#pragma once
#include "offsets.h"
#include <stdbool.h>
#include <stdint.h>

extern uintptr_t g_eboot_base;

static inline bool is_valid_ptr(const void *p) {
    uintptr_t v = (uintptr_t)p;
    return v >= 0x0000000000400000ULL && v <= 0x00007FFFFFFFFFFFULL && ((v & 0x3ULL) == 0);
}

static inline bool is_valid_code_ptr(const void *p) {
    uintptr_t v = (uintptr_t)p;
    return v >= 0x0000000000400000ULL && v <= 0x00007FFFFFFFFFFFULL;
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

/* Canvas & HUD Drawing (call ONLY inside DrawHUD on GameThread) */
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

/* AHUD VTable Shadow Hook (zero .text modification!) */
typedef void (*fn_draw_hud_t)(void *hud);
bool  ue_hook_hud(void *hud, fn_draw_hud_t hook_fn, fn_draw_hud_t *out_orig);
void  ue_unhook_hud(void);
void *ue_current_hooked_hud(void);

/* Logging & Notifications */
void ron_log(const char *fmt, ...);
void ron_notify(const char *fmt, ...);
void ron_notify_async(const char *fmt, ...);
void ron_flush_async_notify(void);
