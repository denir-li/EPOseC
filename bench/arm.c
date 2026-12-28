/* SPDX-License-Identifier: GPL-2.0-or-later
 * 給 bench/sim.c 載入的裸機 ARM 程式 / bare ARM image loaded by bench/sim.c */
#include "palm.h"
/* 不用任何作業系統；memcpy、memset 是 GCC 自己會呼叫的 / no operating system; GCC itself calls memcpy and memset */
static u8 ram[2 << 20] __attribute__((aligned(16)));
static u8 rom[2 << 20] __attribute__((aligned(16)));
extern const u8 romimg[], romend[];
void *memcpy(void *d, const void *s, unsigned n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; return d; }
void *memset(void *d, int c, unsigned n) { u8 *a = d; while (n--) *a++ = c; return d; }
int bench_init(int param) {
    u32 n = romend - romimg; memcpy(rom, romimg, n); rom[0x103] = param;
    return palm_init(ram, sizeof ram, rom, n, sizeof rom);
}
u32 bench_run(int cycles) { palm_run(cycles); return (u32)P.cycles; }
void _start(void) { bench_init(0); bench_run(0); }
int __aeabi_idiv0(void) { return 0; }
