#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# 估計三種工作量的速度：先在 PC 上數 68k 指令，再用模型跑兩個核心
# Estimates three workloads: counts 68k instructions on the PC, then runs both cores in the model.
set -e
UC=$(python3 -c "import unicorn,os;print(os.path.dirname(unicorn.__file__))")
A="arm-linux-gnueabi-gcc -marm -march=armv4 -mfloat-abi=soft -O2 -w -fno-strict-aliasing -fno-tree-loop-distribute-patterns -ffunction-sections -fdata-sections -Isrc -Ibuild -Ithird_party/musashi -Ithird_party/cyclone"
M='-DMUSASHI_CNF="m68kconf_palm.h"'
gcc -O2 -w -I"$UC/include" -o build/sim bench/sim.c "$UC/lib/libunicorn.so.2" -Wl,-rpath,"$UC/lib"
gcc -O2 -w -DCOUNT_INSNS -Isrc -Ibuild -Ithird_party/musashi "$M" -o build/count bench/count.c src/palm.c src/hle.c src/install.c src/cpu_musashi.c build/m68kops.c third_party/musashi/m68kcpu.c third_party/musashi/softfloat/softfloat.c -lm
L="-nostartfiles -static -no-pie -Wl,-Ttext=0x10000 -Wl,--gc-sections -Wl,-u,bench_init -Wl,-u,bench_run -Wl,-z,max-page-size=4096 -Wl,--build-id=none -Wl,-z,noexecstack"
$A $L -o build/b_cyclone.elf bench/arm.c bench/img.S src/palm.c src/hle.c src/install.c src/cpu_cyclone.c src/cyclone_mem.S build/Cyclone.s -lgcc
$A $L "$M" -o build/b_musashi.elf bench/arm.c bench/img.S src/palm.c src/hle.c src/install.c src/cpu_musashi.c build/m68kops.c third_party/musashi/m68kcpu.c third_party/musashi/softfloat/softfloat.c -lm -lc -lgcc -lgcc_eh
arm-linux-gnueabi-size build/b_cyclone.elf build/b_musashi.elf
# 欄位 / columns: core, workload, cycles per line fill | ARM insns per 68k insn, ARM cycles per 68k insn,
# 68k cycles per insn, fetch miss %, data miss %, speed in % of a 16.58 MHz Palm
echo "核心 工作量 每行填入週期 | ARM指令/68k ARM週期/68k 68k週期/指令 取指失誤% 讀寫失誤% 對16.58MHz的速度%"
for w in 1 2 3; do n=$(build/count build/test.rom $w 400000 1000000)
 for core in cyclone musashi; do for p in 12 24; do
  printf "%-8s %s %s | " $core "$(echo db gfx syscall | cut -d' ' -f$w)" $p; build/sim build/b_$core.elf $w 400000 1000000 $p $n; done; done; done
