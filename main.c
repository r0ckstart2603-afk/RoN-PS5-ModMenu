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
 * PS5 DualSense & UserService Native Prototypes (linked from game's SPRXs)
 * ============================================================================ */

typedef struct {
    uint32_t buttons;
    uint8_t  lx, ly, rx, ry;
    uint8_t  l2, r2;
    uint8_t  pad[0x76];
} sce_pad_data_t;

typedef struct {
    int32_t user_id[4];
} sce_user_id_list_t;

extern int sceUserServiceGetInitialUser(int32_t *user_id);
extern int sceUserServiceGetLoginUserIdList(sce_user_id_list_t *list);
extern int scePadGetHandle(int32_t user_id, int32_t type, int32_t index);
extern int scePadReadState(int32_t handle, sce_pad_data_t *data);

static volatile int32_t g_pad_handle   = -1;
static fn_draw_hud_t    g_orig_draw_hud = NULL;

static void refresh_pad_handle(void) {
    int32_t uid = -1;
    if (sceUserServiceGetInitialUser(&uid) == 0 && uid > 0) {
        int32_t h = scePadGetHandle(uid, 0, 0);
        if (h > 0) {
            if (g_pad_handle != h) {
                g_pad_handle = h;
                ron_log("[PAD] Acquired DualSense handle=%d (initial uid=0x%x)", h, uid);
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
 * GameThread Hook Callback: AHUD::DrawHUD()
 * ============================================================================ */

volatile uint32_t g_draw_frames   = 0;
static volatile int32_t g_last_cw = 0;
static volatile int32_t g_last_ch = 0;

static void my_draw_hud(void *hud) {
    if (g_orig_draw_hud) {
        g_orig_draw_hud(hud);
    }

    if (!is_valid_ptr(hud)) return;
    void *canvas = *(void **)((uint8_t *)hud + OFF_HUD_CANVAS);
    if (!is_valid_ptr(canvas)) return;

    if (g_draw_frames == 0) {
        g_last_cw = *(int32_t *)((uint8_t *)canvas + OFF_CANVAS_SIZEX);
        g_last_ch = *(int32_t *)((uint8_t *)canvas + OFF_CANVAS_SIZEY);
    }
    g_draw_frames++;

    uint32_t buttons = 0;
    uint8_t  l2_val  = 0;
    int32_t  h = g_pad_handle;
    if (h > 0) {
        sce_pad_data_t pd;
        memset(&pd, 0, sizeof(pd));
        if (scePadReadState(h, &pd) == 0) {
            buttons = pd.buttons;
            l2_val  = pd.l2;
        }
    }

    mods_tick_gamethread(hud, canvas, buttons, l2_val);
    menu_tick_and_draw(hud, canvas, buttons);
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

    refresh_pad_handle();
    ron_notify("RoN Tactical HUD " RON_MENU_VERSION " READY!\nPress L1 + D-PAD DOWN\nWeb UI: :6165");

    /* Persistent monitor loop: keeps HUD hooked seamlessly across map loads */
    void *pending_hud   = NULL;
    void *last_diag_vp  = (void *)1;
    void *last_diag_w   = (void *)1;
    void *last_diag_pc  = (void *)1;
    void *last_diag_hud = (void *)1;
    bool  logged_first  = false;
    int   pad_tick      = 0;

    while (1) {
        ron_flush_async_notify();

        if (!logged_first && g_draw_frames > 0) {
            logged_first = true;
            ron_log("[DRAW] First DrawHUD frame rendered! canvas=%dx%d (frames=%u)",
                    (int)g_last_cw, (int)g_last_ch, (unsigned)g_draw_frames);
            ron_notify("RoN HUD " RON_MENU_VERSION " HOOKED!\nPress L1 + D-PAD DOWN");
        }

        if ((pad_tick++ % 20) == 0 || g_pad_handle <= 0) {
            refresh_pad_handle();
        }

        void *vp    = ue_get_viewport();
        void *world = ue_get_world();
        void *pc    = ue_get_pc();
        void *hud   = ue_get_hud(pc);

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

        if (is_valid_ptr(hud) && hud != ue_current_hooked_hud()) {
            /* Require same HUD pointer across two ticks so we never hook mid-transition */
            if (hud == pending_hud) {
                void **vt = *(void ***)hud;
                if (is_valid_ptr(vt)) {
                    uintptr_t fn_addr = (uintptr_t)vt[VOFF_HUD_DRAW_HUD / 8];
                    ron_log("[HOOK] Candidate HUD=%p vt=%p DrawHUD=0x%llx (off=0x%llx)",
                            hud, (void *)vt, (unsigned long long)fn_addr,
                            (unsigned long long)(fn_addr - g_eboot_base));
                    if (fn_addr >= g_eboot_base && fn_addr < g_eboot_base + 0x5700000ULL) {
                        g_draw_frames = 0;
                        logged_first  = false;
                        ue_hook_hud(hud, my_draw_hud, &g_orig_draw_hud);
                    }
                }
                pending_hud = NULL;
            } else {
                pending_hud = hud;
            }
        } else {
            pending_hud = NULL;
        }

        usleep(120000);
    }

    return 0;
}
