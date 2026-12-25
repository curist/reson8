/* SPDX-License-Identifier: MPL-2.0 */
/* (RESON-8) device/lcd.c's transfer queue and device/gfx.c's canvases over a simulated SPI1, panel and 10 kHz tick:
 *   - the DMA reads its bytes from RAM as they go out, so a canvas drawn over pixels still being sent, or still waiting
 *     in the queue, shows on the simulated panel;
 *   - the tick (lcd_tick) comes between any two register accesses of the main loop while the interrupts are on, and
 *     between any two reads of the queue's ends (Q: tests/lcd_queue_test.sh puts it around them; time passes there as
 *     the code's fetches from flash take it). Without that, a wait begun just after the tick had emptied the queue was
 *     never seen: it polled for a done bit nobody would set, 1.7 s on unit 1;
 *   - a "render" holds the main loop off for milliseconds, the tick and the DMA going on.
 * Random frames of lists, bands, cells, fills and partial blits must end as they were drawn, with the tick running and
 * masked (a wait then ends by itself), and under a lock. The rows of a list must go out while the render holds the main
 * loop: the time to the last one is bounded. A stuck DMA must end each wait. Not the hardware.
 * tests/run_tests.sh builds it again with cv_begin's wait taken out, and that build must fail. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FM1_TICKS_PER_US 24u
#define LINE_BPS 44u                       /* the measured rate, bits a us */
static uint32_t spi[5], pc_out, pc_dir, pa_out, pa_dir, iomap;
static uint64_t now, dma_t;                /* TIMER4 counts; the time the DMA has sent up to */
static int irq_on = 1, in_tick, tick_on, stuck, fails;
static uint32_t ticks_run, win_n;

/* --- the panel: the bytes on the wire, D/C as it stands --- */
static uint16_t gram[240 * 240], want_px[240 * 240];
static uint8_t p_cmd, p_arg[4];
static uint32_t p_n, wx0, wx1, wy0, wy1, px_x, px_y, px_hi, px_have;
static void panel_byte(uint8_t b)
{
    if (!(pc_out & (1u << 8))) {           /* a command */
        p_cmd = b;
        p_n = px_have = 0;
        if (b == 0x2C)
            px_x = wx0, px_y = wy0, win_n++;
        return;
    }
    if ((p_cmd == 0x2A || p_cmd == 0x2B) && p_n < 4u) {
        p_arg[p_n++] = b;
        if (p_n == 4u) {
            uint32_t a = (uint32_t)p_arg[0] << 8 | p_arg[1], c = (uint32_t)p_arg[2] << 8 | p_arg[3];
            if (p_cmd == 0x2A)
                wx0 = a, wx1 = c;
            else
                wy0 = a, wy1 = c;
        }
    } else if (p_cmd == 0x2C) {
        if (!px_have) {
            px_hi = b;
            px_have = 1;
            return;
        }
        px_have = 0;
        if (px_x < 240u && px_y < 240u) {
            uint8_t *g = (uint8_t *)&gram[px_y * 240u + px_x];
            g[0] = (uint8_t)px_hi;
            g[1] = b;
        }
        if (++px_x > wx1) {
            px_x = wx0;
            if (++px_y > wy1)
                px_y = wy0;
        }
    }
}

/* --- SPI1: a write is seen at the next register access (the header writes through an lvalue) --- */
#define NONE 0xFFFFFFFFu
static const uint8_t *dma_p;
static uint32_t dma_left;
static const uint8_t *host_ptr(uint32_t a);
static void spi_take(void)
{
    if (spi[0] & 0x4000u)                  /* the pending bit cleared */
        spi[0] &= ~0xC000u;
    if (spi[2] != NONE) {
        panel_byte((uint8_t)spi[2]);
        spi[2] = NONE;
        spi[0] |= 0x8000u;
    }
    if (spi[4] != NONE) {
        if (dma_left) {
            printf("  FAIL a transfer started over a running one\n");
            fails++;
        }
        dma_p = host_ptr(spi[3]);
        dma_left = spi[4];
        dma_t = now;
        spi[4] = NONE;
    }
}
static void dma_run(void)
{
    while (dma_left && !stuck && dma_t + 8u * FM1_TICKS_PER_US / LINE_BPS <= now) {
        uint32_t k = (uint32_t)((now - dma_t) * LINE_BPS / (8u * FM1_TICKS_PER_US));
        if (!k)
            break;
        if (k > dma_left)
            k = dma_left;
        dma_t += (uint64_t)k * 8u * FM1_TICKS_PER_US / LINE_BPS;
        dma_left -= k;
        while (k--)
            panel_byte(*dma_p++);
        if (!dma_left)
            spi[0] |= 0x8000u;
    }
}
static void lcd_tick(void);
#define BLOCK (5800u * FM1_TICKS_PER_US)
#define RENDER (4850u * FM1_TICKS_PER_US)
static int render_on;                      /* the render has the CPU for RENDER of every BLOCK: the main loop held */
static void pass(uint32_t counts)          /* time: the DMA, and the tick each 100 us */
{
    static uint64_t next;
    uint64_t end = now + counts;
    if (render_on && irq_on && !in_tick && now % BLOCK < RENDER)
        end += RENDER - now % BLOCK;
    spi_take();
    while (now < end) {
        if (tick_on && irq_on && !in_tick && next <= now) {
            next = now + 100u * FM1_TICKS_PER_US;
            in_tick = 1;
            irq_on = 0;
            ticks_run++;
            lcd_tick();
            spi_take();
            irq_on = 1;
            in_tick = 0;
        }
        now += end - now < 24u ? end - now : 24u;
        dma_run();
    }
}
static uint32_t *reg(uint32_t addr)
{
    pass(1u + (uint32_t)rand() % 6u);
    switch (addr) {
    case 0x50080u: return &pc_out;
    case 0x50088u: return &pc_dir;
    case 0x50000u: return &pa_out;
    case 0x50008u: return &pa_dir;
    case 0x51020u: return &iomap;
    default: return &spi[(addr - 0x11D00u) / 4u];
    }
}
#define FM1_LCD_REG(addr) (*reg(addr))
#define fm1_lcd_read fm1_lcd_read_hw           /* (its ssync is the chip's; nothing here reads the panel) */
#include "fm1_lcd_hw.h"
#undef fm1_lcd_read
static int fm1_lcd_read(void *p, uint32_t n, uint32_t b) { (void)b; memset(p, 0, n); return -1; }
static uint32_t fm1_ticks(void) { pass(2u); return (uint32_t)now; }
static void fm1_delay_ms(uint32_t ms) { pass(ms * 1000u * FM1_TICKS_PER_US); }
static uint32_t plat_lock(void)
{
    uint32_t was = (uint32_t)irq_on;
    pass(1u + (uint32_t)rand() % 6u);
    irq_on = 0;
    return was;
}
static void plat_unlock(uint32_t f) { spi_take(); irq_on = (int)f; pass(1u); }
static void ram_read(void) { pass((uint32_t)rand() % 24u); }   /* up to 1 us */
#define Q(v) (*(ram_read(), &(v)))
#define FM1B_LCD_PANEL 0
#include "lcd.c"
#define APP_CANVAS_PX (240u * 40u)
#define __attribute__(x)                   /* (gfx.c's .pool section: not on the host) */
#include GFX_C
static const uint8_t *host_ptr(uint32_t a)
{
#define IN(buf) if (a - (uint32_t)(uintptr_t)(buf) < sizeof(buf)) return (const uint8_t *)(buf) + (a - (uint32_t)(uintptr_t)(buf))
    IN(cv_mem);
    IN(lcd_small);
    IN(lcd_fillbuf);
    printf("  FAIL a transfer from outside the buffers\n");
    exit(1);
}

static void want(const char *what, int ok)
{
    printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    fails += !ok;
}
static uint32_t hangs;                     /* calls that took over 0.25 s: no transfer is longer than 4 ms */
static void timed(uint64_t t0) { hangs += now - t0 > 250000u * FM1_TICKS_PER_US; }
static uint32_t load;                      /* the render's share of the main loop's time here, per cent */
static void work(uint32_t us)              /* the main loop computes; now and then the render has the CPU 4.8 ms */
{
    pass(us * FM1_TICKS_PER_US);
    if (load && (uint32_t)rand() % 100u < load)
        pass(4800u * FM1_TICKS_PER_US);
}
/* a canvas of w x h at (x, y), each row its own colours, drawn in time, then sent; the picture kept */
static void put(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t from)
{
    uint16_t c = (uint16_t)rand();
    uint32_t i, j;
    uint64_t t0 = now;
    cv_begin(w, h, c);
    for (j = 0; j < h; j++) {
        if (j % 4u == 0)
            work(10u);
        for (i = 0; i < w; i += 1u + (uint32_t)rand() % 5u)
            cv_pset((int32_t)i, (int32_t)j, (uint16_t)rand());
    }
    for (j = from; j < h; j++)
        memcpy(&want_px[(y + j) * 240u + x], &cv_px[j * w], w * 2u);
    if (from)
        cv_blit_from(x, y, from);
    else
        cv_blit(x, y);
    timed(t0);
}
static void fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c)
{
    uint32_t i, j;
    uint64_t t0 = now;
    lcd_fill(x, y, w, h, c);
    timed(t0);
    for (j = y; j < y + h; j++)
        for (i = x; i < x + w; i++)
            want_px[j * 240u + i] = swap16(c);
}
static int same(void)
{
    uint64_t t0 = now;
    lcd_sync();
    timed(t0);
    pass(1000);
    return !memcmp(gram, want_px, sizeof gram);
}
static void frame(void)
{
    uint32_t y, k;
    switch (rand() % 6) {
    case 0: case 1:                        /* a list: the header, rows of 20 and heads of 14, the rest cleared */
        put(0, 0, 240, 24, 0);
        put(0, 24, 240, 1, 0);
        for (y = 25; y + 20u <= 224u; y += k)
            put(0, y, 240, k = rand() % 5 ? 20u : 14u, 0);
        for (; y < 240u; y += k)
            put(0, y, 240, k = 240u - y < 20u ? 240u - y : 20u, 0);
        break;
    case 2:                                /* a page's bands, the whole canvas each */
        for (y = 24; y < 144u; y += 40u)
            put(0, y, 240, 40, 0);
        break;
    case 3:                                /* cells, narrow */
        for (k = 0; k < 8u; k++)
            put(4u + k * 29u, 40u + (uint32_t)rand() % 90u, 27, 46, 0);
        break;
    case 4:                                /* rows here and there, a part of one, a cell between */
        put(0, 60, 240, 20, 0);
        put(0, 80, 240, 20, 0);
        put(0, 140, 240, 20, 7);
        put(0, 160, 240, 20, 0);
        put(9, 180, 101, 13, 0);
        put(0, 180, 240, 20, 0);
        break;
    default:
        put(0, 0, 240, 24, 0);
        fill(0, 24, 240, 50, (uint16_t)rand());
        put(0, 74, 240, 30, 0);
        fill(17, 80, 31, 9, (uint16_t)rand());
        put(0, 104, 240, 5, 0);
    }
}

/* ten rows drawn, 0.25 ms of work each, in the 0.95 ms the render leaves of every 5.8 -> the time to the last one's start
 * (lcd_mark's), us; 0: not timed once, when it started */
static uint32_t list_us(int tick)
{
    uint32_t i, early, left;
    same();
    tick_on = tick;
    load = 0;
    render_on = 1;
    lcd_mk_n = lcd_mk_sum = lcd_mk_max = 0;
    uint32_t t0 = fm1_ticks();
    for (i = 0; i < 10u; i++) {
        cv_begin(240, 20, (uint16_t)i);
        for (left = 250u; left; left--)
            pass(FM1_TICKS_PER_US);
        memcpy(&want_px[(24u + i * 20u) * 240u], cv_px, 240u * 20u * 2u);
        cv_blit(0, 24 + i * 20u);
    }
    lcd_mark(t0);
    early = lcd_mk_n;
    if (!early && lcd_qh - lcd_qt < 2u)
        return 0;
    lcd_sync();
    render_on = 0;
    return lcd_mk_n == 1u && lcd_mk_sum == lcd_mk_max ? lcd_mk_max : 0u;
}

int main(void)
{
    uint32_t i, bad, w0, k;
    spi[2] = spi[4] = NONE;
    srand(1);
    fm1_lcd_hw_init();
    fill(0, 0, 240, 240, 0);
    for (k = 0; k < 3u; k++) {
        static const char *const N[3] = {"300 random frames, the tick on: the panel as drawn",
                                         "300 random frames, the tick masked", "300 random frames, a render between"};
        tick_on = k != 1u;
        load = k == 2u ? 10u : 0u;
        hangs = 0;
        for (i = bad = 0; i < 300u && hangs < 3u; i++) {
            frame();
            if (i % 3u == 0 && !same())
                bad++;
        }
        want(N[k], !bad && same());
        want("  and no wait outlasts its transfers", !hangs);
    }
    {                                      /* a lock held across the draw (lcd_blit_clear's; the crash screen's cli) */
        uint32_t f = plat_lock();
        for (i = bad = 0; i < 20u; i++)
            frame();
        bad = !same();
        plat_unlock(f);
        want("drawn with the interrupts off", !bad && irq_on);
    }
    /* two rows handed over, then the render for 4.8 ms: both are out at its end, by the tick alone, in one window */
    same();
    tick_on = 1;
    load = 0;
    w0 = win_n;
    put(0, 24, 240, 20, 0);
    put(0, 44, 240, 20, 0);
    want("the second row waits behind the first", lcd_qh - lcd_qt == 2u);
    pass(4800u * FM1_TICKS_PER_US);
    want("both sent while the main loop is held", lcd_qh == lcd_qt && !memcmp(gram, want_px, sizeof gram));
    want("in one window", win_n - w0 == 1u);
    /* a list's ten rows, the main loop getting 0.95 ms of every 5.8 */
    k = list_us(1);
    w0 = list_us(0);
    want("a list under a render, the tick on and masked", same());
    printf("       to its last row's start: %u us; without the tick %u us\n", (unsigned)k, (unsigned)w0);
    want("within 32 ms, at most two thirds of the time without the tick", k && k < 32000u && k * 3u <= w0 * 2u);
    /* the DMA never done: a wait ends, counted, and drawing goes on after */
    put(0, 24, 240, 20, 0);
    put(0, 44, 240, 20, 0);
    stuck = 1;
    k = fm1_lcd_timeouts;
    tick_on = 0;
    lcd_sync();
    want("a stuck transfer: the wait ends, counted once, the queue empty", fm1_lcd_timeouts == k + 1u && lcd_late.n == 1u &&
         lcd_late.who == LCD_W_SYNC && lcd_late.h - lcd_late.t >= 1u && lcd_qh == lcd_qt);
    stuck = 0;
    dma_left = 0;
    printf("lcd-queue: %s (%u ticks, %u windows)\n", fails ? "FAILED" : "all passed", (unsigned)ticks_run, (unsigned)win_n);
    return fails != 0;
}
