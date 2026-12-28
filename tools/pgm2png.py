#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""PGM -> PNG (pip: pillow): pgm2png.py a.pgm [b.pgm ...]"""
import sys
from PIL import Image
for f in sys.argv[1:]:
    d = open(f, 'rb').read().split(b'\n', 3); w, h = map(int, d[1].split())
    Image.frombytes('L', (w, h), bytes(v * 17 for v in d[3])).save(f.rsplit('.', 1)[0] + '.png')
