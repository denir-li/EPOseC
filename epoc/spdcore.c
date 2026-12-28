/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "palm.h"
#include "spdcore.h"
#include "testrom.h"
/* 在 spdcal.s / in spdcal.s */
extern void cal_loop(u32 n), cal_read(void *p, u32 n), cal_write(void *p, u32 n);
/* 組出一行文字的小工具；EPOC 上沒有連結 printf / small helpers to build a line of text; no printf is linked on EPOC */
static char ln[100]; static int lp;
static u8 lcd[160 * 160];
static void s(const char *t) { while (*t && lp < 98) ln[lp++] = *t++; }
static void pad(int c) { while (lp < c) ln[lp++] = ' '; }
static void num(u32 v, int dec) {                      /* dec 位小數 / decimals */
    char b[14]; int n = 0;
    do { b[n++] = (char)('0' + v % 10); v /= 10; if (n == dec) b[n++] = '.'; } while (v || (dec && n <= dec + 1));
    while (n) ln[lp++] = b[--n];
}
static void end(void) { ln[lp] = 0; spd_line(ln); lp = 0; }
static u32 edge(void) { u32 t = spd_ticks(); while (spd_ticks() == t) ; return t + 1; }  /* 對齊 tick / align */
/* a * b / c，中間值 64 位元；c 不可超過 2^31 / 64-bit intermediate, shift and subtract */
static u32 muldiv(u32 a, u32 b, u32 c) {
    u64 p = (u64)a * b, r = 0; u32 q = 0; int i;
    if (!c) return 0;
    for (i = 63; i >= 0; i--) { r = (r << 1) | ((p >> i) & 1); q <<= 1; if (r >= c) { r -= c; q |= 1; } }
    return q;
}
/* 量到的 CPU 時脈，單位 0.1 MHz / measured CPU clock in units of 0.1 MHz */
static u32 mhz10 = 368;                                /* 0.1 MHz */

/* 量時脈和記憶體等待。每項跑固定秒數，用已知週期數的迴圈反推，因為 64 Hz 的時鐘太粗，不能量短時間
 * Measures clock and memory waits. Each part runs for a fixed number of seconds and is worked out from a
 * loop of known cycle count, since a 64 Hz clock is too coarse for short intervals. */
void spd_hardware(u8 *buf) {
    u32 t0, t, n; int i;
    t0 = edge(); n = 0;
    do { cal_loop(500000); n += 2; } while ((t = spd_ticks() - t0) < 3 * SPD_HZ);   /* n 百萬週期 */
    mhz10 = muldiv(n, 10 * SPD_HZ, t);
    s("CPU clock"); pad(24); num(mhz10, 1); s(" MHz"); end();
    /* 讀 1 MB = 65536 條快取行；時間扣掉指令本身 (3.5 週期/行) / subtract the 3.5 cycles of the loop itself */
    t0 = edge(); n = 0;
    do { cal_read(buf, 8192); n++; } while ((t = spd_ticks() - t0) < 3 * SPD_HZ);
    n = muldiv(t, mhz10 * 1000000 / SPD_HZ, n * 65536);  /* 0.1 週期/行 */
    s("RAM read, cache miss"); pad(24); num(n > 35 ? n - 35 : 0, 1); s(" cycles/line"); end();
    t0 = edge(); n = 0;
    do { cal_write(buf, 8192); n++; } while ((t = spd_ticks() - t0) < 3 * SPD_HZ);
    n = muldiv(t, mhz10 * 1000000 / SPD_HZ, n * 65536);
    s("RAM write, stall"); pad(24); num(n > 25 ? n - 25 : 0, 1); s(" cycles/word"); end();
    t0 = edge(); n = 0;
    do { cal_read(buf, 32); cal_read(buf, 32); cal_read(buf, 32); cal_read(buf, 32); n++; } while ((t = spd_ticks() - t0) < 2 * SPD_HZ);
    n = muldiv(t, mhz10 * 1000000 / SPD_HZ, n * 1024);
    s("RAM read, cached"); pad(24); num(n > 35 ? n - 35 : 0, 1); s(" cycles/line"); end();
    for (i = 0; i < 65536; i++) buf[i] = 0;
}

/* 跑自製測試 ROM 的三種工作量，算出等效的 68k 時脈 / three workloads of our test ROM, as an equivalent 68k clock */
void spd_synthetic(u8 *buf) {
    /* 模型預測：每行填入 12、24 週期時的 % / the model's prediction for 12 and 24 cycles a line */
    static const char *const name[3] = { "sort, strings, CRC", "text, scroll", "system calls" };
    static const char *const pred[3] = { "80-84%", "52-61%", "50-55%" };
    int k; u32 i, t0, t, c0;
    for (k = 1; k <= 3; k++) {
        u8 *rom = buf + 0x200000;
        for (i = 0; i < sizeof testrom; i++) rom[i] = testrom[i];
        /* 工作量編號，見 rom/crt.S 的 param / workload number, see param in rom/crt.S */
        rom[0x103] = (u8)k;
        if (palm_init(buf, 0x200000, rom, sizeof testrom, 0x200000)) { s("init failed"); end(); return; }
        palm_run(400000);
        t0 = edge(); c0 = (u32)P.cycles;
        do palm_run(200000); while ((t = spd_ticks() - t0) < 5 * SPD_HZ && !spd_poll());
        i = muldiv((u32)P.cycles - c0, SPD_HZ, t);     /* 68k Hz */
        s(name[k - 1]); pad(24); num(i / 10000, 2); s(" MHz "); num(muldiv(i, 100, 16580000), 0); s("%  (model "); s(pred[k - 1]); s(")"); end();
        if (spd_poll()) return;
    }
}

/* 動作表：r 毫秒、t 點、k 按鍵 / actions */
/* op 是 m 時開始一個新的量測項目，pred 為模型預測的毫秒 / op m starts a new item; pred is the predicted time in ms */
struct act { char op; short a, b; const char *name; const char *pred; };
/* CPU 模擬與畫面轉換分開計時；busy0 是這個項目開始時的 68k 忙碌週期
 * CPU emulation and screen conversion are timed apart; busy0 is the 68k busy count when the item began. */
static u32 tk_cpu, tk_lcd, busy0; static int stop;
static void run_ms(int ms) {
    while (ms > 0 && !stop) {
        int y0, y1, st = ms < 40 ? ms : 40; u32 t = spd_ticks(), u;
        palm_run((int)(P.sysclk / 1000) * st); ms -= st;
        u = spd_ticks(); tk_cpu += u - t;
        palm_lcd(lcd, &y0, &y1);
        tk_lcd += spd_ticks() - u;
        if (spd_poll()) stop = 1;
    }
}
/* 百分比 = 真 Palm 需要的時間 / 這裡花的時間 / percentage = time a real Palm needs over the time spent here */
static void report(const struct act *m) {
    u32 busy = muldiv((u32)(P.cycles - P.idle) - busy0, 1000, 16580000), ms = tk_cpu * 1000 / SPD_HZ;
    if (m) { s(m->name); pad(24); num(ms, 0); s(" ms "); num(ms ? busy * 100 / ms : 0, 0); s("%  LCD "); num(tk_lcd * 1000 / SPD_HZ, 0); s("  (model "); s(m->pred); s(" ms)"); end(); }
    spd_screen(lcd);
    tk_cpu = tk_lcd = 0; busy0 = (u32)(P.cycles - P.idle);
}
/* 照固定腳本操作真正的 Palm OS，座標適用 Vx 3.5.3 / drives real Palm OS by a fixed script; coordinates fit Vx 3.5.3 */
void spd_palmos(u8 *buf, u32 romlen) {
    static const struct act A[] = {
        { 'm', 0, 0, "Palm OS boot", "7100-8900" }, { 'r', 6000 },
        { 'm', 0, 0, "calibrate", "2400-3500" }, { 'r', 9000 }, { 't', 10, 10 }, { 'r', 1000 }, { 't', 149, 149 }, { 'r', 1000 }, { 't', 80, 60 }, { 'r', 3000 },
        { 'm', 0, 0, "launcher", "2200-3100" }, { 't', 14, 175 }, { 'r', 2500 },
        { 'm', 0, 0, "Date Book", "1250-1800" }, { 'k', 1 }, { 'r', 2500 },
        { 'm', 0, 0, "week view", "830-1250" }, { 't', 13, 153 }, { 'r', 2500 },
        { 'm', 0, 0, "Calculator", "1100-1300" }, { 't', 147, 175 }, { 'r', 2500 },
        { 'm', 0, 0, "4 calculator keys", "1650-2150" }, { 't', 47, 74 }, { 't', 146, 135 }, { 't', 80, 109 }, { 't', 113, 144 },
        { 'm', 0, 0, "10 s idle", "500-1300" }, { 'r', 10000 }, { 0 } };
    const struct act *a, *cur = 0; int e;
    e = palm_init(buf, 0x200000, buf + 0x200000, romlen, 0x200000);
    if (e) { s("Palm ROM not usable, error "); num((u32)-e, 0); end(); return; }
    stop = 0; tk_cpu = tk_lcd = 0; busy0 = 0;
    for (a = A; a->op && !stop; a++) switch (a->op) {
        case 'm': if (cur) report(cur); cur = a; break;
        case 'r': run_ms(a->a); break;
        case 't': palm_pen(1, a->a, a->b); run_ms(150); palm_pen(0, 0, 0); run_ms(350); break;
        case 'k': palm_keys((u16)a->a); run_ms(150); palm_keys(0); break;
    }
    if (!stop) report(cur); else { s("stopped"); end(); }
}
