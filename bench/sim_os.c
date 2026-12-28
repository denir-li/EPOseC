/* SPDX-License-Identifier: GPL-2.0-or-later
 * 在 Unicorn 裡跑 ARM 版核心，用 ARM7TDMI 指令週期表加 8 KB 快取模型估計 ARM710T 的時間。
 * Runs the ARM build in Unicorn and charges ARM7TDMI cycles plus an 8 KB cache model.
 * 用法 / usage: sim_os ELF ROM SCRIPT miss_penalty
 * 腳本 / script: run MS | tap X Y | hard1 | mark 名稱 name ... 直到下一個 / until the next mark | stop */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <elf.h>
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
static void on_mem(uc_engine *uc, uc_mem_type t, uint64_t a, int sz, int64_t v, void *u) {
    if (!on) return;
    last_mem = 1; acc_d++;
    if (t == UC_MEM_READ && touch((uint32_t)a)) { miss_d++; cyc += pen; }   /* 寫入不配置 / no write-allocate */
}
static uint32_t sym(char *f, const char *n) {
    Elf32_Ehdr *e = (void *)f; Elf32_Shdr *s = (void *)(f + e->e_shoff); int i; unsigned j;
    for (i = 0; i < e->e_shnum; i++) if (s[i].sh_type == SHT_SYMTAB) {
        Elf32_Sym *y = (void *)(f + s[i].sh_offset); char *st = f + s[s[i].sh_link].sh_offset;
        for (j = 0; j < s[i].sh_size / sizeof *y; j++) if (!strcmp(st + y[j].st_name, n)) return y[j].st_value; }
    fprintf(stderr, "no symbol %s\n", n); exit(1);
}
static uint32_t call(uc_engine *uc, uint32_t f, uint32_t r0) {
    uint32_t sp = 0x7FF000, lr = 0x7FFF00; uc_err e;
    uc_reg_write(uc, UC_ARM_REG_SP, &sp); uc_reg_write(uc, UC_ARM_REG_LR, &lr); uc_reg_write(uc, UC_ARM_REG_R0, &r0);
    if ((e = uc_emu_start(uc, f, lr, 0, 0))) { uint32_t pc; uc_reg_read(uc, UC_ARM_REG_PC, &pc); fprintf(stderr, "uc: %s at %08X\n", uc_strerror(e), pc); exit(1); }
    uc_reg_read(uc, UC_ARM_REG_R0, &r0); return r0;
}
static char b[8 << 20], rom[8 << 20];
static u64 lcdc, lcdl, frames;
int main(int c, char **v) {
    uc_engine *uc; uc_hook h1, h2; int i, n; char line[200], cmd[32], arg[150], name[150] = ""; uint32_t b0 = 0, t0 = 0;
    uint32_t fr, fb, ft, fl, fp, fk; FILE *f = fopen(v[1], "rb"); if (!f || !fread(b, 1, sizeof b, f)) return 1;
    f = fopen(v[2], "rb"); n = fread(rom, 1, sizeof rom, f); pen = atoi(v[4]); f = fopen(v[3], "r");
    uc_open(UC_ARCH_ARM, UC_MODE_ARM, &uc); uc_mem_map(uc, 0, 0x2000000, UC_PROT_ALL);
    { Elf32_Ehdr *e = (void *)b; Elf32_Phdr *p = (void *)(b + e->e_phoff); for (i = 0; i < e->e_phnum; i++) if (p[i].p_type == PT_LOAD) uc_mem_write(uc, p[i].p_vaddr, b + p[i].p_offset, p[i].p_filesz); }
    uc_mem_write(uc, 0x1000000, rom, n);
    uc_hook_add(uc, &h1, UC_HOOK_CODE, on_code, 0, 1, 0); uc_hook_add(uc, &h2, UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, on_mem, 0, 1, 0);
    fr = sym(b, "os_run_ms"); fb = sym(b, "os_busy"); ft = sym(b, "os_total"); fl = sym(b, "os_lcd"); fp = sym(b, "os_pen"); fk = sym(b, "os_keys");
    if (call(uc, sym(b, "os_init"), n)) return 1;
/* 每 40 ms 更新一次 LCD，它的時間另外算，不計入該項 / LCD refresh every 40 ms, timed apart from the item itself */
#define RUN(ms) do { int m = ms; while (m > 0) { int q = m < 40 ? m : 40; u64 k; call(uc, fr, q); m -= q; k = cyc; last_pc = 0; lcdl += call(uc, fl, 0); if (on) frames++; lcdc += cyc - k; cyc = k; } } while (0)
    printf("動作 action | Palm 忙碌 busy ms | 5mx ms | 速度 vs 16.58MHz | 取指失誤 I-miss%% | 讀寫失誤 D-miss%% | LCD ms (lines)\n");
    while (fgets(line, sizeof line, f)) {
        int x, y; arg[0] = 0; if (sscanf(line, "%31s %149[^\n]", cmd, arg) < 1) continue;
        if (!strcmp(cmd, "run")) RUN(atoi(arg));
        else if (!strcmp(cmd, "tap")) { sscanf(arg, "%d %d", &x, &y); call(uc, fp, 0x80000000u | x << 8 | y); RUN(150); call(uc, fp, 0); RUN(350); }
        else if (!strcmp(cmd, "hard1")) { call(uc, fk, 1); RUN(150); call(uc, fk, 0); }
        else if (!strcmp(cmd, "mark") || !strcmp(cmd, "stop")) {
            int was = on; on = 0;
            if (was) { double k = call(uc, fb, 0) - b0; printf("%s | %.0f | %.0f | %.0f%% | %.1f | %.1f | %.0f (%llu)\n", name, k / 16580, cyc / 36864., 100 * k / 16.58e6 / (cyc / 36.864e6), 100. * miss_i / insns, 100. * miss_d / acc_d, lcdc / 36864., lcdl); }
            if (!strcmp(cmd, "stop")) break;
            strcpy(name, arg); b0 = call(uc, fb, 0); (void)t0; (void)ft; cyc = insns = miss_i = miss_d = acc_d = lcdc = lcdl = frames = 0; last_pc = 0; on = 1;
        }
    }
    return 0;
}
