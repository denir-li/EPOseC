/* SPDX-License-Identifier: GPL-2.0-or-later
 * 前端中與 EPOC 無關的部分：輸入佇列、畫面、RAM 存檔標頭
 * The part of the front end that is free of EPOC calls: input queue, screen, RAM file header */
#ifndef FE_H
#define FE_H
#ifdef __cplusplus
extern "C" {
#endif
/* 模擬的 Palm 記憶體，可為 2、4、8 MB / emulated Palm RAM: 2, 4 or 8 MB */
#define FE_RAMMIN 0x200000
#define FE_RAMMAX 0x800000
#define FE_ROMMAX 0x800000
/* PALM.RAM 的標頭。romsum 認出是哪顆 ROM 的記憶體；hostday、rtcday 是存檔當天的日期，
 * 下次啟動時補上經過的天數
 * Header of PALM.RAM. romsum tells which ROM the memory belongs to; hostday and rtcday are the dates when
 * it was saved, so that the days gone by can be added at the next start. */
typedef struct {
    unsigned int magic, ramsz, romsum, hostday, rtcday;
} FeState;
#define FE_EXT 0x4000                       /* 快照區大小 / size of the snapshot area */
/* ram: ramsz bytes；rom: rombuf bytes，前 romlen 是檔案內容。0 = 成功 / 0 on success */
int  fe_init(unsigned char *ram, unsigned int ramsz, unsigned char *rom, unsigned int romlen, unsigned int rombuf, int screen_w);
/* ROM 緩衝區大小；head 是檔案開頭 FE_HEAD bytes，tail 是最後 FE_TAIL bytes（空白時可少用一半）
 * size of the ROM buffer; head and tail are the first FE_HEAD and last FE_TAIL bytes of the file */
#define FE_HEAD 0x100
#define FE_TAIL 0x8000
unsigned int fe_blank(const unsigned char *tail, unsigned int n);   /* tail 整段空白時傳回 n，否則 0 / n when blank */
unsigned int fe_rombuf(const unsigned char *head, unsigned int filelen, unsigned int blank);
void fe_clock(unsigned int secs_of_day);        /* 設定 Palm 時鐘 / set the Palm time of day */
/* 主機時間的觸控與按鍵，t_ms 為事件發生時間 / host pen and keys; t_ms is when they happened */
void fe_pen(int down, int hx, int hy, unsigned int t_ms);
void fe_keys(unsigned int mask, unsigned int t_ms);
void fe_release(void);                          /* 放開所有東西 / let go of everything */
int  fe_busy(void);                             /* 佇列中還有事件 / events still queued */
void fe_step(int ms);                           /* 跑 ms 的模擬時間 / emulate that long */
/* 更新畫面，傳回改變的矩形；沒改變時傳回 0 / returns 0 when nothing changed */
int  fe_render(int *x0, int *y0, int *x1, int *y1);
const unsigned char *fe_screen(int *w, int *h); /* 一點一 byte，0 白 15 黑 / 0 white, 15 black */
int  fe_asleep(void);
void fe_reset(void);                            /* 軟重置，資料保留 / soft reset, data is kept */
/* 安裝 PRC／PDB，同步執行：跑到裝完才回來，期間筆和按鍵先排著。buf 會被改寫，容量至少 len+2。
 * 傳回 palm.h 的 INST_*；tick 每 20 ms 模擬時間呼叫一次，用來更新畫面
 * Installs a PRC or PDB and returns when done; pen and keys wait in the queue. buf is modified and needs
 * room for len+2. Returns INST_* from palm.h; tick is called every 20 emulated ms to refresh the screen */
int  fe_install(unsigned char *buf, unsigned int len, void (*tick)(void *), void *arg);
void fe_install_done(void (*tick)(void *), void *arg);  /* 一批裝完後呼叫，更新主畫面 / call after a batch */
/* 匯出 RAM 中所有資料庫，換記憶體大小時用。會先回到主畫面。sink 見 PalmSink，傳回 0 = 全部成功
 * Exports every database in RAM, to change the memory size. Goes to the launcher first. 0 = all done */
int  fe_export(int (*sink)(void *, int, const unsigned char *, unsigned int), void *sarg, void (*tick)(void *), void *arg);
int  fe_import_skip(const unsigned char *pdb);  /* 新機器會自己建立、不必搬的 / made anew by the system */
int  fe_settle(void);                           /* 存檔前跑到 CPU 閒置 / run until the CPU is idle */
void fe_state_fill(FeState *s, unsigned int hostday);
/* 傳回檔案中 RAM 的位元組數，0 表示檔案不可用；比目前設定大時不能載入
 * RAM bytes held by the file, 0 when unusable; a file larger than the current RAM cannot be loaded */
unsigned int fe_state_size(const FeState *s);   /* 不看 ROM，fe_init 前就能用 / ignores the ROM, usable before fe_init */
unsigned int fe_state_check(const FeState *s);
/* 檔案內容依序為 FeState、ramsz 位元組的 RAM、FE_EXT 位元組的快照
 * The file is FeState, ramsz bytes of RAM, then FE_EXT bytes of snapshot */
void fe_snapshot(void *ext);                    /* 寫出 FE_EXT 位元組 / writes FE_EXT bytes */
/* RAM 已載入後呼叫。快照可用時直接接續並傳回 1；ext 為 0 或不相符時照常開機（資料仍在）並傳回 0
 * Call after RAM is loaded: 1 = resumed from the snapshot, 0 = boots normally with the data kept */
int  fe_state_apply(const FeState *s, const void *ext, unsigned int hostday);
#ifdef __cplusplus
}
#endif
#endif
