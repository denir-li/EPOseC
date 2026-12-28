| SPDX-License-Identifier: GPL-2.0-or-later
| 自製測試 ROM 的開頭：Palm 卡片標頭、向量、TRAP #15 分派
| Start of our own test ROM: Palm card header, vectors, TRAP #15 dispatch
    .section .head,"ax"
    .globl _start
    | 68k 重置時從位址 0、4 取堆疊與起點；此時位址 0 是 ROM 的鏡像
    | On reset the 68k takes stack and start address from 0 and 4, where ROM is mirrored at that moment.
    .long 0x4000            | initial SSP
    .long _start            | reset vector
    .long 0xFEEDBEEF        | signature
    .word 1, 0              | hdrVersion, flags
    .ascii "PALMTEST"
    .org 0x100
    .globl param
param: .long 0              | 0 = 互動測試 / interactive, 1..3 = 速度測試 / bench
| 開機順序和 Palm OS 相同：先設 ROM 位址，再致能 CSA 讓 RAM 出現在 0
| Same order as Palm OS: set the ROM base first, then enable CSA so that RAM appears at 0.
_start:
    move.w #0x2700,%sr
    move.w #0x8600,0xFFFFF100   | CSGBA = 0x10C00000
    move.w #0x0001,0xFFFFF110   | CSA enable -> RAM appears at 0
    lea 0x4000,%sp
    lea 0x0,%a0                 | 全部向量先指向 bad / default all vectors
    move.w #255,%d0
1:  move.l #bad,(%a0)+
    dbra %d0,1b
    move.l #trap15,0xBC
    move.l #linea,0x28
    | IVR 設為 0x40，所以等級 n 的向量是 0x40 + n / IVR is 0x40, so level n uses vector 0x40 + n
    move.l #irq4,0x44*4
    move.l #irq5,0x45*4
    move.l #irq6,0x46*4
    lea _data_lma,%a0           | .data / .bss
    lea _data_start,%a1
2:  cmpa.l #_data_end,%a1
    bcc 3f
    move.w (%a0)+,(%a1)+
    bra 2b
3:  cmpa.l #_bss_end,%a1
    bcc 4f
    clr.w (%a1)+
    bra 3b
4:  jsr main
5:  bra 5b
| 沒預期的例外：把 PC 顯示出來 / unexpected exception: show the PC
bad:
    movem.l %d0-%d7/%a0-%a6,-(%sp)
    move.l 62(%sp),-(%sp)
    jsr crash
| Palm OS 的呼叫方式：TRAP #15 後面接一個 0xAxxx 選擇碼
| Palm OS calling convention: TRAP #15 followed by an 0xAxxx selector word
trap15:
    move.l 2(%sp),%a0
    move.w (%a0)+,%d0
    move.l %a0,2(%sp)           | 返回位址跳過選擇碼 / return past the selector
    and.w #0xFFF,%d0
    add.w %d0,%d0
    add.w %d0,%d0
    lea systab,%a1
    move.l (%a1,%d0.w),%a1
    addq.l #2,%sp               | 丟掉 SR，剩下的就是返回位址 / drop SR, leaving the return address
    move.w #0x2000,%sr
    jmp (%a1)
| A-line 例外：跳過該指令並計數，測試用 / A-line exception: skip the opcode and count it, for the test
linea:
    addq.l #2,2(%sp)
    addq.l #1,linea_count
    rte
| C 函式會改掉 D0、D1、A0、A1，其餘由 C 保留 / C functions clobber D0, D1, A0 and A1 and preserve the rest
irq4: movem.l %d0-%d1/%a0-%a1,-(%sp)
    jsr on_irq4
    movem.l (%sp)+,%d0-%d1/%a0-%a1
    rte
irq5: movem.l %d0-%d1/%a0-%a1,-(%sp)
    jsr on_irq5
    movem.l (%sp)+,%d0-%d1/%a0-%a1
    rte
irq6: movem.l %d0-%d1/%a0-%a1,-(%sp)
    jsr on_irq6
    movem.l (%sp)+,%d0-%d1/%a0-%a1
    rte
    | 停住 CPU 直到有中斷，和 Palm OS 閒置時相同 / stop the CPU until an interrupt, as Palm OS does when idle
    .globl doze
doze: stop #0x2000
    rts
    | 用系統呼叫的方式做加法 / an addition made through a system call
    .globl sys_add
sys_add:
    move.l 8(%sp),-(%sp)
    move.l 8(%sp),-(%sp)
    trap #15
    .word 0xA000
    addq.l #8,%sp
    rts
| 讓 CPU 自我檢查算出一個總和 / CPU self-check, returns a checksum
    .globl cpucheck
cpucheck:
    movem.l %d2-%d7/%a2-%a4,-(%sp)
    moveq #0,%d7
    lea 0x100000,%a4
    move.l #0x12345678,%d0
    move.l #0x9ABCDEF1,%d1
    move.w #199,%d6
1:  move.w %d0,%d2
    mulu %d1,%d2
    bsr mix
    move.w %d0,%d2
    muls %d1,%d2
    bsr mix
    move.w %d1,%d3
    or.w #0x4001,%d3
    move.l %d0,%d2
    lsr.l #3,%d2
    and.l #0x1FFFFFFF,%d2
    divu %d3,%d2
    andi.b #0x13,%ccr           | 溢位時 N、Z 未定義 / N, Z undefined on overflow
    bsr mix
    move.l %d0,%d2
    asr.l #4,%d2
    divs %d3,%d2
    andi.b #0x13,%ccr           | 溢位時 N、Z 未定義 / N, Z undefined on overflow
    bsr mix
    move.l %d0,%d2
    roxl.w #5,%d2
    bsr mix
    roxr.b #3,%d2
    bsr mix
    ror.l #7,%d2
    bsr mix
    asl.w #2,%d2
    bsr mix
    asr.b #1,%d2
    bsr mix
    addx.l %d1,%d2
    bsr mix
    subx.w %d0,%d2
    bsr mix
    negx.b %d2
    bsr mix
    move.b %d0,%d2
    and.b #0x77,%d2
    move.b %d1,%d3
    and.b #0x77,%d3
    abcd %d3,%d2
    andi.b #0x15,%ccr           | N、V 在規格上未定義 / N and V are undefined
    bsr mix
    ext.w %d2
    ext.l %d2
    bsr mix
    bset %d0,%d2
    bsr mix
    bchg #7,%d2
    bsr mix
    btst %d1,%d2
    bsr mix
    swap %d2
    not.w %d2
    bsr mix
    cmp.l %d0,%d2
    shi %d2
    bsr mix
    lea scratch,%a2
    movem.l %d0-%d2/%d7,(%a2)
    movem.w 2(%a2),%d3-%d5
    add.l %d3,%d2
    eor.l %d5,%d2
    tas 6(%a2)
    move.w (%a2,%d6.w*1),%d4
    add.w 5+1(%a2),%d2
    bsr mix
    rol.l #5,%d0
    add.l %d1,%d0
    ror.l #3,%d1
    eor.l %d7,%d1
    dbra %d6,1b
    move.l %d7,%d0
    movem.l (%sp)+,%d2-%d7/%a2-%a4
    rts
| 把結果 D2 和旗標混進總和 D7，不改變旗標 / mixes result D2 and the flags into checksum D7, preserving the flags
mix: move.w %sr,-(%sp)
    move.w (%sp),(%a4)+         | 逐步記錄，方便比對 / log each step for comparison
    move.l %d2,(%a4)+
    rol.l #1,%d7
    add.l %d2,%d7
    move.w (%sp),%d5
    and.l #0x1F,%d5
    eor.l %d5,%d7
    move.w (%sp)+,%ccr
    rts
    | 68000 沒有 32 位元乘除，GCC 需要這些輔助函式；-nostdlib 時要自己提供
    | The 68000 has no 32-bit multiply or divide; GCC calls these helpers, which -nostdlib leaves to us.
    .globl __mulsi3, __udivsi3, __umodsi3
__mulsi3:
    move.w 4(%sp),%d0
    mulu 10(%sp),%d0
    move.w 6(%sp),%d1
    mulu 8(%sp),%d1
    add.w %d1,%d0
    swap %d0
    clr.w %d0
    move.w 6(%sp),%d1
    mulu 10(%sp),%d1
    add.l %d1,%d0
    rts
__udivsi3: bsr udm
    rts
__umodsi3: bsr udm
    move.l %d1,%d0
    rts
udm: movem.l %d2-%d3,-(%sp)
    move.l 16(%sp),%d0
    move.l 20(%sp),%d2
    moveq #0,%d1
    moveq #31,%d3
1:  add.l %d0,%d0
    addx.l %d1,%d1
    cmp.l %d2,%d1
    bcs 2f
    sub.l %d2,%d1
    addq.l #1,%d0
2:  dbra %d3,1b
    movem.l (%sp)+,%d2-%d3
    rts
    .globl __divsi3
__divsi3:
    move.l 8(%sp),%d0
    bpl 1f
    neg.l %d0
1:  move.l %d0,-(%sp)
    move.l 8(%sp),%d0
    bpl 2f
    neg.l %d0
2:  move.l %d0,-(%sp)
    bsr __udivsi3
    addq.l #8,%sp
    move.b 4(%sp),%d1
    move.b 8(%sp),-(%sp)
    eor.b %d1,(%sp)
    tst.b (%sp)+
    bpl 3f
    neg.l %d0
3:  rts
    .bss
    .even
    .comm linea_count,4
    .comm scratch,256
    .section .note.GNU-stack,"",@progbits
