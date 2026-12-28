/* SPDX-License-Identifier: GPL-2.0-or-later
 * Linux 前端：照腳本送時間、按鍵、觸控並存出 PGM。時間由模擬週期推進，每次結果相同。
 * Scripted Linux front end. Time advances with emulated cycles, so runs are repeatable.
 *   run MS | key NAME | keyup | pen X Y (主機座標/host) | palm X Y | tap X Y | stroke X1 Y1 X2 Y2 ... | penup | battery N | asleep | hle 0/1 | io REG | shot FILE | layout NAME | install FILE | refresh | reset | regs | mem ADDR | hash | dump ADDR LEN FILE */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "palm.h"
#include "layout.h"
#include "hle.h"
/* 指令說明 / commands:
 *   run MS            跑 MS 毫秒的模擬時間 / run for MS emulated milliseconds
 *   key NAME、keyup   按住一顆鍵、全部放開 / hold a key, release all
 *   pen X Y、penup    落筆在主機螢幕座標、提筆 / pen down at host coordinates, pen up
 *   palm X Y          落筆在 Palm 座標 / pen down at Palm coordinates
 *   tap、stroke       點一下、畫折線，Palm 座標 / tap or draw a polyline, Palm coordinates
 *   shot FILE         把畫面存成 PGM / write the screen as PGM
 *   hash              畫面的雜湊，比對用 / hash of the screen, for comparisons
 *   install FILE、refresh   安裝 PRC／PDB、更新主畫面 / install a PRC or PDB, refresh the launcher
 *   regs、mem、io、dump     看暫存器、RAM、周邊、把 RAM 存檔 / registers, RAM, peripherals, RAM to a file */
#define ROMBUF (8u << 20)
static u8 lcd[160 * 160], fb[640 * 240];
static const Layout *L = &layouts[0];
/* 更新次數與重畫的行數，最後印出來 / refreshes and rows redrawn, printed at the end */
static int frames, drawn;
/* 分段執行，讓畫面以固定頻率更新，和實際使用時一樣 / in slices, so that the screen refreshes as in real use */
static void run_ms(int ms) {
    while (ms > 0) {                                /* 每 40 ms 更新一次畫面 / 25 fps refresh */
        int s = ms < 40 ? ms : 40, y0, y1;
        palm_run((int)(P.sysclk / 1000) * s); ms -= s;
        palm_lcd(lcd, &y0, &y1); frames++;
        if (y1 >= y0) { layout_screen(L, fb, lcd, y0, y1); drawn += y1 - y0 + 1; }
    }
}
/* PGM 的 0 是黑，內部的 0 是白，所以反過來 / PGM has 0 = black, we have 0 = white */
static void shot(const char *f) {
    FILE *o = fopen(f, "wb"); int i;
    if (!o) { perror(f); exit(1); }
    fprintf(o, "P5\n%d %d\n15\n", L->w, L->h);
    for (i = 0; i < L->w * L->h; i++) fputc(15 - fb[i], o);
    fclose(o);
}
static u32 rd32(u32 a) { return ((u32)*(u16 *)(P.ram + a) << 16) | *(u16 *)(P.ram + a + 2); }
int main(int c, char **v) {
    /* 順序與 palm.h 的 KEY_* 位元相同 / in the order of the KEY_* bits in palm.h */
    static const char *kn[] = { "hard1", "hard2", "hard3", "hard4", "up", "down", "power", "contrast" };
    u8 *rom, *ram; char line[256], cmd[32], arg[200]; long n; FILE *f; int ramkb = 2048, r, param = -1;
    if (c < 3) { fprintf(stderr, "usage: %s ROM SCRIPT [RAM_KB] [TEST_ROM_PARAM]\n", v[0]); return 2; }
    if (c > 3) ramkb = atoi(v[3]);
    if (c > 4) param = atoi(v[4]);
    rom = malloc(ROMBUF); ram = malloc(ramkb * 1024);
    if (!(f = fopen(v[1], "rb"))) { perror(v[1]); return 1; }
    n = fread(rom, 1, ROMBUF, f); fclose(f);
    /* 測試 ROM 的工作量編號 / workload number of our test ROM */
    if (param >= 0) rom[0x103] = param;
    if ((r = palm_init(ram, ramkb * 1024, rom, n, ROMBUF))) { fprintf(stderr, "不是可用的 Palm ROM / not a usable Palm ROM (%d)\n", r); return 1; }
    printf("core=%s rom=%ldK base=%08X ram=%dK\n", cpu_name, n / 1024, P.rombase, ramkb);
    layout_static(L, fb);
    if (!(f = strcmp(v[2], "-") ? fopen(v[2], "r") : stdin)) { perror(v[2]); return 1; }
    while (fgets(line, sizeof line, f)) {
        int x, y, i;
        cmd[0] = arg[0] = 0;
        if (sscanf(line, "%31s %199[^\n]", cmd, arg) < 1 || cmd[0] == '#') continue;
        if (!strcmp(cmd, "run")) run_ms(atoi(arg));
        else if (!strcmp(cmd, "key")) { for (i = 0; i < 8; i++) if (!strcmp(arg, kn[i])) palm_keys(P.keys | (1 << i)); }
        else if (!strcmp(cmd, "keyup")) palm_keys(0);
        else if (!strcmp(cmd, "pen") && sscanf(arg, "%d %d", &x, &y) == 2) { if (layout_touch(L, x, y, &x, &y)) palm_pen(1, x, y); }
        else if (!strcmp(cmd, "palm") && sscanf(arg, "%d %d", &x, &y) == 2) palm_pen(1, x, y);
        else if (!strcmp(cmd, "tap") && sscanf(arg, "%d %d", &x, &y) == 2) { palm_pen(1, x, y); run_ms(150); palm_pen(0, 0, 0); run_ms(350); }
        else if (!strcmp(cmd, "stroke")) {          /* 折線筆劃，每 10 ms 一點 / polyline, a point every 10 ms */
            int q[32], k = 0, j, m; char *t = arg;
            while (k < 32 && sscanf(t, "%d%n", &q[k], &m) == 1) { t += m; k++; }
            for (i = 0; i + 3 < k; i += 2) for (j = 0; j < 12; j++) { palm_pen(1, q[i] + (q[i + 2] - q[i]) * j / 11, q[i + 1] + (q[i + 3] - q[i + 1]) * j / 11); run_ms(10); }
            palm_pen(0, 0, 0); run_ms(400);
        }
        else if (!strcmp(cmd, "io")) { u32 a = strtoul(arg, 0, 16); for (i = 0; i < 16; i++) printf("%02X ", P.reg[(a + i) & 0xFFF]); printf("\n"); }
        else if (!strcmp(cmd, "battery")) P.battery = (u16)strtoul(arg, 0, 0);
        else if (!strcmp(cmd, "hle")) hle_enable = atoi(arg);
        else if (!strcmp(cmd, "asleep")) printf("asleep=%d\n", palm_asleep());
        else if (!strcmp(cmd, "penup")) palm_pen(0, 0, 0);
        else if (!strcmp(cmd, "shot")) shot(arg);
        else if (!strcmp(cmd, "layout")) { for (i = 0; i < 3; i++) if (!strcmp(arg, layouts[i].name)) L = &layouts[i]; layout_static(L, fb); layout_screen(L, fb, lcd, 0, 159); }
        else if (!strcmp(cmd, "refresh")) { int k, res; palm_install_refresh(); for (k = 0; k < 500 && palm_install_poll(&res) != 3; k++) run_ms(10); palm_install_cancel(); printf("refresh %s %d\n", k < 500 ? "result" : "TIMEOUT", res); }
        else if (!strcmp(cmd, "reset")) palm_reset();
        else if (!strcmp(cmd, "install")) {
            FILE *in = fopen(arg, "rb"); u8 *b; long len; int res = 0, k, st = 1;
            if (!in) { perror(arg); return 1; }
            fseek(in, 0, 2); len = ftell(in); rewind(in); b = malloc(len + 2); len = fread(b, 1, len, in); fclose(in);
            if (!(res = palm_install(b, len))) for (k = 0; k < 3000 && (st = palm_install_poll(&res)) != 3; k++) run_ms(10);
            printf("install %s: %s %d\n", strrchr(arg, '/') ? strrchr(arg, '/') + 1 : arg, st == 3 || res ? "result" : "TIMEOUT state", st == 3 || res ? res : st);
            if (st != 3) palm_install_cancel();
            free(b);
        }
        else if (!strcmp(cmd, "regs")) { for (i = 0; i < 18; i++) printf("%s%d=%08X%s", i < 8 ? "D" : i < 16 ? "A" : i == 16 ? "PC" : "SR", i & 7, cpu_reg(i), i % 6 == 5 ? "\n" : " "); }
        else if (!strcmp(cmd, "mem")) { u32 a = strtoul(arg, 0, 16); printf("%08X: %08X %08X %08X %08X\n", a, rd32(a), rd32(a + 4), rd32(a + 8), rd32(a + 12)); }
        else if (!strcmp(cmd, "dump")) { unsigned a, n; char fn[128]; FILE *o; if (sscanf(arg, "%x %x %127s", &a, &n, fn) == 3 && (o = fopen(fn, "wb"))) { for (; n--; a++) fputc(P.ram[a ^ 1], o); fclose(o); } }
        else if (!strcmp(cmd, "hash")) { u32 h = 2166136261u; u32 k; for (k = 0; k < sizeof lcd; k++) h = (h ^ lcd[k]) * 16777619u; printf("lcd hash %08X\n", h); }
        else { fprintf(stderr, "bad line: %s", line); return 1; }
    }
    printf("sysclk=%u cycles=%llu idle=%d%% frames=%d lines=%d hle=%u unmapped=%u\n", P.sysclk, P.cycles, (int)(P.cycles ? P.idle * 100 / P.cycles : 0), frames, drawn, hle_count, P.unk);
    return 0;
}
