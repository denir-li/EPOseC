/* SPDX-License-Identifier: GPL-2.0-or-later
 * 在 Linux 數出同樣週期內執行了幾道 68k 指令 / count 68k instructions for the same cycle span */
#include <stdio.h>
#include <stdlib.h>
#include "palm.h"
extern u32 cpu_insns;
int main(int c, char **v) {
    static u8 rom[2 << 20], ram[2 << 20]; FILE *f = fopen(v[1], "rb"); int n = fread(rom, 1, sizeof rom, f); u32 a;
    rom[0x103] = atoi(v[2]);
    if (palm_init(ram, sizeof ram, rom, n, sizeof rom)) return 1;
    palm_run(atoi(v[3])); a = cpu_insns; palm_run(atoi(v[4])); printf("%u\n", cpu_insns - a);
    return 0;
}
