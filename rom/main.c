/* SPDX-License-Identifier: GPL-2.0-or-later
 * 自製測試 ROM：不用任何 Palm 程式碼就能驗證模擬器
 * Our own test ROM: exercises the emulator without any Palm code */
#include "font.h"
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned long u32;
/* 68EZ328 暫存器，名稱與位移見 src/palm.c / 68EZ328 registers; for names and offsets see src/palm.c */
#define IO8(a)  (*(volatile u8 *)(0xFFFFF000UL + (a)))
#define IO16(a) (*(volatile u16 *)(0xFFFFF000UL + (a)))
#define IO32(a) (*(volatile u32 *)(0xFFFFF000UL + (a)))
extern const u32 param; extern volatile u32 linea_count;
extern u32 cpucheck(void); extern void doze(void); extern long sys_add(long, long);
volatile u32 ticks, secs, penirqs, keyirqs;
u8 fb[160 * 40 + 8] __attribute__((aligned(4)));       /* 2 bpp */
/* 結果放在固定的 0x400，tools/check.py 直接讀 RAM 比對 / results sit at 0x400, where tools/check.py reads them */
struct result { u32 magic, check, bench, done; } *const res = (struct result *)0x400;

/* 2 位元灰階，每 byte 四點，左邊在高位元 / 2-bit greys, four pixels per byte, leftmost in the high bits */
static void px(int x, int y, int v) { u8 *p; int s; if ((unsigned)x > 159 || (unsigned)y > 159) return; p = fb + y * 40 + (x >> 2); s = 6 - (x & 3) * 2; *p = (*p & ~(3 << s)) | (v << s); }
static void text(int x, int y, const char *s, int v) {   /* 6x7 不透明字 / opaque cells */
    int i, j, b = v ? 0 : 3;
    for (; *s; s++, x += 6) for (j = 0; j < 7; j++) for (i = 0; i < 6; i++)
        px(x + i, y + j, (font[*s - 32][j] & (0x80 >> i)) ? v : b);
}
static void rect(int x, int y, int w, int h, int v) { int i, j; for (j = 0; j < h; j++) for (i = 0; i < w; i++) px(x + i, y + j, v); }
static void hex(int x, int y, u32 v) { char b[9]; int i; for (i = 7; i >= 0; i--, v >>= 4) b[i] = "0123456789ABCDEF"[v & 15]; b[8] = 0; text(x, y, b, 3); }
static void dec(int x, int y, u32 v, int n) { char b[9]; b[n] = 0; while (n--) { b[n] = '0' + v % 10; v /= 10; } text(x, y, b, 3); }

void on_irq6(void) { u16 s = IO16(0x60A); if (s & 1) { IO16(0x60A) = 0; ticks++; } }
void on_irq5(void) { penirqs++; IO16(0x304) |= 0x10; }  /* 像 Palm OS 一樣先遮掉再輪詢 / mask, then poll */
void on_irq4(void) { if (IO16(0x30E) & 0x10) { IO16(0xB0E) = 0x1F; secs++; } if (IO16(0x30E) & 0xF00) { keyirqs++; IO8(0x419) = 0x0F; } }
void crash(u32 pc) { text(8, 150, "CRASH", 3); hex(50, 150, pc); res->done = 0xDEAD; for (;;) ; }

/* 送出並接收最多 16 位元，等硬體清除 exchange 位元 / exchanges up to 16 bits and waits for the exchange bit to clear */
static u16 spi(u16 v, int bits) { IO16(0x800) = v; IO16(0x802) = 0x4300 | (bits - 1); while (IO16(0x802) & 0x100) ; return IO16(0x800); }
/* 對觸控晶片下指令後再讀 16 位元，前面的 busy 位元與尾端補零要去掉
 * Sends a command to the touch chip, reads 16 bits and drops the busy bit and the padding. */
static u16 adc(u8 cmd) { u16 v; IO8(0x431) &= ~0x20; spi(cmd, 8); v = spi(0, 16); IO8(0x431) |= 0x20; return (v >> 3) & 0xFFF; }
/* 拉低一列，讀回四行 / drives one row low and reads four columns */
static u8 keyrow(int r) { IO8(0x429) = 0x70 & ~(0x10 << r); return IO8(0x419) & 15; }

long do_add(long a, long b) { return a + b; }
u32 do_strlen(const char *s) { const char *p = s; while (*p) p++; return p - s; }
void do_move(u8 *d, const u8 *s, u16 n) { while (n--) *d++ = *s++; }
/* 系統呼叫表，選擇碼 0xA000 起 / system call table, from selector 0xA000 */
void *const systab[] = { do_add, do_strlen, do_move };

/* ---- 速度測試的工作量 / bench workloads ---- */
struct node { struct node *next; short key; char name[10]; };
static u32 rnd = 1;
static u16 rand16(void) { rnd = rnd * 1103515245UL + 12345; return rnd >> 16; }
static int cmpn(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a - *b; }
static struct node pool[64];
static u16 crc(const u8 *p, u16 n) { u16 c = 0xFFFF; int i; while (n--) { c ^= *p++ << 8; for (i = 0; i < 8; i++) c = (c & 0x8000) ? (c << 1) ^ 0x1021 : c << 1; } return c; }
static u32 bench_os(void) {                              /* 類似資料庫、排序、字串 / database-like */
    struct node *h = 0, **pp; int i, j; u32 r = 0;
    for (i = 0; i < 64; i++) {
        struct node *n = &pool[i]; n->key = rand16() & 0x3FF;
        for (j = 0; j < 9; j++) n->name[j] = 'A' + rand16() % 26;
        n->name[9] = 0;
        for (pp = &h; *pp && cmpn((*pp)->name, n->name) < 0; pp = &(*pp)->next) ;
        n->next = *pp; *pp = n;
    }
    for (; h; h = h->next) r = sys_add(r, h->key) * 3;
    return r + crc((u8 *)pool, 256);
}
static u32 bench_gfx(void) {                             /* 文字、方塊、捲動 / text, fills, scroll */
    static int n; int i; u32 *d = (u32 *)fb, *s = (u32 *)(fb + 40 * 8);
    for (i = 0; i < 152 * 10; i += 8) { d[0]=s[0]; d[1]=s[1]; d[2]=s[2]; d[3]=s[3]; d[4]=s[4]; d[5]=s[5]; d[6]=s[6]; d[7]=s[7]; d += 8; s += 8; }
    rect(0, 152, 160, 8, 0); text(2, 152, "PALM OS TEXT 0123456789", 3); dec(142, 152, n++, 3);
    return fb[6100];
}
static u32 bench_sys(void) {                             /* 大量系統呼叫 / many system calls */
    int i; long a = 0; for (i = 0; i < 500; i++) a = sys_add(a, i ^ a); return a;
}

/* 互動測試的固定畫面；各項的數值由 main 更新 / fixed part of the interactive screen; main updates the values */
static void ui(void) {
    int i;
    rect(0, 0, 160, 11, 3); text(3, 2, "EPOSEC TEST ROM", 0);
    text(4, 16, "CPU CHECK", 3); hex(80, 16, res->check);
    text(4, 28, "TRAP 15", 3); text(80, 28, sys_add(1200, 34) == 1234 ? "OK" : "FAIL", 3);
    text(4, 40, "TIMER", 3); text(4, 52, "RTC", 3); text(4, 64, "KEYS", 3); text(4, 76, "PEN", 3);
    for (i = 0; i < 4; i++) rect(120 + i * 9, 40, 9, 9, i);
    rect(4, 90, 152, 1, 2); text(4, 94, "DRAW HERE", 2);
}
/* param 非 0 時只重複跑一種工作量；否則做自我檢查，設定所有周邊，進入互動測試
 * With param set, one workload repeats forever. Otherwise run the self check, set up every peripheral and
 * enter the interactive test. */
void main(void) {
    int i, px0 = -1, py0 = 0, lastk = -1; u32 last = 0, lastp = 99;
    res->magic = 0x54455354; res->done = 0;
    if (param) {
        u32 r = 0, n = 0;
        for (;;) { r += param == 1 ? bench_os() : param == 2 ? bench_gfx() : bench_sys(); res->bench = r; res->done = ++n; }
    }
    res->check = cpucheck();
    asm volatile(".word 0xA123"); asm volatile(".word 0xA456");
    IO16(0x200) = 0x2410;                                /* 16.58 MHz */
    IO8(0x300) = 0x40;                                   /* IVR */
    IO32(0xA00) = (u32)fb; IO8(0xA05) = 20; IO16(0xA08) = 160; IO16(0xA0A) = 159; IO8(0xA20) = 1; IO8(0xA33) = 0xA5;
    IO8(0x410) |= 0x80; IO8(0x413) = 0xFF; IO8(0x411) |= 0x80; IO8(0xA27) = 0x80;
    IO8(0x433) |= 0x20; IO8(0x430) |= 0x20; IO8(0x431) |= 0x20;
    IO8(0x428) = 0x70; IO8(0x42B) = 0x70; IO8(0x429) = 0;          /* 三列都選 / all rows on */
    IO8(0x418) = 0; IO8(0x41C) = 0x0F; IO8(0x41F) = 0x0F; IO8(0x41D) = 0x0F;
    IO16(0x602) = 0; IO16(0x604) = 328; IO16(0x600) = 0x19;        /* 32 kHz -> 約 100 Hz */
    IO16(0xB0C) = 0x80; IO32(0xB00) = 0x0A1E0000; IO16(0xB10) = 0x10;
    IO16(0x304) = 0xFFEF; IO16(0x306) = (u16)~0x0F12;
    asm volatile("move.w #0x2000,%sr");
    ui();
    for (;;) {
        u32 t = IO32(0xB00); int k = 0;
        if (t != last) { last = t; dec(80, 40, ticks, 5); dec(80, 52, (t >> 24) * 10000 + ((t >> 16) & 63) * 100 + (t & 63), 6); }
        for (i = 0; i < 3; i++) k |= keyrow(i) << (i * 4);
        IO8(0x429) = 0;
        if (k != lastk) { lastk = k; dec(80, 64, keyirqs, 3); hex(104, 64, k); }
        if (penirqs != lastp) { lastp = penirqs; dec(80, 76, lastp, 3); }
        if (IO16(0x304) & 0x10) {                                 /* 筆尖按下過 / pen went down */
            u16 x = adc(0xD0), y = adc(0x90);
            if (y < 0xF80) {
                int sx = (0xF47 - x) * 160L / 0xE4A, sy = (0xEE4 - y) * 220L / 0xDF6;
                if (px0 >= 0) for (i = 0; i <= 16; i++) { int cx = px0 + (sx - px0) * i / 16, cy = py0 + (sy - py0) * i / 16; if (cy > 92) rect(cx, cy, 2, 2, 3); }
                px0 = sx; py0 = sy;
            } else { px0 = -1; IO16(0x304) &= ~0x10; }
        }
        res->done = linea_count;
        for (i = 0; i < 2; i++) doze();
    }
}
