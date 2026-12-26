#pragma once
#include "offsets.h"
#include <stdbool.h>
#include <stdint.h>

extern uintptr_t         g_eboot_base;
extern volatile uint32_t g_draw_frames;
extern volatile uint32_t g_hook_stage;
extern volatile uint32_t g_menu_open_frames;
extern volatile uint32_t g_menu_stage;
extern volatile uint32_t g_menu_event_seq;
extern char              g_menu_event_msg[96];
extern volatile uint32_t g_pad_buttons;
extern volatile uint8_t  g_pad_l2;
extern volatile int      g_pad_read_ok;
extern volatile int      g_pawn_is_ron;

static inline bool is_valid_ptr(const void *p) {
    uintptr_t v = (uintptr_t)p;
    return v >= 0x0000000000400000ULL && v <= 0x00007FFFFFFFFFFFULL && ((v & 0x3ULL) == 0);
}

static inline bool is_valid_code_ptr(const void *p) {
    uintptr_t v = (uintptr_t)p;
    return v >= 0x0000000000400000ULL && v <= 0x00007FFFFFFFFFFFULL;
}

static inline bool is_valid_uobject(const void *obj) {
    if (!is_valid_ptr(obj)) return false;
    uint32_t flags = *(const uint32_t *)((const uint8_t *)obj + OFF_UOBJECT_FLAGS);
    return (flags & 0x60000000U) == 0;
}

/* Exact UE5 FStructBaseChain IsA() check (matches eboot 0x438fd87) */
static inline bool ue_is_a(const void *obj, const void *target_uclass) {
    if (!is_valid_uobject(obj) || !is_valid_ptr(target_uclass)) return false;
    const uint8_t *cls = *(const uint8_t *const *)((const uint8_t *)obj + 0x10);
    if (!is_valid_ptr(cls)) return false;
    int32_t target_idx = *(const int32_t *)((const uint8_t *)target_uclass + 0x38);
    int32_t obj_idx    = *(const int32_t *)(cls + 0x38);
    if (target_idx < 0 || target_idx > obj_idx || obj_idx > 64) return false;
    const void *const *chain = *(const void *const *const *)(cls + 0x30);
    if (!is_valid_ptr(chain)) return false;
    return chain[target_idx] == (const void *)((const uint8_t *)target_uclass + 0x30);
}

/* ============================================================================
 * Zero-Libc GameThread Helpers (never touch libSceLibcInternal on GameThread!)
 * ============================================================================ */

static inline void gt_zero(void *dst, size_t n) {
    volatile uint8_t *p = (volatile uint8_t *)dst;
    for (size_t i = 0; i < n; i++) p[i] = 0;
}

static inline void gt_copy(void *dst, const void *src, size_t n) {
    volatile uint8_t *d = (volatile uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0; i < n; i++) d[i] = s[i];
}

static inline size_t gt_strlen(const char *s) {
    if (!s) return 0;
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

static inline bool gt_streq(const char *a, const char *b) {
    if (!a || !b) return false;
    size_t i = 0;
    while (a[i] && b[i]) {
        if (a[i] != b[i]) return false;
        i++;
    }
    return a[i] == b[i];
}

static inline char *gt_append_str(char *dst, char *end, const char *s) {
    if (!s) return dst;
    while (*s && dst < end) *dst++ = *s++;
    *dst = '\0';
    return dst;
}

static inline char *gt_append_str_max(char *dst, char *end, const char *s, size_t max_chars) {
    if (!s) return dst;
    size_t c = 0;
    while (*s && c < max_chars && dst < end) { *dst++ = *s++; c++; }
    *dst = '\0';
    return dst;
}

static inline char *gt_append_int(char *dst, char *end, int v) {
    if (dst >= end) return dst;
    unsigned int uv;
    if (v < 0) {
        *dst++ = '-';
        uv = (unsigned int)(-(v + 1)) + 1U;
    } else {
        uv = (unsigned int)v;
    }
    char tmp[16];
    int n = 0;
    do {
        tmp[n++] = (char)('0' + (uv % 10U));
        uv /= 10U;
    } while (uv && n < 16);
    while (n > 0 && dst < end) *dst++ = tmp[--n];
    *dst = '\0';
    return dst;
}

static inline char *gt_append_fixed(char *dst, char *end, float v, int decimals) {
    if (v < 0.0f) {
        if (dst < end) *dst++ = '-';
        v = -v;
    }
    int mult = (decimals <= 0) ? 1 : (decimals == 1 ? 10 : 100);
    int scaled = (int)(v * (float)mult + 0.5f);
    int ipart = scaled / mult;
    int fpart = scaled % mult;
    dst = gt_append_int(dst, end, ipart);
    if (decimals > 0 && dst < end) {
        *dst++ = '.';
        if (decimals == 2 && fpart < 10 && dst < end) *dst++ = '0';
        dst = gt_append_int(dst, end, fpart);
    }
    *dst = '\0';
    return dst;
}

static inline float gt_fabsf(float x) { return x < 0.0f ? -x : x; }

static inline double gt_sqrt(double x) {
    if (x <= 0.0) return 0.0;
    double r;
    __asm__("sqrtsd %1, %0" : "=x"(r) : "x"(x));
    return r;
}

static inline float gt_sinf(float x) {
    if (!(x >= -1e7f && x <= 1e7f)) return 0.0f;
    const float pi = 3.14159265f;
    const float two_pi = 6.28318530f;
    int k = (int)(x * 0.15915494f);
    x -= (float)k * two_pi;
    if (x > pi)  x -= two_pi;
    if (x < -pi) x += two_pi;
    /* Minimax cubic-quintic approximation accurate to <0.001 */
    float x2 = x * x;
    return x * (1.0f - x2 * (0.16666667f - x2 * (0.00833333f - x2 * 0.00019841f)));
}

static inline float gt_cosf(float x) {
    return gt_sinf(x + 1.57079632f);
}

static inline void gt_record_menu_event(const char *prefix, const char *detail) {
    char *p = g_menu_event_msg;
    char *end = g_menu_event_msg + sizeof(g_menu_event_msg) - 1;
    p = gt_append_str(p, end, prefix);
    if (detail) gt_append_str(p, end, detail);
    __sync_synchronize();
    g_menu_event_seq++;
}

static inline double gt_atan2(double y, double x) {
    const double pi = 3.14159265358979323846;
    if (x == 0.0) {
        if (y > 0.0) return pi * 0.5;
        if (y < 0.0) return -pi * 0.5;
        return 0.0;
    }
    double ax = x < 0.0 ? -x : x;
    double ay = y < 0.0 ? -y : y;
    double a = (ax < ay) ? (ax / ay) : (ay / ax);
    double s = a * a;
    double r = ((-0.0464964749 * s + 0.15931422) * s - 0.327622764) * s * a + a;
    if (ay > ax) r = 1.5707963267948966 - r;
    if (x < 0.0) r = pi - r;
    if (y < 0.0) r = -r;
    return r;
}

/* Core UE5 accessors (GameThread-safe) */
void *ue_get_engine(void);
void *ue_get_viewport(void);
void *ue_get_world(void);
void *ue_get_pc(void);
void *ue_get_hud(void *pc);
void *ue_get_pawn(void *pc);
void *ue_get_camera_mgr(void *pc);
void *ue_get_cheat_mgr(void *pc);

/* Canvas & HUD Drawing (call ONLY inside PostRender/DrawHUD on GameThread) */
void ue_draw_rect(void *hud, float x, float y, float w, float h, FLinearColor col);
void ue_draw_box(void *canvas, float x, float y, float w, float h, float thick, FLinearColor col);
void ue_draw_line(void *canvas, float x1, float y1, float x2, float y2, float thick, FLinearColor col);
void ue_draw_circle(void *canvas, float cx, float cy, float radius, int segs, float thick, FLinearColor col);
void ue_draw_text(void *hud, const char *ascii, float x, float y, float scale, FLinearColor col);
void ue_draw_text_shadow(void *hud, const char *ascii, float x, float y, float scale, FLinearColor col);

/* UE5 Utilities */
bool  ue_project_to_screen(void *pc, const FVector *world_pos, FVector2D *out_screen);
bool  ue_get_actor_loc(void *actor, FVector *out_loc);
void  ue_set_control_rotation(void *pc, const FRotator *rot);
void  ue_set_time_dilation(void *world, float dilation);
void  ue_set_fov(float fov);
void  ue_exec_console_cmd(void *world, void *pc, const char *cmd);
void  ue_get_object_name(void *uobj, char *out_buf, size_t out_sz);
void  ue_enable_cheats(void *pc);
void  ue_set_pc_input_enabled(void *pc, bool enabled);

/* AHUD VTable Shadow Hook on AHUD::PostRender (+0x07A0, zero .text modification!) */
typedef void (*fn_post_render_t)(void *hud);
bool             ue_hook_hud(void *hud, fn_post_render_t hook_fn, fn_post_render_t *out_orig);
void             ue_unhook_hud(void);
void            *ue_current_hooked_hud(void);
fn_post_render_t ue_lookup_orig_post_render(void *hud);

/* Logging & Notifications (ron_log/ron_notify ONLY from main thread!) */
void ron_log(const char *fmt, ...);
void ron_notify(const char *fmt, ...);
void ron_notify_async_str(const char *msg);
void ron_notify_async_int(const char *prefix, int val, const char *suffix);
void ron_notify_async_pair(const char *prefix, const char *val);
void ron_flush_async_notify(void);
