| SPDX-License-Identifier: GPL-2.0-or-later
| 插入 Palm 程式中執行的安裝程式，跑在 0x50000000 的視窗裡，呼叫 Palm OS 自己的 ExgDBRead
| Runs inside a Palm application from the window at 0x50000000 and calls Palm OS's own ExgDBRead
| 進入時堆疊頂端是要重做的 TRAP 位址 / on entry the top of the stack is the TRAP to redo
    .set PB, 0x50000300         | 參數區 / parameters
    .set P_NEED, 0x00           | 需要的空間 / space needed
    .set P_DST, 0x04            | 讀檔目的地 / read destination
    .set P_LEN, 0x08            | 寫入後主機複製，讀回實際長度 / host copies on write, reads back the actual size
    .set P_RES, 0x0C            | 結果，寫入即完成 / result, writing it finishes
    .set P_FLAG, 0x0E           | bit0：無法刪除舊版 / old version not deletable
    .set P_OP, 0x10             | 1 = 只重新整理主畫面，2 = 匯出 / 1 refreshes the launcher, 2 exports
    .set P_DBEND, 0x12          | 匯出完一個資料庫時寫入錯誤碼 / error code after each exported database
    .set P_NAME, 0x20
    | Palm OS 系統呼叫。參數由右到左壓入堆疊，由呼叫者清掉；會改掉 D0-D2、A0、A1，整數結果在 D0，指標在 A0
    | A Palm OS system call. Arguments are pushed right to left and removed by the caller. D0-D2, A0 and A1
    | are clobbered; integers come back in D0, pointers in A0.
    .macro SYS n
    trap #15
    .word \n
    .endm
    .text
    | 入口固定：+0 是主程式，+4 是 wake（bra.w 剛好 4 bytes）
    | Fixed entry points: +0 the main code, +4 wake (bra.w is exactly 4 bytes).
    bra.w install
| 在計時器中斷裡喚醒等事件的程式 / wakes an application that waits for events, from the timer interrupt
wake:
    movem.l %d0-%d2/%a0-%a1,-(%sp)
    SYS 0xA12F                  | EvtWakeup
    movem.l (%sp)+,%d0-%d2/%a0-%a1
    rts
| 步驟：找舊版、確認空間、用 ExgDBRead 寫入。先查空間才動手，免得刪了舊版又裝不下新的
| Steps: find an old version, check the space, then write with ExgDBRead. Space is checked first, so an
| old version is never deleted only to find that the new one does not fit.
install:
    movem.l %d0-%d7/%a0-%a6,-(%sp)
    lea PB,%a3                  | A5 要保持原值，系統靠它找目前的程式 / A5 must stay: the system finds the current app by it
    lea -44(%sp),%sp            | 0 暫存 / scratch, 4 LocalID, 8 needsReset, 12 名稱 / name
    move.l %sp,%a4
    clr.l (%a4)
    clr.l 4(%a4)
    clr.w 8(%a4)
    cmp.w #1,P_OP(%a3)
    beq refresh
    bhi export
    moveq #0,%d4                | 舊版佔用的空間會釋放 / space the old version gives back
    pea P_NAME(%a3)
    clr.w -(%sp)
    SYS 0xA045                  | DmFindDatabase
    addq.l #6,%sp
    btst #0,%d0                 | 偶數是 ROM 裡的 / even: in ROM
    beq 1f
    clr.l -(%sp)
    pea (%a4)
    clr.l -(%sp)
    move.l %d0,-(%sp)
    clr.w -(%sp)
    SYS 0xA048                  | DmDatabaseSize
    lea 18(%sp),%sp
    move.l (%a4),%d4
| 取得可用空間；MemCardInfo 不要的欄位都給 NULL / free bytes; every other MemCardInfo result is NULL
1:  clr.l (%a4)
    pea (%a4)
    clr.l -(%sp)
    clr.l -(%sp)
    clr.l -(%sp)
    clr.l -(%sp)
    clr.l -(%sp)
    clr.l -(%sp)
    clr.w -(%sp)
    SYS 0xA004                  | MemCardInfo
    lea 30(%sp),%sp
    add.l (%a4),%d4
    move.w #0xFFFF,%d0
    cmp.l P_NEED(%a3),%d4
    bcs 2f
    | ExgDBRead 會自己呼叫 read 取資料，遇到同名資料庫時呼叫 delete
    | ExgDBRead calls read for data, and delete when a database of that name exists.
    move.b #1,-(%sp)            | keepDates
    pea 8(%a4)
    clr.w -(%sp)
    pea 4(%a4)
    clr.l -(%sp)
    pea delete(%pc)
    pea read(%pc)
    SYS 0xA342                  | ExgDBRead
    lea 24(%sp),%sp
    tst.w %d0
    bne 2f
    tst.b 8(%a4)
    beq 2f
    move.w #0xFFFE,%d0          | 要重置 / needs a reset
| 共同的出口：回報結果，還原暫存器，回到原本的 TRAP / common exit: report, restore, return to the original TRAP
2:  move.w %d0,P_RES(%a3)
    lea 44(%sp),%sp
    movem.l (%sp)+,%d0-%d7/%a0-%a6
    rts
| D5 是資料庫總數，D6 是目前序號，D4 是目前的 LocalID / D5 number of databases, D6 index, D4 current LocalID
export:                         | 用 ExgDBWrite 送出 RAM 中每個資料庫 / every database in RAM, with ExgDBWrite
    clr.w -(%sp)
    SYS 0xA043                  | DmNumDatabases
    addq.l #2,%sp
    move.w %d0,%d5
    moveq #0,%d6
6:  moveq #0,%d0
    cmp.w %d5,%d6
    bcc 2b
    move.w %d6,-(%sp)
    clr.w -(%sp)
    SYS 0xA044                  | DmGetDatabase
    addq.l #4,%sp
    addq.w #1,%d6
    move.l %d0,%d4
    btst #0,%d0                 | 偶數是 ROM 裡的 / even: in ROM
    beq 6b
    moveq #9,%d3
7:  clr.l -(%sp)
    dbra %d3,7b
    pea 12(%a4)
    move.l %d4,-(%sp)
    clr.w -(%sp)
    SYS 0xA046                  | DmDatabaseInfo
    lea 50(%sp),%sp
    tst.w %d0
    bne 8f
    clr.w -(%sp)
    move.l %d4,-(%sp)
    pea 12(%a4)
    clr.l -(%sp)
    pea write(%pc)
    SYS 0xA343                  | ExgDBWrite
    lea 18(%sp),%sp
8:  move.w %d0,P_DBEND(%a3)
    bra 6b
| Err write(const void *data, UInt32 *size, void *user)
write:
    move.l 4(%sp),PB+P_DST
    move.l 8(%sp),%a0
    move.l (%a0),PB+P_LEN
    move.w PB+P_FLAG,%d0        | 主機寫不出去時非 0 / nonzero when the host cannot write
    rts
| 主畫面只在啟動時讀取程式清單。如果目前的程式就是它（creator 是 lnch），就讓它重新啟動一次
| The launcher reads its list only when it starts. If it is the current application (creator lnch), it is
| simply started again.
refresh:
    pea (%a4)                   | LocalID
    pea 8(%a4)                  | card
    SYS 0xA0AC                  | SysCurAppDatabase
    addq.l #8,%sp
    tst.w %d0
    bne 2b
    pea 4(%a4)                  | creator
    moveq #9,%d3
4:  clr.l -(%sp)
    dbra %d3,4b
    move.l (%a4),-(%sp)
    move.w 8(%a4),-(%sp)
    SYS 0xA046                  | DmDatabaseInfo
    lea 50(%sp),%sp
    tst.w %d0
    bne 2b
    cmp.l #0x6C6E6368,4(%a4)    | 'lnch'
    bne 5f
    clr.l -(%sp)
    clr.w -(%sp)
    move.l (%a4),-(%sp)
    move.w 8(%a4),-(%sp)
    SYS 0xA0A7                  | SysUIAppSwitch：切到自己 / switch to itself
    lea 12(%sp),%sp
5:  moveq #0,%d0
    bra 2b
| Err read(void *data, UInt32 *size, void *user)
| 寫 P_LEN 的瞬間，主機就把資料複製到 P_DST / the host copies to P_DST the moment P_LEN is written
read:
    move.l 4(%sp),PB+P_DST
    move.l 8(%sp),%a0
    move.l (%a0),PB+P_LEN
    move.l PB+P_LEN,(%a0)
    moveq #0,%d0
    rts
| Boolean delete(const char *name, UInt16 version, UInt16 card, LocalID id, void *user)
| 傳回 1 讓 ExgDBRead 繼續，0 則中止 / returning 1 lets ExgDBRead go on, 0 aborts it
delete:
    move.l 12(%sp),%d0
    btst #0,%d0
    beq 3f
    move.w 10(%sp),%d1
    move.l %d0,-(%sp)
    move.w %d1,-(%sp)
    SYS 0xA042                  | DmDeleteDatabase
    addq.l #6,%sp
    tst.w %d0
    beq 3f
    move.w #1,PB+P_FLAG
    moveq #0,%d0
    rts
3:  moveq #1,%d0
    rts
