/* SPDX-License-Identifier: GPL-2.0-or-later
 * 真 Palm OS 測速用的裸機映像，ROM 由 bench/sim_os.c 放進記憶體 / image for real-ROM timing */
#include "palm.h"
/* os_* 是 sim_os.c 會直接呼叫的入口 / os_* are entry points that sim_os.c calls directly */
#define ROMP ((u8 *)0x1000000)
#define RAMP ((u8 *)0x1800000)
static u8 lcd[160 * 160]; static int y0, y1;
void *memcpy(void *d, const void *s, unsigned n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; return d; }
void *memset(void *d, int c, unsigned n) { u8 *a = d; while (n--) *a++ = c; return d; }
int os_init(u32 len) { return palm_init(RAMP, 2u << 20, ROMP, len, 4u << 20); }
u32 os_run_ms(u32 ms) { palm_run((P.sysclk / 1000) * ms); return 0; }
u32 os_busy(void) { return (u32)(P.cycles - P.idle); }
u32 os_total(void) { return (u32)P.cycles; }
u32 os_lcd(void) { palm_lcd(lcd, &y0, &y1); return y1 >= y0 ? y1 - y0 + 1 : 0; }
void os_pen(u32 v) { palm_pen(v >> 31, (v >> 8) & 255, v & 255); }
void os_keys(u32 v) { palm_keys(v); }
void _start(void) { os_init(0); os_run_ms(0); os_busy(); os_total(); os_lcd(); os_pen(0); os_keys(0); }
int __aeabi_idiv0(void) { return 0; }
