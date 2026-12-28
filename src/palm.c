/* SPDX-License-Identifier: GPL-2.0-or-later
 * 68EZ328 (Palm Vx 級) 機器模型。暫存器行為參考 POSE / CloudpilotEmu 與 Mu 的公開原始碼。
 * 68EZ328 (Palm Vx class) model. Register behaviour was checked against the
 * public POSE / CloudpilotEmu and Mu sources; the code here is a new, small one.
 */
#include "palm.h"
#include "mem.h"
extern int inst_state;

Palm P;

/* 暫存器陣列照 68k 的 big endian 存放 / the register array is kept big endian, as the 68k sees it */
#define R8(a)    (P.reg[a])
#define R16(a)   ((u32)((P.reg[a] << 8) | P.reg[(a) + 1]))
#define R32(a)   ((R16(a) << 16) | R16((a) + 2))
/* 用函式而非巨集，參數才不會重複計算 / a function, so arguments are evaluated once */
static __inline void W16(u32 a, u32 v) { P.reg[a] = (u8)(v >> 8); P.reg[a + 1] = (u8)v; }

/* 暫存器位移 / register offsets */
/* CSGBA/CSA：晶片選擇的位址與致能；PLL：時脈；IVR：向量基底；ICR、IMR、ISR、IPR：中斷控制、遮罩、
 * 狀態、等待；PD..PG：I/O 埠；T*：計時器；SPIM：接觸控晶片的 SPI；U*：UART；RTC*、DAYALM：時鐘
 * CSGBA/CSA: chip select base and enable; PLL: clock; IVR: vector base; ICR, IMR, ISR, IPR: interrupt
 * control, mask, status, pending; PD..PG: I/O ports; T*: timer; SPIM: SPI to the touch chip; U*: UART;
 * RTC*, DAYALM: clock. */
#define CSGBA 0x100
#define CSA   0x110
#define PLLCR 0x200
#define PLLFSR 0x202
#define IVR   0x300
#define ICR   0x302
#define IMR_H 0x304
#define IMR_L 0x306
#define ISR_H 0x30C
#define ISR_L 0x30E
#define IPR_H 0x310
#define IPR_L 0x312
#define PD    0x418
#define PE    0x420
#define PF    0x428
#define PG    0x430
#define TCTL  0x600
#define TPRER 0x602
#define TCMP  0x604
#define TCN   0x608
#define TSTAT 0x60A
#define SPIMD 0x800
#define SPIMC 0x802
#define UCTL  0x900
#define URX   0x904
#define UTX   0x906
#define RTCHMS 0xB00
#define RTCALM 0xB04
#define RTCCTL 0xB0C
#define RTCIS  0xB0E
#define RTCIE  0xB10
#define RTCDAY 0xB1A
#define DAYALM 0xB1C

/* 中斷來源的位元：IL_ 在低半字，IH_ 在高半字 / interrupt source bits: IL_ in the low half, IH_ in the high half */
#define IL_SPIM 0x0001
#define IL_TMR  0x0002
#define IL_UART 0x0004
#define IL_RTC  0x0010
#define IL_KBD  0x0040
#define IH_PEN  0x0010

/* 由 IPR 和 IMR 算出 ISR，並把最高的中斷等級交給 CPU。各來源的等級由 68EZ328 固定：
 * NMI 7；IRQ6、計時器 6；筆 5；SPI、UART、RTC、鍵盤 4；外部 IRQ3 到 IRQ1 依序 3、2、1
 * Derives ISR from IPR and IMR and passes the highest level to the CPU. Levels are fixed by the chip:
 * NMI 7; IRQ6 and timer 6; pen 5; SPI, UART, RTC, keyboard 4; external IRQ3..IRQ1 are 3, 2, 1. */
static void irq_update(void) {
    u32 h = R16(IPR_H) & ~R16(IMR_H), l = R16(IPR_L) & ~R16(IMR_L);
    int lv = 0;
    W16(ISR_H, h); W16(ISR_L, l);
    if (h & 0x80) lv = 7;
    else if ((h & 0x08) || (l & 0x82)) lv = 6;
    else if (h & IH_PEN) lv = 5;
    else if ((l & 0x0F5D) || (h & 0x40)) lv = 4;
    else if (h & 4) lv = 3;
    else if (h & 2) lv = 2;
    else if (h & 1) lv = 1;
    cpu_irq(lv);
}
/* 設定或清除一個等待中的來源，並重算中斷 / sets or clears one pending source, then recomputes */
static void pend(u32 reg, u32 bit, int on) {
    u32 v = R16(reg), n = on ? (v | bit) : (v & ~bit);
    W16(reg, n);
    irq_update();
}
int palm_vector(int level) {
    if (palm_asleep()) R8(PLLCR + 1) &= ~8;          /* 中斷喚醒 PLL / wake the PLL */
    /* IVR 還沒設定時，68EZ328 用未初始化中斷向量 15 / before IVR is set, the chip uses vector 15 (uninitialised) */
    return R8(IVR) ? ((R8(IVR) & 0xF8) | level) : 15;
}
int palm_asleep(void) { return (R8(PLLCR + 1) & 8) != 0; }

/* ---- 計時器 / timer ---- */
/* PLL 以 32768 Hz 石英為基準：VCO = 32768 x (14 x (P+1) + Q + 1)，P、Q 來自 PLLFSR；
 * 再依 PLLCR 的預除與 sysclk 選擇往下除。重置時 VCO 是 16.58 MHz，預除後為一半
 * The PLL multiplies the 32768 Hz crystal: VCO = 32768 x (14 x (P+1) + Q + 1), P and Q from PLLFSR,
 * then divided by the prescaler and sysclk selection in PLLCR. After reset the VCO runs at 16.58 MHz
 * and the prescaler halves it. */
static void clock_update(void) {
    static const u8 sh[8] = { 1, 2, 3, 4, 0, 0, 0, 0 };
    u32 f = R16(PLLFSR), c = R16(PLLCR);
    P.sysclk = 32768u * (14 * ((f & 255) + 1) + ((f >> 8) & 15) + 1);
    if (c & 0x20) P.sysclk >>= 1;
    P.sysclk >>= sh[(c >> 8) & 7];
}
/* TCTL 的 bit0 是致能，bit1..3 選來源：1 = sysclk，2 = sysclk/16，4 以上 = 32768 Hz
 * TCTL bit 0 enables; bits 1..3 select the source: 1 = sysclk, 2 = sysclk/16, 4 and up = 32768 Hz. */
static void timer_setup(void) {
    u32 src = (R16(TCTL) >> 1) & 7, pre = (R16(TPRER) & 255) + 1;
    P.trate = 0; P.tper = 0;
    if (!(R16(TCTL) & 1)) return;
    if (src == 1) { P.trate = 1; P.tper = pre; }
    else if (src == 2) { P.trate = 1; P.tper = pre * 16; }
    else if (src & 4) P.tper = pre;                    /* 32768 Hz / pre */
}
/* 讓計時器前進 cyc 個 sysclk 週期。到達 TCMP 時設旗標並發中斷；不是 free-run 模式就歸零重數
 * Advances the timer by cyc sysclk cycles. On reaching TCMP it sets the flag and interrupts, and starts
 * over unless it is in free-run mode. */
static void timer_advance(u32 cyc) {
    u32 t, cnt, cmp;
    if (!P.tper || palm_asleep()) return;
    if (P.trate) {
        P.tacc += cyc;
        if (P.tacc < P.tper) return;
        t = P.tacc / P.tper; P.tacc -= t * P.tper;
    } else {
        /* sysclk 與 32 kHz 沒有整數倍關係，兩邊都乘上對方的頻率，用整數比較就沒有累積誤差
         * sysclk is no multiple of 32 kHz; scaling both sides keeps this in integers, with no drift. */
        u64 per = (u64)P.sysclk * P.tper;
        P.tacc32 += (u64)cyc << 15;
        if (P.tacc32 < per) return;
        for (t = 0; P.tacc32 >= per; t++) P.tacc32 -= per;
    }
    cnt = R16(TCN) + t; cmp = R16(TCMP);
    if (cnt >= cmp) {
        W16(TSTAT, R16(TSTAT) | 1);
        if (!(R16(TCTL) & 0x100)) cnt = cmp ? (cnt - cmp) % cmp : 0;
        W16(TCN, cnt);
        if (R16(TCTL) & 0x10) pend(IPR_L, IL_TMR, 1);
    } else W16(TCN, cnt);
}
static u32 timer_next(void) {                          /* 距下次比對的週期 / cycles to next match */
    u32 d;
    if (!P.tper || palm_asleep() || !(R16(TCTL) & 0x10)) return 0x7FFFFFFF;
    d = (R16(TCMP) - R16(TCN)) & 0xFFFF; if (!d) d = 1;
    if (P.trate) { d = d * P.tper - P.tacc; return d ? d : 1; }
    { u64 n = (((u64)P.sysclk * P.tper * d - P.tacc32) >> 15) + 1; return n > 0x7FFFFFFF ? 0x7FFFFFFF : (u32)n; }
}

/* ---- RTC ---- */
/* RTC 中斷 = 時鐘有開，且有任一個已致能的狀態位元 / clock on and any enabled status bit set */
static void rtc_irq(void) { pend(IPR_L, IL_RTC, (R16(RTCCTL) & 0x80) && (R16(RTCIS) & R16(RTCIE) & 0x1F)); }
/* 每過一秒呼叫一次。RTCIS 位元：0x10 每秒、0x08 換日、0x04 鬧鐘、0x02 每分鐘
 * Called once a second. RTCIS bits: 0x10 every second, 0x08 midnight, 0x04 alarm, 0x02 every minute. */
static void rtc_second(void) {
    u32 s, st = 0x10, hms;
    if (++P.secs >= 86400) { P.secs = 0; st |= 8; W16(RTCDAY, (R16(RTCDAY) + 1) & 511); }
    s = P.secs % 60;
    if (!s) st |= 2;
    hms = ((P.secs / 3600) << 24) | ((P.secs / 60 % 60) << 16) | s;
    if (hms == (R32(RTCALM) & 0x1F3F003F)) st |= 4;
    W16(RTCIS, R16(RTCIS) | st);
    rtc_irq();
}

/* ---- 按鍵與 Port D / keys and port D ---- */
/* 按鍵是 3 列 x 4 行的矩陣：F 口 bit4..6 拉低選列，D 口 bit0..3 讀行。這是 Palm Vx 的接線
 * Keys form a 3 x 4 matrix: port F bits 4..6 driven low select rows, port D bits 0..3 read columns.
 * This is the wiring of the Palm Vx. */
static u32 key_cols(void) {
    static const u16 m[3][4] = {
        { KEY_HARD1, KEY_HARD2, KEY_HARD3, KEY_HARD4 },
        { KEY_UP, KEY_DOWN, 0, 0 }, { KEY_POWER, KEY_CONTRAST, KEY_HARD2, 0 } };
    u32 r, c, v = 0;
    for (r = 0; r < 3; r++)
        if ((R8(PF) & (0x10 << r)) && !(R8(PF + 1) & (0x10 << r)))
            for (c = 0; c < 4; c++) if (P.keys & m[r][c]) v |= 1 << c;
    return v;
}
static u32 portd_in(void) {
    /* G2 拉低時 D 口送出硬體代號 (Palm Vx = 0xB000) / hardware ID while G2 is driven low */
    if ((R8(PG) & 4) && !(R8(PG + 1) & 4) && !(R8(PG + 2) & 4) && (R8(PG + 3) & 4)) return 0xF4;
    return key_cols() | 0x80;                          /* 0x80：電源正常 / power good */
}
/* D 口低 4 位元各有一個中斷（INT0..3），可選準位或邊緣觸發與極性；另外所有位元合成一個鍵盤中斷。
 * 關機時邊緣觸發不能用，只有準位能喚醒，和真機一樣
 * The low four bits of port D each have an interrupt (INT0..3), level or edge, with selectable polarity;
 * all bits together also form the keyboard interrupt. While asleep only level triggering wakes the chip,
 * as on real hardware. */
static void portd_irq(void) {
    u32 d = portd_in(), pol = R8(PD + 4), en = R8(PD + 5), edge = R8(PD + 7), n, l;
    n  = ~edge & ((d & pol) | (~d & ~pol));
    n |= edge & P.dedge & pol & (palm_asleep() ? 0xF0 : 0xFF);
    n &= en & ~(u32)R8(PD) & 0x0F;
    l = R16(IPR_L) & ~(0x0F00u | IL_KBD);
    if (d & ~(u32)R8(PD) & R8(PD + 6)) l |= IL_KBD;
    W16(IPR_L, l | (n << 8));
    irq_update();
}
/* 只有新出現的行才算上升緣 / only columns that newly appear count as rising edges */
void palm_keys(u16 mask) {
    u32 o = key_cols();
    P.keys = mask;
    P.dedge |= (u8)(key_cols() & ~o);
    portd_irq();
}

/* ---- 觸控筆與 ADC / pen and ADC ---- */
/* ADS7843 的 PENIRQ 腳接到 F 口 bit1（也就是 IRQ5）/ the PENIRQ pin of the ADS7843 is on port F bit 1, IRQ5 */
static int pen_pin(void) { return !(P.pendown && P.adcirq); }   /* 低電位有效 / active low */
/* 腳位設成一般輸出入時不產生中斷；ICR bit7 選擇極性 / no interrupt while the pin is plain GPIO; ICR bit 7 is the polarity */
static void pen_irq(void) {
    int gpio = (R8(PF + 3) & R8(PF) & 2) != 0;
    pend(IPR_H, IH_PEN, !gpio && pen_pin() == ((R16(ICR) >> 7) & 1));
}
void palm_pen(int down, int x, int y) { P.pendown = down; P.penx = x; P.peny = y; pen_irq(); }
/* 觸控晶片的 A/D 轉換。通道 1 = Y、5 = X、2 = 電池、6 = 沒有使用。座標換算的常數是沒校正過的 Vx 讀值，
 * 使用者的校正由 Palm OS 自己處理。指令 bit3 是 8 位元模式，bit0 為 0 時轉換後開放筆中斷
 * A/D conversion of the touch chip. Channel 1 = Y, 5 = X, 2 = battery, 6 = unused. The constants give
 * raw readings like those of an uncalibrated Vx; Palm OS does its own calibration on top. Command bit 3
 * selects 8-bit mode; bit 0 clear enables the pen interrupt after the conversion. */
static u32 adc_value(u32 cmd) {
    u32 v = 0xFFF;
    switch ((cmd >> 4) & 7) {
    case 1: v = P.pendown ? 0xEE4 - (u32)P.peny * 0xDF6 / 220 : 0xFEF; break;
    case 5: v = P.pendown ? 0xF47 - (u32)P.penx * 0xE4A / 160 : 0x309; break;
    case 2: v = P.battery; break;
    case 6: v = 0; break;
    }
    if (cmd & 8) v &= 0xFF0;
    P.adcirq = !(cmd & 1); pen_irq();
    return v;
}
/* 起始位元後 15 個時脈（8 位元模式 11 個）內不認新指令；第 9 個時脈是 busy，之後才送出資料
 * No new command is accepted for 15 clocks after a start bit (11 in 8-bit mode); clock 9 is busy */
static u32 adc_xfer(u32 out, int bits) {
    u32 in = 0;
    while (bits--) {
        u32 b = (out >> bits) & 1;
        in = (in << 1) | (P.aout >> 15); P.aout <<= 1;
        if (!P.acnt) { if (b) { P.acnt = 1; P.acmd = 1; } continue; }
        P.acnt++;
        if (P.acnt <= 8) {
            P.acmd = (u8)((P.acmd << 1) | b);
            if (P.acnt == 8) P.apendval = (u16)(adc_value(P.acmd) << 4);
        } else if (P.acnt == 9) P.aout = P.apendval;
        if (P.acnt == ((P.acmd & 8) && P.acnt > 8 ? 12 : 16)) P.acnt = 0;
    }
    return in;
}

/* ---- 暫存器存取 / register access ---- */
/* 讀 I/O 埠：sel 為 0 的腳位接到內部功能（fn），其餘依方向傳回輸出值或外部輸入
 * Reads an I/O port: pins with sel = 0 belong to an internal function (fn); the others return the output
 * latch or the external input, depending on direction. */
static u32 port_data(u32 base) {
    u32 dir = R8(base), out = R8(base + 1), sel = R8(base + 3), in = 0, fn = 0;
    if (base == PD) { in = fn = portd_in(); sel |= 0x0F; }
    else if (base == PE) in = 0xFB;                    /* 子代號 Cobra (Vx) / sub-ID */
    else if (base == PF) in = fn = pen_pin() ? 2 : 0;
    else if (base == 0x400) sel = 0xFF;                /* A 口沒有 select / port A has none */
    return (fn & ~sel & 255) | (out & sel & dir) | (in & sel & ~dir & 255);
}
/* 讀暫存器。多數直接傳回存著的值，只有會隨硬體變化的才特別處理
 * Register reads. Most return the stored value; only those driven by the hardware need code. */
u32 palm_ior(u32 a) {
    switch (a) {
    /* Palm OS 開機時等這個位元跳動來計時，每次讀都翻轉就不會卡住
     * Palm OS waits for this bit to toggle while booting; flipping it on every read keeps it moving. */
    case PLLFSR: R8(PLLFSR) ^= 0x80; break;            /* CLK32 */
    /* 必須先讀到旗標才能清除，這裡記住讀過哪些 / a flag can only be cleared after being read; remember which were */
    case TSTAT: P.tstat_seen |= (u16)R16(TSTAT); break;
    case URX: return 0;
    case UTX: return 0xE000 | (R16(UTX) & 0x1F00);     /* FIFO 空 / always empty */
    case RTCHMS: return ((P.secs / 3600) << 8) | (P.secs / 60 % 60);
    case RTCHMS + 2: return P.secs % 60;
    case 0x400: case 0x408: case 0x410: case 0x418: case 0x420: case 0x428: case 0x430:
        return (R8(a) << 8) | port_data(a);
    }
    return R16(a);
}
/* 寫暫存器。先處理唯讀、寫 1 清除等特殊規則，一般情況存起來之後再觸發副作用
 * Register writes. Special rules (read-only, write 1 to clear) come first; otherwise the value is stored
 * and then its side effects are carried out. */
void palm_iow(u32 a, u32 v, u32 m) {
    u32 o = R16(a), n = (o & ~m) | (v & m);
    switch (a) {
    case 0x004: case 0x006: case ISR_L: case IPR_H: case IPR_L: case URX: return;
    case ISR_H:                                        /* 寫 1 清除邊緣型 IRQ / W1C, edge IRQs only */
        { u32 e = (R16(ICR) >> 8) & 15, c = ((e & 8) >> 3) | ((e & 4) >> 1) | ((e & 2) << 1) | ((e & 1) << 3);
          W16(IPR_H, R16(IPR_H) & ~(v & m & (c | 0x80))); irq_update(); return; }
    case TSTAT:
        n = o & (n | ~(u32)P.tstat_seen); P.tstat_seen = 0; W16(TSTAT, n);
        if (!(n & 1)) pend(IPR_L, IL_TMR, 0);
        return;
    case RTCIS: W16(RTCIS, o & ~(v & m)); rtc_irq(); return;
    case RTCHMS: P.secs = ((n >> 8) & 31) * 3600 + (n & 63) * 60 + P.secs % 60; break;
    case RTCHMS + 2: P.secs = P.secs / 60 * 60 + (n & 63); break;
    case TCN: return;
    }
    W16(a, n);
    switch (a) {
    /* Palm OS 開機時先設 ROM 位址，再致能 CSA，此後 0 的位置才變成 RAM
     * At boot Palm OS sets the ROM base, then enables CSA; from then on address 0 is RAM. */
    case CSGBA: P.rombase = (n & 0xFFFE) << 13; break;
    case CSA: P.booted = n & 1; P.ramlim = P.booted ? P.ramsz : 0; cpu_map(); break;
    case PLLCR: case PLLFSR: clock_update(); timer_setup(); break;
    case ICR: pen_irq(); break;
    case IMR_H: case IMR_L: irq_update(); break;
    case 0x418:                                        /* D 資料：寫 1 清除邊緣 / W1C edges */
        if (m & 255) P.dedge &= ~(v & R8(PD + 7));
        portd_irq(); break;
    case 0x41C: case 0x41E: case 0x432: portd_irq(); break;
    case 0x430:
        if ((n & 0x20) && !(o & 0x20)) { P.acnt = 0; P.aout = 0; P.adcirq = 1; pen_irq(); }  /* ADC 取消選擇 / deselected */
        portd_irq(); break;
    case 0x428: case 0x42A: portd_irq(); pen_irq(); break;
    case TCTL: case TPRER: timer_setup(); break;
    /* 觸控晶片的傳輸在這裡一次做完，軟體看到的是立刻完成。G 口 bit5 是晶片選擇，低電位有效
     * The whole transfer to the touch chip happens here, so software sees it finish at once. Port G bit 5 is
     * the chip select, active low. */
    case SPIMC:
        if ((n & 0x300) == 0x300) {
            int bits = (n & 15) + 1;
            if (!(R8(PG + 1) & 0x20)) W16(SPIMD, adc_xfer(R16(SPIMD), bits));
            W16(SPIMC, (n & ~0x100u) | 0x80);
            pend(IPR_L, IL_SPIM, (n & 0x40) != 0);
        } else if (!(n & 0x80)) pend(IPR_L, IL_SPIM, 0);
        break;
    case UCTL: pend(IPR_L, IL_UART, (n & 0x8000) && (n & 7)); break;
    case RTCCTL: case RTCIE: rtc_irq(); break;
    }
}

/* ---- 啟動與執行 / boot and run ---- */
/* 只有 big ROM 的檔案，big ROM 在卡片中的位移；否則 0
 * for a dump holding only the big ROM: its offset in the card, else 0 */
/* 檔頭版本 2 以上，offset 0x68 有 big ROM 的位址；更舊的固定在 0x3000
 * From header version 2 on, offset 0x68 holds the address of the big ROM; older ones have it at 0x3000. */
static u32 big_off(const u8 *rom) {
    u32 be = 0x3000;
    if ((((u32)rom[12] << 8) | rom[13]) >= 2) be = (((u32)rom[0x68] << 24) | (rom[0x69] << 16) | (rom[0x6A] << 8) | rom[0x6B]) & 0xFFFFF;
    return be;
}
u32 palm_rom_size(const u8 *head, u32 len, u32 blank) { /* 不確定要不要挪，一律當作要 / assume it has to move */
    u32 sz = 0x200000, off = big_off(head);
    len += off;
    if (blank > off) blank = off;                      /* 只抵掉挪位多出來的 / only makes up for the move */
    while (sz < len - blank) sz <<= 1;
    return sz < len - off ? sz << 1 : sz;
}
int palm_init(u8 *ram, u32 ramsz, u8 *rom, u32 len, u32 rombuf) {
    u32 i, sz, be;
    for (i = 0; i < sizeof P; i++) ((u8 *)&P)[i] = 0;
    /* 卡片標頭：offset 8 是 0xFEEDBEEF / card header signature */
    if (len < 0x100 || rom[8] != 0xFE || rom[9] != 0xED || rom[10] != 0xBE || rom[11] != 0xEF) return -1;
    /* 只有 big ROM 的檔案要往後挪，並在前面補標頭
     * a dump holding only the big ROM is moved up and gets a header in front */
    be = big_off(rom);
    if (be && len > be + 12 && !(rom[be + 8] == 0xFE && rom[be + 9] == 0xED && rom[be + 10] == 0xBE)) {
        while (len + be > rombuf && len > 0x1000 && (rom[len - 1] == 0 || rom[len - 1] == 0xFF)) len--;
        if (len + be > rombuf) return -2;
        for (i = len; i-- > 0; ) rom[i + be] = rom[i];
        for (i = 256; i < be; i++) rom[i] = 0xFF;
        len += be;
    }
    if (ramsz < 0x200000 || ramsz > 0x1000000) return -3;                   /* 快速路徑固定用 2 MB / fast paths assume 2 MB */
    /* ROM 大小補成 2 的次方，位址就能用遮罩換算 / round up to a power of two so that a mask maps addresses */
    for (sz = 0x200000; sz < len; sz <<= 1) ;
    if (sz > rombuf) return -2;
    for (i = len; i < sz; i++) rom[i] = 0xFF;
    P.rombase = (((u32)rom[4] << 24) | (rom[5] << 16)) & 0xFFF00000;
    if (P.rombase != 0x10C00000) return -4;
    /* 轉成主機順序，見 palm.h 開頭 / convert to host order, see the top of palm.h */
    for (i = 0; i < sz; i += 2) { u8 t = rom[i]; rom[i] = rom[i + 1]; rom[i + 1] = t; }
    inst_state = 0;
    P.ram = ram; P.ramsz = ramsz; P.rom = rom; P.rommask = sz - 1;
    P.battery = 0xE60;                                 /* 約滿電 4.05 V / about full */
    for (i = 0; i < ramsz; i++) ram[i] = 0;
    cpu_init();
    palm_reset();
    return 0;
}
/* init 是 68EZ328 手冊的重置值，沒列出的都是 0
 * init holds the reset values from the 68EZ328 manual; registers not listed are 0. */
void palm_reset(void) {
    static const u16 init[][2] = {
        {0x000,0x1C00},{0x004,0x4501},{CSA,0x00E0},{0x118,0x0060},{PLLCR,0x2430},{PLLFSR,0x0123},{0x206,0x001F},
        {IMR_H,0x00FF},{IMR_L,0xFFFF},{0x402,0xFF00},{0x40A,0xFFFF},{0x412,0xFFFF},{0x41A,0xFFF0},{0x422,0xFFFF},
        {0x42A,0xFF00},{0x432,0x3D08},{0x500,0x0020},{0x504,0xFE00},{TCMP,0xFFFF},{0x902,0x003F},{0xA04,0x00FF},
        {0xA08,0x03FF},{0xA0A,0x01FF},{0xA1C,0x0101},{0xA1E,0x007F},{0xA26,0x0040},{0xA28,0x00FF},{0xA30,0x00B9},
        {0xA32,0x0084},{0xB0A,0x0001} };
    u32 i, base = P.rombase;
    for (i = 0; i < sizeof P.reg; i++) P.reg[i] = 0;
    for (i = 0; i < sizeof init / sizeof init[0]; i++) W16(init[i][0], init[i][1]);
    inst_reset();
    P.booted = 0; P.ramlim = 0; P.rombase = base; P.adcirq = 1; P.dedge = 0; P.keys = 0;
    P.tacc = 0; P.tacc32 = 0; P.acnt = 0; P.aout = 0; P.lcdmode = 0xFFFF;
    clock_update(); timer_setup();
    cpu_map(); cpu_reset(); irq_update();
}
/* 主迴圈：每次跑到下一個計時器事件為止，但不超過 2048 週期，然後推進計時器和時鐘。
 * CPU 停在 STOP 時不必逐道執行，直接跳到下一個事件，Palm 閒置時才會省電
 * Main loop: run up to the next timer event, but at most 2048 cycles, then advance timer and clock.
 * While the CPU sits in STOP nothing is executed; time jumps to the next event, which is what makes an
 * idle Palm cheap to emulate. */
int palm_run(int cyc) {
    u64 idle0 = P.idle;
    while (cyc > 0) {
        u32 s = timer_next();
        int used;
        if (cpu_stopped()) {                           /* 閒置：直接跳到下一個事件 / idle: skip ahead */
            if (s > (u32)cyc) s = cyc;
            if (s > P.sysclk - P.rtcacc) s = P.sysclk - P.rtcacc;
            if (!s) s = 1;
            used = (int)s; P.idle += s;
        } else {
            if (s > 2048) s = 2048;                    /* 更長會讓中斷晚到 / longer slices delay interrupts */
            if (s > (u32)cyc) s = cyc;
            used = cpu_run((int)s);
        }
        cyc -= used; P.cycles += used;
        timer_advance(used);
        P.rtcacc += used;
        if (P.rtcacc >= P.sysclk) { P.rtcacc -= P.sysclk; rtc_second(); }
        if (cpu_stopped() && (R16(ISR_H) | R16(ISR_L))) cpu_run(1);   /* 收下中斷 / take the interrupt */
    }
    return (int)(P.idle - idle0);
}

/* ---- 快照 / snapshot ---- */
static void copy(void *d, const void *s, u32 n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; }
void palm_save(Palm *p, u32 *cpu) { copy(p, &P, sizeof P); cpu_save(cpu); }
/* 指標和記憶體大小屬於這次執行，不能用存檔裡的值 / pointers and sizes belong to this run, not to the file */
void palm_load(const Palm *p, const u32 *cpu) {
    u8 *ram = P.ram, *rom = P.rom;
    u32 ramsz = P.ramsz, mask = P.rommask;
    copy(&P, p, sizeof P);
    P.ram = ram; P.rom = rom; P.ramsz = ramsz; P.rommask = mask;
    P.ramlim = P.booted ? ramsz : 0;
    P.keys = 0; P.pendown = 0; P.lcdmode = 0xFFFF;
    cpu_map(); cpu_load(cpu);
    portd_irq(); pen_irq();                            /* 依放開的按鍵和筆重算中斷 / recompute IRQs */
}

/* ---- LCD ---- */
/* 把 LCD 控制器設定的畫面轉成一點一個 byte。0xA00 起始位址、0xA05 每行寬度、0xA20 每點位元數、
 * 0xA21 反相、0xA2D 平移、0xA33 灰階調色盤。每行先和上次的內容比對，沒變就跳過，因為轉換和
 * 送上螢幕的成本遠比比對高
 * Converts the picture set up in the LCD controller to one byte per pixel. 0xA00 start address, 0xA05
 * line width, 0xA20 bits per pixel, 0xA21 inversion, 0xA2D panning, 0xA33 grey palette. Each row is
 * compared with the last one and skipped when unchanged: converting and drawing cost far more. */
int palm_lcd(u8 *out, int *y0, int *y1) {
    u32 start = R32(0xA00) & 0x1FFFFFFE, stride = R8(0xA05) * 2, bpp = 1u << (R8(0xA20) & 3);
    u32 h = (R16(0xA0A) & 511) + 1, y, x, i, bytes, pan = R8(0xA2D) & 15;
    int on = (R8(0x411) & 0x80) && !palm_asleep();
    u16 mode = (u16)((on << 15) | (pan << 8) | (bpp << 1) | (R8(0xA21) & 1));
    u8 pal = R8(0xA33), lut[4];
    int all = mode != P.lcdmode || pal != P.lcdpal;
    P.lcdmode = mode; P.lcdpal = pal;
    *y0 = 160; *y1 = -1;
    if (bpp > 4) return -1;
    if (h > 160) h = 160;
    lut[0] = 0; lut[1] = pal & 15; lut[2] = pal >> 4; lut[3] = 15;
    bytes = 160 * bpp / 8;
    if (pan) all = 1;                                  /* 平移少見，直接重畫 / panning is rare */
    for (y = 0; y < 160; y++) {
        u32 a = start + y * stride;
        u8 *d = out + y * 160, *sh = P.lcd + y * 40;
        int diff = all;
        if (!on || y >= h || a + bytes + 4 > P.ramsz) {
            if (all) { for (x = 0; x < 160; x++) d[x] = 0; if ((int)y < *y0) *y0 = y; *y1 = y; }
            continue;
        }
        for (i = 0; i < bytes; i += 2) {
            u16 w = H16(P.ram + a + i);
            if (H16(sh + i) != w) { H16(sh + i) = w; diff = 1; }
        }
        if (!diff) continue;
        if ((int)y < *y0) *y0 = y;
        *y1 = y;
        for (x = 0; x < 160; x++) {
            u32 bit = (x + pan) * bpp, w = H16(P.ram + a + (bit >> 4) * 2), v = (w >> (16 - bpp - (bit & 15))) & ((1u << bpp) - 1);
            v = bpp == 1 ? (v ? 15 : 0) : bpp == 2 ? lut[v] : v;
            d[x] = (u8)((R8(0xA21) & 1) ? 15 - v : v);
        }
    }
    return on;
}
