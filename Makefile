# SPDX-License-Identifier: GPL-2.0-or-later
# make          Linux 版 (Musashi) ＋ 測試 ROM
# make check    自動測試；有 ARM 工具鏈時也比對 Cyclone
# make bench    估算 ARM710T 上的速度 (需要 pip 的 unicorn)
# make          Linux build with Musashi, plus the test ROM
# make check    automatic tests; compares Cyclone too when the ARM tools are present
# make bench    estimates the speed on an ARM710T (needs unicorn from pip)
CC = gcc
CXX = g++
ARMCC = arm-linux-gnueabi-gcc
M68K = m68k-linux-gnu-
W = -Wall -fno-strict-aliasing
MU = third_party/musashi
CY = third_party/cyclone
INC = -Isrc -Ibuild -I$(MU) -I$(CY) -DMUSASHI_CNF='"m68kconf_palm.h"'
# 機器模型與 Linux 前端；CPU 核心分開列，因為 x86 與 ARM 版不同
# Machine model and Linux front end; the CPU core is separate as it differs between x86 and ARM.
SRC = src/palm.c src/hle.c src/install.c src/layout.c src/main_linux.c
MUSRC = src/cpu_musashi.c build/m68kops.c $(MU)/m68kcpu.c $(MU)/softfloat/softfloat.c
HDR = $(wildcard src/*.h) rom/font.h
all: build/eposec build/test.rom
# Musashi 和 Cyclone 都是先建出產生器，再由它產生核心的原始碼
# Musashi and Cyclone both build a generator first, which then writes the source of the core.
build/m68kmake: $(MU)/m68kmake.c
	mkdir -p build; $(CC) -w -o $@ $<
build/m68kops.c: build/m68kmake
	build/m68kmake build $(MU)/m68k_in.c >/dev/null
build/eposec: $(SRC) $(MUSRC) $(HDR)
	$(CC) -O2 $(W) $(INC) -o $@ $(SRC) $(MUSRC) -lm
build/cyclone_gen: src/cyclone_config.h $(CY)/OpBranch.cpp
	mkdir -p build; $(CXX) -w -O1 -I$(CY) -DCONFIG_FILE='"$(CURDIR)/src/cyclone_config.h"' -o $@ $(CY)/*.cpp $(CY)/Disa/Disa.c
build/Cyclone.s: build/cyclone_gen
	cd build && ./cyclone_gen >/dev/null
# ARM 版在 PC 上用 qemu-arm 執行 / the ARM build runs on a PC under qemu-arm
build/eposec-arm: $(SRC) src/cpu_cyclone.c src/cyclone_mem.S build/Cyclone.s $(HDR)
	$(ARMCC) -O2 -marm $(W) $(INC) -static -no-pie -o $@ $(SRC) src/cpu_cyclone.c src/cyclone_mem.S build/Cyclone.s
build/test.rom: rom/crt.S rom/main.c rom/rom.ld rom/font.h
	mkdir -p build
	$(M68K)gcc -m68000 -Os -ffreestanding -fno-builtin -fno-pic -no-pie -fomit-frame-pointer -Wall -Wno-array-bounds -nostdlib -T rom/rom.ld -Wl,--build-id=none -o build/test.elf rom/crt.S rom/main.c
	$(M68K)objcopy -O binary build/test.elf $@
# 在 PC 上測 EPOC 前端的可攜部分 / tests the portable part of the EPOC front end on a PC
build/fetest: tools/fetest.c epoc/fe.c epoc/fe.h src/palm.c src/hle.c src/install.c src/layout.c $(MUSRC) $(HDR)
	$(CC) -O2 $(W) $(INC) -Iepoc -o $@ tools/fetest.c epoc/fe.c src/palm.c src/hle.c src/install.c src/layout.c $(MUSRC) -lm
# 產生的檔案一併收進原始碼，沒有 m68k 工具也能建置 / checked in, so building needs no m68k tools
src/install68k.h: src/install68k.S
	mkdir -p build; $(M68K)gcc -m68000 -c -o build/install68k.o $< && $(M68K)objcopy -O binary -j .text build/install68k.o build/install68k.bin
	python3 tools/bin2h.py build/install68k.bin inst_code >$@
check: all build/eposec-arm
	python3 tools/check.py
bench: build/test.rom build/Cyclone.s build/m68kops.c
	sh bench/run.sh
clean:
	rm -rf build
.PHONY: all check bench clean
