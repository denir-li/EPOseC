/* SPDX-License-Identifier: GPL-2.0-or-later
 * 68EZ328 (Palm Vx 級) 機器模型 / 68EZ328 (Palm Vx class) machine model
 */
#ifndef PALM_H
#define PALM_H
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;

/* 按鍵位元，用在 palm_keys 的遮罩。HARD1 到 HARD4 是行事曆、通訊錄、待辦、記事本四顆按鍵，由左到右
 * Key bits for the palm_keys mask. HARD1..HARD4 are the four application buttons, left to right:
 * Date Book, Address, To Do, Memo Pad. */
#define KEY_HARD1 0x001
#define KEY_HARD2 0x002
#define KEY_HARD3 0x004
#define KEY_HARD4 0x008
#define KEY_UP    0x010
#define KEY_DOWN  0x020
#define KEY_POWER 0x040
#define KEY_CONTRAST 0x080

/* RAM、ROM 以 16 位元為單位存成主機 (little endian) 順序：byte 位址要 ^1。
 * RAM and ROM hold native little-endian halfwords, so byte addresses use ^1. */
/* 整台機器的狀態都在這一個結構裡，所以快照只要整塊複製。改動欄位會讓舊快照失效（見 fe.c 的 SNAPTAG）
 * The whole machine state lives in this one structure, so a snapshot is a plain copy. Changing the
 * fields invalidates old snapshots (see SNAPTAG in fe.c). */
typedef struct Palm {
    u8 *ram; u32 ramlim;        /* ramlim：CSA 致能前為 0 / 0 until chip select A is enabled */
    u8 *rom; u32 rommask, rombase;
    u32 ramsz;
    u32 hlevec, hlebad;         /* 已驗證、已排除的 TRAP #15 向量 / verified and rejected vectors */
    int booted;                 /* CSA 已致能 / chip select A enabled */
    u8 reg[0x1000];             /* 暫存器，big endian / registers, big endian */
    u32 sysclk;
    /* timer */
    /* 計時器的累加器：tacc 累積 sysclk 週期，tacc32 累積「週期 x 32768」；tper 是每次計數要多少個來源時脈
     * Timer accumulators: tacc counts sysclk cycles, tacc32 counts cycles x 32768; tper is the number of
     * source clocks per count. */
    u32 tacc, tper, trate;      /* trate: 1 = sysclk 計數, 0 = 32 kHz */
    u64 tacc32;
    u16 tstat_seen;
    /* rtc */
    /* rtcacc 累積到 sysclk 就是一秒；secs 是當天的秒數，日期另外放在 RTCDAY 暫存器
     * rtcacc reaches sysclk once a second; secs is the second of the day, the day itself is in RTCDAY. */
    u32 rtcacc, secs;
    /* keys */
    /* keys：目前按下的鍵；dedge：D 口已鎖存的上升緣
     * keys: keys held down now; dedge: latched rising edges on port D. */
    u16 keys; u8 dedge;
    /* pen + ADS7843 */
    /* 筆的位置（Palm 座標 160x220），與觸控晶片 ADS7843 的序列傳輸狀態：acmd 收到的指令、acnt 時脈計數、
     * aout 正在送出的位元、apendval 下一筆要送的結果、adcirq 筆中斷是否允許
     * Pen position (Palm coordinates, 160x220) and the serial state of the ADS7843 touch chip: acmd is the
     * command being received, acnt the clock count, aout the bits going out, apendval the next result and
     * adcirq whether the pen interrupt is enabled. */
    int pendown, penx, peny, adcirq;
    u8 acmd, acnt; u16 aout, apendval;
    u16 battery;
    /* stats */
    u64 cycles, idle;
    u32 unk;                    /* 未對映存取次數 / unmapped accesses */
    u8 lcd[160 * 40];           /* 上一格，用來找變更的行 / shadow for diffing */
    u16 lcdmode; u8 lcdpal;
} Palm;

extern Palm P;

/* 初始化並重置。ram 會清為 0；rom 會就地改寫（必要時挪位、補 0xFF、交換位元組）。
 * 傳回 0 成功，-1 不是 Palm ROM，-2 緩衝區太小，-3 RAM 大小不支援，-4 不支援的 ROM 位址
 * Initialises and resets. ram is cleared; rom is changed in place (moved if needed, padded with 0xFF,
 * byte-swapped). Returns 0 on success, -1 not a Palm ROM, -2 buffer too small, -3 RAM size not
 * supported, -4 ROM base address not supported. */
int  palm_init(u8 *ram, u32 ramsz, u8 *rom, u32 romlen, u32 rombuf);
/* 重置 CPU 和周邊，RAM 內容不變，等於按 Palm 背面的重置孔
 * Resets the CPU and peripherals but keeps RAM, like the reset hole on the back of a Palm. */
void palm_reset(void);
/* 執行指定數量的 68k 週期（不足一道指令時會略微超過）
 * Runs for the given number of 68k cycles; may overshoot by part of an instruction. */
int  palm_run(int cycles);      /* 回傳其中閒置的週期 / returns idle cycles */
/* 設定目前按住的鍵（KEY_* 的組合，0 為全部放開）
 * Sets the keys that are held down: a combination of KEY_*, 0 releases all. */
void palm_keys(u16 mask);
/* 筆的狀態；x 0..159，y 0..219，其中 160 以下是手寫區
 * Pen state; x is 0..159 and y 0..219, where y >= 160 is the Graffiti area. */
void palm_pen(int down, int x, int y);
/* Palm 是否關機（PLL 停止）；按鍵或 RTC 中斷可以喚醒
 * Whether the Palm is switched off (PLL stopped); a key or RTC interrupt wakes it. */
int  palm_asleep(void);
/* 轉成 160x160、每點一個 0..15 濃度；回傳變更範圍，沒變更時 *y0 > *y1
 * 160x160, one 0..15 darkness value per byte; empty range when unchanged */
int  palm_lcd(u8 *out160x160, int *y0, int *y1);

/* 68EZ328 暫存器存取，a 是 0xFFFFF000 起的位移；mask 指出哪些位元真的被寫入
 * 68EZ328 register access; a is the offset from 0xFFFFF000 and mask tells which bits are really written. */
u32  palm_ior(u32 a);           /* 16 位元 / word */
void palm_iow(u32 a, u32 v, u32 mask);
/* CPU 接受中斷時呼叫，傳回向量號碼 / called when the CPU takes an interrupt; returns the vector number */
int  palm_vector(int level);

/* 快照：cpu 為 CPU_STATE 個字 / snapshot; cpu holds CPU_STATE words */
#define CPU_STATE 32
void palm_save(Palm *p, u32 *cpu);
void palm_load(const Palm *p, const u32 *cpu);  /* RAM 由呼叫者載入 / the caller restores RAM */

/* 安裝 PRC／PDB。buf 會被改寫，容量至少 len+2，安裝完之前不可釋放。傳回 0 表示已排入
 * Install a PRC or PDB. buf is modified, needs room for len+2 and must stay until done. 0 = queued */
int  palm_install(u8 *buf, u32 len);
int  palm_install_refresh(void);         /* 目前在主畫面時重新整理，一樣用 poll 等結果 / refresh the launcher */
/* 匯出 RAM 中所有資料庫，每個都是 PDB／PRC 格式。sink 的 kind：0 = 資料、1 = 一個資料庫結束（n 為 Palm
 * OS 錯誤碼，0 成功）；傳回非 0 就中止。用 poll 等結果
 * Exports every database in RAM as PDB or PRC. kind 0 is data, 1 ends a database with n = Palm OS error
 * code; a nonzero return stops the export. Poll for the result. */
typedef int (*PalmSink)(void *arg, int kind, const u8 *d, u32 n);
int  palm_export(PalmSink sink, void *arg);
/* 所需的 ROM 緩衝區。head 至少 0x70 bytes；blank 是檔尾已知全為 0 或全為 0xFF 的長度
 * ROM buffer needed. head: at least 0x70 bytes; blank: bytes at the end known to be all 0 or all 0xFF */
u32  palm_rom_size(const u8 *head, u32 filelen, u32 blank);
int  palm_install_poll(int *result);    /* 0 無工作、1 等待、2 進行中、3 完成（result 有效，讀後歸零）*/
void palm_install_cancel(void);         /* 只取消還沒開始的 / only when not yet started */
void inst_reset(void);
#define INST_OK        0
#define INST_NEEDRESET 1                /* 裝好了，但要軟重置才生效 / installed, needs a soft reset */
#define INST_BADFILE  -1                /* 不是 Palm 資料庫 / not a Palm database */
#define INST_NOSPACE  -2
#define INST_INUSE    -3                /* 舊版使用中，無法覆蓋 / old version in use */
#define INST_RESET    -4                /* 途中重置 / reset meanwhile */
#define INST_BUSY     -5
/* 小於 -1000：Palm OS 錯誤碼的負值再減 1000 / Palm OS error code, negated, minus 1000 */

/* CPU 核心介面 / CPU core interface */
void cpu_save(u32 *s);
void cpu_load(const u32 *s);
void cpu_init(void);
void cpu_reset(void);
void cpu_map(void);             /* 記憶體對應改變 / memory map changed */
int  cpu_run(int cycles);
void cpu_irq(int level);
int  cpu_stopped(void);
u32  cpu_reg(int n);            /* 0-7 D, 8-15 A, 16 PC, 17 SR */
extern const char *cpu_name;
#endif
