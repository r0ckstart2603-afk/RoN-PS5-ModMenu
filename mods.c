#include "mods.h"
#include "menu.h"
#include "ue5.h"

mod_state_t g_mods;

/* Cached original weapon stats so toggling OFF restores stock handling cleanly */
typedef struct {
    void   *wep;
    bool    modified;
    float   damage;
    float   fire_rate;
    float   ads_recoil;
    float   ads_spread;
    float   first_recoil;
    float   first_spread;
    float   vel_spread;
    float   vel_recoil;
    float   recoil_pitch;
    float   recoil_yaw;
    float   refire_delay;
    FVector spread_pat;
} wep_backup_t;

static wep_backup_t g_wep_bk[8];
static int          g_wep_bk_count   = 0;
static void        *g_last_world     = NULL;
static void        *g_last_named_wep = NULL;

static wep_backup_t *find_wep_backup(void *wep) {
    for (int i = 0; i < g_wep_bk_count; i++) {
        if (g_wep_bk[i].wep == wep) return &g_wep_bk[i];
    }
    return NULL;
}

static wep_backup_t *get_or_save_wep_backup(void *wep) {
    wep_backup_t *existing = find_wep_backup(wep);
    if (existing) return existing;
    int slot = (g_wep_bk_count < 8) ? g_wep_bk_count++ : 0;
    wep_backup_t *b = &g_wep_bk[slot];
    uint8_t *p = (uint8_t *)wep;
    b->wep          = wep;
    b->modified     = false;
    b->damage       = *(float *)(p + OFF_WEP_DAMAGE);
    b->fire_rate    = *(float *)(p + OFF_WEP_FIRE_RATE);
    b->ads_recoil   = *(float *)(p + OFF_WEP_ADS_RECOIL_MULT);
    b->ads_spread   = *(float *)(p + OFF_WEP_ADS_SPREAD_MULT);
    b->first_recoil = *(float *)(p + OFF_WEP_FIRST_SHOT_RECOIL);
    b->first_spread = *(float *)(p + OFF_WEP_FIRST_SHOT_SPREAD);
    b->vel_spread   = *(float *)(p + OFF_WEP_VEL_SPREAD_MULT);
    b->vel_recoil   = *(float *)(p + OFF_WEP_VEL_RECOIL_MULT);
    b->recoil_pitch = *(float *)(p + OFF_WEP_RECOIL_PITCH);
    b->recoil_yaw   = *(float *)(p + OFF_WEP_RECOIL_YAW);
    b->refire_delay = *(float *)(p + OFF_WEP_REFIRE_DELAY);
    b->spread_pat   = *(FVector *)(p + OFF_WEP_SPREAD_PATTERN);
    return b;
}

static void clean_weapon_name(const char *raw_name, char *out, size_t out_sz) {
    if (out_sz == 0) return;
    if (!raw_name || !raw_name[0]) {
        gt_append_str(out, out + out_sz - 1, "Unknown");
        return;
    }
    size_t len = gt_strlen(raw_name);
    if (len >= out_sz) len = out_sz - 1;
    gt_copy(out, raw_name, len);
    out[len] = '\0';
    /* Strip trailing _C_12345 instance suffix without calling libc strstr */
    for (size_t i = 0; i + 2 < len; i++) {
        if (out[i] == '_' && out[i + 1] == 'C' && out[i + 2] == '_') {
            out[i] = '\0';
            break;
        }
    }
}

void mods_init_defaults(void) {
    gt_zero(&g_mods, sizeof(g_mods));
    g_mods.speed_mult               = 1.0f;
    g_mods.sprint_mult              = 1.0f;
    g_mods.fire_rate_mult           = 1.0f;
    g_mods.dmg_mult                 = 1.0f;
    g_mods.show_boxes               = true;
    g_mods.show_health_bars         = true;
    g_mods.show_names_dist          = true;
    g_mods.show_suspects            = true;
    g_mods.show_civilians           = true;
    g_mods.show_swat                = false;
    g_mods.hide_downed              = true;
    g_mods.assist_mode              = 0; /* Hold L2 */
    g_mods.assist_bone              = 0; /* Head */
    g_mods.assist_fov_circle        = true;
    g_mods.assist_fov_px            = 160.0f;
    g_mods.assist_smooth            = 4.0f;
    g_mods.assist_ignore_surrendered = true;
    g_mods.time_dilation            = 1.0f;
    g_mods.fov                      = 90.0f;
    g_mods.fps_cap_idx              = 0;
    g_mods.screen_pct               = 100;
    g_mods.req_equip_armory_idx     = -1;
    gt_append_str(g_mods.live_weapon_name, g_mods.live_weapon_name + sizeof(g_mods.live_weapon_name) - 1, "None");
}

/* Native Ready or Not function typedefs */
typedef void   *(*fn_static_class_t)(void);
typedef void    (*fn_get_all_actors_t)(void *world, void *uclass, TArray *out_arr);
typedef uint8_t (*fn_char_bool_t)(void *ch);
typedef float   (*fn_char_float_t)(void *ch);
typedef void   *(*fn_char_ptr_t)(void *ch);
typedef void    (*fn_set_limbs_max_t)(void *health_comp, const uint8_t *limb_type);
typedef uint8_t (*fn_inv_add_t)(void *inv, void *item);
typedef void    (*fn_inv_put_hands_t)(void *inv, void *item, uint8_t inst, uint8_t force, uint8_t multi);
typedef void    (*fn_cm_void_t)(void *cm);
typedef void    (*fn_cm_float_t)(void *cm, float v);
typedef void    (*fn_fmem_free_t)(void *ptr);

static void *ensure_cheat_manager(void *pc) {
    void *cm = ue_get_cheat_mgr(pc);
    if (!cm && is_valid_uobject(pc)) {
        ue_enable_cheats(pc);
        cm = ue_get_cheat_mgr(pc);
    }
    return cm;
}

static void apply_cheat_manager_flags(void *pc) {
    bool need_cm = g_mods.god_mode || g_mods.inf_ammo || g_mods.inf_swat_gear ||
                   g_mods.dmg_mult > 1.01f || g_mods.freeze_ai || g_mods.ai_blind ||
                   g_mods.evidence_markers || g_mods.objective_markers ||
                   g_mods.req_weaken_all || g_mods.req_open_doors || g_mods.req_enable_cheats;

    void *cm = ue_get_cheat_mgr(pc);
    if (!cm) {
        if (!need_cm) return;
        cm = ensure_cheat_manager(pc);
    }
    if (!is_valid_uobject(cm)) {
        /* Retail Shipping build stubs AddCheats() (ret), so clear CM-only one-shots cleanly */
        if (g_mods.req_open_doors) {
            g_mods.req_open_doors = 0;
            ron_notify_async_str("Open Doors requires CheatManager (stripped in Shipping)");
        }
        if (g_mods.req_enable_cheats) {
            g_mods.req_enable_cheats = 0;
            ron_notify_async_str("Shipping build: Direct mods active (CheatManager stripped)");
        }
        return;
    }
    uint8_t *p = (uint8_t *)cm;

    /* GodMode bit 0x04, InfAmmo bit 0x08 at +0x30 */
    if (g_mods.god_mode) p[OFF_CM_FLAGS_30] |= 0x04;
    else                 p[OFF_CM_FLAGS_30] &= ~0x04;

    if (g_mods.inf_ammo) p[OFF_CM_FLAGS_30] |= 0x08;
    else                 p[OFF_CM_FLAGS_30] &= ~0x08;

    /* Global weapon damage multiplier (disabled when Shoot-to-Incapacitate is ON) */
    if (!g_mods.non_lethal_bullets && g_mods.dmg_mult > 1.01f) {
        p[OFF_CM_FLAGS_37] |= 0x01;
        fn_cm_float_t set_dmg = (fn_cm_float_t)(g_eboot_base + OFF_FN_CM_SET_DMG_MULT_WEAPONS);
        set_dmg(cm, g_mods.dmg_mult);
    } else {
        p[OFF_CM_FLAGS_37] &= ~0x01;
    }

    /* Markers at +0x40 */
    if (g_mods.objective_markers) p[OFF_CM_FLAGS_40] |= 0x02;
    else                          p[OFF_CM_FLAGS_40] &= ~0x02;
    if (g_mods.evidence_markers)  p[OFF_CM_FLAGS_40] |= 0x04;
    else                          p[OFF_CM_FLAGS_40] &= ~0x04;

    /* Infinite SWAT Items (0x20) & Freeze AI Movement (0x80) at +0x42 */
    if (g_mods.inf_swat_gear) p[OFF_CM_FLAGS_42] |= 0x20;
    else                      p[OFF_CM_FLAGS_42] &= ~0x20;

    if (g_mods.freeze_ai)     p[OFF_CM_FLAGS_42] |= 0x80;
    else                      p[OFF_CM_FLAGS_42] &= ~0x80;

    /* AI Blind / Disable Targeting (0x02) at +0x43 */
    if (g_mods.ai_blind)      p[OFF_CM_FLAGS_43] |= 0x02;
    else                      p[OFF_CM_FLAGS_43] &= ~0x02;

    if (g_mods.req_weaken_all) {
        g_mods.req_weaken_all = 0;
        fn_cm_void_t fn = (fn_cm_void_t)(g_eboot_base + OFF_FN_CM_WEAKEN_ALL_ENEMIES);
        fn(cm);
        ron_notify_async_str("All Hostiles Weakened!");
    }
    if (g_mods.req_open_doors) {
        g_mods.req_open_doors = 0;
        fn_cm_void_t fn = (fn_cm_void_t)(g_eboot_base + OFF_FN_CM_OPEN_ALL_DOORS);
        fn(cm);
        ron_notify_async_str("All Doors Opened!");
    }
    if (g_mods.req_enable_cheats) {
        g_mods.req_enable_cheats = 0;
        ron_notify_async_str("UE5 CheatManager Active!");
    }
}

static bool g_speed_dirty  = false;
static bool g_sprint_dirty = false;

static void *get_ron_char_uclass(void) {
    static void *cached = NULL;
    if (!cached && g_eboot_base) {
        fn_static_class_t fn = (fn_static_class_t)(g_eboot_base + OFF_FN_RON_CHAR_STATIC_CLASS);
        void *c = fn();
        if (is_valid_ptr(c)) cached = c;
    }
    return cached;
}

static void *get_player_char_uclass(void) {
    static void *cached = NULL;
    if (!cached && g_eboot_base) {
        fn_static_class_t fn = (fn_static_class_t)(g_eboot_base + OFF_FN_PLAYER_CHAR_STATIC_CLASS);
        void *c = fn();
        if (is_valid_ptr(c)) cached = c;
    }
    return cached;
}

static void *get_base_mag_wep_uclass(void) {
    static void *cached = NULL;
    if (!cached && g_eboot_base) {
        fn_static_class_t fn = (fn_static_class_t)(g_eboot_base + OFF_FN_BASE_MAG_WEAPON_STATIC_CLASS);
        void *c = fn();
        if (is_valid_ptr(c)) cached = c;
    }
    return cached;
}

static void apply_player_and_weapon_mods(void *pawn) {
    void *char_cls = get_ron_char_uclass();
    if (!ue_is_a(pawn, char_cls)) {
        g_pawn_is_ron = 0;
        return;
    }
    g_pawn_is_ron = 1;
    bool is_player_char = ue_is_a(pawn, get_player_char_uclass());
    uint8_t *cp = (uint8_t *)pawn;

    /* Health Component (read-only telemetry when mods OFF) */
    void *hcomp = *(void **)(cp + OFF_RON_CHAR_HEALTH_COMP);
    if (is_valid_uobject(hcomp)) {
        uint8_t *hp = (uint8_t *)hcomp;
        float cur_hp = *(float *)(hp + OFF_HEALTH_CURRENT);
        float max_hp = *(float *)(hp + OFF_HEALTH_MAX);
        if (max_hp < 1.0f || max_hp > 10000.0f) max_hp = 100.0f;
        g_mods.live_hp     = (int)cur_hp;
        g_mods.live_max_hp = (int)max_hp;

        if (g_mods.god_mode || g_mods.inf_health_no_bleed) {
            *(float *)(hp + OFF_HEALTH_CURRENT) = max_hp;
            hp[OFF_HEALTH_FLAGS] &= ~0x01;
            float max_rev = *(float *)(hp + OFF_HEALTH_MAX_REVIVE);
            if (max_rev > 0.0f && max_rev < 10000.0f) {
                *(float *)(hp + OFF_HEALTH_REM_REVIVE) = max_rev;
            }
        }
        if (g_mods.req_heal_limbs || g_mods.inf_health_no_bleed || g_mods.god_mode) {
            void **hvt = *(void ***)hcomp;
            if (is_valid_ptr(hvt)) {
                fn_set_limbs_max_t fn = (fn_set_limbs_max_t)hvt[VOFF_HEALTH_SET_LIMBS_MAX / 8];
                if (is_valid_code_ptr((void *)fn)) {
                    for (uint8_t limb = 1; limb <= 5; limb++) {
                        fn(hcomp, &limb);
                    }
                }
            }
            if (g_mods.req_heal_limbs) {
                g_mods.req_heal_limbs = 0;
                ron_notify_async_str("All Limbs & Health Restored!");
            }
        }
    }

    /* Movement Speed & No Injury Slowdown (0x24AC..0x2A30 exist on APlayerCharacter 0x3090!) */
    if (is_player_char && g_mods.no_injury_slowdown) {
        *(float *)(cp + OFF_RON_CHAR_LEG_INJURY_SLOW) = 0.0f;
        *(float *)(cp + OFF_RON_CHAR_CARRY_SLOW)      = 0.0f;
    }
    if (g_mods.speed_mult > 1.01f || g_speed_dirty) {
        void *move = *(void **)(cp + OFF_CHAR_MOVEMENT);
        if (is_valid_uobject(move)) {
            if (g_mods.speed_mult > 1.01f) {
                *(float *)((uint8_t *)move + OFF_MOVE_MAX_WALK_SPEED) = 320.0f * g_mods.speed_mult;
                if (is_player_char) *(float *)(cp + OFF_RON_CHAR_WALK_MULT) = g_mods.speed_mult;
                g_speed_dirty = true;
            } else {
                *(float *)((uint8_t *)move + OFF_MOVE_MAX_WALK_SPEED) = 320.0f;
                if (is_player_char) *(float *)(cp + OFF_RON_CHAR_WALK_MULT) = 1.0f;
                g_speed_dirty = false;
            }
        }
    }
    if (is_player_char) {
        if (g_mods.sprint_mult > 1.01f) {
            *(float *)(cp + OFF_RON_CHAR_SPEED_SPRINT)     = g_mods.sprint_mult;
            *(float *)(cp + OFF_RON_CHAR_SPEED_SPRINT_MAX) = g_mods.sprint_mult;
            g_sprint_dirty = true;
        } else if (g_sprint_dirty) {
            *(float *)(cp + OFF_RON_CHAR_SPEED_SPRINT)     = 1.0f;
            *(float *)(cp + OFF_RON_CHAR_SPEED_SPRINT_MAX) = 1.0f;
            g_sprint_dirty = false;
        }

        if (g_mods.no_recoil) {
            FVector *pr = (FVector *)(cp + OFF_RON_CHAR_PENDING_RECOIL);
            pr->X = 0.0; pr->Y = 0.0; pr->Z = 0.0;
        }
    }

    /* Equipped Weapon (verified ABaseMagazineWeapon via IsA!) */
    fn_char_ptr_t get_wep = (fn_char_ptr_t)(g_eboot_base + OFF_FN_RON_CHAR_GET_EQUIP_WEAPON);
    void *wep = get_wep(pawn);
    if (!ue_is_a(wep, get_base_mag_wep_uclass())) return;

    if (wep != g_last_named_wep) {
        g_last_named_wep = wep;
        char raw_nm[64];
        ue_get_object_name(wep, raw_nm, sizeof(raw_nm));
        clean_weapon_name(raw_nm, g_mods.live_weapon_name, sizeof(g_mods.live_weapon_name));
    }

    bool any_wep_mod = g_mods.inf_ammo || g_mods.no_recoil || g_mods.no_spread ||
                       g_mods.fire_rate_mult > 1.01f || g_mods.dmg_mult > 1.01f ||
                       g_mods.non_lethal_bullets;

    wep_backup_t *bk = find_wep_backup(wep);
    if (!any_wep_mod && (!bk || !bk->modified)) {
        /* Never touch stock weapon fields when all weapon mods are OFF! */
        return;
    }

    if (!bk) bk = get_or_save_wep_backup(wep);
    uint8_t *wp = (uint8_t *)wep;

    if (!any_wep_mod) {
        /* One-time clean restore back to stock stats */
        wp[OFF_WEP_INF_AMMO_FLAGS] &= ~0x01;
        *(float *)(wp + OFF_WEP_ADS_RECOIL_MULT)   = bk->ads_recoil;
        *(float *)(wp + OFF_WEP_FIRST_SHOT_RECOIL) = bk->first_recoil;
        *(float *)(wp + OFF_WEP_VEL_RECOIL_MULT)   = bk->vel_recoil;
        *(float *)(wp + OFF_WEP_RECOIL_PITCH)      = bk->recoil_pitch;
        *(float *)(wp + OFF_WEP_RECOIL_YAW)        = bk->recoil_yaw;
        *(float *)(wp + OFF_WEP_ADS_SPREAD_MULT)   = bk->ads_spread;
        *(float *)(wp + OFF_WEP_FIRST_SHOT_SPREAD) = bk->first_spread;
        *(float *)(wp + OFF_WEP_VEL_SPREAD_MULT)   = bk->vel_spread;
        *(FVector *)(wp + OFF_WEP_SPREAD_PATTERN)  = bk->spread_pat;
        *(float *)(wp + OFF_WEP_FIRE_RATE)         = bk->fire_rate;
        *(float *)(wp + OFF_WEP_REFIRE_DELAY)      = bk->refire_delay;
        *(float *)(wp + OFF_WEP_DAMAGE)            = bk->damage;
        bk->modified = false;
        return;
    }

    bk->modified = true;

    /* Native bInfiniteAmmo bit at +0x16F4 (only on player's ABaseMagazineWeapon!) */
    if (g_mods.inf_ammo) wp[OFF_WEP_INF_AMMO_FLAGS] |= 0x01;
    else                 wp[OFF_WEP_INF_AMMO_FLAGS] &= ~0x01;

    /* Recoil */
    if (g_mods.no_recoil) {
        *(float *)(wp + OFF_WEP_ADS_RECOIL_MULT)   = 0.0f;
        *(float *)(wp + OFF_WEP_FIRST_SHOT_RECOIL) = 0.0f;
        *(float *)(wp + OFF_WEP_VEL_RECOIL_MULT)   = 0.0f;
        *(float *)(wp + OFF_WEP_RECOIL_PITCH)      = 0.0f;
        *(float *)(wp + OFF_WEP_RECOIL_YAW)        = 0.0f;
    } else {
        *(float *)(wp + OFF_WEP_ADS_RECOIL_MULT)   = bk->ads_recoil;
        *(float *)(wp + OFF_WEP_FIRST_SHOT_RECOIL) = bk->first_recoil;
        *(float *)(wp + OFF_WEP_VEL_RECOIL_MULT)   = bk->vel_recoil;
        *(float *)(wp + OFF_WEP_RECOIL_PITCH)      = bk->recoil_pitch;
        *(float *)(wp + OFF_WEP_RECOIL_YAW)        = bk->recoil_yaw;
    }

    /* Spread */
    if (g_mods.no_spread) {
        *(float *)(wp + OFF_WEP_ADS_SPREAD_MULT)   = 0.0f;
        *(float *)(wp + OFF_WEP_FIRST_SHOT_SPREAD) = 0.0f;
        *(float *)(wp + OFF_WEP_VEL_SPREAD_MULT)   = 0.0f;
        FVector *sp = (FVector *)(wp + OFF_WEP_SPREAD_PATTERN);
        FVector *ps = (FVector *)(wp + OFF_WEP_PENDING_SPREAD);
        sp->X = 0.0; sp->Y = 0.0; sp->Z = 0.0;
        ps->X = 0.0; ps->Y = 0.0; ps->Z = 0.0;
    } else {
        *(float *)(wp + OFF_WEP_ADS_SPREAD_MULT)   = bk->ads_spread;
        *(float *)(wp + OFF_WEP_FIRST_SHOT_SPREAD) = bk->first_spread;
        *(float *)(wp + OFF_WEP_VEL_SPREAD_MULT)   = bk->vel_spread;
        *(FVector *)(wp + OFF_WEP_SPREAD_PATTERN)  = bk->spread_pat;
    }

    /* Rapid Fire */
    if (g_mods.fire_rate_mult > 1.01f && bk->fire_rate > 0.001f) {
        *(float *)(wp + OFF_WEP_FIRE_RATE)    = bk->fire_rate / g_mods.fire_rate_mult;
        *(float *)(wp + OFF_WEP_REFIRE_DELAY) = bk->refire_delay / g_mods.fire_rate_mult;
    } else {
        *(float *)(wp + OFF_WEP_FIRE_RATE)    = bk->fire_rate;
        *(float *)(wp + OFF_WEP_REFIRE_DELAY) = bk->refire_delay;
    }

    /* Damage Multiplier (or non-lethal cap when Shoot-to-Incapacitate is ON) */
    if (g_mods.non_lethal_bullets) {
        *(float *)(wp + OFF_WEP_DAMAGE) = (bk->damage > 0.0f && bk->damage < 22.0f) ? bk->damage : 22.0f;
    } else if (g_mods.dmg_mult > 1.01f && bk->damage > 0.0f) {
        *(float *)(wp + OFF_WEP_DAMAGE) = bk->damage * g_mods.dmg_mult;
    } else {
        *(float *)(wp + OFF_WEP_DAMAGE) = bk->damage;
    }
}

static void draw_esp_box(void *hud, float x, float y, float w, float h, float t, FLinearColor col) {
    if (w <= 1.0f || h <= 1.0f) return;
    if (t < 1.5f) t = 1.5f;
    ue_draw_rect(hud, x, y, w, t, col);
    ue_draw_rect(hud, x, y + h - t, w, t, col);
    ue_draw_rect(hud, x, y + t, t, h - 2.0f * t, col);
    ue_draw_rect(hud, x + w - t, y + t, t, h - 2.0f * t, col);
}

static void draw_fov_reticle(void *hud, float cx, float cy, float radius, FLinearColor col) {
    if (radius < 10.0f || radius > 800.0f) return;
    const int dots = 24;
    const float step = 6.28318530718f / (float)dots;
    for (int i = 0; i < dots; i++) {
        float ang = step * (float)i;
        float px = cx + gt_cosf(ang) * radius - 1.5f;
        float py = cy + gt_sinf(ang) * radius - 1.5f;
        ue_draw_rect(hud, px, py, 3.0f, 3.0f, col);
    }
    /* Cardinal tactical ticks */
    ue_draw_rect(hud, cx - 1.0f, cy - radius - 6.0f, 2.0f, 10.0f, col);
    ue_draw_rect(hud, cx - 1.0f, cy + radius - 4.0f, 2.0f, 10.0f, col);
    ue_draw_rect(hud, cx - radius - 6.0f, cy - 1.0f, 10.0f, 2.0f, col);
    ue_draw_rect(hud, cx + radius - 4.0f, cy - 1.0f, 10.0f, 2.0f, col);
}

static void apply_engine_gfx_actions(void *world, void *pc) {
    if (g_mods.req_apply_time) {
        g_mods.req_apply_time = 0;
        ue_set_time_dilation(world, g_mods.time_dilation);
    }
    if (g_mods.req_apply_fov) {
        g_mods.req_apply_fov = 0;
        float fov = g_mods.fov;
        if (!(fov >= 60.0f && fov <= 130.0f)) fov = 90.0f;
        ue_set_fov(fov);
        void *cam = ue_get_camera_mgr(pc);
        if (is_valid_uobject(cam)) {
            *(float *)((uint8_t *)cam + OFF_CAM_DEFAULT_FOV) = fov;
        }
    }
    if (g_mods.req_apply_gfx) {
        g_mods.req_apply_gfx = 0;
        static const int fps_vals[5] = { 60, 40, 60, 120, 0 };
        int fidx = g_mods.fps_cap_idx;
        if (fidx < 0 || fidx >= 5) fidx = 0;
        int spct = g_mods.screen_pct;
        if (spct < 50) spct = 50;
        if (spct > 100) spct = 100;
        char cmd[64];
        char *p = gt_append_str(cmd, cmd + sizeof(cmd) - 1, "t.MaxFPS ");
        gt_append_int(p, cmd + sizeof(cmd) - 1, fps_vals[fidx]);
        ue_exec_console_cmd(world, pc, cmd);
        ue_exec_console_cmd(world, pc, g_mods.vsync_off ? "r.VSync 0" : "r.VSync 1");
        ue_exec_console_cmd(world, pc, g_mods.no_motion_blur ? "r.MotionBlurQuality 0" : "r.MotionBlurQuality 3");
        ue_exec_console_cmd(world, pc, g_mods.no_dof ? "r.DepthOfFieldQuality 0" : "r.DepthOfFieldQuality 2");
        ue_exec_console_cmd(world, pc, g_mods.no_bloom ? "r.BloomQuality 0" : "r.BloomQuality 5");
        ue_exec_console_cmd(world, pc, g_mods.no_lens_flare ? "r.LensFlareQuality 0" : "r.LensFlareQuality 2");
        p = gt_append_str(cmd, cmd + sizeof(cmd) - 1, "r.ScreenPercentage ");
        gt_append_int(p, cmd + sizeof(cmd) - 1, spct);
        ue_exec_console_cmd(world, pc, cmd);
    }
}

static void handle_armory(void *world, void *pawn) {
    if (g_mods.req_scan_armory) {
        g_mods.req_scan_armory = 0;
        g_mods.armory_count = 0;

        /* Use verified ABaseMagazineWeapon::StaticClass() (0x3BEB1D0) */
        fn_static_class_t get_wep_cls = (fn_static_class_t)(g_eboot_base + OFF_FN_BASE_MAG_WEAPON_STATIC_CLASS);
        fn_get_all_actors_t get_all   = (fn_get_all_actors_t)(g_eboot_base + OFF_FN_GS_GET_ALL_ACTORS_OF_CLASS);
        fn_fmem_free_t ffree          = (fn_fmem_free_t)(g_eboot_base + OFF_FN_FMEMORY_FREE);

        void *wep_cls = get_wep_cls();
        if (is_valid_ptr(wep_cls)) {
            TArray arr = { NULL, 0, 0 };
            get_all(world, wep_cls, &arr);
            if (is_valid_ptr(arr.Data) && arr.Num > 0 && arr.Num < 2048) {
                void **ptrs = (void **)arr.Data;
                for (int i = 0; i < arr.Num && g_mods.armory_count < MAX_ARMORY_WEAPONS; i++) {
                    void *w = ptrs[i];
                    if (!is_valid_uobject(w)) continue;
                    char raw_nm[64], clean_nm[48];
                    ue_get_object_name(w, raw_nm, sizeof(raw_nm));
                    clean_weapon_name(raw_nm, clean_nm, sizeof(clean_nm));

                    bool dup = false;
                    for (int k = 0; k < g_mods.armory_count; k++) {
                        if (gt_streq(g_mods.armory[k].name, clean_nm)) { dup = true; break; }
                    }
                    if (dup) continue;

                    g_mods.armory[g_mods.armory_count].actor = w;
                    gt_append_str(g_mods.armory[g_mods.armory_count].name,
                                  g_mods.armory[g_mods.armory_count].name + 47, clean_nm);
                    g_mods.armory_count++;
                }
            }
            if (is_valid_ptr(arr.Data)) ffree(arr.Data);
        }
        ron_notify_async_int("Armory Scanned: ", g_mods.armory_count, " Weapons Found");
    }

    int idx = g_mods.req_equip_armory_idx;
    if (idx >= 0) {
        g_mods.req_equip_armory_idx = -1;
        if (idx < g_mods.armory_count && ue_is_a(pawn, get_ron_char_uclass())) {
            void *target_wep = g_mods.armory[idx].actor;
            void *inv = *(void **)((uint8_t *)pawn + OFF_RON_CHAR_INV_COMP);
            if (ue_is_a(target_wep, get_base_mag_wep_uclass()) && is_valid_uobject(inv)) {
                fn_inv_add_t add_fn = (fn_inv_add_t)(g_eboot_base + OFF_FN_INV_ADD_ITEM);
                fn_inv_put_hands_t put_fn = (fn_inv_put_hands_t)(g_eboot_base + OFF_FN_INV_PUT_IN_HANDS);
                add_fn(inv, target_wep);
                put_fn(inv, target_wep, 1, 1, 1);
                ron_notify_async_pair("Equipped: ", g_mods.armory[idx].name);
            }
        }
    }
}

typedef void (*fn_char_void_t)(void *ch);

static bool g_ai_frozen_dirty = false;

static void run_tactical_overlay_and_assist(void *hud, void *canvas, void *world, void *pc, void *pawn, uint32_t pad_buttons, uint8_t l2_analog) {
    bool do_surrender_all = (g_mods.req_surrender_all != 0);
    bool do_incap_all     = (g_mods.req_incapacitate_all != 0);
    bool do_weaken_all    = (g_mods.req_weaken_all != 0);
    if (do_surrender_all) g_mods.req_surrender_all = 0;
    if (do_incap_all)     g_mods.req_incapacitate_all = 0;
    if (do_weaken_all)    g_mods.req_weaken_all = 0;

    bool do_freeze_pass = g_mods.freeze_ai || g_ai_frozen_dirty;
    if (!g_mods.hud_overlay && !g_mods.assist_enabled && !g_mods.non_lethal_bullets &&
        !do_surrender_all && !do_incap_all && !do_weaken_all && !do_freeze_pass) return;
    if (!is_valid_uobject(world) || !is_valid_uobject(pc) || !is_valid_uobject(pawn)) return;

    int32_t sw = *(int32_t *)((uint8_t *)canvas + OFF_CANVAS_SIZEX);
    int32_t sh = *(int32_t *)((uint8_t *)canvas + OFF_CANVAS_SIZEY);
    if (sw < 320 || sh < 240) { sw = 1920; sh = 1080; }
    float cx = (float)sw * 0.5f;
    float cy = (float)sh * 0.5f;

    if (g_mods.assist_enabled && g_mods.assist_fov_circle) {
        FLinearColor fcol = { 0.10f, 0.90f, 1.0f, 0.55f };
        draw_fov_reticle(hud, cx, cy, g_mods.assist_fov_px, fcol);
    }

    FVector my_loc = {0, 0, 0};
    if (!ue_get_actor_loc(pawn, &my_loc)) return;

    fn_get_all_actors_t get_all    = (fn_get_all_actors_t)(g_eboot_base + OFF_FN_GS_GET_ALL_ACTORS_OF_CLASS);
    fn_char_bool_t is_suspect      = (fn_char_bool_t)(g_eboot_base + OFF_FN_RON_CHAR_IS_SUSPECT);
    fn_char_bool_t is_civilian     = (fn_char_bool_t)(g_eboot_base + OFF_FN_RON_CHAR_IS_CIVILIAN);
    fn_char_bool_t is_dead         = (fn_char_bool_t)(g_eboot_base + OFF_FN_RON_CHAR_IS_DEAD);
    fn_char_float_t get_hp         = (fn_char_float_t)(g_eboot_base + OFF_FN_RON_CHAR_GET_CURRENT_HEALTH);
    fn_char_void_t fn_incapacitate = (fn_char_void_t)(g_eboot_base + OFF_FN_RON_CHAR_INCAPACITATE);
    fn_fmem_free_t ffree           = (fn_fmem_free_t)(g_eboot_base + OFF_FN_FMEMORY_FREE);

    void *char_cls = get_ron_char_uclass();
    if (!is_valid_ptr(char_cls)) return;

    TArray actors = { NULL, 0, 0 };
    get_all(world, char_cls, &actors);
    if (!is_valid_ptr(actors.Data) || actors.Num <= 0 || actors.Num > 512) {
        if (is_valid_ptr(actors.Data)) ffree(actors.Data);
        return;
    }

    int suspects_alive = 0, civs_alive = 0;
    int surrendered_cnt = 0, incapped_cnt = 0;
    int esp_drawn = 0;
    void   *best_target   = NULL;
    float   best_dist_2d  = g_mods.assist_fov_px;
    FVector best_aim_pos  = {0, 0, 0};
    FVector2D best_scr    = {0, 0};

    void **list = (void **)actors.Data;
    for (int i = 0; i < actors.Num; i++) {
        void *ch = list[i];
        if (!ue_is_a(ch, char_cls) || ch == pawn) continue;

        bool dead    = is_dead(ch) != 0;
        bool suspect = is_suspect(ch) != 0;
        bool civ     = is_civilian(ch) != 0;

        void *hcomp = *(void **)((uint8_t *)ch + OFF_RON_CHAR_HEALTH_COMP);
        uint8_t hstat = 0;
        if (is_valid_uobject(hcomp)) {
            hstat = ((uint8_t *)hcomp)[OFF_HEALTH_STATUS];
        }
        bool incapped = (hstat == 3);

        bool arrested = false, surrendered = false;
        void **vt = *(void ***)ch;
        if (is_valid_ptr(vt)) {
            fn_char_bool_t fn_arr = (fn_char_bool_t)vt[VOFF_CHAR_IS_ARRESTED / 8];
            fn_char_bool_t fn_sur = (fn_char_bool_t)vt[VOFF_CHAR_IS_SURRENDERED / 8];
            if (is_valid_code_ptr((void *)fn_arr)) arrested    = fn_arr(ch) != 0;
            if (is_valid_code_ptr((void *)fn_sur)) surrendered = fn_sur(ch) != 0;
        }

        /* One-shot Force Surrender All Suspects */
        if (do_surrender_all && suspect && !dead && !arrested && !incapped && !surrendered) {
            if (is_valid_ptr(vt)) {
                fn_char_void_t fn_sur_now = (fn_char_void_t)vt[VOFF_CHAR_SURRENDER / 8];
                if (is_valid_code_ptr((void *)fn_sur_now)) {
                    fn_sur_now(ch);
                    surrendered_cnt++;
                    surrendered = true;
                }
            }
        }

        /* One-shot Incapacitate All Suspects */
        if (do_incap_all && suspect && !dead && !arrested && !incapped) {
            if (is_valid_uobject(hcomp)) {
                uint8_t *hp = (uint8_t *)hcomp;
                hp[OFF_HEALTH_ENABLE_INCAP] |= 0x01;
                *(float *)(hp + OFF_HEALTH_INCAP_MULT) = 1.05f;
                float mhp = *(float *)(hp + OFF_HEALTH_MAX);
                if (mhp < 20.0f || mhp > 10000.0f) mhp = 100.0f;
                *(float *)(hp + OFF_HEALTH_CURRENT) = mhp * 0.5f;
            }
            fn_incapacitate(ch);
            incapped_cnt++;
            incapped = true;
        }

        /* Shoot-to-Incapacitate (Non-Lethal Bullets): any hit incapacitates ALIVE instead of killing */
        if (g_mods.non_lethal_bullets && (suspect || civ) && !dead && !arrested && is_valid_uobject(hcomp)) {
            uint8_t *hp = (uint8_t *)hcomp;
            hp[OFF_HEALTH_ENABLE_INCAP] |= 0x01;
            *(float *)(hp + OFF_HEALTH_INCAP_MULT) = 1.05f;
            float cur = *(float *)(hp + OFF_HEALTH_CURRENT);
            float mx  = *(float *)(hp + OFF_HEALTH_MAX);
            if (mx >= 20.0f && mx <= 10000.0f) {
                if (incapped) {
                    if (cur < 20.0f) *(float *)(hp + OFF_HEALTH_CURRENT) = 20.0f;
                } else {
                    if (cur > 0.0f && cur < 20.0f) {
                        *(float *)(hp + OFF_HEALTH_CURRENT) = 20.0f;
                    }
                    if (cur < mx - 1.5f) {
                        *(float *)(hp + OFF_HEALTH_CURRENT) = mx * 0.5f;
                        fn_incapacitate(ch);
                        incapped = true;
                    }
                }
            }
        }

        /* Direct Weaken All Hostiles (works even without CheatManager in Shipping) */
        if (do_weaken_all && suspect && !dead && !arrested && is_valid_uobject(hcomp)) {
            uint8_t *hp = (uint8_t *)hcomp;
            float cur = *(float *)(hp + OFF_HEALTH_CURRENT);
            if (cur > 5.0f) *(float *)(hp + OFF_HEALTH_CURRENT) = 5.0f;
            incapped_cnt++;
        }

        /* Direct Freeze AI Movement (locks/restores MaxWalkSpeed on suspects & civilians) */
        if (do_freeze_pass && (suspect || civ) && !dead) {
            void *mv = *(void **)((uint8_t *)ch + OFF_CHAR_MOVEMENT);
            if (is_valid_uobject(mv)) {
                *(float *)((uint8_t *)mv + OFF_MOVE_MAX_WALK_SPEED) = g_mods.freeze_ai ? 0.0f : 320.0f;
            }
        }

        if (suspect && !dead && !arrested && !incapped) suspects_alive++;
        if (civ && !dead && !arrested && !incapped)     civs_alive++;

        if (!g_mods.hud_overlay && !g_mods.assist_enabled) continue;

        FVector loc = {0, 0, 0};
        if (!ue_get_actor_loc(ch, &loc)) continue;

        double dx = loc.X - my_loc.X;
        double dy = loc.Y - my_loc.Y;
        double dz = loc.Z - my_loc.Z;
        double dist_m = gt_sqrt(dx*dx + dy*dy + dz*dz) / 100.0;
        if (!(dist_m >= 0.5 && dist_m <= 250.0)) continue;

        FVector head_w = { loc.X, loc.Y, loc.Z + 74.0 };
        FVector chest_w = { loc.X, loc.Y, loc.Z + 38.0 };
        FVector feet_w = { loc.X, loc.Y, loc.Z - 88.0 };

        FVector2D head_s, feet_s;
        if (!ue_project_to_screen(pc, &head_w, &head_s)) continue;
        if (!ue_project_to_screen(pc, &feet_w, &feet_s)) continue;
        if (!(head_s.X >= -200.0 && head_s.X <= (double)sw + 200.0 &&
              head_s.Y >= -200.0 && head_s.Y <= (double)sh + 200.0 &&
              feet_s.X >= -200.0 && feet_s.X <= (double)sw + 200.0 &&
              feet_s.Y >= -200.0 && feet_s.Y <= (double)sh + 200.0)) continue;

        /* Solo AI target assist candidate check */
        if (g_mods.assist_enabled && suspect && !dead && !arrested && !incapped) {
            if (!g_mods.assist_ignore_surrendered || !surrendered) {
                FVector aim_w = (g_mods.assist_bone == 0) ? head_w : chest_w;
                FVector2D aim_s;
                if (ue_project_to_screen(pc, &aim_w, &aim_s)) {
                    double ddx = aim_s.X - (double)cx;
                    double ddy = aim_s.Y - (double)cy;
                    float d2 = (float)gt_sqrt(ddx * ddx + ddy * ddy);
                    if (d2 < best_dist_2d) {
                        best_dist_2d = d2;
                        best_target  = ch;
                        best_aim_pos = aim_w;
                        best_scr     = aim_s;
                    }
                }
            }
        }

        /* Tactical Overlay filter */
        if (!g_mods.hud_overlay || esp_drawn >= 32) continue;
        if (g_mods.hide_downed && (dead || arrested || incapped)) continue;
        if (suspect && !g_mods.show_suspects) continue;
        if (civ && !g_mods.show_civilians)    continue;
        if (!suspect && !civ && !g_mods.show_swat) continue;

        float box_h = (float)(feet_s.Y - head_s.Y);
        if (!(box_h >= 10.0f && box_h <= (float)sh * 1.1f)) continue;
        float box_w = box_h * 0.48f;
        float bx = (float)head_s.X - box_w * 0.5f;
        float by = (float)head_s.Y;

        FLinearColor col;
        const char *tag;
        if (dead) {
            col = (FLinearColor){ 0.55f, 0.55f, 0.60f, 0.55f };
            tag = "DOWN";
        } else if (arrested) {
            col = (FLinearColor){ 0.30f, 0.85f, 0.55f, 0.75f };
            tag = "CUFFED";
        } else if (incapped) {
            col = (FLinearColor){ 0.85f, 0.45f, 1.00f, 0.88f };
            tag = "INCAP";
        } else if (suspect) {
            col = surrendered ? (FLinearColor){ 1.0f, 0.65f, 0.15f, 0.90f }
                              : (FLinearColor){ 1.0f, 0.18f, 0.22f, 0.95f };
            tag = surrendered ? "SURR" : "HOSTILE";
        } else if (civ) {
            col = (FLinearColor){ 1.0f, 0.85f, 0.20f, 0.90f };
            tag = "CIV";
        } else {
            col = (FLinearColor){ 0.15f, 0.80f, 1.0f, 0.85f };
            tag = "SWAT";
        }

        if (g_mods.show_boxes) {
            draw_esp_box(hud, bx, by, box_w, box_h, 2.0f, col);
        }
        if (g_mods.show_health_bars && !dead) {
            float hp_val = get_hp(ch);
            float pct = hp_val / 100.0f;
            if (pct < 0.0f) pct = 0.0f;
            if (pct > 1.0f) pct = 1.0f;
            FLinearColor bg = { 0.0f, 0.0f, 0.0f, 0.70f };
            FLinearColor fg = { 1.0f - pct, pct, 0.2f, 0.95f };
            ue_draw_rect(hud, bx - 6.0f, by, 4.0f, box_h, bg);
            ue_draw_rect(hud, bx - 5.0f, by + box_h * (1.0f - pct), 2.0f, box_h * pct, fg);
        }
        if (g_mods.show_snaplines && suspect && !dead && !arrested && !incapped) {
            float sx2 = (float)feet_s.X;
            float sy2 = (float)feet_s.Y;
            if (sx2 >= 0.0f && sx2 <= (float)sw && sy2 >= 0.0f && sy2 <= (float)sh) {
                FLinearColor lcol = { col.R, col.G, col.B, 0.50f };
                ue_draw_line(canvas, cx, (float)sh - 20.0f, sx2, sy2, 1.2f, lcol);
            }
        }
        if (g_mods.show_names_dist) {
            char lbl[48];
            char *p = gt_append_str(lbl, lbl + sizeof(lbl) - 1, tag);
            p = gt_append_str(p, lbl + sizeof(lbl) - 1, " ");
            p = gt_append_int(p, lbl + sizeof(lbl) - 1, (int)(dist_m + 0.5));
            gt_append_str(p, lbl + sizeof(lbl) - 1, "m");
            ue_draw_text(hud, lbl, bx, by - 16.0f, 0.85f, col);
        }
        esp_drawn++;
    }

    if (do_freeze_pass) {
        g_ai_frozen_dirty = g_mods.freeze_ai;
    }
    if (do_surrender_all) {
        ron_notify_async_int("Forced ", surrendered_cnt, " Suspects to Surrender!");
    }
    if (do_incap_all) {
        ron_notify_async_int("Incapacitated ", incapped_cnt, " Suspects (Alive)!");
    } else if (do_weaken_all) {
        ron_notify_async_int("Weakened ", incapped_cnt, " Hostiles to 5 HP!");
    }

    g_mods.live_suspects_alive = suspects_alive;
    g_mods.live_civs_alive     = civs_alive;

    /* Apply Smooth Solo AI Target Assist if trigger active (suppressed while menu is open!) */
    if (best_target) {
        FLinearColor lock_c = { 1.0f, 0.25f, 0.30f, 0.95f };
        draw_esp_box(hud, (float)best_scr.X - 6.0f, (float)best_scr.Y - 6.0f, 12.0f, 12.0f, 1.8f, lock_c);

        bool active = !menu_is_open() && (
                      (g_mods.assist_mode == 2) ||
                      (g_mods.assist_mode == 0 && ((pad_buttons & 0x0100U) || l2_analog > 60)) ||
                      (g_mods.assist_mode == 1 && (pad_buttons & 0x0800U)));
        if (active) {
            FVector eye = { my_loc.X, my_loc.Y, my_loc.Z + 64.0 };
            double dx = best_aim_pos.X - eye.X;
            double dy = best_aim_pos.Y - eye.Y;
            double dz = best_aim_pos.Z - eye.Z;
            double horiz = gt_sqrt(dx*dx + dy*dy);
            if (horiz > 1.0) {
                double target_yaw   = gt_atan2(dy, dx) * (180.0 / 3.14159265358979323846);
                double target_pitch = gt_atan2(dz, horiz) * (180.0 / 3.14159265358979323846);

                FRotator cur = *(FRotator *)((uint8_t *)pc + OFF_PC_CONTROL_ROTATION);
                double dyaw = target_yaw - cur.Yaw;
                while (dyaw > 180.0)  dyaw -= 360.0;
                while (dyaw < -180.0) dyaw += 360.0;
                double dpitch = target_pitch - cur.Pitch;
                while (dpitch > 180.0)  dpitch -= 360.0;
                while (dpitch < -180.0) dpitch += 360.0;

                double sm = (double)g_mods.assist_smooth;
                if (sm < 1.0) sm = 1.0;

                FRotator next_rot;
                next_rot.Pitch = cur.Pitch + dpitch / sm;
                next_rot.Yaw   = cur.Yaw   + dyaw   / sm;
                next_rot.Roll  = cur.Roll;
                ue_set_control_rotation(pc, &next_rot);
            }
        }
    }

    ffree(actors.Data);
}

void mods_tick_gamethread(void *hud, void *canvas, uint32_t pad_buttons, uint8_t l2_analog) {
    void *world = ue_get_world();
    void *pc    = ue_get_pc();
    if (!is_valid_uobject(world) || !is_valid_uobject(pc)) return;

    if (world != g_last_world) {
        g_last_world              = world;
        g_wep_bk_count            = 0;
        g_last_named_wep          = NULL;
        g_speed_dirty             = false;
        g_sprint_dirty            = false;
        g_ai_frozen_dirty         = false;
        g_mods.armory_count       = 0;
        g_mods.req_equip_armory_idx = -1;
        g_mods.live_hp            = 0;
        g_mods.live_max_hp        = 0;
        g_mods.live_suspects_alive = 0;
        g_mods.live_civs_alive    = 0;
        gt_append_str(g_mods.live_weapon_name,
                      g_mods.live_weapon_name + sizeof(g_mods.live_weapon_name) - 1, "None");
    }

    void *pawn = ue_get_pawn(pc);
    apply_cheat_manager_flags(pc);
    apply_player_and_weapon_mods(pawn);
    apply_engine_gfx_actions(world, pc);
    handle_armory(world, pawn);
    run_tactical_overlay_and_assist(hud, canvas, world, pc, pawn, pad_buttons, l2_analog);
}
