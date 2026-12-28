#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""跑測試 ROM，檢查結果，並比對兩個 CPU 核心 / run the test ROM and compare both cores."""
import os, shutil, subprocess, sys
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
# 兩個核心每道指令計的週期略有出入，計時器的讀數可能差 1，所以把那 5 位數字塗掉再比。
# The cores charge slightly different cycles per instruction, so the timer reading may differ by one:
# blank those five digits before comparing. (x, y) is the top left of the Palm screen in each layout.
AT = [(240, 5), (240, 5), (80, 0), (0, 20)]
def shot(i):
    head, size, depth, px = open(f'build/t{i + 1}.pgm', 'rb').read().split(b'\n', 3)
    w = int(size.split()[0]); px = bytearray(px); x, y = AT[i]
    for row in range(40, 47):
        o = (y + row) * w + x + 80; px[o:o + 30] = bytes(30)
    return size, bytes(px)
# 執行一次，取出畫面雜湊、結果區的內容、最後一行統計與四張截圖
# One run; returns screen hashes, the result area, the statistics line and four screenshots.
def run(cmd):
    r = subprocess.run(cmd + ['build/test.rom', 'tests/ui.txt'], capture_output=True, text=True, timeout=120)
    assert r.returncode == 0, r.stderr
    l = r.stdout.splitlines()
    return dict(core=l[0].split()[0], hashes=[x.split()[-1] for x in l if x.startswith('lcd hash')],
                mem=[int(x, 16) for x in next(x for x in l if x.startswith('00000400')).split()[1:]],
                last=l[-1], shots=[shot(i) for i in range(4)])
bad = 0
def ok(name, cond):
    global bad; bad += not cond; print(('ok   ' if cond else 'FAIL ') + name)
a = run(['build/eposec'])
ok('ROM 開機、有回報 / boots', a['mem'][0] == 0x54455354)
ok('沒有例外、A-line 兩次 / no crash, two A-line traps', a['mem'][3] == 2)
ok('沒有未映射存取 / no unmapped access', a['last'].endswith('unmapped=0'))
ok('按鍵與筆改變畫面 / input changes the screen', a['hashes'][0] != a['hashes'][1])
q = shutil.which('qemu-arm')
if q and os.path.exists('build/eposec-arm'):
    b = run([q, 'build/eposec-arm'])
    ok('CPU 總和 Musashi == Cyclone / same CPU checksum', a['mem'][1] == b['mem'][1])
    ok('四張畫面相同（計時器讀數除外）/ identical screens, timer reading aside', a['shots'] == b['shots'])
    print(a['last']); print(b['last'])
sys.exit(bad != 0)
