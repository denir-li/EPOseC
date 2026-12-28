#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""產生測試用的 PDB / makes PDB files for tests: mkpdb.py OUT NAME GAP RECORD_SIZE COUNT [SEED]"""
import struct, sys
out, name, gap, size, cnt = sys.argv[1], sys.argv[2], *map(int, sys.argv[3:6])
seed = int(sys.argv[6]) if len(sys.argv) > 6 else 1
# GAP 是目錄與內容之間的空隙，用來測非標準檔案 / GAP is the space between entries and contents, to test odd files
at = 78 + 8 * cnt + gap; ents = b''; body = b''
for i in range(cnt):
    ents += struct.pack('>IBBH', at + len(body), 0x40, 0, i + 1)
    body += bytes((seed * 7 + i * 13 + j * (j >> 8 | 1)) & 255 for j in range(size))
h = name.encode().ljust(32, b'\0') + struct.pack('>HHIIIIII', 0, 1, 0xB0000000, 0xB0000000, 0, 0, 0, 0) + b'DATATest' + struct.pack('>IIH', 0, 0, cnt)
open(out, 'wb').write(h + ents + b'\0' * gap + body)
