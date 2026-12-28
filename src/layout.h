/* SPDX-License-Identifier: GPL-2.0-or-later
 * 把 Palm 的 160x160 畫面和手寫區排進各機種的螢幕
 * Places the 160x160 Palm screen and Graffiti area on each EPOC screen */
#ifndef LAYOUT_H
#define LAYOUT_H
#include "palm.h"
/* sx、sy：Palm 畫面左上角；gx、gy：手寫區左上角，都是主機螢幕座標。w 不可超過 640、h 不可超過 240
 * sx, sy: top left of the Palm screen; gx, gy: of the Graffiti area, in host coordinates. Limits: w 640, h 240. */
typedef struct { const char *name; int w, h, sx, sy, gx, gy; } Layout;   /* s: 畫面, g: 手寫區 160x60 */
extern const Layout layouts[3];
/* 畫不會變的部分：底色、手寫區與四個按鈕 / draws what never changes: background, Graffiti area, four buttons */
void layout_static(const Layout *l, u8 *fb);                    /* fb：一點一 byte，0 白 15 黑 */
/* 把 Palm 畫面的第 y0 到 y1 行複製到定位 / copies Palm rows y0..y1 into place */
void layout_screen(const Layout *l, u8 *fb, const u8 *lcd, int y0, int y1);
/* 兩個區域以外傳回 0 / returns 0 outside both areas */
int  layout_touch(const Layout *l, int hx, int hy, int *px, int *py);  /* 主機座標 -> Palm 160x220 */
#endif
