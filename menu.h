#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Standard PS4 / PS5 DualSense ScePadData button masks */
#define PAD_L3       0x00000002U
#define PAD_R3       0x00000004U
#define PAD_OPTIONS  0x00000008U
#define PAD_UP       0x00000010U
#define PAD_RIGHT    0x00000020U
#define PAD_DOWN     0x00000040U
#define PAD_LEFT     0x00000080U
#define PAD_L2       0x00000100U
#define PAD_R2       0x00000200U
#define PAD_L1       0x00000400U
#define PAD_R1       0x00000800U
#define PAD_TRIANGLE 0x00001000U
#define PAD_CIRCLE   0x00002000U
#define PAD_CROSS    0x00004000U
#define PAD_SQUARE   0x00008000U
#define PAD_TOUCHPAD    0x00100000U
#define PAD_INTERCEPTED 0x80000000U

void menu_init(void);
bool menu_is_open(void);
void menu_set_open(bool open);
void menu_tick_and_draw(void *hud, void *canvas, uint32_t pad_buttons);
