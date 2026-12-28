/* SPDX-License-Identifier: GPL-2.0-or-later
 * 安裝 PRC／PDB：在 Palm 程式呼叫 EvtGetEvent 時插入 install68k.S，由 Palm OS 自己建立資料庫。
 * Installs PRC and PDB files: install68k.S is inserted where an application calls EvtGetEvent, so
 * Palm OS itself creates the database. */
#include "hle.h"
#include "install68k.h"
/* 視窗（1 KB）的配置：前 0x300 是 68k 程式，之後是參數區 PB，位移與 install68k.S 的 P_* 相同
 * Layout of the 1 KB window: 68k code in the first 0x300 bytes, then the parameter block PB, whose
 * offsets match the P_* names in install68k.S. */
#define PB 0x300
#define W(o) inst_win[(PB + (o)) >> 1]
#define L(o) (((u32)W(o) << 16) | W((o) + 2))
/* 狀態依序前進：IDLE（無工作）、PENDING（等 Palm 程式呼叫 EvtGetEvent）、RUNNING（68k 程式執行中）、
 * DONE（結果等著被讀走）
 * States, in order: IDLE, PENDING (waiting for the application to call EvtGetEvent), RUNNING (the 68k
 * code is executing) and DONE (the result waits to be read). */
#define IDLE 0
#define PENDING 1
#define RUNNING 2
#define DONE 3
static u16 win[WIN_SIZE / 2];
u16 *inst_win = win;
int inst_state;
/* 正在安裝的檔案、大小、已讀到的位置；ticks 用來計算叫醒的間隔
 * The file being installed, its size and read position; ticks spaces out the wake-ups. */
static u8 *data;
static u32 size, pos, ticks;
static int result;
static PalmSink sink;
static void *sink_arg;
typedef char code_fits[sizeof inst_code <= PB ? 1 : -1];

/* PRC／PDB 是 big endian / PRC and PDB files are big endian */
static u32 be16(const u8 *p) { return ((u32)p[0] << 8) | p[1]; }
static u32 be32(const u8 *p) { return (be16(p) << 16) | be16(p + 2); }
static void put32(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }

/* 檢查結構；Palm OS 3 只接受目錄後恰好空 2 bytes 的檔案，不是的話在這裡調整
 * Checks the structure. Palm OS 3 wants exactly 2 bytes after the entry list; other gaps are fixed here */
/* 檔案格式：78 bytes 標頭，接著每筆的目錄（資源 10 bytes、紀錄 8 bytes），再來是 appInfo、sortInfo
 * 和各筆內容。標頭 offset 32 的 bit0 表示資源檔（PRC），52 和 56 是 appInfo、sortInfo 的位置，
 * 76 是筆數
 * File format: a 78-byte header, an entry list (10 bytes per resource, 8 per record), then appInfo,
 * sortInfo and the contents. Bit 0 at offset 32 marks a resource file (PRC); offsets 52 and 56 locate
 * appInfo and sortInfo, 76 holds the number of entries. */
static int prepare(u8 *d, u32 *len) {
    u32 n, i, e, at, first, prev, res;
    if (*len < 78) return INST_BADFILE;
    for (i = 0; i < 32 && d[i]; i++) if (d[i] < 0x20) return INST_BADFILE;
    if (!i || i == 32) return INST_BADFILE;
    res = be16(d + 32) & 1; n = be16(d + 76); e = res ? 10 : 8;
    if (be32(d + 72)) return INST_BADFILE;             /* 多段目錄，實際上沒人用 / chained lists are never used */
    prev = at = 78 + n * e;
    if (at > *len) return INST_BADFILE;
    first = 0;
    for (i = 0; i < n + 2; i++) {                      /* appInfo、sortInfo、各筆資料 / then the records */
        u32 o = be32(i < 2 ? d + 52 + i * 4 : d + 78 + (i - 2) * e + (res ? 6 : 0));
        if (i < 2 && !o) continue;
        if (o < prev || o > *len) return INST_BADFILE;
        if (!first) first = o;
        prev = o;
    }
    /* 搬動內容使空隙剛好是 2 bytes，再把所有位移加上同樣的差值。往後搬時要從尾端開始，避免蓋掉還沒搬的
     * Move the contents so that the gap is exactly 2 bytes and add the same difference to every offset.
     * Moving up starts at the end, so nothing is overwritten before it has been copied. */
    if (first && first != at + 2) {
        u32 to = at + 2, cnt = *len - first, delta = to - first;
        if (to < first) for (i = 0; i < cnt; i++) d[to + i] = d[first + i];
        else for (i = cnt; i-- > 0; ) d[to + i] = d[first + i];
        d[at] = d[at + 1] = 0;
        for (i = 0; i < n + 2; i++) {
            u8 *p = i < 2 ? d + 52 + i * 4 : d + 78 + (i - 2) * e + (res ? 6 : 0);
            if (i >= 2 || be32(p)) put32(p, be32(p) + delta);
        }
        *len += delta;
    } else if (!first) {                               /* 沒有內容 / empty database */
        d[at] = d[at + 1] = 0; *len = at + 2;
    }
    return 0;
}
/* 把 68k 程式放進視窗並清空參數；每次都重放，不怕上次被改壞
 * Copies the 68k code into the window and clears the parameters; done afresh every time. */
static void start(u8 *d, u32 len) {
    u32 i;
    for (i = 0; i < WIN_SIZE / 2; i++) inst_win[i] = i < sizeof inst_code / 2 ? inst_code[i] : 0;
    data = d; size = len; ticks = 0; result = 0;
}
int palm_install(u8 *d, u32 len) {
    u32 i, need;
    int r;
    if (inst_state) return INST_BUSY;
    if ((r = prepare(d, &len))) return r;
    start(d, len);
    /* 名稱給 DmFindDatabase 查有沒有舊版 / the name lets DmFindDatabase look for an old version */
    for (i = 0; i < 32; i += 2) W(0x20 + i) = (u16)be16(d + i);
    need = len + be16(d + 76) * 16 + 4096;             /* 每筆的管理成本加餘裕 / per-record overhead plus slack */
    W(0) = (u16)(need >> 16); W(2) = (u16)need;
    inst_state = PENDING;
    return 0;
}
int palm_install_refresh(void) {
    if (inst_state) return INST_BUSY;
    start(0, 0);
    W(0x10) = 1;
    inst_state = PENDING;
    return 0;
}
int palm_export(PalmSink s, void *arg) {
    if (inst_state) return INST_BUSY;
    start(0, 0);
    sink = s; sink_arg = arg;
    W(0x10) = 2;
    inst_state = PENDING;
    return 0;
}
int palm_install_poll(int *r) {
    int s = inst_state;
    if (s == DONE) { *r = result; inst_state = IDLE; }
    return s;
}
void palm_install_cancel(void) { if (inst_state == PENDING) inst_state = IDLE; }
/* 重置時 68k 程式已經不在執行，要讓等結果的人知道 / after a reset the 68k code is gone; tell whoever waits */
void inst_reset(void) { if (inst_state == RUNNING) { result = INST_RESET; inst_state = DONE; } }

/* 傳回要跳去的位址，0 表示不插入 / where to go instead, or 0 */
/* 每次系統呼叫都會經過這裡（inst_state 為 PENDING 時）。選在 EvtGetEvent 插入，因為此時程式正要等
 * 待事件，手上沒有做到一半的工作，用的又是它自己的堆疊和 A5，資料庫函式可以安全呼叫
 * Called for every system call while PENDING. EvtGetEvent is the right moment: the application is about
 * to wait and has nothing half done, and its own stack and A5 are in place, so Data Manager calls are safe. */
u32 inst_hook(u32 sel, u32 sr) {
    if (sel == 0xA11D && !(sr & 0x700)) {              /* EvtGetEvent，非中斷中 / not in an interrupt */
        inst_state = RUNNING; pos = 0;
        return WIN_BASE;
    }
    /* 程式可能正睡在 EvtGetEvent 裡：在計時器中斷中叫醒它，約每 0.3 秒一次
     * The application may be asleep inside EvtGetEvent: wake it from the timer interrupt, about every 0.3 s */
    if (sel == 0xA0FB && !(ticks++ & 31)) return WIN_BASE + 4;
    return 0;
}
/* 68k 程式寫參數區時會進來，等於主機與 68k 之間的呼叫介面 / writes to the parameter block act as calls to the host */
void inst_write(u32 off, u32 v) {
    u32 o = off - PB, dst, n, i;
    if (off < PB || inst_state != RUNNING) return;
    inst_win[off >> 1] = (u16)v;
    if (o == 0x0A) {                                   /* 長度的低半字最後寫 / low half of the length comes last */
        dst = L(4); n = L(8);
        /* 匯出：資料可能在 RAM 或 ROM，所以經由 mem_r8 讀，分段交給 sink
         * Export: the data may be in RAM or ROM, so read it with mem_r8 and pass it on in pieces. */
        if (W(0x10) == 2) {
            u8 b[256];
            while (n && !W(0x0E)) {
                u32 k = n < sizeof b ? n : sizeof b;
                for (i = 0; i < k; i++) b[i] = (u8)mem_r8(dst + i);
                if (sink(sink_arg, 0, b, k)) W(0x0E) = 1;
                dst += k; n -= k;
            }
            return;
        }
        /* 安裝：把檔案的下一段放進 Palm 給的緩衝區，並回報實際長度
         * Install: copy the next piece of the file into the buffer Palm OS supplied and report the real length. */
        if (n > size - pos) n = size - pos;
        if (dst >= P.ramlim || n > P.ramlim - dst) n = 0;
        for (i = 0; i < n; i++) P.ram[(dst + i) ^ 1] = data[pos + i];
        pos += n;
        W(8) = (u16)(n >> 16); W(0x0A) = (u16)n;
    } else if (o == 0x12) {
        if (W(0x10) == 2 && sink(sink_arg, 1, 0, v)) W(0x0E) = 1;
    } else if (o == 0x0C) {
        result = v == 0 ? INST_OK : v == 0xFFFE ? INST_NEEDRESET : v == 0xFFFF ? INST_NOSPACE : -1000 - (int)v;
        if (W(0x0E)) result = W(0x10) == 2 ? INST_NOSPACE : INST_INUSE;
        else if (v == 0x0101 || v == 0x0102 || v == 0x0201) result = INST_NOSPACE;     /* memErr*, dmErrMemError */
        inst_state = DONE;
    }
}
