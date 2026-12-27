/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal */
/* RESON-8's own over USB-MIDI SysEx: F0 7D 46 4C cmd args.. F7, the framing X0X's and Felucca's editors also speak,
 * 7-bit bytes, data packed 7 to 8 (a byte of high bits, then up to seven bytes). The diagnostics and the preset
 * audition: the instruments' sounds need no protocol (they ride in the firmware's package, app/instruments.h).
 *   INFO        1                    -> "LOOM-8 <version>", 0 0 0 0 0 0
 *   PING       25                    -> 0
 *   PROF       26 part               -> part, count, then count 32-bit values (5 bytes each, 7 bits, low first): the
 *                                       profiler's running totals (tools/perf_read.py takes differences). part 0:
 *                                       the clock, the frames, engine.h's stages, the slowest block's stages, the
 *                                       load, voices, their cap, saws, guard trips, dropouts, the load check's
 *                                       steals, the guard's over-run high-water (cleared by the reset bit), its trims;
 *                                       part 1: synth.h's synth_prof (each engine's time, both halves); part 2: each drum
 *                                       track's time; part 6: guard trip diagnostics
 *                                       (engine.h eng_guard_diag), cumulative counters and the last trip; part 7:
 *                                       (a probe build, XY_VPROF=1; otherwise no values) synth.h's synth_vprof,
 *                                       [core][engine][bucket]; part 8 m: synth_vp_mask = m (no values back).
 *                                       parts 10 and 11: (a probe build, XY_INSPROF=1; otherwise no values) synth.h's
 *                                       synth_insprof, since the start and in the slowest block.
 *                                       part | 64: the slowest block starts again after this reply
 *   BENCH      27 k reps             -> k, count, name (0-terminated), runs, then 4 32-bit values (5 bytes each, as PROF):
 *                                       the fastest run, the median, the slowest, the samples a run (dsp/bench.h): the
 *                                       hardware profiler's kernel k timed in plat_cycles() (24 MHz) over reps runs
 *                                       (at most 64, and no longer than ~100 ms); k 127: only the count. A build with
 *                                       XY_BENCH=1 only (tools/hw_bench.py); the audio keeps running meanwhile
 *   SOUND      28 trk pre_lo pre_hi  -> trk, NPRESETS (2 bytes, 7 bits), the preset's engine, its name: factory preset
 *                                       pre (14 bits) put on track trk (0-based), which is selected (USB MIDI in
 *                                       plays it); pre past the table: only the count. tools/preset_prof.py
 *   AUD_BEGIN  29 l0 c0 l1 c1       -> rc: a project sent from the computer is opened from RAM (audition.c): object 0's
 *                                       length and CRC-32, the arena's length (objects 1..6, as the store holds them,
 *                                       back to back) and CRC-32, each 5 groups of seven bits, the lowest first
 *   AUD_DATA   30 obj off bytes     -> rc: object 0..6, the offset into it (3 groups), the bytes packed 7 to 8; in
 *                                       order, an object whole before the next
 *   AUD_END    31 0|1               -> rc: 0 the project is applied (no slot: it is never written unless the player
 *                                       saves it), 1 leave: the project that was open comes back
 *                                       rc 0 ok, 1 playing or recording, 2 unsaved changes, 3 store held (a backup or
 *                                       restore), 4 a CRC, 5 out of order, 6 not a project this build opens, 7 no
 *                                       audition running
 *   USER_PUT   32 slot fmt2 data     -> slot, rc     a user preset (U1..U64: slot 0..63) as RESON-8 saves one
 *                                       (user_preset_t), in presets format fmt (2 bytes, 7 bits, low first; app.h
 *                                       PRESETS_FORMAT, a newer one refused), its bytes packed, saved at once and said
 *                                       ("U3 SAVED", its name). A preset pack is a .syx of these (tools/loom_presets.py;
 *                                       LOOM 3257221's, at 29 there: 29..31 are the audition's here). rc 1 slot or
 *                                       size, 5 no sound, 9 a newer format, 3 the save failed or an audition's
 *                                       transfer is open (its object 0 is gathering in proj_stage, which the save
 *                                       builds in)
 * rc: 0 ok. Every frame is answered (the tool waits for each). Part of the app's unity build, after ui.c; fm1-base
 * hands it the SysEx frames it does not take (app_sysex). */
#define SB_HDR0 0x7D
#define SB_HDR1 0x46
#define SB_HDR2 0x4C
#include "dsp/bench.h"
enum { SB_INFO = 1, SB_PING = 25, SB_PROF, SB_BENCH, SB_SOUND, SB_AUD_BEGIN, SB_AUD_DATA, SB_AUD_END, SB_UPUT };
static int aud_cmd(uint32_t cmd, const uint8_t *a, uint32_t na);   /* (audition.c, after this) */
static int aud_open(void);                       /* (audition.c: a transfer is gathering in proj_stage) */

/* PROF's values, its largest part's count: part 0's (2 + 2·ENG_PROF_N + 12: the other parts fit in it) and, in a probe
 * build, part 7's [core][engine][bucket], which grows with NENGINE. The count goes in one 7-bit byte */
#define SB_PROF_V0 (2u + 2u * ENG_PROF_N + 12u)
#if XY_VPROF
#define SB_PROF_V7 (2u * NENGINE * VP_N)
#define SB_PROF_V (SB_PROF_V7 > SB_PROF_V0 ? SB_PROF_V7 : SB_PROF_V0)
#else
#define SB_PROF_V SB_PROF_V0
#endif
_Static_assert(2u * (NENGINE + 1u) + 3u <= SB_PROF_V0 && NTRK <= SB_PROF_V0 && NVOICE + 3u <= SB_PROF_V0
               && TRACE_N * TRACE_K / 2u <= SB_PROF_V0, "PROF parts 1 to 4 fit part 0's values");
_Static_assert(SB_PROF_V < 128u, "a PROF part has more values than its 7-bit count says (part 7: NENGINE x VP_N)");
/* the reply being made: F0 7D 46 4C cmd, then 7-bit bytes (rp_*), F7 added as it goes out. 320 bytes, or a probe
 * build's part 7 when that is longer (F0 .. cmd, part, count, 5 bytes a value, F7): a normal build's size unchanged */
#define SB_PROF_REPLY (5u + 2u + 5u * SB_PROF_V + 1u)
_Static_assert(5u + 2u + 5u * SB_PROF_V0 + 1u <= 320u, "part 0's reply outgrows the 320 bytes a normal build keeps");
static struct { uint8_t b[SB_PROF_REPLY > 320u ? SB_PROF_REPLY : 320u]; uint32_t n; } rp;
_Static_assert(SB_PROF_REPLY <= sizeof rp.b, "a PROF reply is longer than rp.b");
#if XY_BENCH
typedef char sb_bench_fits[BENCH_RAM_BYTES <= sizeof io_buf ? 1 : -1];   /* (io_buf lent to the kernels: free
                                                                          * between frames) */
/* a bench row's name in its reply: not NAME_LEN, because it is a measured thing the host joins its own line on
 * (tools/hw_bench.py's h.get(d["name"])), not a track name the panel draws in 12 columns */
#define BENCH_NAME 40u
#endif

static void rp_start(uint32_t cmd)
{
    static const uint8_t head[5] = {0xF0, SB_HDR0, SB_HDR1, SB_HDR2};
    memcpy(rp.b, head, 4);
    rp.b[4] = (uint8_t)cmd;
    rp.n = sizeof head;
}
static void rp_byte(uint32_t v)                      /* one data byte (its low seven bits); room kept for the F7 */
{
    if (rp.n + 1u < sizeof rp.b)
        rp.b[rp.n++] = (uint8_t)(v & 0x7Fu);
}
static void rp_num(uint32_t v, uint32_t groups)      /* v in groups of seven bits, the lowest first */
{
    while (groups--) {
        rp_byte(v);
        v >>= 7;
    }
}
static void rp_text(const char *s, uint32_t max)     /* up to max characters, then a 0 */
{
    while (s && *s && max--)
        rp_byte((uint8_t)*s++);
    rp_byte(0);
}
static void rp_end(void)
{
    rp.b[rp.n++] = 0xF7;
    plat_sysex_send(rp.b, rp.n);
}
/* a frame (between F0 and F7): 1 = ours, answered */
static int smp_frame(const uint8_t *p, uint32_t n)
{
    static const uint8_t ours[3] = {SB_HDR0, SB_HDR1, SB_HDR2};
    uint32_t i, cmd, na;
    const uint8_t *a;
    if (n < 4u || memcmp(p, ours, sizeof ours))
        return 0;
    cmd = p[3], a = p + 4, na = n - 4u;              /* the command, its arguments */
    rp_start(cmd);
    switch (cmd) {
    case SB_INFO: {
        const char *nm = APP_NAME " " APP_VERSION;
        for (i = 0; nm[i] && i < 24u; i++)
            rp_byte((uint8_t)nm[i]);
        rp_byte(0);
        for (i = 0; i < 6u; i++)
            rp_byte(0);
        break;
    }
    case SB_PING:
        rp_byte(0);
        break;
    case SB_PROF: {
        uint32_t part = na ? a[0] & 63u : 0u, v[SB_PROF_V], nv = 0;
        if (part == 0u) {
            v[nv++] = plat_cycles();
            v[nv++] = eng_prof_frames;
            for (i = 0; i < ENG_PROF_N; i++)
                v[nv++] = eng_prof[i];
            for (i = 0; i < ENG_PROF_N; i++)
                v[nv++] = eng_prof_worst[i];
            v[nv++] = plat_cpu_pct();
            v[nv++] = eng_voices;
            v[nv++] = eng_voices_max;
            v[nv++] = 0;                             /* (once brocade's saws under the guard, then acid's 303s' lite
                                                      * switches: kept, the reply's layout) */
            v[nv++] = eng_guard_count;
            v[nv++] = plat_xruns();
            v[nv++] = synth_load_steals;
            v[nv++] = eng_heals;
            v[nv++] = eng_fq_trips;
            v[nv++] = eng_heal_cyc;                  /* (the slowest heal, plat_cycles: its largest, not a total) */
            {
                uint32_t irq = plat_lock();
                v[nv++] = eng_guard_run_max(na && (a[0] & 64u));   /* (the longest run of over-budget blocks since
                                                                     * the last read with the reset bit; it clears) */
                v[nv++] = synth_load_trims;          /* (the release tails the guard trimmed: a running total) */
                plat_unlock(irq);
            }
        } else if (part == 1u) {
            for (i = 0; i < 2u * (NENGINE + 1u); i++)
                v[nv++] = synth_prof[i / (NENGINE + 1u)][i % (NENGINE + 1u)];
            {   /* the slowest voice: the core whose triple's time is the larger, its engine and frames with it */
                const uint32_t w = synth_vworst[1][0] > synth_vworst[0][0];
                for (i = 0; i < 3u; i++)
                    v[nv++] = synth_vworst[w][i];
            }
            if (na && (a[0] & 64u))
                synth_vworst[0][0] = synth_vworst[1][0] = 0;
        } else if (part == 2u) {
            for (i = 0; i < NTRK; i++)
                v[nv++] = eng_prof_drum[i];
        } else if (part == 4u) {                     /* the slowest block's voices (engine.h eng_vworst) */
            for (i = 0; i < NVOICE + 3u; i++)
                v[nv++] = eng_vworst[i];
        } else if (part == 5u) {                     /* the slowest block's timeline (engine.h TL_*) */
            _Static_assert(TL_HEAD + TL_S * TL_W <= SB_PROF_V0, "the timeline fits the reply");
            for (i = 0; i < TL_HEAD + TL_S * TL_W; i++)
                v[nv++] = eng_tl_worst[i];
        } else if (part == 6u) {                     /* guard trip reasons and the last trip; coherent with the ISR */
            uint32_t irq = plat_lock();
            for (i = 0; i < 8u; i++)
                v[nv++] = eng_guard_diag[i];
            plat_unlock(irq);
#if XY_VPROF
        } else if (part == 7u) {                     /* the probe's split of each engine's voice time (synth.h) */
            _Static_assert(SB_PROF_V7 <= SB_PROF_V, "the split fits the reply");
            for (i = 0; i < 2u * NENGINE * VP_N; i++)
                v[nv++] = synth_vprof[i / (NENGINE * VP_N)][i / VP_N % NENGINE][i % VP_N];
        } else if (part == 8u) {                     /* a saving off (its bit set) or on: one binary measures both */
            synth_vp_mask = na > 1u ? a[1] : 0u;
#endif
#if XY_INSPROF
        } else if (part == 10u || part == 11u) {     /* the insert probe (synth.h synth_insprof): totals, the slowest block */
            extern uint32_t eng_insprof_worst[INSP_N];
            _Static_assert(INSP_N <= SB_PROF_V, "the insert probe fits the reply");
            for (i = 0; i < INSP_N; i++)
                v[nv++] = part == 10u ? synth_insprof[i] : eng_insprof_worst[i];
#endif
#if FM1B_FLASH_QUAD_TEST && !defined(PLAT_HOST) && !defined(PLAT_WEB)
        } else if (part == 14u) {                    /* the flash read mode's stress (base/bsp/chip/fm1_flash_quad_stress.h) */
            extern uint32_t plat_flash_quad_test(uint32_t op, uint32_t arg, uint32_t key, uint32_t *v);
            nv = plat_flash_quad_test(na > 1u ? a[1] : 2u, na > 2u ? a[2] : 0u, na > 3u ? a[3] : 0u, v);
#endif
        } else if (part == 3u) {                     /* the trace up to the slowest block, two values a word */
            for (i = 0; i < TRACE_N * TRACE_K / 2u; i++)
                v[nv++] = (uint32_t)trace_worst[0][2u * i] | (uint32_t)trace_worst[0][2u * i + 1u] << 16;
        }
        rp_byte(part);
        rp_byte(nv);
        for (i = 0; i < nv; i++)
            rp_num(v[i], 5);
        if (na && (a[0] & 64u))
            eng_prof_reset = 1;
        break;
    }
    case SB_SOUND: {
        uint32_t t = na ? a[0] : 0u, k = na > 2u ? (uint32_t)a[1] | (uint32_t)a[2] << 7 : 0x3FFFu;
        rp_byte(t);
        rp_num((uint32_t)NPRESETS, 2);
        if (t >= NTRK || k >= (uint32_t)NPRESETS || !preset_at((int)k)) {   /* (not in this build's set: as none) */
            rp_byte(127);
            rp_byte(0);
            break;
        }
        load_preset((int)t, preset_at((int)k));
        proj.trk_sel = (uint8_t)t;
        band_follow();                           /* (the track picked here, past track_select) */
        rp_byte(preset_at((int)k)->par[TP_ENGINE]);
        rp_text(preset_at((int)k)->name, NAME_LEN);
        break;
    }
    case SB_AUD_BEGIN:
    case SB_AUD_DATA:
    case SB_AUD_END:
        rp_byte((uint32_t)aud_cmd(cmd, a, na));
        break;
    case SB_UPUT: {
        uint8_t b[sizeof(user_preset_t) + 7u];
        const uint32_t k = na ? a[0] : 127u, fmt = na > 2u ? (uint32_t)a[1] | (uint32_t)a[2] << 7 : 0u;
        uint32_t nb = 0, rc;
        if (aud_open()) {                            /* (the audition's object 0 is in proj_stage: not overwritten) */
            rp_byte(k);
            rp_byte(3);
            break;
        }
        for (i = 3; i < na; i++) {                   /* (unpacked: a byte of high bits, then up to seven bytes) */
            const uint32_t g = (i - 3u) % 8u;
            if (g && nb < sizeof b)
                b[nb++] = (uint8_t)(a[i] | (a[i - g] >> (g - 1u) & 1u) << 7);
        }
        rc = (uint32_t)user_preset_put((int)k, b, fmt, nb);
        rp_byte(k);
        rp_byte(rc);
        if (!rc) {                                   /* (said: where it went, its name) */
            char t[12];
            band_gen++;                              /* (Band's list may show it) */
            s_cat(num_s(k + 1u, s_cat(t, "U")), " SAVED");
            say(t, user_name[k]);
        }
        break;
    }
#if XY_BENCH
    case SB_BENCH: {   /* (io_buf lent to the kernels: free between frames) */
        uint32_t k = na ? a[0] : 127u, reps = na > 1u ? a[1] : 16u, t[64], nr = 0, start, v[4], j;
        volatile float sink;
        rp_byte(k);
        rp_byte((uint32_t)bench_count());
        if (k >= (uint32_t)bench_count())
            break;
        reps = reps < 1u ? 1u : reps > 64u ? 64u : reps;
        bench_prep((int)k, io_buf);
        sink = bench_run((int)k);                    /* (the first run warms the caches; not counted) */
        start = plat_cycles();
        while (nr < reps && plat_cycles() - start < 2400000u) {
            uint32_t t0 = plat_cycles();
            sink = bench_run((int)k);
            t[nr++] = plat_cycles() - t0;
        }
        (void)sink;
        for (i = 1; i < nr; i++)                     /* (sorted: a few dozen) */
            for (j = i; j > 0u && t[j - 1u] > t[j]; j--) {
                uint32_t x = t[j];
                t[j] = t[j - 1u];
                t[j - 1u] = x;
            }
        v[0] = t[0], v[1] = t[nr / 2u], v[2] = t[nr - 1u], v[3] = BENCH_N;
        /* the reply: the header and command, k, the count, the name and its 0, the runs, four 5-byte values and F7 */
        _Static_assert(5 + 1 + 1 + (int)BENCH_NAME + 1 + 1 + 4 * 5 + 1 <= (int)sizeof rp.b, "the bench reply fits");
        rp_text(bench_name((int)k), BENCH_NAME);
        rp_byte(nr);
        for (i = 0; i < 4u; i++)
            rp_num(v[i], 5);
        break;
    }
#endif
    default:
        return 0;                                    /* not ours */
    }
    rp_end();
    return 1;
}
