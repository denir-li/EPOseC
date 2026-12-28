/* SPDX-License-Identifier: GPL-2.0-or-later
 * 測速程式的核心，不含 EPOC 呼叫，所以也能在電腦上測
 * Core of the speed test, free of EPOC calls so that it can be tested on a PC */
#ifndef SPDCORE_H
#define SPDCORE_H
#ifdef __cplusplus
extern "C" {
#endif
#define SPD_BUF 0x400000                /* 需要的記憶體：RAM 2 MB ＋ ROM 2 MB */
#define SPD_HZ 64                       /* spd_ticks 每秒次數 / ticks a second */
/* 外殼要提供 / supplied by the shell */
extern unsigned int spd_ticks(void);
extern void spd_line(const char *text);         /* 輸出一行（螢幕與檔案）/ one line of output */
extern void spd_screen(const unsigned char *lcd); /* 160x160，每點 0..15 */
extern int  spd_poll(void);                     /* 非 0 表示使用者要中止 / nonzero: stop */
/* buf 至少 SPD_BUF；rom 為 0 時只跑合成測試，否則 rom 已放在 buf+2 MB
 * With romlen 0 only the synthetic tests run; otherwise the ROM is already at buf + 2 MB */
void spd_hardware(unsigned char *buf);
void spd_synthetic(unsigned char *buf);
void spd_palmos(unsigned char *buf, unsigned int romlen);
#ifdef __cplusplus
}
#endif
#endif
