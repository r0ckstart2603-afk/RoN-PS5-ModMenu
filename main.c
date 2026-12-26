#include "menu.h"
#include "mods.h"
#include "offsets.h"
#include "ue5.h"
#include "webui.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <sys/user.h>
#include <unistd.h>

/* ============================================================================
 * PS5 DualSense & UserService Native Prototypes (polled ONLY on main thread!)
 * ScePadData is 0x78 bytes on PS5; pad to 0x100 bytes for extra safety.
 * ============================================================================ */

typedef struct {
    uint32_t buttons;
    uint8_t  lx, ly, rx, ry;
    uint8_t  l2, r2;
    uint8_t  pad[0xF6];
} sce_pad_data_t;

typedef struct {
    int32_t user_id[4];
} sce_user_id_list_t;

extern int sceUserServiceGetInitialUser(int32_t *user_id);
extern int sceUserServiceGetLoginUserIdList(sce_user_id_list_t *list);
extern int scePadGetHandle(int32_t user_id, int32_t type, int32_t index);
extern int scePadReadState(int32_t handle, sce_pad_data_t *data);

static volatile int32_t  g_pad_handle       = -1;
static fn_post_render_t  g_orig_post_render = NULL;

volatile uint32_t g_draw_frames      = 0;
volatile uint32_t g_hook_stage       = 0;
volatile uint32_t g_menu_open_frames = 0;
volatile uint32_t g_menu_stage       = 0;
volatile uint32_t g_menu_event_seq   = 0;
char              g_menu_event_msg[96];
volatile uint32_t g_pad_buttons      = 0;
volatile uint8_t  g_pad_l2           = 0;
volatile int      g_pad_read_ok      = 0;
volatile int      g_pawn_is_ron      = 0;

static volatile int32_t g_last_cw      = 0;
static volatile int32_t g_last_ch      = 0;
static void *volatile   g_last_fcanvas = NULL;

static void poll_pad_main_thread(bool log_first_test) {
    int32_t h = g_pad_handle;
    if (h <= 0) return;

    sce_pad_data_t pd;
    memset(&pd, 0, sizeof(pd));
    int rc = scePadReadState(h, &pd);
    if (rc == 0) {
        g_pad_buttons = pd.buttons;
        g_pad_l2      = pd.l2;
        if (!g_pad_read_ok || log_first_test) {
            g_pad_read_ok = 1;
            ron_log("[PAD] ReadState OK (handle=%d btns=0x%x l2=%u)", h, pd.buttons, (unsigned)pd.l2);
        }
    } else if (log_first_test) {
        ron_log("[PAD] ReadState failed rc=0x%x (handle=%d)", rc, h);
    }
}

static void refresh_pad_handle(void) {
    int32_t uid = -1;
    if (sceUserServiceGetInitialUser(&uid) == 0 && uid > 0) {
        int32_t h = scePadGetHandle(uid, 0, 0);
        if (h > 0) {
            if (g_pad_handle != h) {
                g_pad_handle = h;
                ron_log("[PAD] Acquired DualSense handle=%d (initial uid=0x%x)", h, uid);
                poll_pad_main_thread(true);
            }
            return;
        }
    }

    sce_user_id_list_t list;
    memset(&list, 0xFF, sizeof(list));
    if (sceUserServiceGetLoginUserIdList(&list) == 0) {
        for (int i = 0; i < 4; i++) {
            if (list.user_id[i] > 0) {
                int32_t h = scePadGetHandle(list.user_id[i], 0, 0);
                if (h > 0) {
                    if (g_pad_handle != h) {
                        g_pad_handle = h;
                        ron_log("[PAD] Acquired DualSense handle=%d (list uid=0x%x)", h, list.user_id[i]);
                        poll_pad_main_thread(true);
                    }
                    return;
                }
            }
        }
    }
}

/* ============================================================================
 * Locate Ready or Not eboot.bin Base Address via KERN_PROC_VMMAP
 * Ready or Not PPSA18605 v01.001.008 .text segment is ~0x5630C8C bytes (90 MB)
 * ============================================================================ */

static uintptr_t find_eboot_base(void) {
    int mib[4] = { CTL_KERN, KERN_PROC, KERN_PROC_VMMAP, getpid() };
    size_t len = 0;
    if (sysctl(mib, 4, NULL, &len, NULL, 0) != 0 || len == 0) {
        ron_log("[BASE] sysctl VMMAP size query failed");
        return 0;
    }

    len = len * 4 / 3 + 4096;
    uint8_t *buf = (uint8_t *)malloc(len);
    if (!buf) return 0;

    if (sysctl(mib, 4, buf, &len, NULL, 0) != 0) {
        ron_log("[BASE] sysctl VMMAP read failed");
        free(buf);
        return 0;
    }

    uintptr_t best_by_path = 0;
    uintptr_t best_by_size = 0;

    size_t off = 0;
    while (off < len) {
        struct kinfo_vmentry *kve = (struct kinfo_vmentry *)(buf + off);
        if (kve->kve_structsize <= 0) break;

        uint64_t seg_sz = kve->kve_end - kve->kve_start;
        bool is_exec = (kve->kve_protection & KVME_PROT_EXEC) != 0;

        if (is_exec && seg_sz >= 0x5000000ULL && seg_sz <= 0x7000000ULL) {
            if (!best_by_size) {
                best_by_size = (uintptr_t)kve->kve_start;
                ron_log("[BASE] Candidate (size=0x%llx) start=0x%llx path='%s'",
                        (unsigned long long)seg_sz,
                        (unsigned long long)kve->kve_start,
                        kve->kve_path);
            }
        }
        if (is_exec && strstr(kve->kve_path, "eboot.bin") != NULL) {
            if (!best_by_path) {
                best_by_path = (uintptr_t)kve->kve_start;
                ron_log("[BASE] Candidate (path) start=0x%llx size=0x%llx path='%s'",
                        (unsigned long long)kve->kve_start,
                        (unsigned long long)seg_sz,
                        kve->kve_path);
            }
        }

        off += (size_t)kve->kve_structsize;
    }

    free(buf);
    return best_by_path ? best_by_path : best_by_size;
}

/* ============================================================================
 * GameThread Hook Callback: AHUD::PostRender() (vtable +0x07A0)
 * 100% Zero-Libc, Zero-ScePad, Zero-I/O on GameThread!
 * ============================================================================ */

static void *g_input_locked_pc = NULL;

static void my_post_render(void *hud) {
    if (g_hook_stage < 1) g_hook_stage = 1;

    fn_post_render_t orig = ue_lookup_orig_post_render(hud);
    if (!orig) orig = g_orig_post_render;
    if (orig) {
        orig(hud);
    }
    if (g_hook_stage < 2) g_hook_stage = 2;

    if (hud != ue_current_hooked_hud()) return;
    if (!is_valid_uobject(hud)) return;
    void *canvas = *(void **)((uint8_t *)hud + OFF_HUD_CANVAS);
    if (!is_valid_ptr(canvas)) return;
    void *fcanvas = *(void **)((uint8_t *)canvas + OFF_CANVAS_FCANVAS);
    if (!is_valid_ptr(fcanvas)) return;

    if (g_draw_frames == 0) {
        g_last_cw      = *(int32_t *)((uint8_t *)canvas + OFF_CANVAS_SIZEX);
        g_last_ch      = *(int32_t *)((uint8_t *)canvas + OFF_CANVAS_SIZEY);
        g_last_fcanvas = fcanvas;
    }
    if (g_hook_stage < 3) g_hook_stage = 3;

    /* Lock-free snapshot of DualSense input polled by main thread at 125 Hz */
    uint32_t buttons = g_pad_buttons;
    uint8_t  l2_val  = g_pad_l2;

    mods_tick_gamethread(hud, canvas, buttons, l2_val);
    if (g_hook_stage < 4) g_hook_stage = 4;

    menu_tick_and_draw(hud, canvas, buttons);

    /* Block all in-game controller actions (R1/L1 wheels, D-PAD swaps, X/O) while menu is open */
    void *pc = ue_get_pc();
    if (menu_is_open()) {
        if (is_valid_uobject(pc) && pc != g_input_locked_pc) {
            if (is_valid_uobject(g_input_locked_pc)) {
                ue_set_pc_input_enabled(g_input_locked_pc, true);
            }
            ue_set_pc_input_enabled(pc, false);
            g_input_locked_pc = pc;
        }
    } else if (g_input_locked_pc) {
        if (is_valid_uobject(g_input_locked_pc)) {
            ue_set_pc_input_enabled(g_input_locked_pc, true);
        }
        if (is_valid_uobject(pc) && pc != g_input_locked_pc) {
            ue_set_pc_input_enabled(pc, true);
        }
        g_input_locked_pc = NULL;
    }

    if (g_hook_stage < 8) g_hook_stage = 8;

    g_draw_frames++;
}

/* ============================================================================
 * Plugin Entrypoint (injected into Ready or Not PPSA18605 by nexHEN)
 * ============================================================================ */

int main(void) {
    ron_log("========================================================");
    ron_log("[INIT] RoN Tactical Mod Menu " RON_MENU_VERSION " starting (PID=%d)", getpid());

    mods_init_defaults();
    menu_init();

    /* Locate eboot.bin base */
    for (int tries = 0; tries < 60 && !g_eboot_base; tries++) {
        g_eboot_base = find_eboot_base();
        if (!g_eboot_base) usleep(250000);
    }
    if (!g_eboot_base) {
        ron_notify("RoN Mod Menu " RON_MENU_VERSION " ERROR: eboot.bin base not found!");
        ron_log("[ERR] Failed to locate eboot.bin base address");
        return 1;
    }
    ron_log("[INIT] eboot.bin base = 0x%llx", (unsigned long long)g_eboot_base);

    /* Start companion phone/laptop Web UI on port 6165 */
    webui_start(6165);

    /* Wait for UE5 GEngine to finish booting */
    void *engine = NULL;
    for (int tries = 0; tries < 240; tries++) {
        engine = ue_get_engine();
        if (is_valid_ptr(engine)) break;
        usleep(250000);
    }
    ron_log("[INIT] GEngine = %p", engine);

    /* Acquire & test DualSense on main thread BEFORE installing any HUD hook */
    refresh_pad_handle();
    ron_notify("RoN Tactical HUD " RON_MENU_VERSION " READY!\nPress L3 + D-PAD DOWN (or L1+DOWN)\nWeb UI: :6165");

    /* Persistent 125 Hz loop: polls DualSense cleanly + maintains HUD PostRender hook */
    void    *pending_hud      = NULL;
    int      pending_hud_hits = 0;
    void    *last_diag_vp     = (void *)1;
    void    *last_diag_w      = (void *)1;
    void    *last_diag_pc     = (void *)1;
    void    *last_diag_hud    = (void *)1;
    bool     logged_first     = false;
    uint32_t last_stage       = 0;
    uint32_t last_menu_seq    = 0;
    uint32_t last_menu_stage  = 0;
    uint32_t logged_open_mile = 0;
    int      hb_remaining     = 0;
    uint32_t tick             = 0;

    while (1) {
        poll_pad_main_thread(false);
        ron_flush_async_notify();

        uint32_t st = g_hook_stage;
        if (st != last_stage) {
            last_stage = st;
            ron_log("[STAGE] PostRender milestone=%u frames=%u", (unsigned)st, (unsigned)g_draw_frames);
        }

        uint32_t mseq = g_menu_event_seq;
        if (mseq != last_menu_seq) {
            __sync_synchronize();
            last_menu_seq = mseq;
            if (hb_remaining < 5) hb_remaining = 5;
            ron_log("[MENU] %s (open_f=%u mstage=%u total_f=%u ron_pawn=%d)",
                    g_menu_event_msg, (unsigned)g_menu_open_frames,
                    (unsigned)g_menu_stage, (unsigned)g_draw_frames, (int)g_pawn_is_ron);
        }

        uint32_t mst = g_menu_stage;
        if (mst != last_menu_stage && g_menu_open_frames == 0) {
            last_menu_stage = mst;
            ron_log("[MENU-STAGE] first_open_stage=%u total_f=%u", (unsigned)mst, (unsigned)g_draw_frames);
        }

        uint32_t mof = g_menu_open_frames;
        if ((mof >= 1 && logged_open_mile < 1) ||
            (mof >= 10 && logged_open_mile < 10) ||
            (mof >= 60 && logged_open_mile < 60)) {
            logged_open_mile = (mof >= 60) ? 60 : (mof >= 10 ? 10 : 1);
            ron_log("[MENU] Open render stable: open_frames=%u total_frames=%u",
                    (unsigned)mof, (unsigned)g_draw_frames);
        }

        if (!logged_first && g_draw_frames > 0) {
            logged_first = true;
            hb_remaining = 10;
            ron_log("[DRAW] First PostRender frame rendered! canvas=%dx%d fcanvas=%p (frames=%u stage=%u ron_pawn=%d)",
                    (int)g_last_cw, (int)g_last_ch, (void *)g_last_fcanvas,
                    (unsigned)g_draw_frames, (unsigned)g_hook_stage, (int)g_pawn_is_ron);
            ron_notify("RoN HUD " RON_MENU_VERSION " LIVE!\nPress L3 + D-PAD DOWN (or L1+DOWN)");
        }

        if (hb_remaining > 0 && (tick % 125) == 0) {
            hb_remaining--;
            ron_log("[HB] frames=%u open=%d open_f=%u mstage=%u hstage=%u ron_pawn=%d btns=0x%x",
                    (unsigned)g_draw_frames, menu_is_open() ? 1 : 0, (unsigned)g_menu_open_frames,
                    (unsigned)g_menu_stage, (unsigned)g_hook_stage, (int)g_pawn_is_ron,
                    (unsigned)g_pad_buttons);
        }

        if ((tick % 250) == 0 || g_pad_handle <= 0) {
            refresh_pad_handle();
        }

        /* Scan UE5 pointers & maintain PostRender hook every ~120ms */
        if ((tick % 15) == 0) {
            void *vp    = ue_get_viewport();
            void *world = ue_get_world();
            void *pc    = ue_get_pc();
            void *hud   = is_valid_uobject(pc) ? ue_get_hud(pc) : NULL;

            if (vp != last_diag_vp || world != last_diag_w || pc != last_diag_pc || hud != last_diag_hud) {
                last_diag_vp  = vp;
                last_diag_w   = world;
                last_diag_pc  = pc;
                last_diag_hud = hud;
                void *gw = g_eboot_base ? *(void **)(g_eboot_base + OFF_GWORLD) : NULL;
                void *gi_vp  = is_valid_ptr(vp) ? *(void **)((uint8_t *)vp + OFF_VIEWPORT_GAME_INSTANCE) : NULL;
                void *gi_eng = is_valid_ptr(engine) ? *(void **)((uint8_t *)engine + OFF_GAMEENGINE_GAME_INSTANCE) : NULL;
                ron_log("[SCAN] vp=%p gi_vp=%p gi_eng=%p gw=%p w=%p pc=%p hud=%p",
                        vp, gi_vp, gi_eng, gw, world, pc, hud);
            }

            if (is_valid_uobject(hud) && hud != ue_current_hooked_hud()) {
                if (hud == pending_hud) {
                    pending_hud_hits++;
                    if (pending_hud_hits >= 5) {
                        void **vt = *(void ***)hud;
                        if (is_valid_ptr(vt)) {
                            uintptr_t pr_addr = (uintptr_t)vt[VOFF_HUD_POST_RENDER / 8];
                            uintptr_t dh_addr = (uintptr_t)vt[VOFF_HUD_DRAW_HUD / 8];
                            ron_log("[HOOK] Candidate HUD=%p vt=%p PostRender=0x%llx (off=0x%llx) DrawHUD=0x%llx (off=0x%llx)",
                                    hud, (void *)vt,
                                    (unsigned long long)pr_addr, (unsigned long long)(pr_addr - g_eboot_base),
                                    (unsigned long long)dh_addr, (unsigned long long)(dh_addr - g_eboot_base));
                            if (pr_addr >= g_eboot_base && pr_addr < g_eboot_base + 0x5700000ULL) {
                                g_draw_frames      = 0;
                                g_hook_stage       = 0;
                                g_menu_open_frames = 0;
                                g_menu_stage       = 0;
                                last_stage         = 0;
                                last_menu_stage    = 0;
                                logged_open_mile   = 0;
                                logged_first       = false;
                                ue_hook_hud(hud, my_post_render, &g_orig_post_render);
                            }
                        }
                        pending_hud = NULL;
                        pending_hud_hits = 0;
                    }
                } else {
                    pending_hud = hud;
                    pending_hud_hits = 1;
                }
            } else {
                pending_hud = NULL;
                pending_hud_hits = 0;
            }
        }

        tick++;
        usleep(8000);
    }

    return 0;
}
