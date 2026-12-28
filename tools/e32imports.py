#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""從連結對照表列出匯入函式：DLL、序號、名稱 / list imports from a link map: DLL, ordinal, name."""
import re, struct, subprocess, sys, os, tempfile
# ld 的對照表指出用到哪些匯入物件檔，再從匯入庫解出每個物件檔的序號。
# bench 的替身程式要靠這份清單，因為 EXE 裡只有序號，沒有名稱
# The link map tells which import objects were used; their ordinals come out of the import libraries.
# The stand-ins in bench need this list, since an EXE holds ordinals only, no names.
def imports(mapfile, rel):
    text = open(mapfile).read(); out = {}
    with tempfile.TemporaryDirectory() as tmp:
        for lib, obj, sym in sorted(set(re.findall(r'/(\w+)\.lib\((ds\d+\.o)\)\n[^\n]*\.o \((.*)\)\n', text))):
            subprocess.run(['arm-pe-ar', 'x', os.path.join(rel, lib + '.lib'), obj], check=True, cwd=tmp, stderr=subprocess.DEVNULL)
            s = subprocess.run(['arm-pe-objdump', '-s', '-j', '.idata$5', obj], capture_output=True, text=True, cwd=tmp).stdout
            m = re.search(r'^ 0000 ([0-9a-f]{8})', s, re.M)
            n = subprocess.run(['arm-pe-nm', obj], capture_output=True, text=True, cwd=tmp).stdout
            t = [l.split()[-1] for l in n.splitlines() if ' T ' in l]
            out[lib, struct.unpack('<I', bytes.fromhex(m[1]))[0] & 0xFFFF] = t[0] if t else sym
    return out
if __name__ == '__main__':
    for (l, o), s in sorted(imports(sys.argv[1], sys.argv[2]).items()): print('%-8s %4d %s' % (l, o, s))
