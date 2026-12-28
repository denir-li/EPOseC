@ SPDX-License-Identifier: GPL-2.0-or-later
@ 量時脈與記憶體速度的固定迴圈 / fixed loops for measuring clock and memory speed
	.text
	.global	cal_loop
	.global	cal_read
	.global	cal_write
	.align	4
@ void cal_loop(n)：每圈 4 週期 / 4 cycles a turn
cal_loop:
	subs	r0, r0, #1
	bne	cal_loop
	mov	pc, lr
	.align	4
@ void cal_read(p, n)：n 組，每組讀 8 條快取行；每組 8*3+1+3 週期加 8 次填入
@ n groups of 8 cache lines: 8*3+1+3 cycles plus 8 line fills
cal_read:
	ldr	r2, [r0], #16
	ldr	r2, [r0], #16
	ldr	r2, [r0], #16
	ldr	r2, [r0], #16
	ldr	r2, [r0], #16
	ldr	r2, [r0], #16
	ldr	r2, [r0], #16
	ldr	r2, [r0], #16
	subs	r1, r1, #1
	bne	cal_read
	mov	pc, lr
	.align	4
@ void cal_write(p, n)：n 組，每組寫 8 個 word，位址相隔 16；8*2+1+3 週期加寫入等待
@ n groups of 8 word stores 16 bytes apart: 8*2+1+3 cycles plus write stalls
cal_write:
	str	r2, [r0], #16
	str	r2, [r0], #16
	str	r2, [r0], #16
	str	r2, [r0], #16
	str	r2, [r0], #16
	str	r2, [r0], #16
	str	r2, [r0], #16
	str	r2, [r0], #16
	subs	r1, r1, #1
	bne	cal_write
	mov	pc, lr
@ ER5 的 SDK 沒有這兩個 64 位元輔助函式 / 64-bit helpers the ER5 SDK lacks
	.global	__muldi3
	.global	__lshrdi3
@ r1:r0 x r3:r2，只留低 64 位元 / r1:r0 times r3:r2, low 64 bits only
__muldi3:
	mul	r3, r0, r3
	mla	r1, r2, r1, r3
	umull	r3, r12, r0, r2
	add	r1, r1, r12
	mov	r0, r3
	mov	pc, lr
@ r1:r0 右移 r2 位，超過 32 時高半直接移到低半 / r1:r0 shifted right by r2; from 32 on, the high half moves down
__lshrdi3:
	subs	r3, r2, #32
	movpl	r0, r1, lsr r3
	movpl	r1, #0
	movpl	pc, lr
	rsb	r3, r2, #32
	mov	r0, r0, lsr r2
	orr	r0, r0, r1, lsl r3
	mov	r1, r1, lsr r2
	mov	pc, lr
