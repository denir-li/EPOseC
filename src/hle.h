/* SPDX-License-Identifier: GPL-2.0-or-later
 * Palm OS 系統呼叫的原生分派 / native dispatch of Palm OS system calls
 *
 * Palm OS 的 TrapDispatcher 每次呼叫要跑 17 道以上的 68k 指令。這裡在 TRAP #15 當下直接算出
 * 目標位址，暫存器結果與原程式相同（D0、D1、D2、A0、A1、SP、PC）。
 * 只有在向量指到的程式碼與已知內容完全相同時才啟用，否則照常產生例外。
 * Does the work of TrapDispatcher at the TRAP itself, with the same register results. Used only
 * while the vector points at code that matches the known dispatcher byte for byte. */
#ifndef HLE_H
#define HLE_H
#include "mem.h"
/* hle_enable：0 時一律照常產生例外，用來比對結果；hle_count：原生分派次數
 * hle_enable: 0 always takes the normal exception, for comparing results; hle_count: calls dispatched. */
extern int hle_enable;
extern u32 hle_count;
/* 檢查 TRAP #15 向量指到的是不是已知的分派程式，結果記在 P.hlevec 或 P.hlebad
 * Checks that the TRAP #15 vector points at the known dispatcher; caches the answer in P.hlevec / hlebad. */
int hle_verify(u32 vec);
extern int inst_state;              /* 1 = 等待插入安裝程式 / waiting to insert the installer */
u32 inst_hook(u32 sel, u32 sr);
/* r：D0-7、A0-7；sr：完整 SR；*pc：TRAP 之後的位址 / address after the TRAP opcode */
/* 直接讀寫低位址 RAM 的捷徑，呼叫前必須先用 INRAM 確認 / direct RAM access, check with INRAM first */
#define RAM16(a) H16(P.ram + (a))
#define RAM32(a) (((u32)RAM16(a) << 16) | RAM16((a) + 2))
#define INRAM(a) ((a) < 0x1FFFF0u && !((a) & 1))       /* palm_init 保證 RAM 至少 2 MB / RAM is at least 2 MB */
/* 傳回 1 表示已處理，*pc 是接下來要執行的位址；0 表示請 CPU 核心照常產生例外。
 * Palm OS 的呼叫寫成「TRAP #15」加一個 16 位元選擇碼。原本的流程是：例外把 PC、SR 壓入堆疊，
 * TrapDispatcher 取出選擇碼、查表、把返回位址改成選擇碼之後，再跳到目標函式
 * Returns 1 when handled, with *pc set to where to go on; 0 asks the core to raise the exception.
 * A Palm OS call is TRAP #15 plus a 16-bit selector. Normally the exception pushes PC and SR, then
 * TrapDispatcher fetches the selector, looks up the table, makes the return address skip the selector
 * and jumps to the target. */
static __inline int hle_trap15(u32 *r, u32 sr, u32 *pc) {
    u32 vec, a, t, sel, d, sp = r[15];
    if ((sr & 0xA000) != 0x2000 || !P.booted) return 0; /* 只處理 supervisor、非 trace */
    /* 0xBC 是 TRAP #15 的向量。每次都比對，因為有些程式會換掉它 / vector of TRAP #15; checked each time, programs may patch it */
    vec = RAM32(0xBC);
    if (vec != P.hlevec) { if (vec == P.hlebad || !hle_verify(vec)) return 0; }
    if (!hle_enable || !INRAM(sp - 4)) return 0;
    a = *pc;
    if (a - P.rombase < P.rommask) sel = H16(P.rom + (a - P.rombase)); else sel = mem_r16(a);
    if (inst_state == 1 && (t = inst_hook(sel, sr)) != 0) { /* 先執行安裝程式，再重做這道 TRAP / run it, then redo this TRAP */
        r[15] = sp -= 4; a -= 2;
        RAM16(sp) = (u16)(a >> 16); RAM16(sp + 2) = (u16)a;
        *pc = t;
        return 1;
    }
    a += 2;
    if (sel & 0x800) {                                 /* 函式庫呼叫 / library call */
        /* 第一個參數是函式庫編號，0x140 指向函式庫表，每筆 16 bytes，開頭是該函式庫的跳躍表
         * The first argument is the library number; 0x140 points at the library table, 16 bytes per entry,
         * each starting with a pointer to the library's own jump table. */
        d = (u32)RAM16(sp) << 4;
        r[2] = (r[2] & 0xFFFF0000) | (d & 0xFFFF);
        t = mem_r32(RAM32(0x140) + (int)(short)d);
        d = (sel & 0x7FF) << 1;
        t += (int)(short)mem_r16(t + d);
    } else {
        /* 0x122 指向系統呼叫表，每筆 4 bytes / 0x122 points at the system trap table, 4 bytes per entry */
        d = (sel & 0x7FF) << 2;
        t = RAM32(0x122) + d;
        t = INRAM(t) ? RAM32(t) : mem_r32(t);
    }
    /* 原本的分派程式會留下這些暫存器值，有些程式會依賴，所以照樣還原
     * The original dispatcher leaves these values behind and some code relies on them, so they are reproduced. */
    r[0] = (r[0] & 0xFFFF0000) | sr;
    r[1] = (r[1] & 0xFFFF0000) | d;
    r[8] = a; r[9] = t;
    /* 壓入返回位址，之後就像剛執行完 JSR / push the return address, as if by JSR */
    r[15] = sp -= 4;
    RAM16(sp) = (u16)(a >> 16); RAM16(sp + 2) = (u16)a;
    *pc = t;
    hle_count++;
    return 1;
}
#endif
