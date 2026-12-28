/* SPDX-License-Identifier: GPL-2.0-or-later
 * Cyclone 只能在 32 位元 ARM 上跑 / Cyclone only runs on 32-bit ARM */
#include "hle.h"
#include "Cyclone.h"
/* Cyclone 是 ARM 組語的 68k 核心，在 5mx 上實際使用。它的 PC 直接是主機指標：PC = membase + 68k 位址，
 * 所以跳躍後要由 checkpc 重新決定 membase
 * Cyclone is a 68k core in ARM assembly, the one used on the 5mx. Its PC is a host pointer: membase plus
 * the 68k address; checkpc therefore picks a new membase after jumps. */
const char *cpu_name = "Cyclone";
/* cyclone_mem.S 依固定位移讀這幾個欄位 / cyclone_mem.S reads these at fixed offsets */
static struct { struct Cyclone c; u8 *ram, *rom, *wram; u32 lim; } X;
#define C X.c
/* Cyclone 改版而結構變大時，在編譯期就會發現 / fails to compile if Cyclone's structure ever changes size */
typedef char ctx_size_check[sizeof(struct Cyclone) == 0xB0 ? 1 : -1];
extern unsigned int cyclone_checkpc(unsigned int);
extern unsigned int cyclone_read8(unsigned int), cyclone_read16(unsigned int), cyclone_read32(unsigned int);
extern unsigned int cyclone_fetch8(unsigned int), cyclone_fetch16(unsigned int), cyclone_fetch32(unsigned int);
extern void cyclone_write8(unsigned int, unsigned char), cyclone_write16(unsigned int, unsigned short), cyclone_write32(unsigned int, unsigned int);
/* 把目前的記憶體對應告訴組語 / tells the assembly code about the current memory map */
void cpu_map(void) { X.rom = P.rom; X.wram = P.ram; X.lim = P.ramlim; X.ram = P.booted ? P.ram : P.rom; }
unsigned int slow_checkpc(unsigned int pc) {           /* pc 已扣掉 membase / membase already removed */
    if (pc < P.ramlim) C.membase = (int)P.ram;
    else if (P.booted && pc - P.rombase <= P.rommask) C.membase = (int)P.rom - (int)P.rombase;
    else if (pc - WIN_BASE < WIN_SIZE) C.membase = (int)inst_win - (int)WIN_BASE;
    else C.membase = (int)P.rom - (int)(pc & ~P.rommask);
    return C.membase + pc;
}
/* 組語的快速路徑沒有命中時呼叫 / called when the fast paths in assembly miss */
unsigned int slow_read8(unsigned int a)  { return mem_r8(a); }
unsigned int slow_read16(unsigned int a) { return mem_r16(a); }
unsigned int slow_read32(unsigned int a) { return mem_r32(a); }
void slow_write8(unsigned int a, unsigned int v)  { mem_w8(a, v & 255); }
void slow_write16(unsigned int a, unsigned int v) { mem_w16(a, v & 0xFFFF); }
void slow_write32(unsigned int a, unsigned int v) { mem_w32(a, v); }
/* 由產生的 TRAP 處理碼呼叫；回傳新的 PC (含 membase)，0 表示照常產生例外
 * Called from the generated TRAP handler: new PC with membase, or 0 for a normal exception */
unsigned int cyclone_trap(unsigned int pc, unsigned int fl, unsigned int op) {
    u32 sr, a, f = fl >> 28;
    if ((op & 15) != 15) return 0;
    /* Cyclone 把旗標放在 ARM 的 NZCV 順序，X 另外存；這裡組回 68k 的 SR
     * Cyclone keeps the flags in ARM NZCV order with X apart; put them back into a 68k SR. */
    sr = ((u32)C.srh << 8) | ((C.xc >> 25) & 0x10) | (f & 12) | ((f & 1) << 1) | ((f >> 1) & 1);
    a = pc - C.membase;
    if (!hle_trap15(C.d, sr, &a)) return 0;
    return slow_checkpc(a);
}
void cpu_save(u32 *s) { CyclonePack(&C, s); }
void cpu_load(const u32 *s) {
    CycloneUnpack(&C, s);
    C.a[7] = s[15];                                    /* CycloneSetSr 可能換過堆疊 / SetSr may swap stacks */
}
static int ack(int level) { return palm_vector(level); }
void cpu_init(void) {
    C.read8 = cyclone_read8; C.read16 = cyclone_read16; C.read32 = cyclone_read32;
    C.fetch8 = cyclone_fetch8; C.fetch16 = cyclone_fetch16; C.fetch32 = cyclone_fetch32;
    C.write8 = cyclone_write8; C.write16 = cyclone_write16; C.write32 = cyclone_write32;
    C.checkpc = cyclone_checkpc; C.IrqCallback = ack;
    CycloneInit();
    cpu_map();
}
void cpu_reset(void) { CycloneReset(&C); }
/* Cyclone 跑到 cycles 變成負數才停，所以先減 1 / Cyclone runs until cycles goes negative, hence the 1 */
int  cpu_run(int c) { C.cycles = c - 1; CycloneRun(&C); return c - 1 - C.cycles; }
void cpu_irq(int l) { C.irq = (unsigned char)l; }
int  cpu_stopped(void) { return C.state_flags & 1; }
u32  cpu_reg(int n) {
    if (n < 16) return n < 8 ? C.d[n] : C.a[n - 8];
    return n == 16 ? C.pc - C.membase : CycloneGetSr(&C);
}
