/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "layout.h"
#include "../rom/font.h"
const Layout layouts[3] = {
    { "5mx",    640, 240, 240, 5, 240, 172 },      /* 1:1，手寫區在下 / Graffiti below */
    { "revo",   480, 160,  80, 0, 244,  50 },      /* 高度剛好 160 / exact fit in height */
    { "osaris", 320, 200,   0, 20, 160, 70 } };    /* 寬度剛好 160+160 / exact fit in width */
/* 畫一點，超出範圍就忽略 / one pixel, clipped */
static void set(const Layout *l, u8 *fb, int x, int y, int v) { if (x >= 0 && y >= 0 && x < l->w && y < l->h) fb[y * l->w + x] = (u8)v; }
/* 空心方框；高度 1 時就是橫線 / hollow box; a height of 1 gives a line */
static void box(const Layout *l, u8 *fb, int x, int y, int w, int h, int v) {
    int i; for (i = 0; i < w; i++) { set(l, fb, x + i, y, v); set(l, fb, x + i, y + h - 1, v); }
    for (i = 0; i < h; i++) { set(l, fb, x, y + i, v); set(l, fb, x + w - 1, y + i, v); }
}
/* 以 cx 為中心寫一行 5x7 字，字型只有大寫、數字和少數符號
 * Text in the 5x7 font, centred on cx; the font has capitals, digits and a few symbols only. */
static void word(const Layout *l, u8 *fb, int cx, int y, const char *s, int v) {
    int n = 0, i, j; while (s[n]) n++;
    for (cx -= n * 3; *s; s++, cx += 6) for (j = 0; j < 7; j++) for (i = 0; i < 5; i++)
        if (font[*s - 32][j] & (0x80 >> i)) set(l, fb, cx + i, y + j, v);
}
void layout_static(const Layout *l, u8 *fb) {
    int i, x = l->gx, y = l->gy;
    /* 背景用淺灰，才看得出 Palm 畫面的邊界 / light grey, so that the edge of the Palm screen shows */
    for (i = 0; i < l->w * l->h; i++) fb[i] = 4;
    for (i = 0; i < 160 * 60; i++) set(l, fb, x + i % 160, y + i / 160, 0);
    box(l, fb, x, y, 160, 60, 10);
    box(l, fb, x + 27, y, 106, 60, 10);            /* 手寫區 / writing area */
    for (i = 4; i < 56; i += 3) set(l, fb, x + 27 + 62, y + i, 8);   /* 字母｜數字 */
    box(l, fb, x, y + 30, 28, 1, 10); box(l, fb, x + 132, y + 30, 28, 1, 10);
    word(l, fb, x + 14, y + 11, "APP", 15); word(l, fb, x + 14, y + 41, "MENU", 15);
    word(l, fb, x + 147, y + 11, "CALC", 15); word(l, fb, x + 147, y + 41, "FIND", 15);
    word(l, fb, x + 58, y + 50, "ABC", 6); word(l, fb, x + 111, y + 50, "123", 6);
}
void layout_screen(const Layout *l, u8 *fb, const u8 *lcd, int y0, int y1) {
    int x, y;
    for (y = y0; y <= y1; y++) { u8 *d = fb + (l->sy + y) * l->w + l->sx; const u8 *s = lcd + y * 160; for (x = 0; x < 160; x++) d[x] = s[x]; }
}
int layout_touch(const Layout *l, int hx, int hy, int *px, int *py) {
    int x = hx - l->sx, y = hy - l->sy;
    /* 先試畫面，再試手寫區；後者接在畫面下方，所以 y 加 160
     * Try the screen, then the Graffiti area, which continues below the screen: y + 160. */
    if (x >= 0 && x < 160 && y >= 0 && y < 160) { *px = x; *py = y; return 1; }
    x = hx - l->gx; y = hy - l->gy;
    if (x >= 0 && x < 160 && y >= 0 && y < 60) { *px = x; *py = y + 160; return 1; }
    return 0;
}
