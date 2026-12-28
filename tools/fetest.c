/* SPDX-License-Identifier: GPL-2.0-or-later
 * 在電腦上測 fe.c：fetest ROM SCRIPT [RAMFILE]
 * 環境變數 RAMMB=2|4|8 設定 Palm 記憶體 / RAMMB sets the Palm memory
 * 指令：run MS | tap X Y | stroke x y x y ...（主機座標，點距 25 ms）| key MASK | shot FILE | save | clock SECONDS | day N | reg */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fe.h"
#include "palm.h"
/* 匯出檔：每個資料庫前面有 4 bytes 長度，以 0 結束，與 PALM.DBS 相同
 * Export file: a 4-byte length before each database, ended by 0, the same as PALM.DBS. */
static FILE *xf; static long xpos; static int xn, xbad;
static int sink(void *a, int kind, const unsigned char *d, unsigned n) {
    if (kind == 0) { fwrite(d, 1, n, xf); return 0; }
    { long e = ftell(xf); unsigned l = (unsigned)(e - xpos - 4); fseek(xf, xpos, 0); fwrite(&l, 4, 1, xf); fseek(xf, e, 0); xpos = e; l = 0; fwrite(&l, 4, 1, xf); }
    xn++; if (n) { xbad++; printf("export error %u\n", n); }
    return 0;
}
int main(int c, char **v) {
    unsigned char *ram = malloc(FE_RAMMAX), *rom, *tmp; char line[512], cmd[32], arg[480]; FILE *f; long n; unsigned FE_RAM = (getenv("RAMMB") ? atoi(getenv("RAMMB")) : 2) << 20, got_n, t = 1000, day = 100, buf;
    if (c < 3) return 2;
    if (!(f = fopen(v[1], "rb"))) return 1;
    fseek(f, 0, 2); n = ftell(f); rewind(f);
    rom = malloc(16 << 20);
    if (fread(rom, 1, n, f) != (size_t)n) return 1;
    buf = fe_rombuf(rom, n, fe_blank(rom + n - FE_TAIL, FE_TAIL)); printf("rom buffer %uK, ram %uK\n", buf >> 10, FE_RAM >> 10); rom = realloc(rom, buf);
    fclose(f);
    if (fe_init(ram, FE_RAM, rom, n, buf, 640)) { fprintf(stderr, "bad rom\n"); return 1; }
    if (c > 3 && (f = fopen(v[3], "rb"))) {
        FeState s; tmp = malloc(FE_RAM);
        if (fread(&s, sizeof s, 1, f) == 1 && (got_n = fe_state_check(&s)) && fread(tmp, 1, got_n, f) == got_n) { static unsigned int x[FE_EXT / 4]; int got = fread(x, 1, FE_EXT, f) == FE_EXT; memcpy(ram, tmp, got_n); printf("loaded, resumed=%d\n", fe_state_apply(&s, got && !getenv("NOSNAP") ? x : 0, day)); }
        fclose(f);
    }
    if (!(f = fopen(v[2], "r"))) return 1;
    /* t 是假想的主機時間，事件的時間戳記都用它 / t is the pretended host time, used to stamp the events */
    while (fgets(line, sizeof line, f)) {
        int x, y, k = 0, m, p[64];
        cmd[0] = arg[0] = 0;
        if (sscanf(line, "%31s %479[^\n]", cmd, arg) < 1) continue;
        if (!strcmp(cmd, "run")) { int ms = atoi(arg); while (ms > 0) { fe_step(20); ms -= 20; t += 20; { int a, b, d, e; fe_render(&a, &b, &d, &e); } } }
        else if (!strcmp(cmd, "tap") && sscanf(arg, "%d %d", &x, &y) == 2) { fe_pen(1, x, y, t); fe_pen(0, x, y, t += 10); fe_step(400); t += 400; }
        else if (!strcmp(cmd, "stroke")) {          /* 全部事件一次排入，模擬器來不及處理時的情形 / all queued at once */
            char *s = arg; while (k < 64 && sscanf(s, "%d%n", &p[k], &m) == 1) { s += m; k++; }
            fe_pen(1, p[0], p[1], t += 25);
            for (x = 0; x + 3 < k; x += 2) for (y = 1; y <= 8; y++) fe_pen(1, p[x] + (p[x + 2] - p[x]) * y / 8, p[x + 1] + (p[x + 3] - p[x + 1]) * y / 8, t += 15);
            fe_pen(0, p[k - 2], p[k - 1], t += 25);
            while (fe_busy()) fe_step(20);
            fe_step(400); t += 400;
        }
        else if (!strcmp(cmd, "key")) { fe_keys(strtoul(arg, 0, 0), t); fe_keys(0, t += 10); fe_step(400); t += 400; }
        else if (!strcmp(cmd, "shot")) { int w, h, a, b, d, e, i; const unsigned char *s; FILE *o = fopen(arg, "wb"); fe_render(&a, &b, &d, &e); s = fe_screen(&w, &h); fprintf(o, "P5\n%d %d\n15\n", w, h); for (i = 0; i < w * h; i++) fputc(15 - s[i], o); fclose(o); }
        else if (!strcmp(cmd, "install")) { FILE *i = fopen(arg, "rb"); static unsigned char b[9 << 20]; long l = fread(b, 1, sizeof b - 2, i); fclose(i); printf("install %d asleep=%d", fe_install(b, l, 0, 0), fe_asleep()); fe_install_done(0, 0); printf("\n"); }
        else if (!strcmp(cmd, "export")) { unsigned z = 0; int r; xf = fopen(arg, "wb"); xpos = 0; xn = xbad = 0; fwrite(&z, 4, 1, xf); r = fe_export(sink, 0, 0, 0); fclose(xf); printf("export %d: %d databases, %d failed\n", r, xn, xbad); }
        else if (!strcmp(cmd, "import")) { unsigned l; static unsigned char b[9 << 20]; FILE *i = fopen(arg, "rb");
            while (fread(&l, 4, 1, i) == 1 && l) { int r = -99; char nm[33] = ""; if (fread(b, 1, l, i) != l) break; memcpy(nm, b, 32); if (!fe_import_skip(b)) r = fe_install(b, l, 0, 0); printf("  %-31s %7u %d\n", nm, l, r); }
            fclose(i); }
        else if (!strcmp(cmd, "reset")) palm_reset();
        else if (!strcmp(cmd, "dump")) { FILE *o = fopen(arg, "wb"); fwrite(ram, 1, FE_RAM, o); fclose(o); }
        else if (!strcmp(cmd, "clock")) fe_clock(atoi(arg));       /* 當天的秒數 / second of the day */
        else if (!strcmp(cmd, "day")) day = atoi(arg);
        else if (!strcmp(cmd, "reg")) printf("rtcday=%d secs=%u idle=%d asleep=%d\n", (P.reg[0xB1A] << 8 | P.reg[0xB1B]) & 511, P.secs, cpu_stopped(), fe_asleep());
        else if (!strcmp(cmd, "save") && c > 3) { FeState s; FILE *o; printf("settled=%d\n", fe_settle()); fe_state_fill(&s, day); o = fopen(v[3], "wb"); fwrite(&s, sizeof s, 1, o); fwrite(ram, 1, FE_RAM, o); { static unsigned int x[FE_EXT / 4]; fe_snapshot(x); fwrite(x, 1, FE_EXT, o); } fclose(o); }
    }
    return 0;
}
