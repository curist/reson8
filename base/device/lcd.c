/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* ST7789-class 240x240 panel on SPI1: PC9 CLK, PC10 DO, PC7 CS, PC8 D/C,
 * backlight PA2 active low. Polled DMA transfers; every source buffer must be
 * in RAM. A pixel transfer is left running: the next LCD access waits for it
 * (lcd_sync), and so does a write to its source buffer (lcd_wait_px), so the main
 * loop works while the last strip of a frame goes out.
 * (RESON-8) A full-width blit that goes on where the one before ends is queued
 * behind it (lcd_q), and the 10 kHz tick starts it when that one is done
 * (lcd_tick): the audio's render does not stop the drawing's transfers. */
/* pins and SPI1: hal/fm1_lcd_hw.h */
#ifndef LCD_BAUD
#define LCD_BAUD 0u                /* lsb/(BAUD+1): 0 = 60 MHz (~44 MHz effective, measured). Felucca's
                                    * 4 (12 MHz) took 23 ms for a 240x72 strip, longer than the panel's
                                    * 16.7 ms refresh: tearing. ST7789: <= ~62 MHz. The FM-1 has no TE
                                    * line; the panel's scanline can be read (RDSCL on the data wire), but
                                    * timing writes to it did not stop the tearing on hardware. */
#endif

static uint8_t lcd_small[64];
/* (RESON-8) the transfers handed over and not known done: entries lcd_qt .. lcd_qh - 1, the first of them the DMA's now
 * (CS low), the others waiting, each the rows right after the one before (one RAMWR goes on across them, CS high in
 * between, as lcd_fill's transfers do). Without the queue a song's render, 4.8 of every 5.8 ms, let one 20-row transfer
 * out a block: the DMA was done within 1.8 ms and nothing could start the next before the main loop ran again.
 * The main loop pushes, under the lock; whoever sees the DMA done (the tick, or the main loop waiting, under the
 * lock) moves lcd_qt on and starts the next, so with the tick masked or not started yet, a wait still ends */
#define LCD_QN 4u                  /* (a canvas of two rows of a list: two waiting at most; a power of 2) */
static struct { const uint8_t *p; uint32_t n; } lcd_q[LCD_QN];
static volatile uint32_t lcd_qh, lcd_qt;
static uint32_t lcd_next_y;        /* a full-width blit at this row goes on in the panel's open RAMWR (0: none open) */
/* the time from a moment to the start of the transfer queued last (lcd_mark: a list's redraw, for the log), us */
static uint32_t lcd_go_at, lcd_mk_t0, lcd_mk_at, lcd_mk_n, lcd_mk_sum, lcd_mk_max;
static uint8_t lcd_mk_on;
#if FM1B_MIRROR
/* screen mirroring over USB (mirror.c): every blit and fill copied while a host watches */
static uint8_t mirror_on;
static void mirror_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px);
static void mirror_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c);
#endif

#if FM1B_SD
static void sd_bus_lend(void);     /* sd.c: a card transfer left open on SPI1 ended (an app's write: parked) */
static void sd_wake(uint32_t lcd_baud);   /* sd.c: a card in SD mode put in SPI mode, before the panel's traffic */
#endif

static void lcd_mark_end(void)
{
    uint32_t us = (lcd_go_at - lcd_mk_t0) / FM1_TICKS_PER_US;
    lcd_mk_on = 0;
    lcd_mk_n++;
    lcd_mk_sum += us;
    if (us > lcd_mk_max)
        lcd_mk_max = us;
}
static void lcd_go(void)            /* entry lcd_qt to the DMA (interrupts off, or the tick) */
{
    fm1_lcd_send_data(lcd_q[lcd_qt % LCD_QN].p, lcd_q[lcd_qt % LCD_QN].n);
    lcd_go_at = fm1_ticks();
    if (lcd_mk_on && lcd_mk_at == lcd_qt)
        lcd_mark_end();
}
static void lcd_step(void)          /* the DMA done: the next started (interrupts off, or the tick) */
{
    if (lcd_qh == lcd_qt || !fm1_lcd_done())
        return;
    fm1_lcd_ack();
    fm1_lcd_deselect();
    lcd_qt++;
    if (lcd_qh != lcd_qt)
        lcd_go();
}
/* TIMER5's, every tick, in the render or not: one compare with nothing queued, one register read while the DMA runs, and
 * about ten register accesses when it is done (under 1 us, a redraw's ten or so times) */
static inline void lcd_tick(void)
{
    if (lcd_qh != lcd_qt)
        lcd_step();
}
/* a wait that ran its 4,000,000 polls out (1.7 s while a song plays), for the log: how many, and of the last one who
 * waited, the queue's ends and SPI1's CON and CNT, all as they were at the end of it; and the longest wait of any, us.
 * A wait with a transfer behind it ends within 2 ms and what holds the main loop off: more is a fault */
enum { LCD_W_SYNC = 1, LCD_W_CANVAS, LCD_W_FULL, LCD_W_CMD, LCD_W_SCAN };
static struct { uint32_t n, who, h, t, con, cnt, us_max; } lcd_late;
static void lcd_gave_up(uint32_t who)
{
    lcd_late.n++;
    lcd_late.who = who;
    lcd_late.h = lcd_qh;
    lcd_late.t = lcd_qt;
    fm1_lcd_regs(&lcd_late.con, &lcd_late.cnt);
}
/* the main loop waits for entry t, the first of the queue when the caller saw the queue not empty, and starts the next.
 * t is the caller's, never read again here: the tick may end t between the caller's look and this, and an lcd_qt read
 * then, of a queue now empty, is an entry nobody will end -- the done bit taken by the tick, the wait ran all its polls
 * out (unit 1: 1.7 s of a held main loop, again and again while a song played) */
static void lcd_turn(uint32_t t, uint32_t who)
{
    uint32_t n, irq, t0 = fm1_ticks();
    for (n = 0; n < 4000000u && lcd_qt == t && !fm1_lcd_done(); n++)
        ;
    irq = plat_lock();
    if (n == 4000000u)
        lcd_gave_up(who);
    if (lcd_qt == t) {
        if (n == 4000000u && !fm1_lcd_done()) {
            fm1_lcd_timeouts++;    /* (as fm1_lcd_wait: counted, the SPI left on; what waited is dropped) */
            fm1_lcd_ack();
            fm1_lcd_deselect();
            lcd_qt = lcd_qh;
            lcd_mk_on = 0;
        } else {
            lcd_step();
        }
    }
    plat_unlock(irq);
    t0 = (fm1_ticks() - t0) / FM1_TICKS_PER_US;
    if (t0 > lcd_late.us_max)
        lcd_late.us_max = t0;
}
static void lcd_push(const void *p, uint32_t n)   /* (room in the queue, the window open) */
{
    uint32_t irq;
    __asm__ volatile("" ::: "memory");             /* (the pixels written before the DMA may read them) */
    irq = plat_lock();
    lcd_q[lcd_qh % LCD_QN].p = p;
    lcd_q[lcd_qh % LCD_QN].n = n;
    lcd_qh++;
    if (lcd_qh - lcd_qt == 1u)
        lcd_go();
    plat_unlock(irq);
}

static void lcd_sync(void)          /* every transfer handed over done: the bus free, no buffer read any more */
{
#if FM1B_SD
    sd_bus_lend();                 /* (every LCD access comes through here first: the bus is the panel's again) */
#endif
    {
        uint32_t t;
        while ((t = lcd_qt) != lcd_qh)      /* (one look: lcd_turn's t is the entry seen here) */
            lcd_turn(t, LCD_W_SYNC);
    }
}
/* n pixels at px are about to be written: wait until no transfer, running or waiting, reads any of them. (The tick only
 * takes entries off the front, so a scan from lcd_qt misses none.) */
static void lcd_wait_px(const uint16_t *px, uint32_t n)
{
    const uint8_t *a = (const uint8_t *)px, *b = a + n * 2u;
    uint32_t i, t;
    for (i = lcd_qt; i != lcd_qh; i++)
        while (t = lcd_qt, (int32_t)(i - t) >= 0 && lcd_q[i % LCD_QN].p < b && a < lcd_q[i % LCD_QN].p + lcd_q[i % LCD_QN].n)
            lcd_turn(t, LCD_W_CANVAS);
}
static void lcd_mark(uint32_t t0)   /* the last transfer handed over: its start timed from t0 (fm1_ticks), now or when it comes */
{
    uint32_t irq = plat_lock();
    lcd_mk_t0 = t0;
    lcd_mk_at = lcd_qh - 1u;
    if (lcd_qh - lcd_qt > 1u)
        lcd_mk_on = 1;
    else
        lcd_mark_end();
    plat_unlock(irq);
}

static void lcd_cmd(uint8_t c)
{
    lcd_sync();
    lcd_next_y = 0;                /* (a command ends the panel's RAMWR) */
    fm1_lcd_send_cmd(c);
    if (fm1_lcd_wait())
        lcd_gave_up(LCD_W_CMD);
    fm1_lcd_deselect();
#if FM1B_SD
    fm1_sd_park();                 /* D/C high: the SD card is selected now, its DO (this line) idles high */
#endif
}

static void lcd_data(const void *p, uint32_t n)
{
    if (!n)
        return;                    /* SPI_CNT = 0 never completes */
    lcd_sync();
    lcd_push(p, n);                /* completed by lcd_sync, or the tick */
}

static void lcd_window(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1)
{
    lcd_sync();
    lcd_small[0] = (uint8_t)(x0 >> 8);
    lcd_small[1] = (uint8_t)x0;
    lcd_small[2] = (uint8_t)(x1 >> 8);
    lcd_small[3] = (uint8_t)x1;
    lcd_cmd(0x2A);
    lcd_data(lcd_small, 4);
    lcd_small[4] = (uint8_t)(y0 >> 8);       /* own bytes: the x transfer may still read [0..3] */
    lcd_small[5] = (uint8_t)y0;
    lcd_small[6] = (uint8_t)(y1 >> 8);
    lcd_small[7] = (uint8_t)y1;
    lcd_cmd(0x2B);
    lcd_data(lcd_small + 4, 4);
    lcd_cmd(0x2C);
}

/* (RESON-8) the panel's scan line, RDSCL (0x45), read back on the data wire: the command with CS kept low, then SPI1
 * turned to receive on the data wire for three bytes at a read's clock (fm1_lcd_read; the ST7789V's serial read:
 * tSCYCR >= 150 ns, so ~5 MHz), SPI1 back as it was after. The
 * panel sends a dummy bit first: the line is the 16 bits after it. The raw 24 bits in *raw (for the log); -1 when the
 * transfer timed out. The FM-1 has no TE line: this is how a write can keep out of the rows the panel is scanning */
#define LCD_READ_BAUD 11u                  /* lsb / 12: ~4.4-5 MHz */
static uint8_t lcd_rx[4] __attribute__((aligned(4)));
static int32_t lcd_scanline(uint32_t *raw)
{
    uint32_t v;
    int rc;
    lcd_sync();
    lcd_next_y = 0;
    fm1_lcd_send_cmd(0x45);
    rc = fm1_lcd_wait();
    rc |= fm1_lcd_read(lcd_rx, 3u, LCD_READ_BAUD);
    fm1_lcd_deselect();
    if (rc)
        lcd_gave_up(LCD_W_SCAN);
    v = (uint32_t)lcd_rx[0] << 16 | (uint32_t)lcd_rx[1] << 8 | lcd_rx[2];
    if (raw)
        *raw = v;
    return rc ? -1 : (int32_t)(v >> 7 & 0xFFFFu);
}

/* (RESON-8) a small blit kept out of the rows the panel is scanning. The DMA writes a 46-row cell ~5x faster than
 * the panel scans (~100 rows/ms against 20.7; 344 lines a 16.6 ms frame: 320 gate lines and the 12 + 12 porch), so a
 * write begun before the scan reaches the box stays ahead of it; begun while the scan is inside the box, the panel
 * shows its top from before and its bottom from after for a refresh (the user: a Steps cell split top and bottom). So
 * it waits while the scan line is in [y - LCD_SCAN_PRE, y + h + LCD_SCAN_POST] (POST: the porch lines the count may
 * start with, up to 12), at most LCD_SCAN_WAIT_US; a read that fails sends at once. The waits run with interrupts on,
 * for as long as the scan needs to leave the box; only the last read and the transfer's start are under the lock (a
 * loop that unlocked for an instruction between reads held the render off for a whole wait: the log's gap 2.2 ms).
 * The log's: the sends, those that waited, those that gave up waiting, the longest wait (us), and the scan line each
 * send began at against the box's top (the lowest and the highest) */
#define LCD_SCAN_PRE 4u
#define LCD_SCAN_POST 14u
#define LCD_SCAN_WAIT_US 20000u                /* (a stuck count's limit, past a frame: under whale's load the
                                                * render's preemption pushed 6 of 151 waits past 5 ms, sent into the scan) */
#define LCD_SCAN_LINES 344u                    /* a frame: 320 gate lines and the 12 + 12 porch */
#define LCD_SCAN_US_100 483u                   /* 100 lines in us (20.7 a ms, measured on unit 1) */
static uint32_t lcd_scan_n, lcd_scan_held, lcd_scan_late, lcd_scan_us_max, lcd_scan_lock_us;   /* (lock_us: the longest
                                                                                * locked read and start, us) */
static int32_t lcd_scan_at_min = 0x7FFF, lcd_scan_at_max = -0x7FFF;   /* (where the sends began, against the box's top) */
static void lcd_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px);
static int lcd_scan_in(int32_t s, uint32_t y, uint32_t h)   /* the scan line in the box's rows (and the margins) */
{
    return (uint32_t)s + LCD_SCAN_PRE >= y && (uint32_t)s <= y + h + LCD_SCAN_POST;
}
static void lcd_blit_clear(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px)
{
    uint32_t t0 = fm1_ticks(), us = 0, irq, until;
    int32_t s;
    int held = 0;
    lcd_sync();
    for (;;) {
        s = lcd_scanline(0);                   /* (interrupts on: the waits below are theirs too) */
        if (s >= 0 && lcd_scan_in(s, y, h) && (us = (fm1_ticks() - t0) / FM1_TICKS_PER_US) < LCD_SCAN_WAIT_US) {
            held = 1;                          /* in the box: wait until the scan should have left it */
            until = fm1_ticks() + (y + h + LCD_SCAN_POST + 1u - (uint32_t)s) * LCD_SCAN_US_100 / 100u * FM1_TICKS_PER_US;
            while ((int32_t)(fm1_ticks() - until) < 0)
                ;
            continue;
        }
        irq = plat_lock();                     /* the last read and the transfer's start as one (~20 us): an
                                                * interrupt between them would leave the decision stale; the DMA then
                                                * runs on its own */
        {
            uint32_t tl = fm1_ticks(), dl;
            int go;
            s = lcd_scanline(0);
            go = s < 0 || !lcd_scan_in(s, y, h) || (us = (fm1_ticks() - t0) / FM1_TICKS_PER_US) >= LCD_SCAN_WAIT_US;
            if (go)
                lcd_blit(x, y, w, h, px);
            dl = (fm1_ticks() - tl) / FM1_TICKS_PER_US;
            plat_unlock(irq);
            if (dl > lcd_scan_lock_us)
                lcd_scan_lock_us = dl;
            if (go)
                break;
        }
    }
    lcd_scan_n++;
    if (us >= LCD_SCAN_WAIT_US)
        lcd_scan_late++;
    if (s >= 0) {
        int32_t at = s - (int32_t)y;
        if (at < lcd_scan_at_min)
            lcd_scan_at_min = at;
        if (at > lcd_scan_at_max)
            lcd_scan_at_max = at;
    }
    if (held) {
        lcd_scan_held++;
        if (us > lcd_scan_us_max)
            lcd_scan_us_max = us;
    }
}

static uint16_t lcd_fillbuf[240];

static void lcd_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c)
{
    uint32_t i, n, k, sw = (uint16_t)((c >> 8) | (c << 8));
    if (!w || !h || x >= 240u || y >= 240u)
        return;
    if (x + w > 240u)
        w = 240u - x;
    if (y + h > 240u)
        h = 240u - y;
#if FM1B_MIRROR
    if (mirror_on)
        mirror_fill(x, y, w, h, c);
#endif
    lcd_sync();
    k = 240u / w * w;                       /* whole rows per transfer (narrow fills: one DMA) */
    for (i = 0; i < k; i++)
        lcd_fillbuf[i] = (uint16_t)sw;
    lcd_window(x, y, x + w - 1u, y + h - 1u);
    for (n = w * h; n; n -= k) {
        if (k > n)
            k = n;
        lcd_data(lcd_fillbuf, k * 2u);
    }
}

static void lcd_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px)
{
    const int wide = x == 0 && w == 240u && y + h <= 240u;
    int queued = 0;
    if (!w || !h)
        return;
#if !FM1B_SD                                     /* (a card on the bus: one transfer at a time, as before) */
    if (wide && y == lcd_next_y && y) {          /* the rows after the last blit's, that one still going out: behind it */
        uint32_t irq, t;
        while (t = lcd_qt, lcd_qh - t == LCD_QN)
            lcd_turn(t, LCD_W_FULL);
        irq = plat_lock();
        queued = lcd_qh != lcd_qt;               /* (done meanwhile: a window of its own, as any other) */
        if (queued)
            lcd_push(px, w * h * 2u);
        plat_unlock(irq);
    }
#endif
    if (!queued) {
        lcd_window(x, y, x + w - 1u, wide ? 239u : y + h - 1u);   /* (to the foot: the rows after may follow) */
        lcd_data(px, w * h * 2u);
    }
    lcd_next_y = wide ? y + h : 0u;
#if FM1B_MIRROR
    if (mirror_on)
        mirror_blit(x, y, w, h, px);              /* (while the DMA sends it: both only read px) */
#endif
}

/* ST7789V init: reset, then 16-bit colour, scan direction and IPS inversion;
 * voltage and gamma stay at the defaults. Format: cmd, n, n data bytes;
 * cmd 0x00 = wait (data byte: ~ms). */
static const uint8_t LCD_SEQ[] = {
    0x01, 0,                     /* SWRESET */
    0x00, 1, 120,                /* (ms: the ST7789V's 120 before SLPOUT after a reset; was 150) */
    0x11, 0,                     /* SLPOUT */
    0x00, 1, 10,                 /* (its 5 before the next command, kept at 10; was 120) */
    0x3A, 1, 0x55,               /* COLMOD: RGB565 */
    0x36, 1, 0x00,               /* MADCTL: top-left origin, RGB order */
    0x21, 0,                     /* INVON: IPS panel */
    0x13, 0,                     /* NORON */
#if FM1B_LCD_PANEL
    /* The M-VAVE FM-1 panel's own setup (fm1.toml lcd_panel = true), the ST7789V datasheet's registers at the values the
     * panel is driven with: without them VCOMS stays at the reset value 0x20 (the panel wants 0x18), GCTRL 0x35 (0x56),
     * VRHS 0x0B (0x1F) and the gamma at its default (a VCOM off the panel's value shows as flicker). */
    0xB2, 5, 0x0C, 0x0C, 0x0C, 0x00, 0x33,   /* PORCTRL: porch */
    0xB7, 1, 0x56,                           /* GCTRL: VGH / VGL */
    0xBB, 1, 0x18,                           /* VCOMS */
    0xC0, 1, 0x2C,                           /* LCMCTRL */
    0xC2, 1, 0x01,                           /* VDVVRHEN */
    0xC3, 1, 0x1F,                           /* VRHS */
    0xC4, 1, 0x20,                           /* VDVS */
    0xC6, 1, 0x0F,                           /* FRCTRL2: 60 Hz */
    0xD0, 2, 0xA6, 0xA1,                     /* PWCTRL1 */
    0xE0, 14, 0xD0, 0x0D, 0x14, 0x0B, 0x0B, 0x07, 0x3A, 0x44, 0x50, 0x08, 0x13, 0x13, 0x2D, 0x32,   /* PVGAMCTRL */
    0xE1, 14, 0xD0, 0x0D, 0x14, 0x0B, 0x0B, 0x07, 0x3A, 0x44, 0x50, 0x08, 0x13, 0x13, 0x2D, 0x32,   /* NVGAMCTRL */
#endif
};

/* RESON-8 (local, docs/superpowers/plans/2026-11-20-boot-time.md): the waits are timed on TIMER4 (fm1_delay_ms). They
 * were spins of 25000 a ms by an older calibration, which at 320 MHz ran ~1.6x long (lcd_init 543 ms on unit 2, for
 * 350 ms of waits). LCD_POR_MS before the sequence (the panel's power-on reset), then LCD_SEQ's, at the panel's
 * minimums */
#define LCD_POR_MS 80u
/* in two halves, so the boot can spend SWRESET's wait (LCD_SEQ's second record) on its store checks (main_fm1.c): the
 * wait is counted on TIMER4 from the reset, so whatever ran meanwhile shortens it, and a longer job only delays SLPOUT */
static uint32_t lcd_rst_at;                              /* TIMER4 when SWRESET went */
static void lcd_start(void)
{
    fm1_lcd_hw_init();
    fm1_lcd_backlight(0);                                /* off until the panel is up (lcd_finish): the reset now
                                                         * comes just after the audio's start, and a slow power-on
                                                         * with it so is silent (unit 2, 2026-11-20) */
    fm1_delay_ms(LCD_POR_MS);
#if FM1B_SD
    sd_wake(4u);                                         /* (4: fm1_lcd_hw_init's clock for the set-up, its FM1_LCD_SPI_BAUD) */
#endif
    lcd_cmd(LCD_SEQ[0]);                                 /* SWRESET */
    lcd_rst_at = fm1_ticks();
}
static void lcd_finish(void)
{
    uint32_t r, x, span = LCD_SEQ[4] * 1000u * FM1_TICKS_PER_US;
    while ((uint32_t)(fm1_ticks() - lcd_rst_at) < span)  /* SWRESET's wait, what is left of it */
        ;
    for (r = 5u; r < sizeof LCD_SEQ; r += 2u + LCD_SEQ[r + 1u]) {   /* the rest, from SLPOUT */
        if (LCD_SEQ[r] == 0x00u) {                       /* pseudo command: wait, ms */
            fm1_delay_ms(LCD_SEQ[r + 2u]);
            continue;
        }
        lcd_cmd(LCD_SEQ[r]);
        for (x = 0; x < LCD_SEQ[r + 1u]; x++)
            lcd_small[x] = LCD_SEQ[r + 2u + x];
        if (LCD_SEQ[r + 1u])
            lcd_data(lcd_small, LCD_SEQ[r + 1u]);
    }
    fm1_lcd_baud(LCD_BAUD);
    lcd_fill(0, 0, 240, 240, 0);
    lcd_cmd(0x29);
    fm1_lcd_backlight(1);
}
static void lcd_init(void)
{
    lcd_start();
    lcd_finish();
}
