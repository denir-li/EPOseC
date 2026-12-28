/* SPDX-License-Identifier: GPL-2.0-or-later
 * 模擬器比真機慢，觸控軌跡若照主機時間送入，Palm OS 取到的點會太少，Graffiti 認不出。
 * 所以事件先排隊，再照模擬時間重播原本的間隔。
 * The emulator runs slower than a Palm, so a stroke fed in host time would give Palm OS too few
 * samples for Graffiti. Events are queued and replayed with their spacing in emulated time. */
#include "fe.h"
#include "palm.h"
#include "layout.h"

/* 佇列長度，筆的取樣約每秒 60 到 100 點，足夠好幾秒 / queue length: several seconds of pen samples */
#define QLEN 512
#define HOLD 60                             /* 落筆、提筆至少維持 / shortest pen press or lift, ms */
#define KEYHOLD 150                         /* 按鍵要過得了 Palm OS 的防彈跳 / long enough for key debounce */
#define FE_TIMEOUT -6
#define RTCDAY 0xB1A
#define MAGIC 0x314D5250u                   /* "PRM1" */
/* 存檔尾端的快照。tag 含結構大小，core 是 CPU 核心的字首：不同版本或不同核心的快照不會被誤用
 * Snapshot at the end of the file. tag includes the size and core the initial of the CPU core, so that a
 * snapshot from another version or core is never used. */
typedef struct { u32 tag, core; Palm p; u32 cpu[CPU_STATE]; } Snap;
typedef char snap_fits[sizeof(Snap) <= FE_EXT ? 1 : -1];
#define SNAPTAG (0x534E0100u + sizeof(Snap))    /* Palm 結構改變時自動失效 / changes with the layout */

typedef struct { u32 due; short x, y; u16 keys; u8 kind, down; } Ev;    /* kind 0 筆 pen, 1 鍵 keys */
static Ev q[QLEN];
static int head, count;
/* now 是模擬時間；last_due 是上一個事件排定的時間，last_t 是它的主機時間，全為毫秒
 * now is emulated time; last_due is when the previous event is due, last_t its host time; all in ms. */
static u32 now, last_due, last_t, romsum;
/* 落筆時記下主機座標與 Palm 座標的差，拖曳期間沿用，筆畫超出邊界也不會跳到另一區
 * The offset between host and Palm coordinates is fixed at pen down and kept while dragging, so that a
 * stroke that leaves its area does not jump into the other one. */
static int pen_on, pen_dx, pen_dy;
static const Layout *L;
static u8 lcd[160 * 160], fb[640 * 240];
/* 下次 fe_render 要傳回整個畫面 / the next fe_render reports the whole screen */
static int full;

unsigned int fe_blank(const unsigned char *t, unsigned int n) {
    u32 i;
    for (i = 0; i < n; i++) if (t[i] != t[0]) return 0;
    return t[0] == 0 || t[0] == 0xFF ? n : 0;
}
unsigned int fe_rombuf(const unsigned char *head, unsigned int len, unsigned int blank) {
    return palm_rom_size(head, len, blank);
}
/* ROM 的指紋只取前 128 KB，在 5mx 上才不會拖慢啟動 / only the first 128 KB are hashed, to keep the start quick */
int fe_init(unsigned char *ram, unsigned int ramsz, unsigned char *rom, unsigned int len, unsigned int rombuf, int screen_w) {
    u32 i, h = 2166136261u;
    int r;
    for (i = 0; i < len && i < 0x20000; i++) h = (h ^ rom[i]) * 16777619u;     /* 挪位前 / before it is moved */
    romsum = h ^ len;
    if ((r = palm_init(ram, ramsz, rom, len, rombuf))) return r;
    L = &layouts[screen_w >= 640 ? 0 : screen_w >= 480 ? 1 : 2];
    head = count = 0; now = last_due = last_t = 0; pen_on = 0; full = 1;
    layout_static(L, fb);
    for (i = 0; i < 160 * 160; i++) lcd[i] = 0;
    layout_screen(L, fb, lcd, 0, 159);
    return 0;
}
void fe_clock(unsigned int s) { P.secs = s % 86400; }

/* 把事件排入佇列。與前一個事件的間隔照主機時間，最多 1 秒，最少 min 毫秒
 * Queues an event, spaced from the previous one as in host time: at most 1 second, at least min ms. */
static void push(Ev *e, u32 t, int edge, u32 min) {
    u32 dt = t - last_t, due;
    if (dt > 1000) dt = 1000;
    if (dt < min) dt = min;
    due = last_due + dt;
    if ((int)(due - now) < 0) due = now;
    if (count == QLEN) return;
    if (count > QLEN - 16 && !edge) return;            /* 滿了先丟拖曳點 / drop drag points first */
    e->due = due;
    q[(head + count++) % QLEN] = *e;
    last_due = due; last_t = t;
}
static int clampi(int v, int hi) { return v < 0 ? 0 : v > hi ? hi : v; }
void fe_pen(int down, int hx, int hy, unsigned int t) {
    Ev e; int px, py, edge = down != pen_on;
    if (down && !pen_on) {                             /* 由落筆處決定是畫面還是手寫區 / area picked at pen down */
        if (!layout_touch(L, hx, hy, &px, &py)) return;
        pen_dx = hx - px; pen_dy = hy - py;
    }
    if (!down && !pen_on) return;
    e.kind = 0; e.down = (u8)down; e.keys = 0;
    e.x = (short)clampi(hx - pen_dx, 159); e.y = (short)clampi(hy - pen_dy, 219);
    pen_on = down;
    push(&e, t, edge, edge ? HOLD : 0);
}
void fe_keys(unsigned int mask, unsigned int t) {
    Ev e;
    e.kind = 1; e.keys = (u16)mask; e.down = 0; e.x = e.y = 0;
    push(&e, t, 1, KEYHOLD);
}
void fe_release(void) {
    head = count = 0; pen_on = 0;
    palm_pen(0, 0, 0); palm_keys(0);
}
int fe_busy(void) { return count; }
/* 推進 ms 毫秒的模擬時間，途中到期的事件準時送出 / advances emulated time, delivering events exactly when due */
void fe_step(int ms) {
    while (ms > 0 || (count && (int)(q[head].due - now) <= 0)) {
        int s = ms;
        while (count && (int)(q[head].due - now) <= 0) {
            Ev *e = &q[head];
            if (e->kind) palm_keys(e->keys); else palm_pen(e->down, e->x, e->y);
            head = (head + 1) % QLEN; count--;
        }
        if (ms <= 0) break;
        if (count && (int)(q[head].due - now) < s) s = (int)(q[head].due - now);
        palm_run((int)(P.sysclk / 1000) * s);
        now += s; ms -= s;
    }
}
int fe_render(int *x0, int *y0, int *x1, int *y1) {
    int a, b;
    palm_lcd(lcd, &a, &b);
    if (b >= a) layout_screen(L, fb, lcd, a, b);
    if (full) { full = 0; *x0 = *y0 = 0; *x1 = L->w; *y1 = L->h; return 1; }
    if (b < a) return 0;
    *x0 = L->sx; *x1 = L->sx + 160; *y0 = L->sy + a; *y1 = L->sy + b + 1;
    return 1;
}
const unsigned char *fe_screen(int *w, int *h) { *w = L->w; *h = L->h; return fb; }
int fe_asleep(void) { return palm_asleep(); }
void fe_reset(void) { fe_release(); palm_reset(); full = 1; }
/* 跑到安裝或匯出有結果為止，最多 turns 圈 / runs until an install or export has a result, at most turns rounds */
static int inst_wait(void (*tick)(void *), void *arg, int turns) {
    int i, r = FE_TIMEOUT;
    for (i = 0; i < turns; i++) {                      /* 一圈 20 ms 模擬時間 / one turn is 20 emulated ms */
        palm_run((int)(P.sysclk / 1000) * 20); now += 20;
        if (tick) tick(arg);
        if (palm_install_poll(&r) == 3) return r;
    }
    palm_install_cancel();
    if (palm_install_poll(&r)) { palm_reset(); palm_install_poll(&r); full = 1; }    /* 卡在半途：重置 / stuck halfway */
    return FE_TIMEOUT;
}
/* Palm 關機時沒有程式在執行，安裝前要先按電源鍵 / nothing runs while the Palm is off, so press the power key first */
static void wake(void) {
    if (!palm_asleep()) return;
    palm_keys(KEY_POWER); palm_run((int)(P.sysclk / 1000) * KEYHOLD);
    palm_keys(0); palm_run((int)(P.sysclk / 1000) * KEYHOLD);
}
int fe_install(unsigned char *buf, unsigned int len, void (*tick)(void *), void *arg) {
    int r;
    fe_release(); wake();
    if ((r = palm_install(buf, len))) return r;
    return inst_wait(tick, arg, 3000);
}
void fe_install_done(void (*tick)(void *), void *arg) {
    if (!palm_install_refresh()) inst_wait(tick, arg, 3000);
}
/* 先點 APP 按鈕回主畫面並等 4 秒，讓原本的程式寫回資料並關閉資料庫
 * Tap the APP button and give it 4 seconds, so that the running application writes its data and closes its
 * databases. */
int fe_export(int (*sink)(void *, int, const unsigned char *, unsigned int), void *sarg, void (*tick)(void *), void *arg) {
    int i;
    fe_release(); wake();
    palm_pen(1, 14, 175); palm_run((int)(P.sysclk / 1000) * HOLD);     /* APP：讓程式存好資料 / the app closes its files */
    palm_pen(0, 14, 175);
    for (i = 0; i < 200; i++) { palm_run((int)(P.sysclk / 1000) * 20); now += 20; if (tick) tick(arg); }
    if ((i = palm_export(sink, sarg))) return i;
    return inst_wait(tick, arg, 30000);
}
/* 比對名稱開頭 32 bytes / compares the 32-byte name at the start */
int fe_import_skip(const unsigned char *d) {
    static const char *const no[] = { "Unsaved Preferences", "psysLaunchDB" };
    u32 i, k;
    for (i = 0; i < 2; i++) {
        for (k = 0; k < 31 && no[i][k] && d[k] == (u8)no[i][k]; k++) ;
        if (!no[i][k] && !d[k]) return 1;
    }
    return 0;
}
/* CPU 停在 STOP 表示沒有做到一半的工作，此時存檔最安全；2 秒內等不到也照樣存，快照仍是一致的
 * A CPU in STOP has nothing half done, the best time to save. If that does not happen within 2 seconds the
 * snapshot is taken anyway; it is consistent either way. */
int fe_settle(void) {
    int i;
    fe_release();
    for (i = 0; i < 200; i++) { palm_run((int)(P.sysclk / 100)); now += 10; if (i >= 10 && cpu_stopped()) return 1; }
    return 0;
}
void fe_state_fill(FeState *s, unsigned int hostday) {
    s->magic = MAGIC; s->ramsz = P.ramsz; s->romsum = romsum; s->hostday = hostday;
    s->rtcday = ((P.reg[RTCDAY] << 8) | P.reg[RTCDAY + 1]) & 511;
}
unsigned int fe_state_size(const FeState *s) {
    u32 n = s->ramsz;
    return s->magic == MAGIC && n >= FE_RAMMIN && n <= FE_RAMMAX && !(n & (n - 1)) ? n : 0;
}
unsigned int fe_state_check(const FeState *s) {
    u32 n = fe_state_size(s);
    return n <= P.ramsz && s->romsum == romsum ? n : 0;
}
void fe_snapshot(void *ext) {
    Snap *n = (Snap *)ext;
    u32 i;
    for (i = 0; i < FE_EXT; i++) ((u8 *)ext)[i] = 0;
    n->tag = SNAPTAG; n->core = (u32)cpu_name[0];
    palm_save(&n->p, n->cpu);
}
/* RTCDAY 只有 9 位元，所以日期以 512 天為一輪 / RTCDAY has only 9 bits, so days wrap at 512 */
int fe_state_apply(const FeState *s, const void *ext, unsigned int hostday) {
    const Snap *n = (const Snap *)ext;
    u32 d = s->rtcday, secs = P.secs;
    int resumed = n && s->ramsz == P.ramsz && n->tag == SNAPTAG && n->core == (u32)cpu_name[0];
    if (resumed) { palm_load(&n->p, n->cpu); P.secs = secs; full = 1; }
    if (hostday > s->hostday) d += hostday - s->hostday;
    d &= 511;
    P.reg[RTCDAY] = (u8)(d >> 8); P.reg[RTCDAY + 1] = (u8)d;
    return resumed;
}
