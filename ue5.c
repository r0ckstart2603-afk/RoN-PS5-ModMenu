#include "ue5.h"
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

uintptr_t g_eboot_base = 0;

/* PS5 Notification Request */
typedef struct {
    char pad[45];
    char message[3075];
} notify_req_t;

extern int sceKernelSendNotificationRequest(int device, notify_req_t *req, size_t size, int blocking);

static FILE *g_log_fp = NULL;
static pthread_mutex_t g_log_mu = PTHREAD_MUTEX_INITIALIZER;

void ron_log(const char *fmt, ...) {
    pthread_mutex_lock(&g_log_mu);
    if (!g_log_fp) {
        mkdir("/data/ron_modmenu", 0777);
        g_log_fp = fopen("/data/ron_modmenu/ron_modmenu.log", "a");
    }
    if (g_log_fp) {
        va_list ap;
        va_start(ap, fmt);
        vfprintf(g_log_fp, fmt, ap);
        fprintf(g_log_fp, "\n");
        va_end(ap);
        fflush(g_log_fp);
    }
    pthread_mutex_unlock(&g_log_mu);
}

static char         g_async_msg[256];
static volatile int g_async_pending = 0;

void ron_notify(const char *fmt, ...) {
    notify_req_t req;
    memset(&req, 0, sizeof(req));
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(req.message, sizeof(req.message) - 1, fmt, ap);
    va_end(ap);
    sceKernelSendNotificationRequest(0, &req, sizeof(req), 0);
    ron_log("[NOTIFY] %s", req.message);
}

/* Lock-free, zero-libc async notify queue callable safely from UE5 GameThread */
void ron_notify_async_str(const char *msg) {
    if (!msg || g_async_pending) return;
    char *p = g_async_msg;
    char *end = g_async_msg + sizeof(g_async_msg) - 1;
    gt_append_str(p, end, msg);
    __sync_synchronize();
    g_async_pending = 1;
}

void ron_notify_async_int(const char *prefix, int val, const char *suffix) {
    if (g_async_pending) return;
    char *p = g_async_msg;
    char *end = g_async_msg + sizeof(g_async_msg) - 1;
    p = gt_append_str(p, end, prefix);
    p = gt_append_int(p, end, val);
    gt_append_str(p, end, suffix);
    __sync_synchronize();
    g_async_pending = 1;
}

void ron_notify_async_pair(const char *prefix, const char *val) {
    if (g_async_pending) return;
    char *p = g_async_msg;
    char *end = g_async_msg + sizeof(g_async_msg) - 1;
    p = gt_append_str(p, end, prefix);
    gt_append_str(p, end, val);
    __sync_synchronize();
    g_async_pending = 1;
}

void ron_flush_async_notify(void) {
    if (!g_async_pending) return;
    __sync_synchronize();
    ron_notify("%s", g_async_msg);
    g_async_pending = 0;
}

static inline void *rd_ptr(const void *base, uint32_t off) {
    if (!is_valid_ptr(base)) return NULL;
    void *val = *(void *const *)((const uint8_t *)base + off);
    return is_valid_ptr(val) ? val : NULL;
}

void *ue_get_engine(void) {
    if (!g_eboot_base) return NULL;
    return rd_ptr((const void *)g_eboot_base, (uint32_t)OFF_GENGINE);
}

void *ue_get_viewport(void) {
    void *eng = ue_get_engine();
    return rd_ptr(eng, OFF_ENGINE_GAME_VIEWPORT);
}

void *ue_get_world(void) {
    void *vp = ue_get_viewport();
    void *w  = rd_ptr(vp, OFF_VIEWPORT_WORLD);
    if (w) return w;
    if (!g_eboot_base) return NULL;
    return rd_ptr((const void *)g_eboot_base, (uint32_t)OFF_GWORLD);
}

static void *pc_from_gi(void *gi) {
    if (!is_valid_ptr(gi)) return NULL;
    const TArray *lps = (const TArray *)((const uint8_t *)gi + OFF_GAMEINSTANCE_LOCALPLAYERS);
    if (!is_valid_ptr(lps->Data) || lps->Num <= 0 || lps->Num > 16) return NULL;
    void *lp0 = ((void *const *)lps->Data)[0];
    return rd_ptr(lp0, OFF_PLAYER_PC);
}

void *ue_get_pc(void) {
    void *vp = ue_get_viewport();
    void *pc = pc_from_gi(rd_ptr(vp, OFF_VIEWPORT_GAME_INSTANCE));
    if (pc) return pc;

    void *eng = ue_get_engine();
    pc = pc_from_gi(rd_ptr(eng, OFF_GAMEENGINE_GAME_INSTANCE));
    if (pc) return pc;

    void *w = ue_get_world();
    return pc_from_gi(rd_ptr(w, OFF_WORLD_OWNING_GAME_INSTANCE));
}

void *ue_get_hud(void *pc)        { return rd_ptr(pc, OFF_PC_MY_HUD); }
void *ue_get_pawn(void *pc)       {
    void *p = rd_ptr(pc, OFF_PC_PAWN);
    return p ? p : rd_ptr(pc, OFF_PC_ACK_PAWN);
}
void *ue_get_camera_mgr(void *pc) { return rd_ptr(pc, OFF_PC_CAMERA_MGR); }
void *ue_get_cheat_mgr(void *pc)  { return rd_ptr(pc, OFF_PC_CHEAT_MGR); }

/* ============================================================================
 * Native UE5 AHUD & UCanvas Rendering (100% zero-libc on GameThread!)
 * ============================================================================ */

typedef void (*fn_tile_ctor_t)(void *tile, const FVector2D *pos, void *tex, const FVector2D *size, const FLinearColor *col);
typedef void (*fn_canvas_draw_item_t)(void *canvas, void *item);
typedef void (*fn_canvas_k2_box_t)(void *canvas, FVector2D pos, FVector2D size, float thick, FLinearColor col);
typedef void (*fn_canvas_k2_line_t)(void *canvas, FVector2D a, FVector2D b, float thick, FLinearColor col);
typedef void (*fn_hud_draw_text_t)(void *hud, const FString *text, FLinearColor col, float x, float y, void *font, float scale, uint8_t bScalePos);

void ue_draw_rect(void *hud, float x, float y, float w, float h, FLinearColor col) {
    if (!is_valid_ptr(hud) || !g_eboot_base) return;
    if (w <= 0.0f || h <= 0.0f) return;
    void *canvas = rd_ptr(hud, OFF_HUD_CANVAS);
    if (!canvas) return;
    if (!rd_ptr(canvas, OFF_CANVAS_FCANVAS)) return;
    void *white_tex = rd_ptr((const void *)g_eboot_base, (uint32_t)OFF_GWHITE_TEXTURE);
    if (!white_tex) return;

    uint8_t tile[0x100];
    gt_zero(tile, sizeof(tile));
    FVector2D pos  = { (double)x, (double)y };
    FVector2D size = { (double)w, (double)h };

    fn_tile_ctor_t ctor = (fn_tile_ctor_t)(g_eboot_base + OFF_FN_TILE_ITEM_CTOR);
    fn_canvas_draw_item_t draw_item = (fn_canvas_draw_item_t)(g_eboot_base + OFF_FN_CANVAS_DRAW_ITEM);

    ctor(tile, &pos, white_tex, &size, &col);
    *(uint32_t *)(tile + 0x1C) = 2; /* SE_BLEND_Translucent */
    draw_item(canvas, tile);
}

void ue_draw_box(void *canvas, float x, float y, float w, float h, float thick, FLinearColor col) {
    if (!is_valid_ptr(canvas) || !g_eboot_base) return;
    if (w <= 0.0f || h <= 0.0f) return;
    if (!rd_ptr(canvas, OFF_CANVAS_FCANVAS)) return;
    fn_canvas_k2_box_t fn = (fn_canvas_k2_box_t)(g_eboot_base + OFF_FN_CANVAS_K2_DRAW_BOX);
    FVector2D pos  = { (double)x, (double)y };
    FVector2D size = { (double)w, (double)h };
    fn(canvas, pos, size, thick, col);
}

void ue_draw_line(void *canvas, float x1, float y1, float x2, float y2, float thick, FLinearColor col) {
    if (!is_valid_ptr(canvas) || !g_eboot_base) return;
    if (!rd_ptr(canvas, OFF_CANVAS_FCANVAS)) return;
    fn_canvas_k2_line_t fn = (fn_canvas_k2_line_t)(g_eboot_base + OFF_FN_CANVAS_K2_DRAW_LINE);
    FVector2D a = { (double)x1, (double)y1 };
    FVector2D b = { (double)x2, (double)y2 };
    fn(canvas, a, b, thick, col);
}

void ue_draw_circle(void *canvas, float cx, float cy, float radius, int segs, float thick, FLinearColor col) {
    if (!is_valid_ptr(canvas) || segs < 8 || radius <= 1.0f) return;
    const float step = 6.28318530718f / (float)segs;
    float px = cx + radius;
    float py = cy;
    for (int i = 1; i <= segs; i++) {
        float ang = step * (float)i;
        float nx = cx + gt_cosf(ang) * radius;
        float ny = cy + gt_sinf(ang) * radius;
        ue_draw_line(canvas, px, py, nx, ny, thick, col);
        px = nx;
        py = ny;
    }
}

void ue_draw_text(void *hud, const char *ascii, float x, float y, float scale, FLinearColor col) {
    if (!is_valid_ptr(hud) || !ascii || !ascii[0] || !g_eboot_base) return;
    void *canvas = rd_ptr(hud, OFF_HUD_CANVAS);
    if (!canvas || !rd_ptr(canvas, OFF_CANVAS_FCANVAS)) return;

    uint16_t wbuf[192];
    int n = 0;
    while (ascii[n] && n < 190) {
        wbuf[n] = (uint8_t)ascii[n];
        n++;
    }
    wbuf[n] = 0;

    FString fs;
    fs.Data = wbuf;
    fs.Num  = n + 1;
    fs.Max  = n + 1;

    fn_hud_draw_text_t fn = (fn_hud_draw_text_t)(g_eboot_base + OFF_FN_HUD_DRAW_TEXT);
    fn(hud, &fs, col, x, y, NULL, scale, 0);
}

void ue_draw_text_shadow(void *hud, const char *ascii, float x, float y, float scale, FLinearColor col) {
    FLinearColor shadow = { 0.0f, 0.0f, 0.0f, col.A * 0.85f };
    ue_draw_text(hud, ascii, x + 1.5f, y + 1.5f, scale, shadow);
    ue_draw_text(hud, ascii, x, y, scale, col);
}

/* ============================================================================
 * UE5 Utility Wrappers
 * ============================================================================ */

typedef uint8_t (*fn_project_t)(void *pc, const FVector *world_pos, FVector2D *out_screen, uint8_t rel);
typedef void (*fn_set_rot_t)(void *pc, const FRotator *rot);
typedef void *(*fn_get_ws_t)(void *world, uint8_t a, uint8_t b);
typedef void (*fn_set_td_t)(void *ws, float td);
typedef uint8_t (*fn_set_fov_t)(float fov);
typedef void (*fn_exec_cmd_t)(void *world_ctx, const FString *cmd, void *pc);
/* FString FName::ToString() const — SysV x86-64 sret passes FString* out in RDI, const FName* this in RSI! */
typedef void (*fn_fname_to_str_t)(FString *out, const FName *fn);
typedef void (*fn_fmem_free_t)(void *ptr);
typedef void (*fn_enable_cheats_t)(void *pc);

bool ue_project_to_screen(void *pc, const FVector *world_pos, FVector2D *out_screen) {
    if (!is_valid_ptr(pc) || !world_pos || !out_screen || !g_eboot_base) return false;
    fn_project_t fn = (fn_project_t)(g_eboot_base + OFF_FN_PC_PROJECT_WORLD_TO_SCREEN);
    return fn(pc, world_pos, out_screen, 0) != 0;
}

bool ue_get_actor_loc(void *actor, FVector *out_loc) {
    if (!is_valid_ptr(actor) || !out_loc) return false;
    void *root = rd_ptr(actor, OFF_ACTOR_ROOT_COMP);
    if (!root) return false;
    *out_loc = *(const FVector *)((const uint8_t *)root + OFF_SCENECOMP_REL_LOC);
    return true;
}

void ue_set_control_rotation(void *pc, const FRotator *rot) {
    if (!is_valid_ptr(pc) || !rot) return;
    void **vt = *(void ***)pc;
    if (!is_valid_ptr(vt)) return;
    fn_set_rot_t fn = (fn_set_rot_t)vt[VOFF_PC_SET_CONTROL_ROTATION / 8];
    if (is_valid_code_ptr((void *)fn)) fn(pc, rot);
}

void ue_set_time_dilation(void *world, float dilation) {
    if (!is_valid_ptr(world) || !g_eboot_base) return;
    if (dilation < 0.05f) dilation = 0.05f;
    if (dilation > 5.0f)  dilation = 5.0f;
    fn_get_ws_t get_ws = (fn_get_ws_t)(g_eboot_base + OFF_FN_WORLD_GET_WORLD_SETTINGS);
    void *ws = get_ws(world, 0, 1);
    if (!is_valid_ptr(ws)) return;
    void **vt = *(void ***)ws;
    if (!is_valid_ptr(vt)) return;
    fn_set_td_t set_td = (fn_set_td_t)vt[VOFF_WS_SET_TIME_DILATION / 8];
    if (is_valid_code_ptr((void *)set_td)) set_td(ws, dilation);
}

void ue_set_fov(float fov) {
    if (!g_eboot_base) return;
    fn_set_fov_t fn = (fn_set_fov_t)(g_eboot_base + OFF_FN_RON_SET_FOV);
    fn(fov);
}

void ue_exec_console_cmd(void *world, void *pc, const char *cmd) {
    if (!is_valid_ptr(world) || !cmd || !g_eboot_base) return;
    uint16_t wbuf[192];
    int n = 0;
    while (cmd[n] && n < 190) {
        wbuf[n] = (uint8_t)cmd[n];
        n++;
    }
    wbuf[n] = 0;
    FString fs = { wbuf, n + 1, n + 1 };
    fn_exec_cmd_t fn = (fn_exec_cmd_t)(g_eboot_base + OFF_FN_KSL_EXEC_CONSOLE_CMD);
    fn(world, &fs, pc);
}

void ue_get_object_name(void *uobj, char *out_buf, size_t out_sz) {
    if (!out_buf || out_sz == 0) return;
    out_buf[0] = '\0';
    if (!is_valid_uobject(uobj) || !g_eboot_base) return;

    const FName *fn_ptr = (const FName *)((const uint8_t *)uobj + OFF_UOBJECT_NAME);
    FString fs = { NULL, 0, 0 };
    fn_fname_to_str_t to_str = (fn_fname_to_str_t)(g_eboot_base + OFF_FN_FNAME_TOSTRING);
    to_str(&fs, fn_ptr);

    if (is_valid_ptr(fs.Data) && fs.Num > 0 && fs.Num < 2048) {
        size_t len = (size_t)fs.Num;
        if (len > out_sz - 1) len = out_sz - 1;
        size_t j = 0;
        for (size_t i = 0; i < len && fs.Data[i] != 0; i++) {
            uint16_t ch = fs.Data[i];
            out_buf[j++] = (ch >= 32 && ch < 127) ? (char)ch : '_';
        }
        out_buf[j] = '\0';
    }
    if (is_valid_ptr(fs.Data)) {
        fn_fmem_free_t ffree = (fn_fmem_free_t)(g_eboot_base + OFF_FN_FMEMORY_FREE);
        ffree(fs.Data);
    }
}

void ue_enable_cheats(void *pc) {
    if (!is_valid_ptr(pc)) return;
    void **vt = *(void ***)pc;
    if (!is_valid_ptr(vt)) return;
    fn_enable_cheats_t fn = (fn_enable_cheats_t)vt[VOFF_PC_ENABLE_CHEATS / 8];
    if (is_valid_code_ptr((void *)fn)) fn(pc);
}

typedef void (*fn_actor_input_t)(void *actor, void *pc);

void ue_set_pc_input_enabled(void *pc, bool enabled) {
    if (!is_valid_uobject(pc)) return;
    void **vt = *(void ***)pc;
    if (!is_valid_ptr(vt)) return;
    uint32_t voff = enabled ? VOFF_ACTOR_ENABLE_INPUT : VOFF_ACTOR_DISABLE_INPUT;
    fn_actor_input_t fn = (fn_actor_input_t)vt[voff / 8];
    if (is_valid_code_ptr((void *)fn)) {
        fn(pc, pc);
    }
}

/* ============================================================================
 * Safe Heap VTable Shadow Hook on AHUD::PostRender (+0x07A0, zero .text mods!)
 * Preserves 4 negative prefix slots (offset-to-top / RTTI) before vtable[0].
 * ============================================================================ */

#define HUD_VTABLE_PREFIX 4
#define HUD_VTABLE_SLOTS  320
#define HUD_SHADOW_POOL   8

typedef struct {
    void            *raw[HUD_VTABLE_PREFIX + HUD_VTABLE_SLOTS];
    void            *hud;
    void           **orig_vt;
    fn_post_render_t orig_pr;
} hud_shadow_slot_t;

static hud_shadow_slot_t g_shadow_pool[HUD_SHADOW_POOL] __attribute__((aligned(64)));
static int               g_shadow_active = -1;
static int               g_shadow_next   = 0;
static void *volatile    g_hooked_hud    = NULL;

static bool is_our_shadow_vt(void **vt) {
    for (int i = 0; i < HUD_SHADOW_POOL; i++) {
        if (vt == &g_shadow_pool[i].raw[HUD_VTABLE_PREFIX]) return true;
    }
    return false;
}

void *ue_current_hooked_hud(void) {
    return g_hooked_hud;
}

fn_post_render_t ue_lookup_orig_post_render(void *hud) {
    for (int i = 0; i < HUD_SHADOW_POOL; i++) {
        if (g_shadow_pool[i].hud == hud && g_shadow_pool[i].orig_pr) {
            return g_shadow_pool[i].orig_pr;
        }
    }
    return NULL;
}

static void restore_slot_vtable(int slot_idx) {
    if (slot_idx < 0 || slot_idx >= HUD_SHADOW_POOL) return;
    hud_shadow_slot_t *s = &g_shadow_pool[slot_idx];
    void **shadow_vt = &s->raw[HUD_VTABLE_PREFIX];
    if (is_valid_uobject(s->hud) && is_valid_ptr(s->orig_vt)) {
        if (*(void ***)s->hud == shadow_vt) {
            *(void ***)s->hud = s->orig_vt;
            __sync_synchronize();
        }
    }
}

bool ue_hook_hud(void *hud, fn_post_render_t hook_fn, fn_post_render_t *out_orig) {
    if (!is_valid_ptr(hud) || !hook_fn) return false;
    if (hud == g_hooked_hud) return true;

    void **orig_vt = *(void ***)hud;
    if (!is_valid_ptr(orig_vt) || is_our_shadow_vt(orig_vt)) {
        ron_log("[HOOK-FAIL] hud=%p orig_vt=%p (invalid or already shadow)", hud, (void *)orig_vt);
        return false;
    }

    const size_t idx = VOFF_HUD_POST_RENDER / 8;
    if (idx >= HUD_VTABLE_SLOTS) return false;

    void *orig_fn   = orig_vt[idx];
    void *orig_draw = orig_vt[VOFF_HUD_DRAW_HUD / 8];
    if (!is_valid_code_ptr(orig_fn)) {
        ron_log("[HOOK-FAIL] hud=%p orig_fn=%p invalid code ptr", hud, orig_fn);
        return false;
    }

    /* Cleanly restore previous HUD's original vtable before hooking new HUD */
    if (g_shadow_active >= 0) {
        restore_slot_vtable(g_shadow_active);
    }

    /* Pick a fresh slot from the rotating pool so retiring HUDs never get clobbered */
    int slot_idx = g_shadow_next;
    g_shadow_next = (g_shadow_next + 1) % HUD_SHADOW_POOL;
    hud_shadow_slot_t *slot = &g_shadow_pool[slot_idx];
    void **shadow_vt = &slot->raw[HUD_VTABLE_PREFIX];

    /* Explicitly copy prefix [-4..-1] + vtable [0..319] into 64-byte aligned shadow table */
    void *const *src = orig_vt - HUD_VTABLE_PREFIX;
    for (size_t i = 0; i < HUD_VTABLE_PREFIX + HUD_VTABLE_SLOTS; i++) {
        slot->raw[i] = src[i];
    }
    shadow_vt[idx] = (void *)hook_fn;

    slot->hud     = hud;
    slot->orig_vt = orig_vt;
    slot->orig_pr = (fn_post_render_t)orig_fn;

    g_shadow_active = slot_idx;
    g_hooked_hud    = hud;
    if (out_orig) *out_orig = (fn_post_render_t)orig_fn;

    ron_log("[HOOK] Installing shadow_vt[%d]=%p on HUD=%p (orig PostRender=%p off=0x%llx, orig DrawHUD=%p off=0x%llx, hook=%p)",
            slot_idx, (void *)shadow_vt, hud, orig_fn,
            (unsigned long long)((uintptr_t)orig_fn - g_eboot_base),
            orig_draw,
            (unsigned long long)((uintptr_t)orig_draw - g_eboot_base),
            (void *)hook_fn);

    __sync_synchronize();
    *(void ***)hud = shadow_vt;
    __sync_synchronize();
    return true;
}

void ue_unhook_hud(void) {
    for (int i = 0; i < HUD_SHADOW_POOL; i++) {
        restore_slot_vtable(i);
    }
    g_shadow_active = -1;
    g_hooked_hud    = NULL;
}
