/* SPDX-License-Identifier: GPL-2.0-or-later
 * 記憶體快速路徑，由各 CPU 核心直接展開 / memory fast paths, inlined into each core */
/* 68k 看到的位址空間 / the address space seen by the 68k:
 *   0x00000000 起        RAM；CSA 致能前是 ROM 的鏡像 / RAM, or a mirror of ROM until CSA is enabled
 *   0x10C00000 起        ROM（P.rombase）/ ROM
 *   0x50000000 起 1 KB   安裝程式的視窗，真機沒有 / installer window, not on real hardware
 *   0xFFFFF000 起 4 KB   68EZ328 暫存器 / 68EZ328 registers
 * 存取的順序是 RAM、ROM、其他，因為絕大多數落在前兩者
 * Tests go RAM, ROM, the rest, because nearly all accesses hit the first two. */
#ifndef MEM_H
#define MEM_H
#include "palm.h"
/* 以主機的 16 位元讀寫；指標必須是偶數 / a native halfword; the pointer must be even */
#define H16(p) (*(u16 *)(void *)(p))
#define IS_IO(a) ((a) >= 0xFFFFF000u)
/* 安裝程式用的小視窗，內容見 install68k.S / small window used by the installer, see install68k.S */
#define WIN_BASE 0x50000000u
#define WIN_SIZE 0x400u
extern u16 *inst_win;               /* 用指標：直接用陣列時編譯器會摺出 petran 不能重定位的常數 / a pointer keeps constants relocatable */
void inst_write(u32 off, u32 v);
/* 不在 RAM、ROM 快速範圍時走這裡。讀到沒有對映的位址傳回 0 並計數，方便找出模型缺漏
 * Reached when neither the RAM nor the ROM range matches. Unmapped reads give 0 and are counted, which
 * helps to find gaps in the model. */
static __inline u32 mem_slow_r16(u32 a) {
    if (IS_IO(a)) return palm_ior(a & 0xFFE);
    if (!P.booted) return H16(P.rom + (a & P.rommask & ~1u));
    if (a - WIN_BASE < WIN_SIZE) return inst_win[(a - WIN_BASE) >> 1];
    P.unk++; return 0;
}
/* 68k 的位元組位址在交換過的半字裡要 ^1 / byte addresses use ^1 because halfwords are stored swapped */
static __inline u32 mem_r8(u32 a) {
    u32 o;
    if (a < P.ramlim) return P.ram[a ^ 1];
    o = a - P.rombase;
    if (o <= P.rommask) return P.rom[o ^ 1];
    o = mem_slow_r16(a & ~1u);
    return (a & 1) ? (o & 255) : (o >> 8);
}
static __inline u32 mem_r16(u32 a) {
    u32 o;
    if (a < P.ramlim) return H16(P.ram + (a & ~1u));
    o = a - P.rombase;
    if (o <= P.rommask) return H16(P.rom + (o & ~1u));
    return mem_slow_r16(a);
}
/* 拆成兩個半字：68k 只要求偶數位址，ARM 的 32 位元讀取卻要對齊 4
 * Two halfwords: the 68k only needs even addresses, while ARM word loads need alignment to 4. */
static __inline u32 mem_r32(u32 a) {
    u32 o; u8 *p;
    if (a < P.ramlim) { p = P.ram + (a & ~1u); return ((u32)H16(p) << 16) | H16(p + 2); }
    o = a - P.rombase;
    if (o <= P.rommask) { p = P.rom + (o & ~1u); return ((u32)H16(p) << 16) | H16(p + 2); }
    o = mem_slow_r16(a) << 16;
    return o | mem_slow_r16(a + 2);
}
/* 暫存器只有 16 位元介面，寫位元組時用 mask 標出是哪一半 / registers are 16 bits wide; mask selects the half */
static __inline void mem_w8(u32 a, u32 v) {
    if (a < P.ramlim) { P.ram[a ^ 1] = (u8)v; return; }
    if (IS_IO(a)) palm_iow(a & 0xFFE, (a & 1) ? (v & 255) : ((v & 255) << 8), (a & 1) ? 0x00FF : 0xFF00);
    else P.unk++;
}
/* 寫 ROM 或未對映的位址會被忽略，只計數 / writes to ROM or unmapped addresses are only counted */
static __inline void mem_w16(u32 a, u32 v) {
    if (a < P.ramlim) { H16(P.ram + (a & ~1u)) = (u16)v; return; }
    if (IS_IO(a)) palm_iow(a & 0xFFE, v & 0xFFFF, 0xFFFF);
    else if (a - WIN_BASE < WIN_SIZE) inst_write(a - WIN_BASE, v & 0xFFFF);
    else P.unk++;
}
static __inline void mem_w32(u32 a, u32 v) {
    if (a < P.ramlim) { u8 *p = P.ram + (a & ~1u); H16(p) = (u16)(v >> 16); H16(p + 2) = (u16)v; return; }
    mem_w16(a, v >> 16); mem_w16(a + 2, v);
}
#endif
