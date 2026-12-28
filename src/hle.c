/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "hle.h"
int hle_enable = 1;
u32 hle_count;
int hle_verify(u32 vec) {
    /* Vx 3.5.3、Vx 4.1、TRG 3.5 的 TrapDispatcher 相同，以長度與雜湊辨認
     * Identified by length and FNV-1a hash; identical in all three ROMs tested */
    u32 i, h = 2166136261u;
    /* 先記成不合格，通過才改掉，下次遇到同一個向量就不必重算
     * Assume it fails and correct that on success, so the same vector is never hashed twice. */
    P.hlebad = vec;
    if (vec - P.rombase > P.rommask - 66) return 0;
    for (i = 0; i < 66; i += 2) h = (h ^ mem_r16(vec + i)) * 16777619u;
    if (h != 0x9BBFA234u) return 0;
    P.hlebad = 0; P.hlevec = vec;
    return 1;
}
