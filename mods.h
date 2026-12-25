#pragma once
#include "offsets.h"
#include <stdbool.h>
#include <stdint.h>

#define MAX_ARMORY_WEAPONS 32

typedef struct {
    void *actor;
    char  name[48];
} armory_entry_t;

typedef struct {
    /* Player */
    bool  god_mode;
    bool  inf_health_no_bleed;
    bool  no_injury_slowdown;
    float speed_mult;        /* 1.0 - 3.0 */
    float sprint_mult;       /* 1.0 - 3.0 */

    /* Weapons & Gear */
    bool  inf_ammo;
    bool  no_recoil;
    bool  no_spread;
    float fire_rate_mult;    /* 1.0 - 4.0 */
    float dmg_mult;          /* 1.0, 2.0, 5.0, 10.0, 50.0, 100.0 */
    bool  non_lethal_bullets;/* Shoot-to-Incapacitate (never kill!) */
    bool  inf_swat_gear;

    /* Tactical HUD Overlay (Solo Offline AI) */
    bool  hud_overlay;
    bool  show_boxes;
    bool  show_health_bars;
    bool  show_snaplines;
    bool  show_names_dist;
    bool  show_suspects;
    bool  show_civilians;
    bool  show_swat;
    bool  hide_downed;
    bool  evidence_markers;
    bool  objective_markers;

    /* Solo AI Target Assist */
    bool  assist_enabled;
    int   assist_mode;       /* 0=Hold L2, 1=Hold R1, 2=Always */
    int   assist_bone;       /* 0=Head, 1=Chest */
    bool  assist_fov_circle;
    float assist_fov_px;     /* 60 - 400 */
    float assist_smooth;     /* 1.0 - 12.0 */
    bool  assist_ignore_surrendered;

    /* World & Engine / GFX */
    float time_dilation;     /* 0.15 - 2.0 */
    float fov;               /* 60 - 130 */
    bool  freeze_ai;
    bool  ai_blind;
    int   fps_cap_idx;       /* 0=Stock, 1=40, 2=60, 3=120, 4=Uncapped */
    bool  vsync_off;
    bool  no_motion_blur;
    bool  no_dof;
    bool  no_bloom;
    bool  no_lens_flare;
    int   screen_pct;        /* 50 - 100 */

    /* One-shot action requests (executed safely on GameThread) */
    volatile int req_heal_limbs;
    volatile int req_weaken_all;
    volatile int req_surrender_all;
    volatile int req_incapacitate_all;
    volatile int req_open_doors;
    volatile int req_enable_cheats;
    volatile int req_scan_armory;
    volatile int req_equip_armory_idx; /* -1 = none */
    volatile int req_apply_gfx;
    volatile int req_apply_time;
    volatile int req_apply_fov;

    /* Live telemetry for HUD header */
    int   live_hp;
    int   live_max_hp;
    int   live_suspects_alive;
    int   live_civs_alive;
    char  live_weapon_name[48];

    /* Discovered level weapons for Armory */
    int            armory_count;
    armory_entry_t armory[MAX_ARMORY_WEAPONS];
} mod_state_t;

extern mod_state_t g_mods;

void mods_init_defaults(void);
void mods_tick_gamethread(void *hud, void *canvas, uint32_t pad_buttons, uint8_t l2_analog);
