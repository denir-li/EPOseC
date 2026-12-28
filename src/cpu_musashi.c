/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Musashi 的接合層：把它的記憶體、中斷、TRAP 回呼接到機器模型。C 寫成，較慢但可靠，當作對照組
 * Glue for Musashi: connects its memory, interrupt and TRAP callbacks to the machine model. It is written
 * in C, slower but reliable, and serves as the reference. */
#include "hle.h"
#include "m68k.h"
const char *cpu_name = "Musashi";
extern int palm_m68k_stopped(void);
unsigned int m68k_read_memory_8(unsigned int a)  { return mem_r8(a); }
unsigned int m68k_read_memory_16(unsigned int a) { return mem_r16(a); }
unsigned int m68k_read_memory_32(unsigned int a) { return mem_r32(a); }
void m68k_write_memory_8(unsigned int a, unsigned int v)  { mem_w8(a, v); }
void m68k_write_memory_16(unsigned int a, unsigned int v) { mem_w16(a, v); }
void m68k_write_memory_32(unsigned int a, unsigned int v) { mem_w32(a, v); }
unsigned int m68k_read_disassembler_16(unsigned int a) { return mem_r16(a); }
unsigned int m68k_read_disassembler_32(unsigned int a) { return mem_r32(a); }
int palm_int_ack(int level) { return palm_vector(level); }
/* 只在 bench/count.c 用 COUNT_INSNS 編譯時才會計數 / only counted when built with COUNT_INSNS for bench/count.c */
u32 cpu_insns;
void palm_insn_hook(void) { cpu_insns++; }
void cpu_reset(void) { m68k_pulse_reset(); }
int  cpu_run(int c) { return m68k_execute(c); }
void cpu_irq(int l) { m68k_set_irq(l); }
int  cpu_stopped(void) { return palm_m68k_stopped(); }
u32  cpu_reg(int n) {
    if (n < 16) return m68k_get_reg(0, (m68k_register_t)(M68K_REG_D0 + n));
    return m68k_get_reg(0, n == 16 ? M68K_REG_PC : M68K_REG_SR);
}
/* 以下用到 Musashi 的內部變數，所以引入它的私有標頭 / the rest needs Musashi internals */
#include "m68kcpu.h"
int palm_m68k_stopped(void) { return CPU_STOPPED != 0; }
/* 68EC000 核心對外是 32 位元位址，Musashi 的 68000 預設只留 24 位元
 * DragonBall uses full 32-bit addresses; Musashi's 68000 masks to 24 */
void cpu_init(void) { m68k_init(); m68k_set_cpu_type(M68K_CPU_TYPE_68000); CPU_ADDRESS_MASK = 0xFFFFFFFF; }
void cpu_map(void) {}
/* 只計入例外本身的成本（取 38 週期），分派程式省下的指令不計入
 * Only the exception itself is charged (38 cycles); the skipped dispatcher code is not. */
int palm_trap_hook(int n) {
    u32 pc = REG_PC;
    if (n != 15 || !hle_trap15(REG_DA, m68ki_get_sr(), &pc)) return 0;
    REG_PC = pc; USE_CYCLES(38);
    return 1;
}
/* 順序：D0-7、A0-7、PC、SR、USP、SSP、是否 STOP、中斷等級。Cyclone 的格式不同，快照不能互換
 * Order: D0-7, A0-7, PC, SR, USP, SSP, stopped, interrupt level. Cyclone uses another layout, so
 * snapshots cannot be exchanged. */
void cpu_save(u32 *s) {
    int i;
    for (i = 0; i < 16; i++) s[i] = cpu_reg(i);
    s[16] = cpu_reg(16); s[17] = cpu_reg(17);
    s[18] = m68k_get_reg(0, M68K_REG_USP); s[19] = m68k_get_reg(0, M68K_REG_ISP);
    s[20] = CPU_STOPPED; s[21] = CPU_INT_LEVEL;
}
void cpu_load(const u32 *s) {
    int i;
    /* 先設 SR，因為它決定 A7 是哪一個堆疊指標 / SR first: it decides which stack pointer A7 is */
    m68k_set_reg(M68K_REG_SR, s[17]);
    m68k_set_reg(M68K_REG_USP, s[18]); m68k_set_reg(M68K_REG_ISP, s[19]);
    for (i = 0; i < 16; i++) m68k_set_reg((m68k_register_t)(M68K_REG_D0 + i), s[i]);
    m68k_set_reg(M68K_REG_PC, s[16]);
    CPU_STOPPED = s[20]; CPU_INT_LEVEL = s[21];
}
