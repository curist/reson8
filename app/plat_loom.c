/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8 on the FM-1: its platform extras beyond fm1-base's plat.h (app.h), on felucca-bsp's helpers (the second
 * core is fm1-base's: fm1.toml cpu2 = true, plat_cpu2_*). Part
 * of the app's unity build (app.c), compiled inside fm1-base's (device/unity.c: after the platform, before its
 * main_fm1.c); the simulator's are in host.c. */
/* the render's load: measured around each block (app_render), its peak for the Status page */
static volatile uint32_t audio_peak_pct;
uint32_t plat_cpu_peak_pct(void)
{
    uint32_t p = audio_peak_pct;
    audio_peak_pct = 0;
    return p;
}
static uint32_t render_t0(void) { return fm1_ticks(); }
#if FM1B_AUDIO_RING
static int render_ahead(void) { return plat_audio_ahead(); }   /* (local fork) fm1-base's output ring: the guard's */
#else
static int render_ahead(void) { return -1; }
#endif
static uint32_t render_pct(uint32_t t0, uint32_t n)   /* the block's share of its time (n frames at 44.1 kHz), % */
{
#if FM1B_AUDIO_RING
    uint32_t us = (fm1_ticks() - t0 - plat_audio_nested_ticks()) / FM1_TICKS_PER_US;   /* (the outputs' interrupt
                                                     * inside this render is not its time) */
#else
    uint32_t us = (fm1_ticks() - t0) / FM1_TICKS_PER_US;
#endif
    uint32_t budget = n * 1000000u / 44100u, pct = us * 100u / budget;
    if (pct > audio_peak_pct)
        audio_peak_pct = pct;
    return pct;
}

/* the profiler's clock: the 24 MHz timer, which both cores read alike (the CPU's cycle counter is the first core's:
 * the second core's job is timed too, engine.c core2_job) */
uint32_t plat_cycles(void) { return fm1_ticks(); }

/* the supplies as fm1-base set them at start (the Status page), the last crash */
static uint8_t vdc14_level, sysvdd_level;
int plat_vdc14_mv(void) { return 1250 + 50 * vdc14_level; }
int plat_sysvdd_mv(void) { return 930 + 30 * sysvdd_level; }
int plat_last_crash(uint32_t v[5])                   /* fm1_crash (.noinit): a warm reset keeps it, power-off clears it */
{
    if (fm1_crash.magic != FM1_CRASH_MAGIC)
        return 0;
    v[0] = fm1_crash.vec, v[1] = fm1_crash.pc, v[2] = fm1_crash.emu, v[3] = fm1_crash.dbg, v[4] = fm1_crash.rets;
    return 1;
}

/* the copy before the current one (storage.c keeps it while it can: the pool's next older): a stream torn across
 * objects falls back to the save before (project.c load_stream). fm1-base's storage.c, in the same unit */
int plat_store_load_prev(uint32_t obj, void *dst, uint32_t max) { return flash_ok ? st_load_prev(obj, dst, max) : -1; }
int loom_store_save(uint32_t obj, const void *src, uint32_t len) { return plat_store_save(obj, src, len); }

/* the development readout (APP_LOG, `fm1_remote.py log`), seventeen lines, the erases counted since boot:
 *   erase sl N held M      N: erases that took the sliced path (failed ones too); M: hold events (plat_flash_held): an
 *                          erase that held the interrupts off for all of it, and one erase can count twice (the part
 *                          would not suspend, then the read-back fallback)
 *   erase us X win W nos K X: the longest sliced erase's windows summed (us); W: the most windows one erase took (> 1
 *                          is a real suspend: about 8-17 at 1 ms; 1 is an erase waited out whole); K: suspends that
 *                          showed no SUS bit
 *   usb in P dry D full F miss M stall S   USB audio's input since the start (plat_usb_audio_stats): P packets
 *                          sent, D the ring run dry (a frame repeated), F full (a block dropped), M an IN token that
 *                          found no packet ready (a hole in the computer's recording), S the computer stopped reading
 *   bands main B moved V   since the last read (it clears them), the page's main area and then the knobs' row ("knob"):
 *                          B the banded draws (more than one pass), V those a later pass of which saw the state move
 *   bands main us max X mean Y  how long after a banded draw's first band reached the screen its last one did, us: the
 *                          time a change across the bands shows torn
 *   scan A B C D (x2)      the panel's scan line, eight reads 2 ms apart (~41 lines a read, 344 a frame)
 *   scan n N held H late L us U   the cells sent clear of the scan (lcd.c lcd_blit_clear): sent, waited, gave up
 *                          waiting, the longest wait (us); scan at A .. B: the line each began at against the cell's top
 *                          (+1000); scan read us R lock us K: one read's time, the longest locked read and start
 *   list full F part P     since the last read, a SEL list's redraws (pages/draw_list.c draw_list): F whole, P only rows changed
 *   list us max X mean Y   a whole redraw's time, us, from its start (its list_build too) to the start of its last
 *                          transfer, which the queue may hold after draw_list is done (lcd.c lcd_mark)
 *   list us begin B paint P build Q  of a whole redraw, means: B its rows' canvases started (cv_begin: the wait for the
 *                          transfer that still reads that part of the canvas, then the clear), P its rows drawn; Q
 *                          list_build a frame (a mean: the frames that skip it count 0)
 *   list us send S hash H  of a whole redraw, means: S its rows' sends (lcd_blit: queued, or a window and the first
 *                          transfer's start), H the rows' hashes
 *   lcd late N us max U    since the start: the waits for the panel's SPI that ran out (lcd.c lcd_late: 0, always), and
 *                          the longest wait of the queue, us (a transfer is 1.8 ms at most, a render over it 5)
 *   lcd last who W q H T   when N is not 0, the last one: 1 lcd_sync, 2 a canvas, 3 the queue full, 4 a command, 5 the
 *                          scan line; the queue's head and tail; lcd con C cnt K timeouts M: SPI1's CON and CNT, and
 *                          those with the transfer truly not done (fm1_lcd_timeouts)
 * (The log frame carries 43 characters a line, `log_line_send`: line 2 stays within it up to 5-digit us, 3-digit win and nos; only
 * absurd values pass it and are cut.) The longest interrupts-off window is the log's own "gap" (the longest 10 kHz tick gap, us, hex; read clears it). */
static void log_nums(void (*line)(const char *t), const char *const *L, const uint32_t *v, uint32_t n)
{
    char b[56], *q = b, t[11];
    uint32_t i;
    for (i = 0; i < n; i++) {
        const char *l = L[i];
        uint32_t x = v[i], k = 0;
        while (*l)
            *q++ = *l++;
        do t[k++] = (char)('0' + x % 10u); while ((x /= 10u) != 0 && k < 10u);
        while (k)
            *q++ = t[--k];
    }
    *q = 0;
    line(b);
}
void app_log(void (*line)(const char *t))
{
    static const char *const L1[2] = {"erase sl ", " held "};
    static const char *const L2[3] = {"erase us ", " win ", " nos "};
    const uint32_t a[2] = {
#if FM1B_ERASE_SLICED
        flash_sliced, plat_flash_held()
#else
        0u, plat_flash_held()
#endif
    };
    const uint32_t c[3] = {
#if FM1B_ERASE_SLICED
        flash_sliced_us, flash_sl_win, flash_sl_nosus
#else
        0u, 0u, 0u
#endif
    };
    log_nums(line, L1, a, 2);
    log_nums(line, L2, c, 3);
    {
        static const char *const L3[5] = {"usb in ", " dry ", " full ", " miss ", " stall "};
        plat_usb_audio_stats_t us;
        plat_usb_audio_stats(&us);
        const uint32_t u[5] = {us.in_packets, us.in_underruns, us.in_overruns, us.in_missed, us.in_stalls};
        log_nums(line, L3, u, 5);
    }
    {                                                /* the panel's scan line: eight reads 2 ms apart (it climbs ~41
                                                      * a read, 344 lines a frame), and the cells' writes that waited
                                                      * for the scan to leave their rows since the last read (lcd.c
                                                      * lcd_blit_clear: how many, the longest wait in us) */
        static const char *const L5[4] = {"scan ", " ", " ", " "};
        static const char *const L6[4] = {"scan n ", " held ", " late ", " us "};
        static const char *const L7[2] = {"scan at ", " .. "};
        static const char *const L8[2] = {"scan read us ", " lock us "};
        uint32_t s[8], t0 = plat_ticks24(), t;
        for (int i = 0; i < 8; i++) {
            while ((t = plat_ticks24() - t0) < (uint32_t)i * 2000u * PLAT_TICKS_PER_US)
                ;
            s[i] = (uint32_t)lcd_scanline(0);
        }
        log_nums(line, L5, s, 4);
        log_nums(line, L5, s + 4, 4);
        {
            const uint32_t r[4] = {lcd_scan_n, lcd_scan_held, lcd_scan_late, lcd_scan_us_max};
            const uint32_t a[2] = {(uint32_t)(lcd_scan_at_min + 1000), (uint32_t)(lcd_scan_at_max + 1000)};
            log_nums(line, L6, r, 4);
            log_nums(line, L7, a, 2);                /* (+1000: the line each send began at, against the box's top) */
            {
                uint32_t tr = plat_ticks24(), q[2];
                lcd_scanline(0);
                q[0] = (plat_ticks24() - tr) / PLAT_TICKS_PER_US;
                q[1] = lcd_scan_lock_us;
                log_nums(line, L8, q, 2);
            }
            lcd_scan_n = lcd_scan_held = lcd_scan_late = lcd_scan_us_max = lcd_scan_lock_us = 0;
            lcd_scan_at_min = 0x7FFF;
            lcd_scan_at_max = -0x7FFF;
        }
    }
    {                                                /* the waits for the panel's SPI (lcd.c lcd_late) */
        static const char *const L13[2] = {"lcd late ", " us max "};
        static const char *const L14[3] = {"lcd last who ", " q ", " "};
        static const char *const L15[3] = {"lcd con ", " cnt ", " timeouts "};
        const uint32_t a[2] = {lcd_late.n, lcd_late.us_max};
        const uint32_t b[3] = {lcd_late.who, lcd_late.h, lcd_late.t}, c[3] = {lcd_late.con, lcd_late.cnt, fm1_lcd_timeouts};
        log_nums(line, L13, a, 2);
        if (lcd_late.n) {
            log_nums(line, L14, b, 3);
            log_nums(line, L15, c, 3);
        }
    }
    for (int r = 0; r < GB_N; r++) {                 /* the banded draws since the last read (gfx_loom.c gfx_bands) */
        static const char *const L3[2][2] = {{"bands main ", " moved "}, {"bands knob ", " moved "}};
        static const char *const L4[2][2] = {{"bands main us max ", " mean "}, {"bands knob us max ", " mean "}};
        const uint32_t b[2] = {gfx_banded[r], gfx_moved_rg[r]};
        const uint32_t d[2] = {gfx_spread_max[r], gfx_banded[r] ? gfx_spread_sum[r] / gfx_banded[r] : 0u};
        log_nums(line, L3[r], b, 2);
        log_nums(line, L4[r], d, 2);
        gfx_banded[r] = gfx_moved_rg[r] = gfx_spread_max[r] = gfx_spread_sum[r] = 0;
    }
    {                                                /* a SEL list's redraws since the last read (pages/draw_list.c draw_list) */
        static const char *const L9[2] = {"list full ", " part "};
        static const char *const L10[2] = {"list us max ", " mean "};
        static const char *const L11[3] = {"list us begin ", " paint ", " build "};
        const uint32_t n = list_t_full ? list_t_full : 1u;
        const uint32_t a[2] = {list_t_full, list_t_part}, b[2] = {lcd_mk_max, lcd_mk_sum / (lcd_mk_n ? lcd_mk_n : 1u)};
        const uint32_t c[3] = {list_t_begin / n, list_t_paint / n, list_t_frames ? list_t_build / list_t_frames : 0u};
        log_nums(line, L9, a, 2);
        log_nums(line, L10, b, 2);
        log_nums(line, L11, c, 3);
        {
            static const char *const L12[2] = {"list us send ", " hash "};
            const uint32_t d[2] = {list_t_send / n, list_t_hash / n};
            log_nums(line, L12, d, 2);
        }
        list_t_send = list_t_hash = 0;
        lcd_mk_n = lcd_mk_sum = lcd_mk_max = 0;
        list_t_full = list_t_part = list_t_begin = list_t_paint = list_t_build = list_t_frames = 0;
    }
}

/* boot (app_init): the profiler's clock, the supplies */
static void plat_loom_init(void)
{
    vdc14_level = (uint8_t)fm1_vdc14();
    sysvdd_level = (uint8_t)fm1_sysvdd();
}
