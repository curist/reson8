/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8 on fm1-base: the app's unity build (compiled into fm1-base's device/unity.c after the platform, and into its
 * simulator host/plat_host.c) and the glue between fm1-base's contract (app.h) and LOOM-8's parts: its drawing
 * (gfx_loom.c), the engine (engine.c; the DSP and the sequencer in dsp/ and seq/, their own -O2 units), the project
 * (project.c), the factory presets (presets.c), the pages (pages/pages.c, its parts beside it), the input (ui/ui.c, its parts beside it), the SysEx diagnostics (samples.c), and on the FM-1 its
 * platform extras (plat_loom.c: the second core, the profiler's clock, the supplies). */
#include "instruments.h"                        /* the region's directory: instr_find, instr_ok (app_init's log, app_ui_init's
                                             * notice; instruments.c is below, in this same build) */
#include "dsp/hybrid.h"                         /* hyb_bank_hook_set (instr_find), hyb_builtin_hook, hyb_resolve_all,
                                                 * hyb_instr_forget */
#include "container.c"
#include "instruments.c"
#include "presets.c"
#ifdef PLAT_HOST
static uint8_t host_rendering;                      /* (a text asked for in it stops the simulator: names.h, pages/state.c) */
#endif
#include "gfx_loom.c"
#define SP_FAST                                  /* splash.c: fastmath's cosine and exponential */
#include "splash.c"
#include "engine.c"
#include "project.c"
#include "pages/pages.c"
#include "ui/ui.c"
#include "midicc.c"
#include "samples.c"
#include "settings_sx.c"
#include "audition.c"
#ifndef PLAT_HOST
#include "plat_loom.c"
#else
static uint32_t render_t0(void);
static uint32_t render_pct(uint32_t t0, uint32_t n);
static int render_ahead(void);          /* the output ring's spare blocks at its takes since the last block, -1 none */
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
static void work_begin(void);
static int work_end(uint32_t n);
#endif
static int load_force = -1;             /* the script's "load N": the guard sees N %, -1 measured (host.c) */
static void host_c2_env(void);          /* LOOM_C2_REFUSE / LOOM_C2_SEED / LOOM_C2_DIMS / LOOM_MIX_DUMP (host.c) */
#endif

_Static_assert(HBS_PICK_BYTES == 4 * (HYB_PICK_SHORT + HYB_PICK_LONG), "four short and four long guitar contacts");
_Static_assert(OBJ_NOBJ == 2 + NPROJ * PROJ_NOBJ + 2 + 1 && OBJ_PROJ0 == 2 && OBJ_UP0 == OBJ_PROJ0 + NPROJ * PROJ_NOBJ,
               "the store map lists every object (APP_STORE_MAP; the projects and OBJ_UP0, OBJ_UP1 pooled)");
_Static_assert(APP_RES_BASE >= PLAT_DATA_LO && APP_RES_BASE + APP_RES_SECTORS * 4096u <= 0xDC000u &&
               !(APP_RES_BASE & 0xFFFu),
               "the instruments' region: whole sectors of the data area, clear of the panel calibration at 0xDC000");
               /* (device/res.c bounds it by PLAT_DATA_HI only: this is the app's own, tighter, map) */
_Static_assert(APP_RES_BASE >= APP_STORE_POOL_BASE + APP_STORE_POOL_N * 4096u, "the region is not the store's pool");
_Static_assert(APP_RES2_BASE >= 0xEA000u && APP_RES2_BASE + APP_RES2_SECTORS * 4096u <= 0xFC000u &&
               !(APP_RES2_BASE & 0xFFFu),
               "run B: whole sectors of USR, clear of the radio's trim band below and Felucca's globals above");
_Static_assert(APP_RES2_BASE >= APP_RES_BASE + APP_RES_SECTORS * 4096u, "run B is clear of run A");

/* the lights: LOOM-8's (the unlit buttons glowing, keys dim, PLAY green or red) on fm1-base's plat_lights */
void loom_lights(uint32_t buttons, uint32_t keys, int glow, uint32_t dim_keys, int red, uint32_t no_glow_buttons)
{
    uint32_t play = 1u << B_PLAY, b = buttons, dim = glow ? ((1u << NB) - 1u) & ~buttons & ~no_glow_buttons : 0u;
    if (!red) {                                     /* PLAY's green LED, unless recording */
        b = (b & ~play) | (buttons & play ? LED_PLAY_GREEN : 0u);
        dim = (dim & ~play) | (dim & play ? LED_PLAY_GREEN : 0u);
    }
    plat_lights(b, keys, dim, dim_keys & ~keys, glow || dim_keys ? 2 : 0);
}

/* ---- the contract */
static uint8_t usb_two;                             /* SETTINGS' USB AUDIO at stereo, as last seen (usb_stereo_poll) */
static int8_t boot_load;                            /* the start's project_load, until app_frame has said a refusal */
void app_init(void)
{
#ifndef PLAT_HOST
    plat_loom_init();
#if FM1B_CACHE_RAM
    if (plat_cache_ram()->status != PLAT_CR_OK)    /* its test failed: the objects there (app.h CR_*) are not RAM. It
                                                    * stops here and the watchdog restarts it: twice starts safe mode,
                                                    * which doesn't run the app (LOOM 34509a95) */
        __builtin_trap();
#endif
#endif
    /* the instruments' region: the directory the package carries (device/res.c: this build's, or none). app_ui_init
     * says it again on the screen and in the log, once the screen has its messages back (ui_init clears them). The
     * finder is wired here, before a note can start, and every declared set is parsed once: a package whose region
     * lacks one, or whose entry hyb_parse refuses, says so here rather than at the first note (the voice falls back to
     * the exciter, which is the documented floor) */
    hyb_bank_hook_set(instr_find);
    hyb_builtin_hook = instr_builtin;               /* the piano is the region's too (identity 1): parsed once, at the first
                                                     * hyb_init or resolve; one the region lacked now is retried by app_ui_init */
    synth_wt = instr_wavetables();                  /* the frames engine's tables, read in place (0 without them: frames is
                                                     * silent and its picture empty). Before engine_init and the second core;
                                                     * app_ui_init says it again for a region written while running */
    hyb_pick_set(instr_pick());
    synth_vox = instr_vox();                        /* VOX's glottal table, read in place (0 without it: VOX is silent),
                                                     * set with the wavetables above and again in app_ui_init */
    if (!instr_ok())
        plat_log("instruments: MISSING - reinstall");
    else
        plat_log(hyb_resolve_all() ? "instruments: OK" : "instruments: one is missing - reinstall");
    presets_find();                                 /* the factory presets (the region's, or the built-in few): before a new
                                                     * project's defaults take theirs */
    boot_load = (int8_t)project_load(project_last_slot());   /* the slot used last; defaults when nothing (or another
                                                     * format) is saved. Refused: said once the screen is on (app_frame) */
    if (boot_load == -1 && proj_slot < NPROJ)
        band_last = 0;                              /* (nothing saved: it is on the first band, so NEW PROJECT draws another) */
    presets_load();
    engine_init(&pats, proj_par);
    project_apply();
    usb_two = USBA_AT(proj.usb_full) == 2u;
    plat_usb_audio_stereo(usb_two);                 /* (before USB starts: what the computer first sees) */
#ifndef PLAT_HOST
    /* (local fork) always both cores: no project setting turns the second off. At 320 MHz there is no reason to, and
     * upstream's saved one-core choice (a debug build honoured it) left a song on one core unnoticed, 2026-11-30.
     * The platform has no fallback either (FM1_CPU1_FALLBACK 0): a failed start restarts the FM-1 */
    if (plat_cpu2_set(1) == 0)                      /* the second core: at power-on, before the timers and before any render
                                                     * (the I2S clocks already run, silent: fm1-base e3e4b0a) */
        engine_set_core2(plat_cpu2_run, plat_cpu2_wait);
#else
    host_c2_env();                                  /* (the seeded second core and the mix dump: before the first block) */
    engine_set_core2(plat_cpu2_run, plat_cpu2_wait);
#endif
}

volatile uint32_t app_blocks;
void app_render(int32_t *lr, uint32_t n, uint32_t gain_q12)
{
    app_blocks++;                                   /* (once a block: AUDIO TO's arbiter waits two before it lends the USB ring on) */
    uint32_t t0 = render_t0(), pct;
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
    int wl;
    work_begin();                                   /* (the simulator's count of the block's work: host.c) */
#endif
#ifdef PLAT_HOST
    host_rendering = 1;
#endif
    engine_render(lr, n, gain_q12);
#ifdef PLAT_HOST
    host_rendering = 0;
#endif
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
    wl = work_end(n);
#endif
    pct = render_pct(t0, n);
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
    if (wl >= 0)
        pct = (uint32_t)wl;
#endif
#ifdef PLAT_HOST
#ifdef PLAT_WEB
    pct = load_force >= 0 ? (uint32_t)load_force : 0u;   /* a browser's timing is not the FM-1's */
#else
    pct = load_force >= 0 ? (uint32_t)load_force : pct;
#endif
#endif
    engine_load(pct, render_ahead());               /* the overload guard's input */
}

void app_panic(void)
{
    engine_transport(0);
    engine_panic();
    ui_keys_quiet();                         /* (the platform's own screens run now: no key plays, ui/keys_tick.c tk_predict) */
}
#ifndef PLAT_HOST
/* the voices that may hold a parsed set, cut, and the render that cut them waited out (spec 4.6; the forget is before
 * this, so a note from the next set-up on takes the exciter, not a set: the set-up's table refills on hyb_gen). The platform's flows (main_fm1.c: the restore, the
 * resource write, an update that did not commit) panicked once at their start, but the render drains MIDI in all
 * through them (engine.c, plat_midi_in): a note that came in since may sound on a set the parse is about to rewrite.
 * Three blocks after the cut is queued (app_blocks counts at a block's start): the first drains it, the 4 ms fade and
 * the off land in it or the second, the third's start says the second is done, both cores. Bounded: a render that
 * stalls renders no voice meanwhile, and the main loop does not hang on it */
static void sets_quiet(void)
{
    uint32_t b0, t0 = plat_ms();
    engine_panic();
    b0 = app_blocks;
    while (app_blocks - b0 < 3u && plat_ms() - t0 < 100u)
        ;
}
#endif
static uint8_t sp_on;                               /* the pluck splash runs (below) */
/* the bold face and the two big ones, in the region's run B (instr_bigface; upstream LOOM 4dbbc8f1's res_load): found
 * again at the splash and by app_ui_init (a resource write runs it); without them S stands in (gfx_loom.c) */
static void res_load(void)
{
    loom_bigface(instr_bigface(LFONT_BIG_LEN));
    presets_find();                          /* (the factory presets: the region's, or the built-in few; presets.c) */
}
void app_ui_init(void)                       /* boot; again after an update that did not happen, a restore, a resource
                                              * write (main_fm1.c res_rx: the instruments may be there now) */
{
    static uint8_t booted;
    if (booted) {
        hyb_instr_forget();                  /* the region may have been written: the parsed sets are stale. Not at
                                              * boot: app_init has just parsed them (the pluck splash's spec 5.1) */
        /* no voice holds a set while it is parsed again. (The host renders between its commands, on this thread: no
         * render runs here, and a voice held across `res` reads its set again only after the parse, of the same
         * bytes; tests/scenarios/res_hybrid.xy) */
#ifndef PLAT_HOST
        sets_quiet();
#endif
        hyb_resolve_all();                   /* parsed again, here on the main loop: the render only reads the set-up's
                                              * table of them (hyb_tab_fill), and a set the region lacks is the exciter */
    }
    booted = 1;
    res_load();
    synth_wt = instr_wavetables();           /* the tables again: 0 until a region holds them (a device's valid region never
                                              * goes back; the host's `res 0` and `res 1` do). The set-up latches it a stretch */
    hyb_pick_set(instr_pick());
    synth_vox = instr_vox();                 /* the glottal table again, as the wavetables: 0 until the region holds it */
    hyb_builtin_retry();                     /* a piano the region lacked at boot, if it is there now (main loop; state last) */
    ui_init();
    if (!sp_on)                              /* the splash owns the screen until it ends (the boot runs this after the
                                              * power-on splash): cleared then, not now, or the screen flashes */
        ui_clear();
    if (!instr_ok())
        ui_say("SOUNDS", "missing: reinstall");
}
/* the USB MIDI host (SETTINGS' USB PORT, saved: LOOM b733cd4c). The FM-1 starts as a computer's device all the same
 * (the installer, the backup tools): the host starts once no computer has been on the port for PORT_GRACE_MS */
#define PORT_GRACE_MS 3000u
static uint32_t no_pc;                              /* ms_stamp: since no computer is on the port, host wanted */
static void app_usb_port(void)
{
    no_pc = 0;
    plat_usb_host((proj.rsv[9] & USB_HOST_ON) != 0);
}
/* what changed, said; a session's end releases the notes its keys held */
static void usb_host_poll(void)
{
    static const name_t MSG[][2] = {{0, 0}, {N_S_USB_MIDI_HOST, N_S_USE_A_POWERED_HUB}, {N_S_USB, N_S_TO_A_COMPUTER}, {N_S_USB_MIDI, N_S_CONNECTED}, {N_S_NO_USB_MIDI, N_S_ON_THAT_DEVICE}, {N_S_NOT_SUPPORTED, N_S_A_LOW_SPEED_DEVICE}, {N_S_USB_MIDI, N_S_LOST}};
    int m = plat_usb_host_msg();
    if (!(proj.rsv[9] & USB_HOST_ON) || plat_usb_host_state() != USBH_OFF || plat_usb_alive())
        no_pc = 0;
    else if (!no_pc)
        no_pc = ms_stamp(plat_ms());
    else if (plat_ms() - no_pc >= PORT_GRACE_MS)
        app_usb_port();
    if (plat_usb_lost())
        for (int t = 0; t < NTRK; t++)
            engine_keys_off(t);
    if (m > USBH_MSG_NONE && m <= USBH_MSG_LOST) {
        if (m == USBH_MSG_NOMIDI || m == USBH_MSG_LOW || m == USBH_MSG_LOST)
            say_no(TXT(MSG[m][0]), TXT(MSG[m][1]));
        else
            say(TXT(MSG[m][0]), TXT(MSG[m][1]));
    }
}
/* SETTINGS' USB AUDIO at stereo: the FM-1 a two-channel input to the computer. It leaves USB for that and comes back, MIDI
 * too, so once the knob has rested, and not while a backup streams or a restore writes (store_held; an update runs with
 * no frames at all). A project's load keeps the FM-1's own setting (project_device_get), so it never gets here */
#define USB_STEREO_REST_MS 600u
static void usb_stereo_poll(void)
{
    static uint32_t since;
    const uint8_t want = USBA_AT(proj.usb_full) == 2u;
    if (want != usb_two) {
        usb_two = want;
        since = plat_ms();
    } else if (!store_held && plat_ms() - since >= USB_STEREO_REST_MS)
        plat_usb_audio_stereo(usb_two);             /* (no change: nothing; again and again, as it is refused as a host) */
}
static void splash_frame(void);
void app_frame(void)
{
    engine_pool_poll();                            /* (the pool's clear: a slice a call, never in the interrupt) */
    plat_usb_audio_full(proj.usb_full != USBA_FOLLOW);   /* SETTINGS' USB AUDIO: follows the knob, or full (stereo too) */
    usb_stereo_poll();
    plat_bt_audio_full(audio_bt_full());            /* SETTINGS' BT AUDIO: follows the knob, or full */
    usb_host_poll();
    if (sp_on)
        splash_frame();
    else {
        if (boot_load) {                            /* (an empty slot, a first start, is nothing to say) */
            if (proj_slot >= NPROJ)
                say_load_refused(boot_load);
            boot_load = 0;
        }
        ui_frame();
    }
}
void app_input_only(void)
{
    if (sp_on)
        ui_input_swallow();
    else
        ui_input_only();
}
void app_say(text_in a, text_in b) { ui_say(a, b); }
void app_redraw(void) { ui_redraw(); }
int app_sysex(const uint8_t *p, uint32_t n) { return smp_frame(p, n) || set_frame(p, n); }

/* the pluck splash (splash.c; docs/superpowers/specs/2026-11-20-pluck-splash-design.md): the name over ten strings,
 * still at power-on (app_splash), then from the main loop's first frame on (app_frame) plucked, vibrating and frozen
 * on this boot's emblem; no skip: what is pressed meanwhile does nothing (ui_input_swallow). The name is drawn once:
 * the strings stay in the rows under it (tests/host/splash_test.c name_kept), the frames redraw only those */
#define SP_BG RGB(0, 0, 0)                          /* b/w (pages/state.c THEMES[THEME_BW]: bg, text) */
#define SP_INK RGB(235, 235, 238)
#define SP_CY (SP_NAME_INK + 1)                     /* the frames' canvas: rows SP_CY .. 185, columns SP_X0 .. +SP_W */
#define SP_CH (186 - SP_CY)
static uint8_t sp_on, sp_started, sp_frozen;        /* running; its clock started; the emblem drawn (the hold: nothing) */
static uint32_t sp_t0, sp_t, sp_seed;               /* the first frame's plat_ms; the time drawn; a host's seed (0: none) */
static uint32_t sp_frames, sp_gap, sp_last, sp_slow; /* the log's ("splash f70 gap16 us900 at812"): frames
                                                     * drawn, the longest ms between two, the slowest frame's drawing
                                                     * (ticks of 1/24 us; the line: us), the first frame's plat_ms */

/* a frame is worked out once (sp_frame, into each column's rows), then drawn into each band the canvas needs: the
 * strings' rows, from SP_CY, clipped to the canvas (the name's rows are never reached: splash_test name_kept) */
typedef struct {
    uint8_t lo, hi, c0;                             /* the ink: rows [lo, hi); the occlusion: rows [c0, the string's own
                                                     * line + 1) to the background */
} sp_rows_t;
static sp_rows_t (*sp_rows)[SP_W + 1];              /* this frame's, on the stack while it is drawn (4 KB, the splash only) */
static uint8_t sp_clip(int v) { return (uint8_t)(v < 0 ? 0 : v > SP_CH ? SP_CH : v); }
static void splash_row(int i, const float d[SP_W + 1], void *ctx)   /* (sp_frame: each string, top to bottom) */
{
    sp_rows_t *r = ((sp_rows_t (*)[SP_W + 1])ctx)[i];
    sp_span_t s;
    for (int x = 0; x <= SP_W; x++) {
        sp_column(i, x, d, &s);
        r[x].lo = sp_clip(s.lo - SP_CY), r[x].hi = sp_clip(s.hi - SP_CY), r[x].c0 = sp_clip(s.clr0 - SP_CY);
    }
}
static void splash_band(int b0, int b1)             /* the strings' rows b0 .. b1 - 1 (from SP_CY), drawn and sent */
{
    const uint16_t bg = swap16(SP_BG), ink = swap16(SP_INK);
    cv_begin(SP_W + 1, (uint32_t)(b1 - b0), SP_BG); /* (it waits for the band sent before: the canvas is one buffer) */
    for (int i = 0; i < SP_N; i++) {               /* top to bottom: the strings in front hide those behind */
        int c1 = SP_Y0 + i * SP_DY + 1 - SP_CY;
        c1 = c1 < b1 ? c1 : b1;
        for (int x = 0; x <= SP_W; x++) {
            const sp_rows_t *r = &sp_rows[i][x];
            uint16_t *col = cv_px + x;
            int y0 = r->c0 > b0 ? r->c0 : b0, y1 = r->hi < b1 ? r->hi : b1;
            for (int y = y0; y < c1; y++)
                col[(uint32_t)(y - b0) * cv_w] = bg;
            for (int y = r->lo > b0 ? r->lo : b0; y < y1; y++)
                col[(uint32_t)(y - b0) * cv_w] = ink;
        }
    }
    cv_blit(SP_X0, SP_CY + (uint32_t)b0);
}
#define SP_BAND (CV_MAX / (SP_W + 1))               /* the rows one canvas holds (72) */
static void splash_draw(void)                       /* the strings at sp_t: the smaller band first, so the frame waits
                                                     * only for its transfer; the bigger one is sent while the loop goes
                                                     * on (on unit 1 the slowest frame: 8.7 -> 6.8 ms) */
{
    sp_rows_t rows[SP_N][SP_W + 1];
    sp_frame(sp_t, splash_row, rows);
    sp_rows = rows;
    splash_band(SP_BAND < SP_CH ? SP_BAND : 0, SP_CH);
    if (SP_BAND < SP_CH)
        splash_band(0, SP_BAND);
    sp_rows = 0;
}
_Static_assert(SP_CH <= 2 * SP_BAND, "the strings' canvas fits two bands");
static void splash_name(void)
{
    int32_t w = text_w(&FONT_L, APP_NAME);
    lcd_fill(0, 0, 240, 240, SP_BG);
    cv_begin(240, FONT_L.h, SP_BG);
    cv_text((240 - w) / 2, 0, &FONT_L, APP_NAME, SP_INK);
    cv_blit(0, SP_NAME_Y);
}

/* the name's gradient (splash.h; docs/superpowers/specs/2026-11-24-name-gradient-design.md): the pluck flash, the
 * owner's numbers. The name went up flat at power-on (splash_name); from the pull on, its ink box is redrawn each
 * frame. The glyphs go into the box in white -- that is their coverage, per pixel -- and each pixel then takes its
 * column's colour at that coverage, dithered half a 565 step before it is quantised: the panel is 16 bits, and a hue
 * ramp across 109 px bands without it. 2,289 px a frame: 4,578 B, 0.8 ms of panel time. */
static void splash_name_frame(uint32_t t)
{
    uint8_t rgb[SPN_W * 3];
    if (&FONT_L != &LFONT_L || !spn_ramp(t, rgb))
        return;                                 /* still: the ink, and the screen already shows it (and without the region
                                                 * the small face's name, which this ink box does not fit, stays flat) */
    cv_begin(SPN_W, SPN_H, SP_BG);
    cv_text(SPN_TX, SPN_TY, &FONT_L, APP_NAME, 0xFFFFu);
    for (int y = 0; y < SPN_H; y++)
        for (int x = 0; x < SPN_W; x++) {
            const uint32_t i = (uint32_t)y * SPN_W + (uint32_t)x;
            const uint16_t px = swap16(cv_px[i]);
            if (px)                                  /* (not the background: the glyph's coverage) */
                cv_px[i] = swap16(spn_shade(px, &rgb[x * 3], x, y));
        }
    cv_blit(SPN_X, SPN_Y);
}
_Static_assert(SPN_W * SPN_H <= CV_MAX, "the name's box is one canvas");
void app_splash(void)                               /* power-on: the name and the straight strings (no seed needed yet) */
{
    res_load();
    sp_on = 1;
    sp_started = sp_frozen = 0;
    sp_t = 0;
    gfx_bands(splash_name, 0, 0, GB_SPLASH);
    splash_draw();                               /* (the name's ink stands: its colour starts after SPN_HOLD) */
}
static void splash_frame(void)
{
    uint32_t now = plat_ms();
    ui_input_swallow();
    if (!sp_started) {                              /* the first frame: the clock, and the seed from what varies boot to
                                                     * boot (the tick counter's place, the MASTER pot's noise) */
        sp_started = 1;
        sp_t0 = sp_last = now;
        sp_frames = sp_gap = sp_slow = 0;
        sp_build(sp_seed ? sp_seed : plat_ticks24() ^ plat_master() << 12 ^ now << 20);
    }
    sp_t = now - sp_t0;
    if (now - sp_last > sp_gap)
        sp_gap = now - sp_last;
    sp_last = now;
    if (sp_t >= SP_T_END) {                         /* the UI, whole */
        static const char *const LBL[4] = {"splash f", " gap", " us", " at"};   /* (a log line: 39 characters) */
        uint32_t v[4] = {sp_frames, sp_gap, sp_slow / PLAT_TICKS_PER_US, sp_t0};
        char b[80], *p = b;
        for (int k = 0; k < 4; k++) {               /* (no printf on the device) */
            char d[10];
            int n = 0;
            for (const char *q = LBL[k]; *q; q++)
                *p++ = *q;
            do
                d[n++] = (char)('0' + v[k] % 10u);
            while ((v[k] /= 10u) && n < 10);
            while (n)
                *p++ = d[--n];
        }
        *p = 0;
        plat_log(b);
        sp_on = 0;
        sp_seed = 0;
        ui_clear();
        ui_redraw();
        ui_frame();
        return;
    }
    {
        uint32_t t24 = plat_ticks24();
        if (!sp_frozen) {
            splash_name_frame(sp_t);                /* first: the strings' big band is what is left in flight */
            splash_draw();
            sp_frozen = sp_t >= SP_T_STILL + SP_T_PULL + SP_T_RING;
        } else {
            splash_name_frame(sp_t);                /* the strings are frozen; the name's colour settles on */
        }
        t24 = plat_ticks24() - t24;
        if (t24 > sp_slow)
            sp_slow = t24;
        sp_frames++;
    }
}

/* backup and restore over USB (fm1-base's backup.c): the slots and the presets as saved (LOOM-8 saves when asked:
 * what is not saved stays so); no saving while a backup streams; a restore: everything from the flash again */
int app_backup_playing(void) { return seq.playing != 0; }
/* the open project has edits not saved yet: the screen's "unsaved" (ui.dirty, which the autosave clears when it saves),
 * or a take the frame has not marked yet (seq.note_dirty: ui_frame turns it into ui.dirty). A restore asks then, even
 * with the host's proof: a backup holds what is saved, not these */
int app_backup_unsaved(void) { return ui.dirty || seq.note_dirty; }
void app_backup_flush(void) {}
void app_backup_hold(int on)
{
    store_held = (uint8_t)(on != 0);
    if (on)
        aud_held();                                /* (an audition under way ends: the store and proj_stage are lent) */
    else
        aud_released();                            /* (one that failed meanwhile: the player's project again) */
}
void app_backup_restored(void)
{
    aud_restored();                                /* (an audition under way ends) */
    memset(stored_known, 0, sizeof stored_known);  /* (what project.c knew of the flash is stale) */
    slot_known = 0;
    if (project_load(proj_slot) != 0 && proj_slot < NPROJ)   /* (one it cannot read keeps no slot: not ours to write over) */
        project_load(project_last_slot());         /* (the slot is empty in this backup: the project used last, loaded --
                                                    * proj_slot alone left a blank one the autosave wrote over it) */
    presets_load();
    after_load();
    ui.dirty = 0;
}

#ifdef PLAT_HOST
#include "host.c"                                   /* the host simulator's part: LOOM-8's checks and commands */
#endif

/* the platform's own code after this (fm1-base's main_fm1.c) draws with its own fonts again */
#undef felucca_font_t
#undef FONT_XS
#undef FONT_S
#undef FONT_B
#undef FONT_M
#undef FONT_L
#undef cv_begin
#undef cv_line
#undef cv_text
#undef text_w
#undef draw_text_box
