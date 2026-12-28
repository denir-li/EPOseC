@ SPDX-License-Identifier: GPL-2.0-or-later
@ Cyclone 的記憶體處理，ARMv4 組語。r7 是 CPU context，後面接著本檔用的指標。
@ RAM 在 0、ROM 在 0x10C00000，各取前 2 MB 走最快的路徑；超過 2 MB 的 RAM 多一道判斷，其餘交給 C。
@ Memory handlers for Cyclone. r7 is the CPU context, followed by our pointers.
@ The first 2 MB of RAM (at 0) and ROM (at 0x10C00000) take the fastest path;
@ RAM above 2 MB costs one more test; the rest goes to C.
    .set RAM, 0xB0          @ 讀取用；CSA 致能前指向 ROM / for reads; points at ROM until CSA is on
    .set ROM, 0xB4          @ ROM 緩衝區 / ROM buffer
    .set WRAM, 0xB8         @ 寫入用 / for writes
    .set LIM, 0xBC          @ 可存取的 RAM 大小，CSA 致能前為 0 / usable RAM, 0 until CSA is on
    .set BASE, 0x10C00000
    .text
    .align 4
    @ r0 是 68k 位址，寫入時 r1 是資料，讀取結果放 r0；只能動用 r0 到 r3 和 r12
    @ r0 is the 68k address, r1 the data for writes, results go to r0; only r0-r3 and r12 may be used.
    .macro FN n
    .globl \n
    .type \n, %function
\n:
    .endm
    .macro ROMP             @ r1 = ROM 內位移，EQ 表示在範圍內 / offset, EQ when in range
    sub r1, r0, #BASE
    movs r2, r1, lsr #21
    ldreq r2, [r7, #ROM]
    .endm
    .macro HIGH slow        @ 超過 2 MB 的 RAM：r2 = 指標 / RAM above 2 MB: r2 = pointer
    ldr r2, [r7, #LIM]
    cmp r0, r2
    bhs \slow
    ldr r2, [r7, #RAM]
    .endm
    .macro HIGHW slow
    ldr r2, [r7, #LIM]
    cmp r0, r2
    bhs \slow
    ldr r2, [r7, #WRAM]
    .endm
@ lsr #21 為 0 表示位址小於 2 MB。以條件執行接續，命中 RAM 時完全不用跳躍
@ lsr #21 gives 0 below 2 MB. Conditional execution keeps the RAM case free of branches.
FN cyclone_read16
FN cyclone_fetch16
    movs r1, r0, lsr #21
    ldreq r1, [r7, #RAM]
    ldreqh r0, [r1, r0]
    moveq pc, lr
    ROMP
    ldreqh r0, [r2, r1]
    moveq pc, lr
    HIGH slow_read16
    ldrh r0, [r2, r0]
    mov pc, lr
@ 半字已交換，所以位址先 ^1；落到慢速路徑前要還原 / halfwords are swapped: address ^1, undone before the slow path
FN cyclone_read8
FN cyclone_fetch8
    movs r1, r0, lsr #21
    eor r0, r0, #1
    ldreq r1, [r7, #RAM]
    ldreqb r0, [r1, r0]
    moveq pc, lr
    ROMP
    ldreqb r0, [r2, r1]
    moveq pc, lr
    eor r0, r0, #1
    HIGH slow_read8
    eor r0, r0, #1
    ldrb r0, [r2, r0]
    mov pc, lr
FN cyclone_read32
FN cyclone_fetch32
    movs r1, r0, lsr #21
    ldreq r1, [r7, #RAM]
    bne 1f
2:  tst r0, #2
    ldreq r0, [r1, r0]      @ 對齊時一次讀完再換半字 / aligned: one load, then swap halves
    moveq r0, r0, ror #16
    moveq pc, lr
    ldrh r2, [r1, r0]!
    ldrh r0, [r1, #2]
    orr r0, r0, r2, lsl #16
    mov pc, lr
1:  ROMP
    moveq r0, r1
    moveq r1, r2
    beq 2b
    HIGH slow_read32
    mov r1, r2
    b 2b
@ 寫入不檢查 ROM，直接交給 C 忽略 / ROM is not tested for writes; C ignores them
FN cyclone_write16
    movs r2, r0, lsr #21
    ldreq r2, [r7, #WRAM]
    streqh r1, [r2, r0]
    moveq pc, lr
    HIGHW slow_write16
    strh r1, [r2, r0]
    mov pc, lr
FN cyclone_write8
    movs r2, r0, lsr #21
    ldreq r2, [r7, #WRAM]
    bne 3f
4:  eor r0, r0, #1
    strb r1, [r2, r0]
    mov pc, lr
3:  HIGHW slow_write8
    b 4b
FN cyclone_write32
    movs r2, r0, lsr #21
    ldreq r2, [r7, #WRAM]
    bne 3f
4:  tst r0, #2
    moveq r1, r1, ror #16
    streq r1, [r2, r0]
    moveq pc, lr
    add r0, r0, r2
    strh r1, [r0, #2]
    mov r1, r1, lsr #16
    strh r1, [r0]
    mov pc, lr
3:  HIGHW slow_write32
    b 4b
@ 輸入是舊的 membase + 新的 68k PC；輸出是換成新 membase 之後的指標
@ In: old membase plus the new 68k PC. Out: the pointer with the new membase.
FN cyclone_checkpc
    ldr r1, [r7, #0x60]     @ membase
    sub r0, r0, r1
    movs r2, r0, lsr #21
    ldreq r1, [r7, #RAM]
    beq 1f
    sub r2, r0, #BASE
    movs r3, r2, lsr #21
    ldr r1, [r7, #ROM]
    bne slow_checkpc
    sub r1, r1, #BASE
1:  str r1, [r7, #0x60]
    add r0, r0, r1
    mov pc, lr
    .section .note.GNU-stack,"",%progbits
