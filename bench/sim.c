/* SPDX-License-Identifier: GPL-2.0-or-later
 * 在 Unicorn 裡跑 ARM 版核心，用 ARM7TDMI 指令週期表加 8 KB 快取模型估計 ARM710T 的時間。
 * Runs the ARM build in Unicorn and charges ARM7TDMI cycles plus an 8 KB cache model.
 * 用法 / usage: sim ELF param warm_cycles meas_cycles miss_penalty insns_68k */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <elf.h>
#include <unicorn/unicorn.h>
typedef unsigned long long u64;
/* cyc 是估計的 ARM 週期。成本採 ARM7TDMI 手冊的 S、N、I 週期合計，每次快取失誤另加 pen
 * cyc is the estimated ARM cycle count: S, N and I cycles from the ARM7TDMI manual plus pen per cache miss. */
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
/* 從 ELF 符號表找函式位址 / looks up a function in the ELF symbol table */
static uint32_t sym(char *f, const char *n) {
    Elf32_Ehdr *e = (void *)f; Elf32_Shdr *s = (void *)(f + e->e_shoff); int i; unsigned j;
    for (i = 0; i < e->e_shnum; i++) if (s[i].sh_type == SHT_SYMTAB) {
        Elf32_Sym *y = (void *)(f + s[i].sh_offset); char *st = f + s[s[i].sh_link].sh_offset;
        for (j = 0; j < s[i].sh_size / sizeof *y; j++) if (!strcmp(st + y[j].st_name, n)) return y[j].st_value; }
    fprintf(stderr, "no symbol %s\n", n); exit(1);
}
/* 呼叫映像裡的函式：LR 設成停止位址，回來就停 / calls into the image; LR holds the address at which to stop */
static uint32_t call(uc_engine *uc, uint32_t f, uint32_t r0) {
    uint32_t sp = 0x7FF000, lr = 0x7FFF00; uc_err e;
    uc_reg_write(uc, UC_ARM_REG_SP, &sp); uc_reg_write(uc, UC_ARM_REG_LR, &lr); uc_reg_write(uc, UC_ARM_REG_R0, &r0);
    if ((e = uc_emu_start(uc, f, lr, 0, 0))) { uint32_t pc; uc_reg_read(uc, UC_ARM_REG_PC, &pc); fprintf(stderr, "uc: %s at %08X\n", uc_strerror(e), pc); exit(1); }
    uc_reg_read(uc, UC_ARM_REG_R0, &r0); return r0;
}
int main(int c, char **v) {
    FILE *f = fopen(v[1], "rb"); static char b[8 << 20]; uc_engine *uc; uc_hook h1, h2; int i; uint32_t a0, a1; double k;
    int warm = atoi(v[3]), meas = atoi(v[4]); double n68 = atof(v[6]);
    if (!f || !fread(b, 1, sizeof b, f)) return 1;
    pen = atoi(v[5]);
    uc_open(UC_ARCH_ARM, UC_MODE_ARM, &uc); uc_mem_map(uc, 0, 0x800000, UC_PROT_ALL);
    { Elf32_Ehdr *e = (void *)b; Elf32_Phdr *p = (void *)(b + e->e_phoff); for (i = 0; i < e->e_phnum; i++) if (p[i].p_type == PT_LOAD) uc_mem_write(uc, p[i].p_vaddr, b + p[i].p_offset, p[i].p_filesz); }
    /* 要在第一次執行前掛上，否則會漏掉已翻譯的區塊 / hook before anything is translated */
    uc_hook_add(uc, &h1, UC_HOOK_CODE, on_code, 0, 1, 0); uc_hook_add(uc, &h2, UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, on_mem, 0, 1, 0);
    if ((i = call(uc, sym(b, "bench_init"), atoi(v[2])))) { fprintf(stderr, "init %d\n", i); return 1; }
    a0 = call(uc, sym(b, "bench_run"), warm);
    on = 1; a1 = call(uc, sym(b, "bench_run"), meas);
    k = a1 - a0;
    printf("%.1f %.1f %.2f %.1f %.1f %.0f\n", insns / n68, cyc / n68, k / n68, 100.0 * miss_i / insns, 100.0 * miss_d / acc_d, 100 * (k / cyc) * 36.864 / 16.58);
    return 0;
}
