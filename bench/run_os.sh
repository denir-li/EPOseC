#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# 用法 / usage: sh bench/run_os.sh ROM SCRIPT [cyclone|musashi]
# 用真正的 Palm OS ROM 估計各項操作的時間 / estimates the time of real Palm OS actions, using a real ROM
set -e
CORE=${3:-cyclone}; UC=$(python3 -c "import unicorn,os;print(os.path.dirname(unicorn.__file__))"); mkdir -p build
gcc -O2 -w -I"$UC/include" -o build/sim_os bench/sim_os.c "$UC/lib/libunicorn.so.2" -Wl,-rpath,"$UC/lib"
if [ $CORE = cyclone ]; then S="src/cpu_cyclone.c src/cyclone_mem.S build/Cyclone.s"; else S="src/cpu_musashi.c build/m68kops.c third_party/musashi/m68kcpu.c third_party/musashi/softfloat/softfloat.c -lm -lc"; fi
U=""; for f in os_init os_run_ms os_busy os_total os_lcd os_pen os_keys; do U="$U -Wl,-u,$f"; done
arm-linux-gnueabi-gcc -marm -march=armv4 -mfloat-abi=soft -O2 -w -fno-strict-aliasing -fno-tree-loop-distribute-patterns -ffunction-sections -fdata-sections -Isrc -Ibuild -Ithird_party/musashi -Ithird_party/cyclone '-DMUSASHI_CNF="m68kconf_palm.h"' -nostartfiles -static -no-pie -Wl,-Ttext=0x10000 -Wl,--gc-sections -Wl,--build-id=none -Wl,-z,max-page-size=4096 $U -o build/os_$CORE.elf bench/arm_os.c src/palm.c src/hle.c src/install.c $S -lgcc -lgcc_eh 2>/dev/null
for p in 12 24; do echo "每行填入 $p 週期 / line fill"; build/sim_os build/os_$CORE.elf "$1" "$2" $p; done
