#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# 用 ER5 SDK 建置 PALMSPD.EXE 和 EPOSEC.EXE / build PALMSPD.EXE and EPOSEC.EXE with the ER5 SDK
#   make build/test.rom build/Cyclone.s && source .../start_epoc_sdk.sh && epoc/build.sh
# SDK：https://github.com/static-void/psion_cpp_sdk_linux
set -eu
cd "$(dirname "$0")/.."
: "${EPOCROOT:?source start_epoc_sdk.sh first}"
o=build/epoc; rel=$EPOCROOT/epoc32/release/marm/rel; mkdir -p $o
# 把測試 ROM 變成 C 陣列，讓 PALMSPD.EXE 帶著走 / the test ROM as a C array, carried inside PALMSPD.EXE
python3 - <<'P'
d = open('build/test.rom', 'rb').read()
open('build/epoc/testrom.h', 'w').write('static const unsigned char testrom[] = {' + ','.join(map(str, d)) + '};\n')
P
# 濾掉混用 ARM 架構選項時的無害警告 / drops harmless warnings about mixed architecture options
warn() { grep -v "conflicts with -march\|does not support interworking\|supports interworking" || true; }
C="arm-pe-gcc -s -fomit-frame-pointer -c -nostdinc -mcpu=arm710 -mapcs-32 -O2 -fno-strict-aliasing -I$o -Iepoc -Isrc -Ithird_party/cyclone"
# 舊組譯器不認得 ELF 專用的指示 / the old assembler does not know the ELF directives
asm() { arm-pe-gcc -E -P -x assembler-with-cpp "$1" | sed -E '/^[[:space:]]*\.(type|size)/d; /\.note\.GNU-stack/d; s/;?@.*//' >"$o/$2.s"; arm-pe-as -marmv4t -mapcs-32 -o "$o/$2.o" "$o/$2.s" 2>&1 | { grep -v "Assembler messages\|Nothing to put in the pool" || true; }; }
for f in palm hle install cpu_cyclone layout; do $C -o $o/$f.o src/$f.c 2>&1 | warn; done
$C -o $o/fe.o epoc/fe.c 2>&1 | warn
$C -o $o/spdcore.o epoc/spdcore.c 2>&1 | warn
asm build/Cyclone.s cyclone; asm src/cyclone_mem.S cyclone_mem; asm epoc/spdcal.s spdcal
# C++ 檔案需要 EPOC 的標頭與巨集 / C++ files need the EPOC headers and macros
cxx() { arm-pe-gcc -s -fomit-frame-pointer -c -nostdinc -Wall -Wno-ctor-dtor-privacy -Wno-unknown-pragmas -mcpu=arm710 -mapcs-32 -O2 \
    -D__SYMBIAN32__ -D__PSISOFT32__ -D__GCC32__ -D__EPOC32__ -D__MARM__ -D__EXE__ -DNDEBUG \
    -I- -Iepoc -Isrc -I"$EPOCROOT/epoc32/include" -o $o/$1.o epoc/$1.cpp 2>&1 | warn; }
cxx PalmSpd
cxx Eposec
# 兩個程式共用的物件檔 / objects shared by both programs
CORE="$o/spdcal.o $o/palm.o $o/hle.o $o/install.o $o/cpu_cyclone.o $o/cyclone.o $o/cyclone_mem.o"
LIB="$rel/euser.lib $rel/efsrv.lib $rel/ws32.lib $rel/gdi.lib $rel/fbscli.lib"
# link 名稱 物件... / link NAME OBJECTS...
link() {
    local n=$1; shift
    local OBJ="$rel/eexe.o $* $CORE"
    # 連結兩次：第一次取得重定位資料，dlltool 做成 .exp，第二次才產生完整映像，最後由 petran 轉成 E32 格式
    # Linked twice: the first pass yields the relocations, dlltool turns them into .exp, the second pass makes
    # the full image, and petran converts it to the E32 format.
    arm-pe-ld -s -e _E32Startup --base-file $o/$n.bas -o $o/$n.pe $OBJ $LIB 2>&1 | warn
    arm-pe-dlltool --as=arm-pe-as --output-exp $o/$n.exp --base-file $o/$n.bas $OBJ $LIB
    arm-pe-ld -s -e _E32Startup -Map $o/$n.map -o $o/$n.pe $o/$n.exp $OBJ $LIB 2>&1 | warn
    petran $o/$n.pe $o/$n.EXE -nocall -uid1 0x1000007a -uid2 0 -uid3 0 >$o/$n.petran.log
    ls -l $o/$n.EXE
}
link PALMSPD $o/PalmSpd.o $o/spdcore.o
link EPOSEC $o/Eposec.o $o/fe.o $o/layout.o
