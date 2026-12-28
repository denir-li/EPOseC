/* SPDX-License-Identifier: GPL-2.0-or-later
 * 載入真正的 EPOC .EXE（PALMSPD），模擬它用到的系統函式，用 ARM7TDMI 指令週期表加 8 KB 快取模型估計 ARM710T 的時間。
 * Loads the real EPOC .EXE, stubs the system calls it makes, and charges ARM7TDMI cycles plus an 8 KB cache model.
 * 用法 / usage: sim_e32 PALMSPD.EXE imports.txt miss_penalty [PALM.ROM] [screen.pgm] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unicorn/unicorn.h>
typedef unsigned long long u64;
/* 快取與週期模型與 sim.c 相同，說明見該檔 / the same cache and cycle model as sim.c, explained there */
static u64 cyc, insns, miss_i, miss_d, acc_d; static int on, pen;
static uint32_t tag[128][4]; static unsigned lfsr = 0xACE1; static uint32_t last_op, last_pc; static int last_mem;
static int touch(uint32_t a) {                       /* 8 KB，4 路，每行 16 bytes / 4-way, 16-byte lines */
    uint32_t l = a >> 4, s = l & 127; int i;
    for (i = 0; i < 4; i++) if (tag[s][i] == l) return 0;
    lfsr = (lfsr >> 1) ^ (-(lfsr & 1u) & 0xB400u); tag[s][lfsr & 3] = l; return 1;
}
static int pop(unsigned v) { return __builtin_popcount(v); }
static void charge(int branched) {                   /* 前一道指令的成本 / cost of the previous insn */
    uint32_t o = last_op; int c = 1, load = 0;
    if ((o & 0x0E000000) == 0x0A000000) { cyc += branched ? 3 : 1; return; }
    if ((o & 0x0C000000) == 0x04000000 || ((o & 0x0E000090) == 0x00000090 && (o & 0x60))) {
        if (last_mem) { load = (o >> 20) & 1; c = load ? 3 : 2; }
    } else if ((o & 0x0E000000) == 0x08000000) { if (last_mem) { load = (o >> 20) & 1; c = pop(o & 0xFFFF) + (load ? 2 : 1); } }
    else if ((o & 0x0FC000F0) == 0x00000090) c = (o & 0x200000) ? 4 : 3;
    else if ((o & 0x0F8000F0) == 0x00800090) c = 5;
    else if ((o & 0x0C000000) == 0) { if (!(o & 0x02000000) && (o & 0x10)) c = 2; }
    cyc += c + (branched ? 2 : 0);
}
static void on_code(uc_engine *uc, uint64_t a, uint32_t sz, void *u) {
    if (!on) return;
    if (last_pc) charge(a != last_pc + 4);
    uc_mem_read(uc, a, &last_op, 4); last_pc = (uint32_t)a; last_mem = 0; insns++;
    if (touch((uint32_t)a)) { miss_i++; cyc += pen; }
}
static uint32_t lowsp = 0x1FF000; static u64 unal;
static void on_mem(uc_engine *uc, uc_mem_type t, uint64_t a, int sz, int64_t v, void *u) {
    if (!on) return;
    last_mem = 1; acc_d++;
    if (a >= 0x1F0000 && a < 0x1FF000 && a < lowsp) lowsp = (uint32_t)a;            /* 堆疊用量 / stack use */
    if (a & (sz - 1)) unal++;                                                     /* 未對齊 / unaligned */
    if (t == UC_MEM_READ && touch((uint32_t)a)) { miss_d++; cyc += pen; }   /* 寫入不配置 / no write-allocate */
}

#define VT 0x7000000u                                  /* 假的虛擬函式表 / fake vtables */
#define IMP 0x6000000u                                 /* 匯入函式的入口 / import entry points */
#define HEAP 0x2000000u
static uc_engine *uc; static char *name[1000]; static int nimp, done; static uint32_t heap = HEAP;
static FILE *fin; static char full[300]; static uint8_t *rom; static const char *shotf;
static uint8_t scr[240][640]; static uint32_t bmp, bw, bh, bdata, winw = 640, winh = 240; static int color = 0, brush = 1, vis;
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
/* 替身物件的虛擬函式全部指向 VT 區，由位址看得出是哪個類別的第幾個
 * Every virtual function of a stand-in object points into the VT area, where the address tells class and slot. */
static uint32_t vtab(int cls) { uint32_t t = 0x7800000 + cls * 0x1000, i; for (i = 0; i < 256; i++) wr(t + i * 4, VT + cls * 0x1000 + i * 4); return t; }
static void plot(int x, int y, int v) { if (x >= 0 && y >= 0 && x < (int)winw && y < (int)winh) scr[y][x] = v; }
#include "../rom/font.h"
static void text(int x, int y, const char *t) { int i, j; for (; *t; t++, x += 6) for (j = 0; j < 7; j++) for (i = 0; i < 5; i++) { int ch = *t >= 'a' ? *t - 32 : *t; if (ch < 96 && ch >= 32 && (font[ch - 32][j] & (0x80 >> i))) plot(x + i, y - 7 + j, 0); } }
/* 虛擬函式：依類別與呼叫順序辨認，見 vcall 裡的名稱 / virtual calls, identified by class and slot */
enum { DEV = 1, GC, FONT, OTHER };
static int slot_seen[8][256];
#include "slots.h"
static void vcall(int cls, int slot) {
    uint32_t n;
    if (cls == DEV && slot == S_CreateContext) { uint32_t g = alloc(64); wr(g, vtab(GC)); wr(R(1), g); W(0, 0); }
    else if (cls == DEV && slot == S_SizeInPixels) { wr(R(0), winw); wr(R(0) + 4, winh); }
    else if (cls == DEV && slot == S_GetNearestFont) { uint32_t g = alloc(64); wr(g, vtab(FONT)); wr(R(1), g); W(0, 0); }
    else if (cls == FONT && slot == S_HeightInPixels) W(0, 8);
    else if (cls == GC && slot == S_Clear) memset(scr, 15, sizeof scr);
    else if (cls == GC && slot == S_DrawText) { char *t = dstr(R(1)); text(rd(R(2)), rd(R(2) + 4), t); vis++; }
    else if (cls == GC && slot == S_BitBlt) {
        uint32_t x, y, px = rd(R(1)), py = rd(R(1) + 4), pitch = bw / 2;
        for (y = 0; y < bh; y++) for (x = 0; x < bw; x++) { uint8_t b; uc_mem_read(uc, bdata + y * pitch + x / 2, &b, 1); plot(px + x, py + y, (x & 1) ? b >> 4 : b & 15); }
    }
    else if (!slot_seen[cls][slot]++) fprintf(stderr, "  virtual class %d slot %d r0=%08X r1=%08X r2=%08X lr-call\n", cls, slot, R(0), R(1), R(2));
}
#define IS(s) !strncmp(f, s, strlen(s))
/* 依名稱（GCC 3.0 的改編名）模擬 EPOC 函式。前四個參數在 R0 到 R3；傳回結構時 R0 是存放位址
 * Emulates EPOC functions by their GCC 3.0 mangled names. The first four arguments are in R0-R3; for a
 * returned structure R0 is where to store it. */
static void icall(const char *f) {
    uint32_t n, p; int i; uint32_t sp = R(13);
    if (IS("TickCount")) W(0, (uint32_t)(cyc / 576000.));       /* 36.864 MHz / 64 */
    else if (IS("__udivsi3")) W(0, R(0) / R(1)); else if (IS("__umodsi3")) W(0, R(0) % R(1));
    else if (IS("__divsi3")) W(0, (int)R(0) / (int)R(1)); else if (IS("__modsi3")) W(0, (int)R(0) % (int)R(1));
    else if (IS("FillZ")) { char *z = calloc(1, R(1)); uc_mem_write(uc, R(0), z, R(1)); free(z); }
    else if (IS("__nw__5CBase")) W(0, alloc(R(0)));
    else if (IS("__5CBase") || IS("__pure") || IS("New__12CTrapCleanup")) { if (f[2] == 'w') W(0, alloc(64)); }
    else if (IS("LeaveIfError")) { if ((int)R(0) < 0) { fprintf(stderr, "LEAVE %d\n", (int)R(0)); exit(1); } }
    else if (IS("Trap__")) { wr(R(1), 0); W(0, 0); }
    else if (IS("__6TPtrC8PCUc")) { char c = 1; for (n = 0; c; n++) uc_mem_read(uc, R(1) + n, &c, 1); wr(R(0), (n - 1) | 1u << 28); wr(R(0) + 4, R(1)); }
    else if (IS("__5TPtr8PUcii")) { wr(R(0), R(2) | 2u << 28); wr(R(0) + 4, R(3)); wr(R(0) + 8, R(1)); }
    else if (IS("__6TDesC8ii")) { wr(R(0), R(1) | 3u << 28); wr(R(0) + 4, R(2)); }   /* TBuf：長度、上限 */
    else if (IS("Left__")) { uint32_t r = R(0); p = dptr(R(1), &n); wr(r, R(2) | 1u << 28); wr(r + 4, p); }
    else if (IS("Copy__5TDes8")) {
        uint32_t t = R(0), w = rd(t), d; char *b; p = dptr(R(1), &n); d = (w >> 28) == 3 ? t + 8 : rd(t + 8);
        if (n > rd(t + 4)) { fprintf(stderr, "PANIC descriptor overflow %u > %u\n", n, rd(t + 4)); exit(1); }
        b = malloc(n + 1); uc_mem_read(uc, p, b, n); uc_mem_write(uc, d, b, n); free(b); wr(t, (w & 0xF0000000) | n);
    }
    else if (IS("FileName__C8RProcess")) { static const char e[] = "D:\\Palm\\PALMSPD.EXE"; wr(R(0), (sizeof e - 1) | 3u << 28); wr(R(0) + 4, 256); uc_mem_write(uc, R(0) + 8, e, sizeof e - 1); }
    else if (IS("Set__6TParse")) { snprintf(full, sizeof full, "%s", dstr(R(1))); W(0, 0); }
    else if (IS("FullName")) { static uint32_t a; if (!a) a = alloc(8 + 300); wr(a, strlen(full)); uc_mem_write(uc, a + 4, full, strlen(full)); W(0, a); }
    else if (IS("Replace__5RFile")) { printf("[file] %s\n", dstr(R(2))); W(0, 0); }
    else if (IS("Write__5RFile")) { printf("%s", dstr(R(1))); W(0, 0); }
    else if (IS("Open__5RFile")) { if (strstr(dstr(R(2)), "PALM.ROM") && fin) W(0, 0); else W(0, (uint32_t)-1); }
    else if (IS("Size__C5RFile")) { long at = ftell(fin); fseek(fin, 0, 2); wr(R(1), ftell(fin)); fseek(fin, at, 0); W(0, 0); }
    else if (IS("Read__C5RFile")) { uint32_t t = R(1), mx = rd(t + 4); static uint8_t b[65536]; n = fread(b, 1, mx, fin); uc_mem_write(uc, rd(t + 8), b, n); wr(t, (rd(t) & 0xF0000000) | n); W(0, 0); }
    else if (IS("CreateLocal")) { wr(R(0), 0x3000000); W(0, 0); }
    else if (IS("Base__C6RChunk")) W(0, 0x3000000);
    else if (IS("EventReady")) { wr(R(1), 0x80000001); }
    else if (IS("WaitForRequest")) { printf("[wait for key -> exit]\n"); done = 1; uc_emu_stop(uc); }
    else if (IS("__15CWsScreenDevice")) wr(R(0), vtab(DEV));
    else if (IS("Create__10CFbsBitmap")) { bmp = R(0); bw = rd(R(1)); bh = rd(R(1) + 4); bdata = alloc(bw * bh / 2); W(0, 0); }
    else if (IS("DataAddress")) W(0, bdata);
    else if (IS("ScanLineLength")) W(0, ((R(0) * 4 + 31) / 32) * 4);
    else if (IS("__5TRect")) { for (i = 0; i < 2; i++) { n = rd(R(1) + i * 4); wr(R(0) + i * 4, n); wr(R(0) + 8 + i * 4, n + rd(R(2) + i * 4)); } }
    else if (IS("__mi__C6TPoint")) { uint32_t r = R(0), a = R(1), b = R(2); for (i = 0; i < 2; i++) wr(r + i * 4, rd(a + i * 4) - rd(b + i * 4)); }
    else if (IS("InfoPrint")) { printf("INFOPRINT %s\n", dstr(R(0))); }
    else if (IS("_._") || IS("__") || IS("Close") || IS("Push") || IS("Pop") || IS("UnTrap") || IS("Flush") || IS("Connect") || IS("Construct") || IS("Set") || IS("Activate") || IS("GetEvent")) { if (f[0] != '_') W(0, 0); }
    else fprintf(stderr, "unhandled import %s\n", f);
    (void)sp;
}
static void on_sys(uc_engine *u, uint64_t a, uint32_t sz, void *x) {
    if (a >= VT) vcall((a - VT) >> 12, (a & 0xFFF) >> 2); else icall(name[(a - IMP) / 4]);
}
/* 依 E32 映像標頭載入：0x30 程式大小、0x34 資料大小、0x48 起點、0x4C 程式位址、0x50 資料位址、
 * 0x54 DLL 個數、0x60 匯入位址表的位移、0x64 和 0x68 檔案位置、0x6C 匯入區
 * Loads by the E32 image header: 0x30 code size, 0x34 data size, 0x48 entry point, 0x4C code address,
 * 0x50 data address, 0x54 number of DLLs, 0x60 offset of the import address table, 0x64 and 0x68 file offsets, 0x6C import section. */
int main(int c, char **v) {
    static uint8_t img[1 << 20], stub[0x8000]; uint32_t *h = (uint32_t *)img, i, k, code, *q; FILE *f = fopen(v[1], "rb"); char line[200]; uc_hook h1, h2, h3; uc_err e;
    struct { char l[20]; int o; char s[100]; } im[200]; int n = 0;
    if (!f || !fread(img, 1, sizeof img, f)) return 1;
    f = fopen(v[2], "r"); while (fscanf(f, "%19s %d %99s", im[n].l, &im[n].o, im[n].s) == 3) n++;
    pen = atoi(v[3]); if (c > 4 && strcmp(v[4], "-")) fin = fopen(v[4], "rb"); if (c > 5) shotf = v[5];
    uc_open(UC_ARCH_ARM, UC_MODE_ARM, &uc); uc_mem_map(uc, 0, 0x4000000, UC_PROT_ALL); uc_mem_map(uc, 0x6000000, 0x2000000, UC_PROT_ALL);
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
    uc_hook_add(uc, &h1, UC_HOOK_CODE, on_code, 0, code, code + h[0x30 / 4]);
    uc_hook_add(uc, &h2, UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, on_mem, 0, 1, 0);
    uc_hook_add(uc, &h3, UC_HOOK_CODE, on_sys, 0, IMP, VT + 0x7FFF);
    on = 1;
    { uint32_t sp = 0x1FF000, lr = 0x1FFF00, pc = code + h[0x48 / 4]; uc_reg_write(uc, UC_ARM_REG_SP, &sp); uc_reg_write(uc, UC_ARM_REG_LR, &lr);
      e = uc_emu_start(uc, pc, lr, 0, 0); if (e) { uint32_t p, l; uc_reg_read(uc, UC_ARM_REG_PC, &p); uc_reg_read(uc, UC_ARM_REG_LR, &l); fprintf(stderr, "uc: %s pc=%08X lr=%08X\n", uc_strerror(e), p, l); return 1; } }
    printf("\nmodelled time %.1f s, text lines drawn %d\n", cyc / 36.864e6, vis);
    printf("stack used %u bytes, unaligned accesses %llu\n", 0x1FF000 - lowsp, unal);
    if (shotf) { f = fopen(shotf, "wb"); fprintf(f, "P5\n640 240\n15\n"); fwrite(scr, 1, sizeof scr, f); fclose(f); }
    return 0;
}
