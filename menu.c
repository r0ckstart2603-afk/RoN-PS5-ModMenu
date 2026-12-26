#include "menu.h"
#include "mods.h"
#include "ue5.h"

/* ============================================================================
 * RoN Tactical Visual HUD Menu (Native UE5 Canvas Renderer — 100% Zero-Libc)
 * Controls:
 *   L1 + D-PAD DOWN  : Open / Close Menu
 *   L1 / R1          : Switch Category Tabs (when open)
 *   D-PAD UP / DOWN  : Navigate Options
 *   D-PAD LEFT/RIGHT : Adjust Sliders / Cycle Choices
 *   CROSS (X)        : Toggle / Run Action / Equip Weapon
 *   CIRCLE (O)       : Close Menu
 * ============================================================================ */

enum {
    TAB_PLAYER = 0,
    TAB_WEAPONS,
    TAB_OVERLAY,
    TAB_ASSIST,
    TAB_ARMORY,
    TAB_WORLD,
    TAB_COUNT
};

static const char *const k_tab_names[TAB_COUNT] = {
    "PLAYER", "WEAPONS", "ESP", "AIMBOT", "ARMORY", "WORLD"
};

typedef enum {
    ITEM_TOGGLE = 0,
    ITEM_FLOAT,
    ITEM_INT,
    ITEM_CHOICE,
    ITEM_ACTION
} item_kind_t;

typedef struct {
    const char *label;
    const char *desc;
    item_kind_t kind;
    void       *ptr;
    float       fmin, fmax, fstep;
    int         imin, imax, istep;
    int         decimals;
    const char *suffix;
    const char *const *choices;
    int         choice_count;
    int         action_id;
    int         on_change_flag; /* 1=gfx, 2=time, 3=fov, 4=dmg */
} menu_item_t;

enum {
    ACT_HEAL_LIMBS = 1,
    ACT_WEAKEN_ALL,
    ACT_SURRENDER_ALL,
    ACT_INCAPACITATE_ALL,
    ACT_OPEN_DOORS,
    ACT_ENABLE_CHEATS,
    ACT_SCAN_ARMORY,
    ACT_EQUIP_ARMORY_BASE = 100
};

static const char *const k_dmg_labels[]   = { "1x", "2x", "5x", "10x", "50x", "100x" };
static const float       k_dmg_values[]   = { 1.0f, 2.0f, 5.0f, 10.0f, 50.0f, 100.0f };
static const char *const k_assist_modes[] = { "HOLD L2", "HOLD R1", "ALWAYS" };
static const char *const k_assist_bones[] = { "HEAD", "CHEST" };
static const char *const k_fps_labels[]   = { "STOCK", "40 FPS", "60 FPS", "120 FPS", "UNCAPPED" };

static bool     g_menu_open    = false;
static bool     g_show_pill    = true;
static int      g_tab          = TAB_PLAYER;
static int      g_sel[TAB_COUNT];
static int      g_scroll[TAB_COUNT];
static int      g_dmg_idx      = 0;
static uint32_t g_prev_buttons = 0;
static uint32_t g_hold_frames  = 0;
static uint32_t g_frame_tick   = 0;
static int      g_combo_lock   = 0;
static menu_item_t g_items[MAX_ARMORY_WEAPONS + 4];

void menu_init(void) {
    g_menu_open    = false;
    g_show_pill    = true;
    g_tab          = TAB_PLAYER;
    g_dmg_idx      = 0;
    g_prev_buttons = 0;
    g_hold_frames  = 0;
    g_frame_tick   = 0;
    g_combo_lock   = 0;
    gt_zero(g_sel, sizeof(g_sel));
    gt_zero(g_scroll, sizeof(g_scroll));
}

bool menu_is_open(void) {
    return g_menu_open;
}

void menu_set_open(bool open) {
    g_menu_open = open;
}

static void sync_dmg_idx_from_state(void) {
    int best = 0;
    float best_d = 9999.0f;
    for (int i = 0; i < 6; i++) {
        float d = gt_fabsf(g_mods.dmg_mult - k_dmg_values[i]);
        if (d < best_d) { best_d = d; best = i; }
    }
    g_dmg_idx = best;
}

static int build_tab_items(int tab, menu_item_t *out, int max_items) {
    int n = 0;
    #define ADD_TOGGLE(lbl, dsc, field, chg) do { \
        if (n < max_items) { \
            out[n++] = (menu_item_t){ (lbl), (dsc), ITEM_TOGGLE, &(field), 0,0,0, 0,0,0, 0, "", NULL, 0, 0, (chg) }; \
        } \
    } while (0)
    #define ADD_FLOAT(lbl, dsc, field, mn, mx, st, dec, sfx, chg) do { \
        if (n < max_items) { \
            out[n++] = (menu_item_t){ (lbl), (dsc), ITEM_FLOAT, &(field), (mn),(mx),(st), 0,0,0, (dec), (sfx), NULL, 0, 0, (chg) }; \
        } \
    } while (0)
    #define ADD_INT(lbl, dsc, field, mn, mx, st, sfx, chg) do { \
        if (n < max_items) { \
            out[n++] = (menu_item_t){ (lbl), (dsc), ITEM_INT, &(field), 0,0,0, (mn),(mx),(st), 0, (sfx), NULL, 0, 0, (chg) }; \
        } \
    } while (0)
    #define ADD_CHOICE(lbl, dsc, field, arr, cnt, chg) do { \
        if (n < max_items) { \
            out[n++] = (menu_item_t){ (lbl), (dsc), ITEM_CHOICE, &(field), 0,0,0, 0,(cnt)-1,1, 0, "", (arr), (cnt), 0, (chg) }; \
        } \
    } while (0)
    #define ADD_ACTION(lbl, dsc, aid) do { \
        if (n < max_items) { \
            out[n++] = (menu_item_t){ (lbl), (dsc), ITEM_ACTION, NULL, 0,0,0, 0,0,0, 0, "", NULL, 0, (aid), 0 }; \
        } \
    } while (0)

    switch (tab) {
    case TAB_PLAYER:
        ADD_TOGGLE("God Mode (Invincible)", "Native CheatManager GodMode + health lock", g_mods.god_mode, 0);
        ADD_TOGGLE("Infinite Health & No Bleed", "Locks HP to max, clears bleed & heals limbs", g_mods.inf_health_no_bleed, 0);
        ADD_ACTION("Instant Full Limb Heal", "Immediately restores all limb health to 100%", ACT_HEAL_LIMBS);
        ADD_TOGGLE("No Injury / Carry Slowdown", "Removes leg injury & body-carry move penalty", g_mods.no_injury_slowdown, 0);
        ADD_FLOAT ("Walk Speed Multiplier", "Scales tactical walk speed (1.0x - 3.0x)", g_mods.speed_mult, 1.0f, 3.0f, 0.25f, 2, "x", 0);
        ADD_FLOAT ("Sprint / Low-Ready Boost", "Scales low-ready sprint speed (1.0x - 3.0x)", g_mods.sprint_mult, 1.0f, 3.0f, 0.25f, 2, "x", 0);
        break;

    case TAB_WEAPONS:
        sync_dmg_idx_from_state();
        ADD_TOGGLE("Infinite Ammo / No Reload", "Safe player-only native bInfiniteAmmo bit", g_mods.inf_ammo, 0);
        ADD_TOGGLE("Shoot-to-Incapacitate (No Kill)", "Any bullet drops targets alive for zip-tie arrest", g_mods.non_lethal_bullets, 0);
        ADD_TOGGLE("No Recoil", "Zeroes weapon recoil & live camera kick", g_mods.no_recoil, 0);
        ADD_TOGGLE("No Spread (Laser Accurate)", "Zeroes hipfire, ADS & movement bullet spread", g_mods.no_spread, 0);
        ADD_FLOAT ("Rapid Fire Multiplier", "Increases weapon fire rate (1.0x - 4.0x)", g_mods.fire_rate_mult, 1.0f, 4.0f, 0.25f, 2, "x", 0);
        ADD_CHOICE("Weapon Damage Multiplier", "One-hit kill / boosted bullet damage", g_dmg_idx, k_dmg_labels, 6, 4);
        ADD_TOGGLE("Infinite SWAT Tactical Gear", "Unlimited flashbangs, stingers, C2 & wedges", g_mods.inf_swat_gear, 0);
        break;

    case TAB_OVERLAY:
        ADD_TOGGLE("Master ESP Overlay", "Enable 2D tactical unit overlay on screen", g_mods.hud_overlay, 0);
        ADD_TOGGLE("2D Unit Boxes", "Draw color-coded bounding boxes around units", g_mods.show_boxes, 0);
        ADD_TOGGLE("Health Bars", "Vertical HP bar next to each unit box", g_mods.show_health_bars, 0);
        ADD_TOGGLE("Hostile Snaplines", "Draw tactical tracers to active suspects", g_mods.show_snaplines, 0);
        ADD_TOGGLE("Status & Distance Labels", "Show HOSTILE/SURR/INCAP/CIV tag + distance (m)", g_mods.show_names_dist, 0);
        ADD_TOGGLE("Show Suspects", "Display armed & surrendered suspects", g_mods.show_suspects, 0);
        ADD_TOGGLE("Show Civilians", "Display civilians in yellow", g_mods.show_civilians, 0);
        ADD_TOGGLE("Show SWAT Team", "Display friendly SWAT officers in cyan", g_mods.show_swat, 0);
        ADD_TOGGLE("Hide Downed / Arrested", "Declutter ESP by hiding neutralized units", g_mods.hide_downed, 0);
        ADD_TOGGLE("Evidence Wall Markers", "Native RoN evidence highlight markers", g_mods.evidence_markers, 0);
        ADD_TOGGLE("Objective Wall Markers", "Native RoN mission objective markers", g_mods.objective_markers, 0);
        break;

    case TAB_ASSIST:
        ADD_TOGGLE("Solo AI Target Assist", "Smoothly tracks active hostile AI in FOV", g_mods.assist_enabled, 0);
        ADD_CHOICE("Activation Trigger", "Choose when target assist engages", g_mods.assist_mode, k_assist_modes, 3, 0);
        ADD_CHOICE("Target Bone", "Aim point: Head or Center Mass (Chest)", g_mods.assist_bone, k_assist_bones, 2, 0);
        ADD_TOGGLE("Draw FOV Circle", "Show aiming reticle FOV ring on screen", g_mods.assist_fov_circle, 0);
        ADD_FLOAT ("FOV Radius", "Screen-space lock radius in pixels", g_mods.assist_fov_px, 60.0f, 400.0f, 20.0f, 0, " px", 0);
        ADD_FLOAT ("Aim Smoothness", "1.0 = Instant Snap | 12.0 = Ultra Smooth", g_mods.assist_smooth, 1.0f, 12.0f, 0.5f, 1, "", 0);
        ADD_TOGGLE("Ignore Surrendered Suspects", "Avoid locking onto surrendering hostiles", g_mods.assist_ignore_surrendered, 0);
        break;

    case TAB_ARMORY:
        ADD_ACTION("Scan Level Weapons", "Find every firearm loaded in this map", ACT_SCAN_ARMORY);
        for (int i = 0; i < g_mods.armory_count && n < max_items; i++) {
            out[n++] = (menu_item_t){
                g_mods.armory[i].name,
                "Press X to add to inventory & equip in hands",
                ITEM_ACTION, NULL, 0,0,0, 0,0,0, 0, "", NULL, 0,
                ACT_EQUIP_ARMORY_BASE + i, 0
            };
        }
        break;

    case TAB_WORLD:
        ADD_FLOAT ("Slow-Mo / Time Dilation", "0.25x Bullet Time | 1.0x Stock | 2.0x Fast", g_mods.time_dilation, 0.15f, 2.0f, 0.10f, 2, "x", 2);
        ADD_FLOAT ("Field of View (FOV)", "Live camera FOV (60 - 130 deg)", g_mods.fov, 60.0f, 130.0f, 5.0f, 0, " deg", 3);
        ADD_TOGGLE("Freeze AI Movement", "Freezes suspects & civilians in place", g_mods.freeze_ai, 0);
        ADD_TOGGLE("Invisible to AI (Blind AI)", "Hostiles ignore & will not target you", g_mods.ai_blind, 0);
        ADD_ACTION("Force Surrender All Suspects", "Makes every suspect drop guns & kneel to zip-tie", ACT_SURRENDER_ALL);
        ADD_ACTION("Incapacitate All Suspects", "Drops every suspect alive & zip-tieable", ACT_INCAPACITATE_ALL);
        ADD_ACTION("Weaken All Hostiles", "Drops all enemy health via CheatManager", ACT_WEAKEN_ALL);
        ADD_ACTION("Open All Mission Doors", "Unlocks & opens every door on the map", ACT_OPEN_DOORS);
        ADD_CHOICE("FPS Cap (t.MaxFPS)", "Unlock 120Hz or uncapped frame rate", g_mods.fps_cap_idx, k_fps_labels, 5, 1);
        ADD_TOGGLE("Disable VSync", "Lower input latency (r.VSync 0)", g_mods.vsync_off, 1);
        ADD_TOGGLE("No Motion Blur", "Crisp image while turning", g_mods.no_motion_blur, 1);
        ADD_TOGGLE("No Depth of Field", "Disable ADS / background blur", g_mods.no_dof, 1);
        ADD_TOGGLE("No Bloom / Lens Flare", "Cleaner high-contrast night lighting", g_mods.no_bloom, 1);
        ADD_INT   ("Screen Percentage", "Internal resolution scale (50% - 100%)", g_mods.screen_pct, 50, 100, 5, "%", 1);
        ADD_ACTION("Activate UE5 CheatManager", "Manually spawn UReadyOrNotCheatManager", ACT_ENABLE_CHEATS);
        ADD_TOGGLE("Show Closed Watermark Pill", "Show/hide compact top-left status badge", g_show_pill, 0);
        break;
    }

    #undef ADD_TOGGLE
    #undef ADD_FLOAT
    #undef ADD_INT
    #undef ADD_CHOICE
    #undef ADD_ACTION
    return n;
}

static void trigger_on_change(int flag) {
    if (flag == 1) {
        g_mods.no_lens_flare = g_mods.no_bloom;
        g_mods.req_apply_gfx = 1;
    } else if (flag == 2) {
        g_mods.req_apply_time = 1;
    } else if (flag == 3) {
        g_mods.req_apply_fov = 1;
    } else if (flag == 4) {
        if (g_dmg_idx < 0) g_dmg_idx = 0;
        if (g_dmg_idx > 5) g_dmg_idx = 5;
        g_mods.dmg_mult = k_dmg_values[g_dmg_idx];
    }
}

static void run_action(int action_id) {
    if (action_id == ACT_HEAL_LIMBS) {
        g_mods.req_heal_limbs = 1;
    } else if (action_id == ACT_WEAKEN_ALL) {
        g_mods.req_weaken_all = 1;
    } else if (action_id == ACT_SURRENDER_ALL) {
        g_mods.req_surrender_all = 1;
    } else if (action_id == ACT_INCAPACITATE_ALL) {
        g_mods.req_incapacitate_all = 1;
    } else if (action_id == ACT_OPEN_DOORS) {
        g_mods.req_open_doors = 1;
    } else if (action_id == ACT_ENABLE_CHEATS) {
        g_mods.req_enable_cheats = 1;
    } else if (action_id == ACT_SCAN_ARMORY) {
        g_mods.req_scan_armory = 1;
    } else if (action_id >= ACT_EQUIP_ARMORY_BASE) {
        g_mods.req_equip_armory_idx = action_id - ACT_EQUIP_ARMORY_BASE;
    }
}

static int count_active_mods(void) {
    int c = 0;
    if (g_mods.god_mode) c++;
    if (g_mods.inf_health_no_bleed) c++;
    if (g_mods.no_injury_slowdown) c++;
    if (g_mods.speed_mult > 1.01f) c++;
    if (g_mods.sprint_mult > 1.01f) c++;
    if (g_mods.inf_ammo) c++;
    if (g_mods.non_lethal_bullets) c++;
    if (g_mods.no_recoil) c++;
    if (g_mods.no_spread) c++;
    if (g_mods.fire_rate_mult > 1.01f) c++;
    if (g_mods.dmg_mult > 1.01f) c++;
    if (g_mods.inf_swat_gear) c++;
    if (g_mods.hud_overlay) c++;
    if (g_mods.assist_enabled) c++;
    if (g_mods.freeze_ai) c++;
    if (g_mods.ai_blind) c++;
    if (gt_fabsf(g_mods.time_dilation - 1.0f) > 0.02f) c++;
    return c;
}

static void draw_rect_border(void *hud, float x, float y, float w, float h, float t, FLinearColor col) {
    if (t < 1.0f) t = 1.0f;
    ue_draw_rect(hud, x, y, w, t, col);
    ue_draw_rect(hud, x, y + h - t, w, t, col);
    ue_draw_rect(hud, x, y + t, t, h - 2.0f * t, col);
    ue_draw_rect(hud, x + w - t, y + t, t, h - 2.0f * t, col);
}

static void draw_corner_brackets(void *hud, float x, float y, float w, float h, float len, float t, FLinearColor col) {
    if (t < 1.5f) t = 1.5f;
    /* Top-left */
    ue_draw_rect(hud, x, y, len, t, col);
    ue_draw_rect(hud, x, y, t, len, col);
    /* Top-right */
    ue_draw_rect(hud, x + w - len, y, len, t, col);
    ue_draw_rect(hud, x + w - t, y, t, len, col);
    /* Bottom-left */
    ue_draw_rect(hud, x, y + h - t, len, t, col);
    ue_draw_rect(hud, x, y + h - len, t, len, col);
    /* Bottom-right */
    ue_draw_rect(hud, x + w - len, y + h - t, len, t, col);
    ue_draw_rect(hud, x + w - t, y + h - len, t, len, col);
}

static void handle_input(uint32_t btns, menu_item_t *items, int count) {
    if (btns & PAD_INTERCEPTED) {
        g_prev_buttons = 0;
        g_hold_frames  = 0;
        return;
    }

    uint32_t pressed = btns & ~g_prev_buttons;

    /* Toggle keybind: L3 + D-PAD DOWN (clean, no command wheel) OR L1 + D-PAD DOWN */
    if (((btns & PAD_L3) || (btns & PAD_L1)) && (pressed & PAD_DOWN)) {
        g_menu_open  = !g_menu_open;
        g_combo_lock = 18;
        g_prev_buttons = btns;
        gt_record_menu_event(g_menu_open ? "OPENED (" : "CLOSED (",
                             (btns & PAD_L3) ? "L3+DOWN)" : "L1+DOWN)");
        return;
    }

    if (g_combo_lock > 0) g_combo_lock--;

    if (!g_menu_open) {
        g_prev_buttons = btns;
        g_hold_frames  = 0;
        return;
    }

    uint32_t nav_mask = PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT;
    uint32_t repeat   = 0;
    if (btns & nav_mask) {
        g_hold_frames++;
        if (g_hold_frames > 18 && (g_hold_frames % 5) == 0) {
            repeat = btns & nav_mask;
        }
    } else {
        g_hold_frames = 0;
    }
    uint32_t trig = pressed | repeat;

    if (pressed & PAD_CIRCLE) {
        g_menu_open = false;
        g_prev_buttons = btns;
        gt_record_menu_event("CLOSED (CIRCLE)", NULL);
        return;
    }

    if (g_combo_lock == 0) {
        if (pressed & PAD_L1) {
            g_tab = (g_tab + TAB_COUNT - 1) % TAB_COUNT;
            g_prev_buttons = btns;
            gt_record_menu_event("TAB -> ", k_tab_names[g_tab]);
            return;
        }
        if (pressed & PAD_R1) {
            g_tab = (g_tab + 1) % TAB_COUNT;
            g_prev_buttons = btns;
            gt_record_menu_event("TAB -> ", k_tab_names[g_tab]);
            return;
        }
    }

    if (count <= 0) {
        g_prev_buttons = btns;
        return;
    }

    int sel = g_sel[g_tab];
    if (sel < 0) sel = 0;
    if (sel >= count) sel = count - 1;

    if (trig & PAD_UP) {
        sel = (sel + count - 1) % count;
    } else if (trig & PAD_DOWN) {
        sel = (sel + 1) % count;
    }
    g_sel[g_tab] = sel;

    menu_item_t *it = &items[sel];

    if (it->kind == ITEM_TOGGLE) {
        if ((pressed & PAD_CROSS) || (pressed & PAD_LEFT) || (pressed & PAD_RIGHT)) {
            bool *bp = (bool *)it->ptr;
            *bp = !(*bp);
            trigger_on_change(it->on_change_flag);
            gt_record_menu_event(*bp ? "ON: " : "OFF: ", it->label);
        }
    } else if (it->kind == ITEM_FLOAT) {
        float *fp = (float *)it->ptr;
        if (trig & PAD_LEFT) {
            *fp -= it->fstep;
            if (*fp < it->fmin) *fp = it->fmin;
            trigger_on_change(it->on_change_flag);
        } else if (trig & PAD_RIGHT) {
            *fp += it->fstep;
            if (*fp > it->fmax) *fp = it->fmax;
            trigger_on_change(it->on_change_flag);
        } else if (pressed & PAD_CROSS) {
            *fp = (it->fmin <= 1.0f && it->fmax >= 1.0f) ? 1.0f : it->fmin;
            trigger_on_change(it->on_change_flag);
        }
    } else if (it->kind == ITEM_INT) {
        int *ip = (int *)it->ptr;
        if (trig & PAD_LEFT) {
            *ip -= it->istep;
            if (*ip < it->imin) *ip = it->imin;
            trigger_on_change(it->on_change_flag);
        } else if (trig & PAD_RIGHT) {
            *ip += it->istep;
            if (*ip > it->imax) *ip = it->imax;
            trigger_on_change(it->on_change_flag);
        }
    } else if (it->kind == ITEM_CHOICE) {
        int *ip = (int *)it->ptr;
        if (trig & PAD_LEFT) {
            *ip = (*ip + it->choice_count - 1) % it->choice_count;
            trigger_on_change(it->on_change_flag);
        } else if ((trig & PAD_RIGHT) || (pressed & PAD_CROSS)) {
            *ip = (*ip + 1) % it->choice_count;
            trigger_on_change(it->on_change_flag);
        }
    } else if (it->kind == ITEM_ACTION) {
        if (pressed & PAD_CROSS) {
            gt_record_menu_event("ACTION: ", it->label);
            run_action(it->action_id);
        }
    }

    g_prev_buttons = btns;
}

void menu_tick_and_draw(void *hud, void *canvas, uint32_t pad_buttons) {
    if (!is_valid_ptr(hud) || !is_valid_ptr(canvas)) return;
    g_frame_tick++;

    int count = build_tab_items(g_tab, g_items, MAX_ARMORY_WEAPONS + 4);
    handle_input(pad_buttons, g_items, count);

    count = build_tab_items(g_tab, g_items, MAX_ARMORY_WEAPONS + 4);
    if (g_sel[g_tab] >= count) g_sel[g_tab] = (count > 0) ? (count - 1) : 0;

    int32_t sw = *(int32_t *)((uint8_t *)canvas + OFF_CANVAS_SIZEX);
    int32_t sh = *(int32_t *)((uint8_t *)canvas + OFF_CANVAS_SIZEY);
    if (sw < 320 || sh < 240) { sw = 1920; sh = 1080; }
    float S = (float)sh / 1080.0f;
    if (S < 0.7f) S = 0.7f;
    if (S > 2.2f) S = 2.2f;

    /* Palette */
    const FLinearColor col_bg      = { 0.03f, 0.05f, 0.08f, 0.92f };
    const FLinearColor col_header  = { 0.05f, 0.09f, 0.14f, 0.96f };
    const FLinearColor col_telem   = { 0.04f, 0.07f, 0.11f, 0.94f };
    const FLinearColor col_cyan    = { 0.10f, 0.88f, 1.00f, 1.00f };
    const FLinearColor col_cyan_lo = { 0.10f, 0.88f, 1.00f, 0.20f };
    const FLinearColor col_border  = { 0.16f, 0.36f, 0.48f, 0.78f };
    const FLinearColor col_white   = { 0.95f, 0.97f, 1.00f, 1.00f };
    const FLinearColor col_muted   = { 0.66f, 0.74f, 0.82f, 0.98f };
    const FLinearColor col_on_bg   = { 0.08f, 0.45f, 0.24f, 0.94f };
    const FLinearColor col_on_fg   = { 0.35f, 1.00f, 0.58f, 1.00f };
    const FLinearColor col_off_bg  = { 0.11f, 0.14f, 0.19f, 0.92f };
    const FLinearColor col_off_fg  = { 0.60f, 0.65f, 0.72f, 0.98f };
    const FLinearColor col_amber   = { 1.00f, 0.72f, 0.18f, 1.00f };
    const FLinearColor col_red     = { 1.00f, 0.28f, 0.32f, 1.00f };

    /* Compact collapsed pill when closed (inside TV safe-zone, below top-left FPS overlay) */
    if (!g_menu_open) {
        if (!g_show_pill) return;
        float px = 76.0f * S, py = 110.0f * S;
        float pw = 324.0f * S, ph = 32.0f * S;
        int active = count_active_mods();

        ue_draw_rect(hud, px, py, pw, ph, col_bg);
        ue_draw_rect(hud, px, py, 4.0f * S, ph, col_cyan);
        draw_rect_border(hud, px, py, pw, ph, 1.2f * S, col_border);
        if (g_hook_stage < 6) g_hook_stage = 6;

        char pill_txt[64];
        char *p = gt_append_str(pill_txt, pill_txt + sizeof(pill_txt) - 1, "RON HUD " RON_MENU_VERSION " [L3+DOWN] | ");
        if (active > 0) {
            p = gt_append_int(p, pill_txt + sizeof(pill_txt) - 1, active);
            gt_append_str(p, pill_txt + sizeof(pill_txt) - 1, " ON");
        } else {
            gt_append_str(p, pill_txt + sizeof(pill_txt) - 1, "READY");
        }
        ue_draw_text(hud, pill_txt, px + 12.0f * S, py + 8.0f * S, 0.92f * S, col_white);
        if (g_hook_stage < 7) g_hook_stage = 7;
        return;
    }

    g_menu_stage = 10;

    /* Main Tactical Panel Geometry (inside TV safe-zone, cleanly below top-left FPS overlay) */
    const int max_vis = 9;
    float panel_w = 576.0f * S;
    float row_h   = 40.0f * S;
    float head_h  = 52.0f * S;
    float telem_h = 30.0f * S;
    float tab_h   = 36.0f * S;
    float list_h  = (float)max_vis * row_h + 12.0f * S;
    float desc_h  = 30.0f * S;
    float foot_h  = 30.0f * S;
    float panel_h = head_h + telem_h + tab_h + list_h + desc_h + foot_h;

    float x = 76.0f * S;
    float y = 118.0f * S;

    int active_cnt = count_active_mods();
    float bw = 104.0f * S, bh = 24.0f * S;
    float bx = x + panel_w - bw - 14.0f * S;
    float by = y + 14.0f * S;
    float ty = y + head_h;
    float tab_y = ty + telem_h;
    float tw = panel_w / (float)TAB_COUNT;
    float list_y = tab_y + tab_h + 6.0f * S;
    float desc_y = tab_y + tab_h + list_h;
    float foot_y = desc_y + desc_h;

    int sel = g_sel[g_tab];
    int scr = g_scroll[g_tab];
    if (sel < scr) scr = sel;
    if (sel >= scr + max_vis) scr = sel - max_vis + 1;
    if (scr < 0) scr = 0;
    if (count > max_vis && scr > count - max_vis) scr = count - max_vis;
    if (count <= max_vis) scr = 0;
    g_scroll[g_tab] = scr;

    int vis_end = scr + max_vis;
    if (vis_end > count) vis_end = count;

    float pulse = 0.78f + 0.22f * gt_sinf((float)(g_frame_tick & 0xFFFFU) * 0.12f);

    /* ========================================================================
     * PASS 1: ALL RECTANGLES (single FCanvasTileItem batch, zero line switches!)
     * ======================================================================== */
    g_menu_stage = 11;

    /* Shadow + main body + border + brackets */
    ue_draw_rect(hud, x + 6.0f * S, y + 6.0f * S, panel_w, panel_h, (FLinearColor){ 0, 0, 0, 0.55f });
    ue_draw_rect(hud, x, y, panel_w, panel_h, col_bg);
    draw_rect_border(hud, x, y, panel_w, panel_h, 1.5f * S, col_border);
    ue_draw_rect(hud, x, y, panel_w, 3.0f * S, col_cyan);
    draw_corner_brackets(hud, x - 3.0f * S, y - 3.0f * S, panel_w + 6.0f * S, panel_h + 6.0f * S, 16.0f * S, 2.2f * S, col_cyan);

    /* Header + active badge */
    ue_draw_rect(hud, x, y + 3.0f * S, panel_w, head_h - 3.0f * S, col_header);
    ue_draw_rect(hud, bx, by, bw, bh, active_cnt > 0 ? col_on_bg : col_off_bg);
    draw_rect_border(hud, bx, by, bw, bh, 1.2f * S, active_cnt > 0 ? col_on_fg : col_border);

    /* Telemetry strip */
    ue_draw_rect(hud, x, ty, panel_w, telem_h, col_telem);
    ue_draw_rect(hud, x, ty, panel_w, 1.2f * S, col_border);

    /* Tab bar + active tab highlight */
    ue_draw_rect(hud, x, tab_y, panel_w, tab_h, (FLinearColor){ 0.04f, 0.06f, 0.10f, 0.96f });
    ue_draw_rect(hud, x, tab_y, panel_w, 1.2f * S, col_border);
    ue_draw_rect(hud, x, tab_y + tab_h, panel_w, 1.2f * S, col_border);
    {
        float tx = x + tw * (float)g_tab;
        ue_draw_rect(hud, tx + 2.0f * S, tab_y + 2.0f * S, tw - 4.0f * S, tab_h - 4.0f * S, col_cyan_lo);
        ue_draw_rect(hud, tx + 4.0f * S, tab_y + tab_h - 3.0f * S, tw - 8.0f * S, 3.0f * S, col_cyan);
    }

    /* Option row backgrounds & widget shapes */
    g_menu_stage = 12;
    float ctrl_right = x + panel_w - 24.0f * S;
    for (int i = scr; i < vis_end; i++) {
        int slot = i - scr;
        float ry = list_y + (float)slot * row_h;
        bool is_sel = (i == sel);
        menu_item_t *it = &g_items[i];

        if (is_sel) {
            FLinearColor sel_bg = { 0.08f, 0.30f, 0.42f, 0.42f * pulse + 0.18f };
            ue_draw_rect(hud, x + 8.0f * S, ry + 2.0f * S, panel_w - 22.0f * S, row_h - 4.0f * S, sel_bg);
            ue_draw_rect(hud, x + 8.0f * S, ry + 2.0f * S, 4.0f * S, row_h - 4.0f * S, col_cyan);
            draw_rect_border(hud, x + 8.0f * S, ry + 2.0f * S, panel_w - 22.0f * S, row_h - 4.0f * S, 1.0f * S, (FLinearColor){ 0.10f, 0.88f, 1.0f, 0.55f });
        } else if ((slot & 1) == 1) {
            ue_draw_rect(hud, x + 8.0f * S, ry + 2.0f * S, panel_w - 22.0f * S, row_h - 4.0f * S, (FLinearColor){ 1.0f, 1.0f, 1.0f, 0.03f });
        }

        if (it->kind == ITEM_TOGGLE) {
            bool on = *(bool *)it->ptr;
            float pw = 66.0f * S, ph = 22.0f * S;
            float px = ctrl_right - pw;
            float py = ry + (row_h - ph) * 0.5f;
            ue_draw_rect(hud, px, py, pw, ph, on ? col_on_bg : col_off_bg);
            draw_rect_border(hud, px, py, pw, ph, 1.2f * S, on ? col_on_fg : col_border);
        } else if (it->kind == ITEM_FLOAT || it->kind == ITEM_INT) {
            float val = (it->kind == ITEM_FLOAT) ? *(float *)it->ptr : (float)(*(int *)it->ptr);
            float mn  = (it->kind == ITEM_FLOAT) ? it->fmin : (float)it->imin;
            float mx  = (it->kind == ITEM_FLOAT) ? it->fmax : (float)it->imax;
            float pct = (mx > mn) ? (val - mn) / (mx - mn) : 0.0f;
            if (pct < 0.0f) pct = 0.0f;
            if (pct > 1.0f) pct = 1.0f;

            float bar_w = 115.0f * S, bar_h = 8.0f * S;
            float val_w = 78.0f * S;
            float bar_x = ctrl_right - val_w - bar_w - 8.0f * S;
            float bar_y = ry + (row_h - bar_h) * 0.5f;

            ue_draw_rect(hud, bar_x, bar_y, bar_w, bar_h, col_off_bg);
            if (pct > 0.001f) ue_draw_rect(hud, bar_x, bar_y, bar_w * pct, bar_h, col_cyan);
            draw_rect_border(hud, bar_x, bar_y, bar_w, bar_h, 1.0f * S, col_border);
            float kx = bar_x + bar_w * pct - 3.0f * S;
            ue_draw_rect(hud, kx, bar_y - 3.0f * S, 6.0f * S, bar_h + 6.0f * S, col_white);
        } else if (it->kind == ITEM_CHOICE) {
            float pw = 128.0f * S, ph = 24.0f * S;
            float px = ctrl_right - pw;
            float py = ry + (row_h - ph) * 0.5f;
            ue_draw_rect(hud, px, py, pw, ph, col_off_bg);
            draw_rect_border(hud, px, py, pw, ph, 1.2f * S, is_sel ? col_cyan : col_border);
        } else if (it->kind == ITEM_ACTION) {
            float pw = 96.0f * S, ph = 24.0f * S;
            float px = ctrl_right - pw;
            float py = ry + (row_h - ph) * 0.5f;
            ue_draw_rect(hud, px, py, pw, ph, (FLinearColor){ 0.30f, 0.20f, 0.04f, 0.85f });
            draw_rect_border(hud, px, py, pw, ph, 1.2f * S, is_sel ? col_amber : col_border);
        }
    }

    /* Scrollbar */
    if (count > max_vis) {
        float track_x = x + panel_w - 10.0f * S;
        float track_y = list_y + 2.0f * S;
        float track_h = (float)max_vis * row_h - 4.0f * S;
        float thumb_h = track_h * ((float)max_vis / (float)count);
        if (thumb_h < 22.0f * S) thumb_h = 22.0f * S;
        float thumb_y = track_y + (track_h - thumb_h) * ((float)scr / (float)(count - max_vis));
        ue_draw_rect(hud, track_x, track_y, 4.0f * S, track_h, col_off_bg);
        ue_draw_rect(hud, track_x, thumb_y, 4.0f * S, thumb_h, col_cyan);
    }

    /* Description + Footer bars */
    ue_draw_rect(hud, x, desc_y, panel_w, desc_h, col_telem);
    ue_draw_rect(hud, x, desc_y, panel_w, 1.2f * S, col_border);
    ue_draw_rect(hud, x, foot_y, panel_w, foot_h, col_header);
    ue_draw_rect(hud, x, foot_y, panel_w, 1.2f * S, col_border);

    /* ========================================================================
     * PASS 2: ALL TEXT (single clean AHUD::DrawText per string, 50% less alloc!)
     * ======================================================================== */
    g_menu_stage = 13;

    ue_draw_text(hud, "READY OR NOT // TACTICAL HUD", x + 16.0f * S, y + 12.0f * S, 1.20f * S, col_white);
    ue_draw_text(hud, "PS5 14.42  |  " RON_MENU_VERSION, x + 16.0f * S, y + 33.0f * S, 0.80f * S, col_cyan);

    char badge[32];
    char *bp = gt_append_int(badge, badge + sizeof(badge) - 1, active_cnt);
    gt_append_str(bp, badge + sizeof(badge) - 1, " ACTIVE");
    ue_draw_text(hud, badge, bx + 14.0f * S, by + 5.0f * S, 0.85f * S, active_cnt > 0 ? col_on_fg : col_muted);

    char telem[128];
    char *tp = telem;
    char *tend = telem + sizeof(telem) - 1;
    tp = gt_append_str(tp, tend, "HP:");
    tp = gt_append_int(tp, tend, g_mods.live_hp);
    tp = gt_append_str(tp, tend, "/");
    tp = gt_append_int(tp, tend, g_mods.live_max_hp > 0 ? g_mods.live_max_hp : 100);
    tp = gt_append_str(tp, tend, "  |  HOSTILES:");
    tp = gt_append_int(tp, tend, g_mods.live_suspects_alive);
    tp = gt_append_str(tp, tend, "  |  WEP:");
    tp = gt_append_str_max(tp, tend, g_mods.live_weapon_name, 16);
    gt_append_str(tp, tend, "  |  WEB :6165");
    FLinearColor hp_col = (g_mods.live_hp < 40 && g_mods.live_max_hp > 0) ? col_red : col_muted;
    ue_draw_text(hud, telem, x + 14.0f * S, ty + 8.0f * S, 0.82f * S, hp_col);

    for (int t = 0; t < TAB_COUNT; t++) {
        float tx = x + tw * (float)t;
        if (t == g_tab) {
            ue_draw_text(hud, k_tab_names[t], tx + 14.0f * S, tab_y + 10.0f * S, 0.88f * S, col_cyan);
        } else {
            ue_draw_text(hud, k_tab_names[t], tx + 14.0f * S, tab_y + 10.0f * S, 0.84f * S, col_muted);
        }
    }

    g_menu_stage = 14;
    for (int i = scr; i < vis_end; i++) {
        int slot = i - scr;
        float ry = list_y + (float)slot * row_h;
        bool is_sel = (i == sel);
        menu_item_t *it = &g_items[i];

        ue_draw_text(hud, it->label, x + 22.0f * S, ry + 11.0f * S, 0.94f * S, is_sel ? col_white : col_muted);

        if (it->kind == ITEM_TOGGLE) {
            bool on = *(bool *)it->ptr;
            float pw = 66.0f * S, ph = 22.0f * S;
            float px = ctrl_right - pw;
            float py = ry + (row_h - ph) * 0.5f;
            ue_draw_text(hud, on ? "  ON" : " OFF", px + 14.0f * S, py + 4.0f * S, 0.85f * S, on ? col_on_fg : col_off_fg);
        } else if (it->kind == ITEM_FLOAT || it->kind == ITEM_INT) {
            float val = (it->kind == ITEM_FLOAT) ? *(float *)it->ptr : (float)(*(int *)it->ptr);
            float val_w = 78.0f * S;
            char vbuf[32];
            char *vp = vbuf;
            char *vend = vbuf + sizeof(vbuf) - 1;
            if (it->kind == ITEM_FLOAT) vp = gt_append_fixed(vp, vend, val, it->decimals);
            else                        vp = gt_append_int(vp, vend, *(int *)it->ptr);
            gt_append_str(vp, vend, it->suffix);
            ue_draw_text(hud, vbuf, ctrl_right - val_w, ry + 11.0f * S, 0.90f * S, is_sel ? col_cyan : col_white);
        } else if (it->kind == ITEM_CHOICE) {
            int idx = *(int *)it->ptr;
            if (idx < 0 || idx >= it->choice_count) idx = 0;
            char cbuf[40];
            char *cp = gt_append_str(cbuf, cbuf + sizeof(cbuf) - 1, "< ");
            cp = gt_append_str(cp, cbuf + sizeof(cbuf) - 1, it->choices[idx]);
            gt_append_str(cp, cbuf + sizeof(cbuf) - 1, " >");
            float pw = 128.0f * S, ph = 24.0f * S;
            float px = ctrl_right - pw;
            float py = ry + (row_h - ph) * 0.5f;
            ue_draw_text(hud, cbuf, px + 12.0f * S, py + 5.0f * S, 0.85f * S, is_sel ? col_cyan : col_white);
        } else if (it->kind == ITEM_ACTION) {
            const char *albl = (it->action_id >= ACT_EQUIP_ARMORY_BASE) ? "[X] EQUIP" : "[X] RUN";
            float pw = 96.0f * S, ph = 24.0f * S;
            float px = ctrl_right - pw;
            float py = ry + (row_h - ph) * 0.5f;
            ue_draw_text(hud, albl, px + 12.0f * S, py + 5.0f * S, 0.84f * S, col_amber);
        }
    }

    if (g_tab == TAB_ARMORY && g_mods.armory_count == 0) {
        ue_draw_text(hud, "Press X on 'Scan Level Weapons' to list all guns in this mission.",
                     x + 22.0f * S, list_y + row_h + 18.0f * S, 0.85f * S, col_muted);
    }

    g_menu_stage = 15;
    if (count > 0 && sel < count && g_items[sel].desc) {
        ue_draw_text(hud, g_items[sel].desc, x + 16.0f * S, desc_y + 8.0f * S, 0.82f * S, col_cyan);
    }
    ue_draw_text(hud, "L1/R1 Tabs  |  D-PAD Nav/Slide  |  X Toggle/Run  |  O Close  |  L3+DOWN Hide",
                 x + 14.0f * S, foot_y + 8.0f * S, 0.78f * S, col_muted);

    g_menu_stage = 16;
    g_menu_open_frames++;
}
