#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""68k 機器碼轉成 C 的半字陣列 / 68k code as a C array of halfwords: bin2h.py FILE NAME"""
import sys
d = open(sys.argv[1], 'rb').read(); d += b'\0' * (len(d) & 1)
w = ['0x%04X' % int.from_bytes(d[i:i + 2], 'big') for i in range(0, len(d), 2)]
print('/* 由 install68k.S 產生 / generated from install68k.S */')
print('static const unsigned short %s[] = {' % sys.argv[2])
for i in range(0, len(w), 12): print('    ' + ','.join(w[i:i + 12]) + ',')
print('};')
