/* SPDX-License-Identifier: GPL-2.0-or-later
 * 在電腦上執行真正的 EPOSEC.EXE：模擬它用到的 EPOC 函式，照腳本送觸控和按鍵。只測功能，不估時間。
 * Runs the real EPOSEC.EXE on a PC with stub EPOC calls and scripted pen and key events (no timing).
 * 用法 / usage: sim_eposec EPOSEC.EXE imports.txt DIR script screen.pgm   （DIR 內放 PALM.ROM）
 * 環境變數 EPOCMB = 可用記憶體，DISKFULL = 檔案寫到多大就失敗 / free memory in MB; file size at which writes fail */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unicorn/unicorn.h>
typedef unsigned long long u64;
/* 載入方式與替身的做法和 sim_e32.c 相同，另外多了檔案、記憶體塊與事件
 * Loading and stand-ins work as in sim_e32.c, with files, memory chunks and events added. */
#define VT 0x7000000u
#define IMP 0x6000000u
static uc_engine *uc; static char *name[1000]; static int nimp, done; static uint32_t heap = 0x2000000u;
static const char *dir; static uint8_t scr[240][640]; static uint32_t bw, bdata;
static uint32_t R(int n) { uint32_t v; uc_reg_read(uc, n < 13 ? UC_ARM_REG_R0 + n : UC_ARM_REG_SP, &v); return v; }
static void W(int n, uint32_t v) { uc_reg_write(uc, UC_ARM_REG_R0 + n, &v); }
static uint32_t rd(uint32_t a) { uint32_t v = 0; if (uc_mem_read(uc, a, &v, 4)) { fprintf(stderr, "bad read %08X\n", a); done = 1; uc_emu_stop(uc); } return v; }
static void wr(uint32_t a, uint32_t v) { if (uc_mem_write(uc, a, &v, 4)) { fprintf(stderr, "bad write %08X\n", a); done = 1; uc_emu_stop(uc); } }
static uint32_t alloc(uint32_t n) { uint32_t a = heap; heap += (n + 15) & ~15u; return a; }
static uint32_t dptr(uint32_t d, uint32_t *len) {      /* 描述元：型別在高 4 位元 / descriptor, type in the top 4 bits */
    uint32_t w = rd(d); *len = w & 0x0FFFFFFF;
    switch (w >> 28) { case 0: return d + 4; case 1: return rd(d + 4); case 2: return rd(d + 8); case 3: return d + 8; case 4: return rd(d + 8) + 4; }
    fprintf(stderr, "bad descriptor %08X at %08X\n", w, d); exit(1);
}
static char *dstr(uint32_t d) { static char b[4][400]; static int k; uint32_t n, p = dptr(d, &n); k = (k + 1) & 3; if (n > 399) n = 399; uc_mem_read(uc, p, b[k], n); b[k][n] = 0; return b[k]; }
static uint32_t vtab(int cls) { uint32_t t = 0x7800000 + cls * 0x1000, i; for (i = 0; i < 256; i++) wr(t + i * 4, VT + cls * 0x1000 + i * 4); return t; }
enum { DEV = 1, GC };

/* 事件腳本：到了虛擬時間就送 / scripted events delivered at virtual times */
static struct { double t; int type, a, b, c; } ev[4000]; static int nev, at; static double ms; static uint32_t req, timer_us;
/* 腳本指令 / script commands: run MS | tap X Y | line X1 Y1 X2 Y2 K | key SCANCODE | ctrl LETTER | focus | blur
 * 座標都是主機螢幕；K 的 bit0 落筆、bit1 提筆。最後要用 key 4（Esc）離開，否則 EXE 不會結束
 * Coordinates are on the host screen; in K bit 0 puts the pen down and bit 1 lifts it. End with key 4 (Esc),
 * or the EXE never leaves. */
static void load(const char *f) {
    FILE *i = fopen(f, "r"); char l[256], c[16]; int x, y, x2, y2, k; double t = 0;
#define EV(T, A, B, C) (ev[nev].t = t, ev[nev].type = T, ev[nev].a = A, ev[nev].b = B, ev[nev].c = C, nev++)
    while (fgets(l, sizeof l, i)) {
        if (sscanf(l, "%15s", c) != 1) continue;
        if (!strcmp(c, "run")) { sscanf(l, "%*s %d", &x); t += x; }
        else if (!strcmp(c, "tap")) { sscanf(l, "%*s %d %d", &x, &y); EV(5, 0, x, y); t += 100; EV(5, 1, x, y); t += 400; }
        else if (!strcmp(c, "line")) { sscanf(l, "%*s %d %d %d %d %d", &x, &y, &x2, &y2, &k);     /* k: 1 落筆 down, 2 提筆 up */
            if (k & 1) EV(5, 0, x, y);
            { int j; for (j = 1; j <= 8; j++) { t += 15; EV(5, 6, x + (x2 - x) * j / 8, y + (y2 - y) * j / 8); } }
            if (k & 2) { t += 15; EV(5, 1, x2, y2); t += 400; } }
        else if (!strcmp(c, "key")) { sscanf(l, "%*s %d", &x); EV(3, x, 0, 0); t += 100; EV(2, x, 0, 0); t += 400; }
        else if (!strcmp(c, "ctrl")) { char k; sscanf(l, "%*s %c", &k); EV(3, k, 0x80, 0); t += 100; EV(2, k, 0x80, 0); t += 400; }
        else if (!strcmp(c, "focus")) { EV(8, 0, 0, 0); t += 100; }
        else if (!strcmp(c, "blur")) { EV(9, 0, 0, 0); t += 100; }
    }
    fclose(i);
}
static void complete(void) {                          /* 讓等待中的事件要求完成 / complete the pending event request */
    if (req && at < nev && ev[at].t <= ms) { wr(req, 0); req = 0; }
}
/* 依 ER5 的 TWsEvent 配置填入 / filled in the layout of TWsEvent in ER5 */
static void get_event(uint32_t p) {
    uint32_t e[10] = {0}; static const int types[] = { 0, 0 };
    (void)types;
    e[0] = ev[at].type == 5 ? 5 : ev[at].type == 3 ? 3 : ev[at].type == 2 ? 2 : ev[at].type == 8 ? 11 : 10;     /* TEventCode */
    e[2] = (uint32_t)(ev[at].t * 1000);
    if (ev[at].type == 5) { e[4] = ev[at].a; e[6] = ev[at].b; e[7] = ev[at].c; }
    else { e[5] = ev[at].a; e[6] = ev[at].b; }
    uc_mem_write(uc, p, e, 32); at++;
}
/* EPOC 的 RFile 物件對應到主機檔案；第 15 格借給 TParse / maps RFile objects to host files; slot 15 serves TParse */
static struct { uint32_t obj; FILE *f; } files[16];
static FILE **file(uint32_t o) { int i; for (i = 0; i < 16; i++) if (files[i].obj == o) return &files[i].f; for (i = 0; i < 16; i++) if (!files[i].obj) { files[i].obj = o; return &files[i].f; } exit(1); }
static const char *host(uint32_t d) {                 /* D:\Palm\X\Y -> DIR/X/Y */
    static char b[2][900]; static int k; const char *n = dstr(d); char *q; k ^= 1;
    if (!strncasecmp(n, "D:\\Palm\\", 8)) n += 8;
    snprintf(b[k], sizeof b[k], "%s/%s", dir, n); for (q = b[k]; *q; q++) if (*q == '\\') *q = '/'; return b[k];
}
static void vcall(int cls, int slot) {
    if (cls == DEV && slot == 6) { uint32_t g = alloc(64); wr(g, vtab(GC)); wr(R(1), g); W(0, 0); }
    else if (cls == DEV && slot == 4) { wr(R(0), 640); wr(R(0) + 4, 240); }
    else if (cls == GC && slot == 47) {               /* BitBlt(pos, bitmap, rect) */
        int x, y, px = rd(R(1)), py = rd(R(1) + 4), x0 = rd(R(3)), y0 = rd(R(3) + 4), x1 = rd(R(3) + 8), y1 = rd(R(3) + 12);
        for (y = y0; y < y1; y++) for (x = x0; x < x1; x++) { uint8_t b; uc_mem_read(uc, bdata + y * (bw / 2) + x / 2, &b, 1); if (px + x - x0 < 640 && py + y - y0 < 240) scr[py + y - y0][px + x - x0] = (x & 1) ? b >> 4 : b & 15; }
    }
}
/* 已配置的記憶體塊與總量，INSTALL 目錄的項目 / chunks in use and their total; entries of the INSTALL directory */
static uint32_t csize[8], cused; static uint32_t dirent_at[300]; static int ndir;
#define IS(s) !strncmp(f, s, strlen(s))
static void icall(const char *f) {
    uint32_t n, p; int i;
    if (IS("TickCount")) { ms += 5; W(0, (uint32_t)(ms * 64 / 1000)); }
    else if (IS("__udivsi3")) W(0, R(0) / R(1)); else if (IS("__umodsi3")) W(0, R(0) % R(1));
    else if (IS("__divsi3")) W(0, (int)R(0) / (int)R(1)); else if (IS("__modsi3")) W(0, (int)R(0) % (int)R(1));
    else if (IS("FillZ")) { char *z = calloc(1, R(1)); uc_mem_write(uc, R(0), z, R(1)); free(z); }
    else if (IS("__nw__5CBase")) { n = R(0); p = alloc(n); { char *z = calloc(1, n); uc_mem_write(uc, p, z, n); free(z); } W(0, p); }
    else if (IS("New__12CTrapCleanup")) { uint32_t g = alloc(64); wr(g, vtab(3)); wr(g + 4, vtab(3)); W(0, g); }
    else if (IS("Trap__")) { wr(R(1), 0); W(0, 0); }
    else if (IS("__6TPtrC8PCUci")) { wr(R(0), R(2) | 1u << 28); wr(R(0) + 4, R(1)); }
    else if (IS("__6TPtrC8PCUc")) { char c = 1; for (n = 0; c; n++) uc_mem_read(uc, R(1) + n, &c, 1); wr(R(0), (n - 1) | 1u << 28); wr(R(0) + 4, R(1)); }
    else if (IS("__5TPtr8PUcii")) { wr(R(0), R(2) | 2u << 28); wr(R(0) + 4, R(3)); wr(R(0) + 8, R(1)); }
    else if (IS("__6TDesC8ii")) { wr(R(0), R(1) | 3u << 28); wr(R(0) + 4, R(2)); }
    else if (IS("Copy__5TDes8")) { uint32_t t = R(0), w = rd(t), d; char *b; p = dptr(R(1), &n); d = (w >> 28) == 3 ? t + 8 : rd(t + 8); b = malloc(n + 1); uc_mem_read(uc, p, b, n); uc_mem_write(uc, d, b, n); free(b); wr(t, (w & 0xF0000000) | n); }
    else if (IS("FileName__C8RProcess")) { static const char e[] = "D:\\Palm\\EPOSEC.EXE"; wr(R(0), (sizeof e - 1) | 3u << 28); wr(R(0) + 4, 256); uc_mem_write(uc, R(0) + 8, e, sizeof e - 1); }
    else if (IS("Set__6TParse")) { static uint32_t a; char full[300]; if (!a) a = alloc(8 + 300); snprintf(full, sizeof full, "D:\\Palm\\%s", dstr(R(1))); wr(a, strlen(full)); uc_mem_write(uc, a + 4, full, strlen(full)); heap = heap; W(0, 0); files[15].obj = a; }
    else if (IS("FullName")) W(0, files[15].obj);
    else if (IS("Open__5RFile")) { FILE **h = file(R(0)); *h = fopen(host(R(2)), "rb"); W(0, *h ? 0 : (uint32_t)-1); }
    else if (IS("Replace__5RFile")) { FILE **h = file(R(0)); *h = fopen(host(R(2)), "wb"); W(0, *h ? 0 : (uint32_t)-2); printf("[create %s]\n", host(R(2))); }
    else if (IS("Size__C5RFile")) { FILE *h = *file(R(0)); long o = ftell(h); fseek(h, 0, 2); wr(R(1), ftell(h)); fseek(h, o, 0); W(0, 0); }
    else if (IS("Read__C5RFile")) { uint32_t t = R(1), mx = rd(t + 4); static uint8_t b[65536]; FILE *h = *file(R(0)); n = fread(b, 1, mx < sizeof b ? mx : sizeof b, h); uc_mem_write(uc, rd(t + 8), b, n); wr(t, (rd(t) & 0xF0000000) | n); W(0, 0); }
    else if (IS("Write__5RFile")) { static uint8_t b[65536]; FILE *h = *file(R(0)); p = dptr(R(1), &n); uc_mem_read(uc, p, b, n); if (getenv("DISKFULL") && ftell(h) > atol(getenv("DISKFULL"))) { W(0, (uint32_t)-26); return; } W(0, fwrite(b, 1, n, h) == n ? 0 : (uint32_t)-1); }
    else if (IS("Flush__5RFile")) W(0, 0);
    else if (IS("Close__7RFsBase")) { int k; for (k = 0; k < 16; k++) if (files[k].obj == R(0) && files[k].f && k < 15) { fclose(files[k].f); files[k].f = 0; } W(0, 0); }
    else if (IS("Close__11RHandleBase")) { p = rd(R(0)); if (p >= 0x10000000 && p < 0x18000000) { int k = (p >> 24) & 7; cused -= csize[k]; csize[k] = 0; } wr(R(0), 0); }
    else if (IS("Seek__C5RFile")) { FILE *h = *file(R(0)); fseek(h, rd(R(2)), R(1) == 2 ? 1 : R(1) == 3 ? 2 : 0); wr(R(2), ftell(h)); W(0, 0); }
    else if (IS("AppendNum__5TDes8i")) { char b[16]; uint32_t t = R(0), w = rd(t), l = w & 0x0FFFFFFF; n = sprintf(b, "%d", (int)R(1)); uc_mem_write(uc, ((w >> 28) == 3 ? t + 8 : rd(t + 8)) + l, b, n); wr(t, (w & 0xF0000000) | (l + n)); }
    else if (IS("Copy__3Mem") || !strcmp(f, "memcpy")) { char *b = malloc(R(2) + 1); uc_mem_read(uc, R(1), b, R(2)); uc_mem_write(uc, R(0), b, R(2)); if (f[0] == 'C') W(0, R(0) + R(2)); free(b); }
    else if (IS("MemoryInfo__7UserHal")) { wr(R(0) + 8 + 12, ((getenv("EPOCMB") ? atoi(getenv("EPOCMB")) : 14) << 20) - cused); W(0, 0); }
    else if (IS("__15RSubSessionBase")) { }
    else if (IS("Replace__3RFs")) { W(0, rename(host(R(1)), host(R(2))) ? (uint32_t)-1 : 0); printf("[rename]\n"); }
    else if (IS("Delete__3RFs")) { remove(host(R(1))); W(0, 0); }
    else if (IS("CreateLocal__6RChunk")) {              /* 每個 chunk 16 MB 位址，總量受 EPOCMB 限制 / limited by EPOCMB */
        static uint8_t a5[0x10000]; int k; uint32_t lim = (getenv("EPOCMB") ? atoi(getenv("EPOCMB")) : 14) << 20;
        for (k = 0; k < 8 && csize[k]; k++) ;
        if (k == 8 || R(1) > 0x1000000 || cused + R(1) > lim) { printf("[chunk of %u KB refused]\n", R(1) >> 10); W(0, (uint32_t)-4); return; }
        csize[k] = R(1); cused += R(1); p = 0x10000000 + k * 0x1000000; wr(R(0), p); memset(a5, 0xA5, sizeof a5);
        for (n = 0; n < R(1); n += sizeof a5) uc_mem_write(uc, p + n, a5, sizeof a5); W(0, 0); }
    else if (IS("Base__C6RChunk")) W(0, rd(R(0)));
    else if (IS("LocateReverse")) { char *t = dstr(R(0)), *q = strrchr(t, R(1)); W(0, q ? q - t : (uint32_t)-1); }
    else if (IS("Left__") || IS("Right__")) { uint32_t k = R(2), r = R(0); p = dptr(R(1), &n); if (k > n) k = n; wr(r, k | 1u << 28); wr(r + 4, f[0] == 'L' ? p : p + n - k); }
    else if (IS("CompareF__")) { char *a = dstr(R(0)), *b = dstr(R(1)); W(0, strcasecmp(a, b)); }
    else if (IS("SetLength__")) { uint32_t w = rd(R(0)); if (R(1) > rd(R(0) + 4)) { fprintf(stderr, "PANIC SetLength\n"); exit(1); } wr(R(0), (w & 0xF0000000) | R(1)); }
    else if (IS("Append__5TDes8RC6TDesC8")) { uint32_t t = R(0), w = rd(t), d, l = w & 0x0FFFFFFF; char b[600]; p = dptr(R(1), &n); d = (w >> 28) == 3 ? t + 8 : rd(t + 8); if (l + n > rd(t + 4)) { fprintf(stderr, "PANIC append overflow\n"); exit(1); } uc_mem_read(uc, p, b, n); uc_mem_write(uc, d + l, b, n); wr(t, (w & 0xF0000000) | (l + n)); }
    else if (IS("GetDir__")) {                          /* CDir 只有替身：項目陣列另存 / a stand-in CDir */
        const char *w = dstr(R(1)); char path[600]; struct dirent **e; int k, m; uint32_t o = rd(R(13));
        snprintf(path, sizeof path, "%s/%s", dir, "INSTALL"); (void)w; ndir = 0; m = scandir(path, &e, 0, alphasort);
        if (m < 0) { W(0, (uint32_t)-12); return; }
        for (k = 0; k < m; k++) { struct stat st; char q[900]; snprintf(q, sizeof q, "%s/%s", path, e[k]->d_name); if (stat(q, &st) || !S_ISREG(st.st_mode)) continue;
            p = dirent_at[ndir++] = alloc(320); wr(p, 0); wr(p + 4, st.st_size); wr(p + 28, strlen(e[k]->d_name)); uc_mem_write(uc, p + 32, e[k]->d_name, strlen(e[k]->d_name)); }
        p = alloc(16); wr(p, vtab(3)); wr(o, p); W(0, 0);
    }
    else if (IS("Count__C4CDir")) W(0, ndir);
    else if (IS("__vc__C4CDir")) W(0, dirent_at[R(1)]);
    else if (IS("MkDirAll")) { mkdir(host(R(1)), 0755); W(0, 0); }
    else if (IS("HomeTime")) { wr(R(0), 0); wr(R(0) + 4, 0); }
    else if (IS("DaysFrom")) wr(R(0), 10000);
    else if (IS("DateTime__C5TTime")) { uint32_t d[7] = { 2026, 11, 24, 6, 30, 0, 0 }; uc_mem_write(uc, R(0), d, 28); }
    else if (IS("__5TTimeRC9TDateTime") || IS("__9TDateTime")) { }
    else if (IS("EventReady")) { req = R(1); wr(req, 0x80000001); }
    else if (IS("GetFocusWindowGroup")) { complete(); W(0, 0); if (at >= nev && ms > ev[nev - 1].t + 8000) { printf("[script ended without leaving]\n"); done = 1; uc_emu_stop(uc); } }
    else if (IS("GetEvent")) get_event(R(1));
    else if (IS("WaitForRequest__4UserR14TRequestStatusT1")) {
        uint32_t t = R(1);
        if (req && at < nev && ev[at].t <= ms + timer_us / 1000.0) { if (ev[at].t > ms) ms = ev[at].t; complete(); }
        else if (req) { ms += timer_us / 1000.0; wr(t, 0); }
    }
    else if (IS("WaitForRequest__4UserR14TRequestStatus")) { if (rd(R(0)) == 0x80000001) wr(R(0), 0); }
    else if (IS("After__6RTimer")) { wr(R(1), 0x80000001); timer_us = R(2) > 100000000 ? rd(R(2)) : R(2); }
    else if (IS("Cancel__6RTimer")) { }
    else if (IS("After__4User")) ms += 1;
    else if (IS("InfoPrint")) { printf("[%.1f s] %s\n", ms / 1000, dstr(R(0))); W(0, 0); }
    else if (IS("__5TRect")) { uint32_t r = R(0), s4 = rd(R(13)); wr(r, R(1)); wr(r + 4, R(2)); wr(r + 8, R(3)); wr(r + 12, s4); }
    else if (IS("Create__10CFbsBitmap")) { bw = rd(R(1)); bdata = alloc(bw * rd(R(1) + 4) / 2); W(0, 0); }
    else if (IS("DataAddress")) W(0, bdata);
    else if (IS("ScanLineLength")) W(0, ((R(0) * 4 + 31) / 32) * 4);
    else if (IS("__15CWsScreenDevice")) wr(R(0), vtab(DEV));
    else if (IS("LeaveIfError")) { if ((int)R(0) < 0) { fprintf(stderr, "LEAVE %d\n", (int)R(0)); exit(1); } }
    else if (IS("_._") || IS("__") || IS("Close") || IS("Push") || IS("Pop") || IS("UnTrap") || IS("Flush") || IS("Connect") || IS("Construct") || IS("Set") || IS("Activate") || IS("PointerFilter") || IS("CreateLocal__6RTimer") || IS("Begin__") || IS("End__") || IS("NameBuf")) { if (f[0] != '_') W(0, 0); }
    else fprintf(stderr, "unhandled import %s\n", f);
}
static void on_sys(uc_engine *u, uint64_t a, uint32_t sz, void *x) { if (getenv("TRACE")) { uint32_t lr; uc_reg_read(u, UC_ARM_REG_LR, &lr); if (a >= VT) fprintf(stderr, "v %d/%d lr=%08X\n", (int)((a - VT) >> 12), (int)((a & 0xFFF) >> 2), lr); else fprintf(stderr, "%s lr=%08X\n", name[(a - IMP) / 4], lr); } if (a >= VT) vcall((a - VT) >> 12, (a & 0xFFF) >> 2); else icall(name[(a - IMP) / 4]); }
static uint32_t lowsp = 0x1FF000; static u64 unal;
static void on_mem(uc_engine *u, uc_mem_type t, uint64_t a, int sz, int64_t v, void *x) {
    if (a >= 0x1F0000 && a < 0x1FF000 && a < lowsp) lowsp = (uint32_t)a;
    if (a & (sz - 1)) unal++;
}
int main(int c, char **v) {
    static uint8_t img[1 << 20], stub[0x8000]; uint32_t *h = (uint32_t *)img, i, k, code, *q; FILE *f = fopen(v[1], "rb"); char line[200]; uc_hook h2, h3; uc_err e;
    struct { char l[20]; int o; char s[100]; } im[200]; int n = 0;
    if (!f || !fread(img, 1, sizeof img, f)) return 1;
    f = fopen(v[2], "r"); while (fscanf(f, "%19s %d %99s", im[n].l, &im[n].o, im[n].s) == 3) n++;
    if (c < 6) return 2;
    dir = v[3]; load(v[4]);
    uc_open(UC_ARCH_ARM, UC_MODE_ARM, &uc); uc_mem_map(uc, 0, 0x4000000, UC_PROT_ALL); uc_mem_map(uc, 0x10000000, 0x8000000, UC_PROT_ALL); uc_mem_map(uc, 0x6000000, 0x2000000, UC_PROT_ALL);
    code = h[0x4C / 4]; uc_mem_write(uc, code, img + h[0x64 / 4], h[0x30 / 4]); uc_mem_write(uc, h[0x50 / 4], img + h[0x68 / 4], h[0x34 / 4]);
    for (i = 0; i < sizeof stub; i += 4) *(uint32_t *)(stub + i) = 0xE12FFF1E;  /* bx lr */
    uc_mem_write(uc, IMP, stub, sizeof stub); uc_mem_write(uc, VT, stub, sizeof stub);
    uint32_t at = code + h[0x60 / 4] - 4;                          /* 匯入位址表緊接在程式碼後 / IAT follows the text */
    q = (uint32_t *)(img + h[0x6C / 4]) + 1;                       /* 匯入區 / import section */
    for (i = 0; i < h[0x54 / 4]; i++) {
        char *dll = (char *)img + h[0x6C / 4] + *q++; uint32_t cnt = *q++;
        for (k = 0; k < cnt; k++) {
            uint32_t ord = *q++; int j; at += 4; if (rd(at) != ord) { fprintf(stderr, "IAT mismatch\n"); return 1; }
            for (j = 0; j < n; j++) if (im[j].o == (int)ord && !strncasecmp(dll, im[j].l, strlen(im[j].l))) break;
            if (j == n) { fprintf(stderr, "no name for %s @%u\n", dll, ord); return 1; }
            name[nimp] = strdup(im[j].s); wr(at, IMP + nimp++ * 4);
        }
    }
    printf("%d imports from %u DLLs\n", nimp, h[0x54 / 4]);
    
    uc_hook_add(uc, &h2, UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, on_mem, 0, 1, 0);
    uc_hook_add(uc, &h3, UC_HOOK_CODE, on_sys, 0, IMP, VT + 0x7FFF);
        { uint32_t sp = 0x1FF000, lr = 0x1FFF00, pc = code + h[0x48 / 4]; uc_reg_write(uc, UC_ARM_REG_SP, &sp); uc_reg_write(uc, UC_ARM_REG_LR, &lr);
      e = uc_emu_start(uc, pc, lr, 0, 0); if (e) { uint32_t p, l; uc_reg_read(uc, UC_ARM_REG_PC, &p); uc_reg_read(uc, UC_ARM_REG_LR, &l); fprintf(stderr, "uc: %s pc=%08X lr=%08X\n", uc_strerror(e), p, l); return 1; } }
    printf("ran %.1f s, stack used %u bytes, unaligned accesses %llu\n", ms / 1000, 0x1FF000 - lowsp, unal);
    { FILE *o = fopen(v[5], "wb"); int x, y; fprintf(o, "P5\n640 240\n15\n"); for (y = 0; y < 240; y++) for (x = 0; x < 640; x++) fputc(scr[y][x], o); fclose(o); }
    return 0;
}
