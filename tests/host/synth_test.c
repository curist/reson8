/* SPDX-License-Identifier: MPL-2.0 */
/* The voices (dsp/synth.c) on their own: the parameter tables and their texts (the engines' plain
 * defaults, the Braids models, "2:1", "809Hz", the LFO's knobs per type, the names of the filters, the
 * LFO types and the arp); every engine and preset renders a note that stays
 * finite and at a sensible level and dies in its release; the six
 * filter types; the voice modes' retrigger rules; the pool's limit and stealing; locks; the LFO
 * (regular vs free, the wobble's envelope and shapes, the drift's unipolar amount, the pump's hold and
 * release); the character stage (every type bounded and finite, fold keeps the level, crush quantises, ring
 * makes sidebands, mix 0 is a bypass, locks and the LFO reach the amount); the hybrid's own seams in the
 * synth (its pan, its state in the arena, a voice reused); and that
 * splitting a block by voices or by frames changes no sample. Then a benchmark: instructions per sample
 * per voice, 16 voices of each engine and of each character type (macOS: the task's own instruction count,
 * as fm1-sph's sophie_bench.c; elsewhere clock()).
 * The recorded sample engine's cases went with it (2026-11-17): where a check here measures a level it compares a run
 * of the same hybrid source, so the piano's own decay is in both halves and the check shows what the stage or the LFO
 * added (see char_steady, src_lo_hi/deeper, pump_run).
 *   build/host/synth_test            (tests/host/synth_test.sh builds it) */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <math.h>
#include "synth.h"
#include "qmath.h"                              /* (the low cut's reference, in the cheap maths) */
#include "drumline.h"
#include "sample.h"
#include "res_fixture.h"                       /* plat_res over the region's payload (build/gen/instr_res.bin) */
#include "res_base.h"                           /* res_base(): the frames wavetables, from the region */
#include "hybrid.h"
#include "divs.h"                             /* ARP_DIV, DIV_NOTE, DIV_MARK: the arp rate's names */
#include "instruments.h"                      /* instr_find: the every-preset check's hybrid sets, from the region */
#include "pm.h"                               /* (pm_restrike_tests: the kernel's own control and run) */
#include "pulse.h"                            /* the pulse pad's helpers and its state (pulse_pad_t) */
#include "lofi.h"                             /* lofi's chip and wave names: CF_*, CW_* */
#include "vox.h"                              /* VOX's block (vox_t), its knob indices and note kinds (VOX_*) */
#include "vox_ref.h"                           /* build/host: the twin's causal gesture traces (tests/fixtures/vox_ref.json) */
#include "h1/h1_inst.h"                       /* the h1 engine's instruments: H1_INST, h1_clamp_* */
#include "h1/h1_eng.h"                        /* a voice's h1 state (h1_vstate_t): KOI's gate and strike, read */
#include "wavetables_data.h"                  /* WT[WT_NTABLE][WT_NFRAME][WT_FRAME], static: wt_frame_at reads level 0 of it */
#include "h1_ref/cases.h"                     /* the h1 gate's case rows (r1, r2, idx), read as h1_match reads them */
#include "fixq.h"                             /* the track bus's scale (FQ_TRK) and the sinks' flags (check) */

static int bad;
/* a case's verdict; a case that set an integer sink's flag (fixq.h: a contribution past its limit) is named and
 * fails -- no engine links here to clear it, and on the FM-1 that block is silenced and healed, so what the case
 * asserts of its samples is not what plays. The flag is cleared for the next case */
static void check(const char *what, int ok)
{
    if (fq_flag_take()) {
        printf("%-64s FAIL (an integer sink's flag: a contribution past its limit)\n", what);
        bad++;
    }
    printf("%-64s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

#define N 256
static uint8_t par[NTRK + 1][NTP];          /* (+ the conductor's row: the shared LFO, off) */
static _Alignas(16) uint8_t mem[SYNTH_BYTES];
static synth_t *S = (synth_t *)mem;
static float L[N], R[N], S1[N], S2[N];
static float last_rms;                           /* the last block's RMS (left) */

static int finite_f(float x) { return x == x && x < 1e30f && x > -1e30f; }
static float fabs_f(float x) { return x < 0.0f ? -x : x; }

/* render n frames in one range, return the block's peak and whether all was finite */
static float block(uint32_t n, int *finite)
{
    uint32_t i;
    float pk = 0.0f;
    memset(L, 0, sizeof L);
    memset(R, 0, sizeof R);
    memset(S1, 0, sizeof S1);
    memset(S2, 0, sizeof S2);
    synth_prepare(S, n);
    synth_render(S, 0, NVOICE, L, R, S1, S2, n);
    last_rms = 0.0f;
    for (i = 0; i < n; i++) {
        if (!finite_f(L[i]) || !finite_f(R[i]) || !finite_f(S1[i]))
            *finite = 0;
        if (fabs_f(L[i]) > pk)
            pk = fabs_f(L[i]);
        if (fabs_f(R[i]) > pk)
            pk = fabs_f(R[i]);
        last_rms += L[i] * L[i];
    }
    last_rms = (float)sqrt((double)(last_rms / (float)n));
    return pk;
}

/* the block's render alone, its prepare already made: for a case that reads what a prepare published before the
 * voices' own chunk work follows it (MOD VIEW's tuple) */
static void render_only(uint32_t n)
{
    memset(L, 0, sizeof L);
    memset(R, 0, sizeof R);
    memset(S1, 0, sizeof S1);
    memset(S2, 0, sizeof S2);
    synth_render(S, 0, NVOICE, L, R, S1, S2, n);
}

static void reset(void)
{
    int t;
    for (t = 0; t < NTRK; t++)
        sound_default(par[t], EG_HYBRID);
    synth_init(S, par);
    synth_tempo(S, 120.0f);
}

static int preset_k(const char *name)
{
    int k;
    for (k = 0; k < NPRESETS; k++)
        if (!strcmp(PRESETS[k].name, name))
            return k;
    return -1;
}
static const uint8_t *preset_par(const char *name)  /* its sound (none of that name: said, and the first preset's) */
{
    const int k = preset_k(name);
    if (k < 0)
        printf("    no preset \"%s\"\n", name);
    return PRESETS[k < 0 ? 0 : k].par;
}
static void load_preset(int t, int k)
{
    memcpy(par[t], PRESETS[k].par, NTP_SOUND);
}

static float db(float x) { return x > 0.0f ? 20.0f * (float)log10((double)x) : -200.0f; }

/* a one-second note, then its release: peak in range, finite, silent at the end */
static int note_test(const char *name, int t, float *peak_out, int level_check)
{
    int finite = 1, b, ok;
    float pk = 0.0f, tail = 0.0f;
    synth_all_off(S, -1);
    for (b = 0; b < 20; b++)
        block(N, &finite);                       /* let any old release die */
    synth_note_on(S, t, 60, 100, 0, 1);
    for (b = 0; b < 172; b++) {                  /* 1 s */
        float p = block(N, &finite);
        if (p > pk)
            pk = p;
    }
    synth_note_off(S, t, 1);
    for (b = 0; b < 172 * 12; b++) {             /* up to 12 s of release (10 s is the longest) */
        int i;
        block(N, &finite);
        if (!synth_sounding(S, 0, NVOICE)) {     /* the end of the last block: silence by then */
            tail = 0.0f;
            for (i = N - 16; i < N; i++)
                if (fabs_f(L[i]) > tail)
                    tail = fabs_f(L[i]);
            break;
        }
    }
    ok = finite && (pk > 0.0316f || !level_check) && pk <= 1.0f && !synth_sounding(S, 0, NVOICE) && tail < 1e-3f;
    if (!ok)
        printf("    %s: peak %.1f dBFS finite %d sounding %d tail %g\n", name, (double)db(pk), finite,
               synth_sounding(S, 0, NVOICE), (double)tail);
    *peak_out = pk;
    return ok;
}

/* the quietest and the loudest block RMS over nblocks of a held note, after skipping some: a swing without the
 * division (a block a modulation drove to silence is lo 0, the deepest swing there is, not a sentinel) */
static void swing_lo_hi(int skip, int nblocks, int *finite, float *lo, float *hi)
{
    int b;
    float mn = 1e9f, mx = 0.0f;
    for (b = 0; b < skip; b++)
        block(N, finite);
    for (b = 0; b < nblocks; b++) {
        float p;
        block(N, finite);
        p = last_rms;
        if (p < mn)
            mn = p;
        if (p > mx)
            mx = p;
    }
    *lo = mn;
    *hi = mx;
}
/* is one window's swing more than k times another's? The two are compared as lo.hi pairs, cross multiplied, so nothing
 * divides by a block that fell silent: lo 0 is a swing as deep as it gets, and a window that never sounded (hi 0) is
 * not deeper than anything */
static int deeper(float lo, float hi, float clo, float chi, float k)
{
    return hi > 0.0f && hi * clo > k * chi * lo;
}

/* the first block's samples of a one-note render into out[N] (a fingerprint of the sound) */
static void fingerprint(int t, float *out)
{
    int finite = 1, b;
    synth_all_off(S, -1);
    for (b = 0; b < 400 && synth_sounding(S, 0, NVOICE); b++)
        block(N, &finite);
    synth_note_on(S, t, 60, 100, 0, 1);
    for (b = 0; b < 20; b++)
        block(N, &finite);
    memcpy(out, L, sizeof L);
    synth_note_off(S, t, 1);
}
static int differ(const float *a, const float *b)
{
    int i;
    for (i = 0; i < N; i++)
        if (fabs_f(a[i] - b[i]) > 1e-4f)
            return 1;
    return 0;
}

#include "instr_count.h"                       /* instr_now, ns_now */


/* ---- the sample engine ---- */
/* (2026-11-17 the recorded sample engine went: its cases - every factory row through every mode, its loops, its
 * pages, the index past the rows - went with it. What stays here is what the rest of the file measures with.) */
static float rms_d(const float *x, int n)
{
    double s = 0.0;
    int i;
    for (i = 0; i < n; i++)
        s += (double)x[i] * (double)x[i];
    return n ? (float)sqrt(s / n) : 0.0f;
}
static int period_of(const float *x, int n, int lo, int hi)   /* the autocorrelation's best lag in lo..hi */
{
    int lag, best = lo, i;
    double bv = -1e30;
    for (lag = lo; lag <= hi; lag++) {
        double s = 0.0;
        for (i = 0; i + lag < n; i++)
            s += (double)x[i] * (double)x[i + lag];
        if (s > bv) {
            bv = s;
            best = lag;
        }
    }
    return best;
}

/* the scope of track 2 after a held note or chord (the hybrid's default sound, its pan set): the samples read, their rms;
 * split: the voices shared between the two cores as the FM-1 does (the second [0, 1), the first the rest) */
static int scope_of(const int *notes, int nn, int pan, int split, int16_t *sb, float *hz, float *rms)
{
    static float x[SCOPE_LEN];
    int finite = 1, b, k, got;
    reset();
    par[1][TP_PAN] = (uint8_t)pan;
    synth_init(S, par);
    synth_scope_track(S, 1);
    for (k = 0; k < nn; k++)
        synth_note_on(S, 1, notes[k], 100, 0, (uint32_t)(1 + k));
    for (b = 0; b < 60; b++) {
        if (!split) {
            block(N, &finite);
            continue;
        }
        memset(L, 0, sizeof L), memset(R, 0, sizeof R), memset(S1, 0, sizeof S1), memset(S2, 0, sizeof S2);
        synth_prepare(S, N);
        synth_render_on(S, 1, 0, 1, &(fq_sink_t){L, R, S1, S2, 0, 0}, N);
        synth_render_on(S, 0, 1, NVOICE, &(fq_sink_t){L, R, S1, S2, 0, 0}, N);
    }
    got = synth_scope_read(sb, SCOPE_LEN, hz);
    for (k = 0; k < got; k++)
        x[k] = (float)sb[k];
    *rms = got > 0 ? rms_d(x, got) : 0.0f;
    synth_scope_track(S, -1);
    synth_all_off(S, -1);
    return finite ? got : -1;
}
/* a stealing pulse voice's cost (spec 4.6): priced in the stretch whose render ends the fade, from that stretch's plan --
 * a knob of the track moved between the request and the fade's end counts, the request's value does not. Short
 * stretches, so the fade spans several */
static void pcost_at_prepare_tests(void)
{
    enum { SN = 16 };
    int finite = 1, b, vi = -1, at = -1, ok;
    int req, cost = -1, moved = -1;
    char what[160];
    reset();
    sound_default(par[0], EG_PULSE);
    par[0][TP_X4] = 0;
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    synth_limit(S, 1);
    synth_note_on(S, 0, 48, 100, 0, 1);
    for (b = 0; b < 20; b++)
        block(SN, &finite);
    synth_note_on(S, 0, 55, 100, 0, 2);          /* (the pool of one: the second note steals the first's voice) */
    for (b = 0; b < NVOICE; b++)
        if (synth_host_voice_phase(S, b) == 1)
            vi = b;
    req = synth_host_pulse_cost(S, 0);
    for (b = 0; b < 200 && vi >= 0; b++) {
        if (b == 2) {
            synth_lock(S, 0, TP_X4, 127);        /* (two stretches after the request: the cost it prices moves) */
            moved = synth_host_pulse_cost(S, 0);
        }
        cost = synth_host_pulse_cost(S, 0);       /* (this stretch's plan) */
        block(SN, &finite);
        if (synth_host_voice_phase(S, vi) != 1) {
            at = b;
            break;
        }
    }
    ok = vi >= 0 && at > 2 && moved != req && synth_host_voice_note(S, vi) == 55 &&
         synth_host_voice_pcost(S, vi) == cost && cost == moved;
    sprintf(what, "pcost: a steal's pulse cost is its fade's end stretch's (%d at stretch %d; request %d)",
            vi >= 0 ? synth_host_voice_pcost(S, vi) : -1, at, req);
    check(what, ok && finite);
    synth_limit(S, NVOICE);
    synth_all_off(S, -1);
    reset();                                     /* (no X4 lock, no pulse track left for the next case) */
}

/* the profiler's slowest voice, one triple a core (spec 4.6): a render on one core writes its own triple alone */
static uint32_t vw_ticks;
static uint32_t vw_clk(void) { return vw_ticks += 3u; }
static void vworst_per_core_tests(void)
{
    int finite = 1, b, c;
    char what[160];
    reset();
    synth_note_on(S, 0, 60, 100, 0, 1);
    for (b = 0; b < 4; b++)
        block(N, &finite);
    synth_clock = vw_clk;
    for (c = 0; c < 2; c++) {
        int o = 1 - c, mine;
        memset((void *)synth_vworst, 0, sizeof synth_vworst);
        memset(L, 0, sizeof L), memset(R, 0, sizeof R), memset(S1, 0, sizeof S1), memset(S2, 0, sizeof S2);
        synth_prepare(S, N);
        synth_render_on(S, c, 0, NVOICE, &(fq_sink_t){L, R, S1, S2, 0, 0}, N);
        mine = synth_vworst[c][0] > 0 && synth_vworst[c][1] == EG_HYBRID && synth_vworst[c][2] == N;
        sprintf(what, "vworst: a render on core %d writes its triple (%u %u %u) and not core %d's (%u %u %u)", c,
                synth_vworst[c][0], synth_vworst[c][1], synth_vworst[c][2], o, synth_vworst[o][0], synth_vworst[o][1],
                synth_vworst[o][2]);
        check(what, mine && !synth_vworst[o][0] && !synth_vworst[o][1] && !synth_vworst[o][2]);
    }
    synth_clock = 0;
    memset((void *)synth_vworst, 0, sizeof synth_vworst);
    synth_all_off(S, -1);
}
/* the core context (voice-path ownership spec 3, Task 8d): a render reads the clock synth_prepare stored, never
 * synth_clock itself. After synth_init, with the clock set but no prepare made since (the prepare below runs with none),
 * a render on each core is untimed, as one before any set-up is (audit_self_test renders before any prepare at all:
 * this program cannot group a voice without one): both cores' worst triples stay 0. A render flags only its own
 * core's fq_flag */
static void core_own_static_tests(void)
{
    int finite = 1, b, c;
    char what[160];
    reset();
    synth_note_on(S, 0, 60, 127, 0, 1);
    synth_note_on(S, 0, 67, 127, 0, 2);
    for (b = 0; b < 4; b++)
        block(N, &finite);
    for (c = 0; c < 2; c++) {
        memset((void *)synth_vworst, 0, sizeof synth_vworst);
        fq_flag[0] = fq_flag[1] = 0u;
        memset(L, 0, sizeof L), memset(R, 0, sizeof R), memset(S1, 0, sizeof S1), memset(S2, 0, sizeof S2);
        synth_prepare(S, N);                     /* (with no clock: synth_clock 0) */
        synth_clock = vw_clk;
        synth_render_on(S, c, 0, NVOICE, &(fq_sink_t){L, R, S1, S2, 0, 0}, N);
        synth_clock = 0;
        sprintf(what, "core_own_static: a render on core %d with no clock stored is untimed (worst %u %u %u / %u %u %u) "
                "and flags no other core (%u)", c, synth_vworst[0][0], synth_vworst[0][1], synth_vworst[0][2],
                synth_vworst[1][0], synth_vworst[1][1], synth_vworst[1][2], fq_flag[1 - c]);
        check(what, finite && !synth_vworst[0][0] && !synth_vworst[0][1] && !synth_vworst[0][2] &&
                    !synth_vworst[1][0] && !synth_vworst[1][1] && !synth_vworst[1][2] && !fq_flag[1 - c]);
    }
    fq_flag[0] = fq_flag[1] = 0u;
    synth_all_off(S, -1);
}
/* the hybrid set a note at E1 reads (voice-path ownership spec 4, Task 8e): E1 is a byte, and an index past the slots
 * is the builtin's only when the builtin's identity is that index's (1 + E1), else the exciter -- hyb_lookup's rule, which
 * the set-up's table keeps. Hybrid notes at E1 9 and 127 with the builtin's identity at 1 (inside), 10 and 128 (past the
 * slots: E1 9's and 127's): each render's FNV-1a over 8 blocks, pinned at the parent f519eaff (scratch/8e-pin: the
 * helper hyb_test_builtin_id alone), where it passes by construction */
static uint32_t fnv_f(uint32_t h, const float *x, int n)
{
    const uint8_t *b = (const uint8_t *)x;
    for (int i = 0; i < n * 4; i++)
        h = (h ^ b[i]) * 16777619u;
    return h;
}
/* the first prepare after synth_init fills the set-up's table (its seen copy starts at a value hyb_gen never holds): a
 * hybrid note at E1 0 then plays the builtin piano, the pin's render (hyb_e1_past's), not the exciter's. main runs it
 * before any other prepare */
static void hyb_first_prepare_test(void)
{
    uint32_t h = 2166136261u;
    int b, finite = 1;
    char what[160];
    reset();
    par[0][TP_E1] = 0;
    synth_note_on(S, 0, 60, 110, 0, 1);
    for (b = 0; b < 8; b++) {
        block(N, &finite);
        h = fnv_f(fnv_f(h, L, N), R, N);
    }
    synth_all_off(S, -1);
    sprintf(what, "hyb_first_prepare: a hybrid note at E1 0 plays its set (%08X), not the exciter", h);
    /* (re-pinned 2026-12-17, the cheap-maths sweep: the hybrid's set-ups and the voice's envelopes on qmath.h moved the
     * render's bits by design; dsp_hash's note holds what moved and why) */
    check(what, finite && h == 0xB5EFAC25u);
    reset();
}
static void hyb_e1_past_tests(void)
{
    static const int E1[2] = {10, 127}, ID[3] = {HYB_ID_PIANO, 11, 128};
    static const uint32_t PIN[2][3] = {{0x75C0739Du, 0xB5EFAC25u, 0x75C0739Du},   /* (the exciter; the builtin) */
                                         {0x75C0739Du, 0x75C0739Du, 0xB5EFAC25u}};   /* (re-pinned 2026-12-17, the cheap-maths sweep: the hybrid's set-ups and the voice's envelopes on qmath.h moved the
                                                  * render's bits by design; dsp_hash's note holds what moved and why) */
    int i, j, b, finite = 1;
    char what[160];
    for (i = 0; i < 2; i++)
        for (j = 0; j < 3; j++) {
            uint32_t h = 2166136261u;
            reset();
            par[0][TP_E1] = (uint8_t)E1[i];
            hyb_test_builtin_id(ID[j]);
            synth_note_on(S, 0, 60, 110, 0, 1);
            for (b = 0; b < 8; b++) {
                block(N, &finite);
                h = fnv_f(fnv_f(h, L, N), R, N);
            }
            synth_all_off(S, -1);
            sprintf(what, "hyb_e1_past: E1 %d, the builtin's identity %d: %08X", E1[i], ID[j], h);
            check(what, finite && h == PIN[i][j]);
        }
    hyb_test_builtin_id(HYB_ID_PIANO);
    reset();
}
static void scope_tests(void)
{
    static int16_t sb[SCOPE_LEN], sc[SCOPE_LEN];
    float hz = 0.0f, x[SCOPE_LEN], r1, r2, rp;
    int finite = 1, b, i, got, per, g2, same;
    char what[96];
    const int A4 = 69, CHORD[2] = {69, 76}, A3 = 57;
    reset();
    synth_scope_track(S, 1);
    synth_note_on(S, 1, 69, 100, 0, 1);              /* A4, 440 Hz: two periods in the ring */
    for (b = 0; b < 40; b++)
        block(N, &finite);
    got = synth_scope_read(sb, SCOPE_LEN, &hz);
    for (i = 0; i < got; i++)
        x[i] = (float)sb[i];
    per = got > 0 ? period_of(x, got, 35, 65) : 0;         /* (SCOPE_RATE: half the rate) */
    sprintf(what, "scope: track 2's voice, %.1f Hz, period %d samples", (double)hz, per);
    check(what, got > 0 && finite && hz > 436.0f && hz < 444.0f && per >= 49 && per <= 51 && rms_d(x, got) > 100.0f);
    /* a voice panned hard right shows as one in the middle (the scope takes it before the pan: L and R averaged) */
    scope_of(&A4, 1, 64, 0, sb, &hz, &r1);
    scope_of(&A4, 1, 127, 0, sb, &hz, &rp);
    sprintf(what, "scope_before_pan: hard right %.0f, centred %.0f (rms)", (double)rp, (double)r1);
    check(what, r1 > 100.0f && rp > 0.6f * r1);
    /* a chord: the track's voices summed, locked to the lowest note's pitch */
    g2 = scope_of(CHORD, 2, 64, 0, sb, &hz, &r2);
    sprintf(what, "scope_track_sum: A4 + E5 rms %.0f (A4 alone %.0f), %.1f Hz", (double)r2, (double)r1, (double)hz);
    check(what, g2 > 0 && r2 > 1.2f * r1 && hz > 436.0f && hz < 444.0f);
    /* the voices split between the cores: the same picture (each core its own ring, summed when read) */
    got = scope_of(CHORD, 2, 64, 1, sc, &hz, &r2);
    for (i = 0, same = got == g2 && got > 0; same && i < got; i++)
        same = abs(sc[i] - sb[i]) <= 2;
    check("scope_two_cores: a chord split between the cores reads as on one", same);
    check("scope window: 383 samples (the 512 ring since 2026-11-04: the kit the cores share took the room)",
          SCOPE_SHOW == 383);
    /* a low note: two periods and the period before them fit what a read returns (A3, 220 Hz: the 512 ring's reach
     * is ~173 Hz; A2 fitted the 1024 ring) */
    got = scope_of(&A3, 1, 64, 0, sb, &hz, &r1);
    sprintf(what, "scope_low_notes: %d samples at %.1f Hz (%d wanted)", got, (double)hz, (int)(3.0f * SCOPE_RATE / 220.0f) + 1);
    check(what, got >= (int)(3.0f * SCOPE_RATE / 220.0f) + 1);
    reset();
    synth_scope_track(S, 1);
    synth_note_on(S, 1, 69, 100, 0, 1);
    for (b = 0; b < 40; b++)
        block(N, &finite);
    synth_scope_track(S, 2);
    for (b = 0; b < 4; b++)
        block(N, &finite);
    check("scope_cleared_on_track_change: nothing from track 2 on track 3", !synth_scope_read(sb, SCOPE_LEN, &hz));
    synth_note_on(S, 2, 60, 100, 0, 2);
    for (b = 0; b < 8; b++)
        block(N, &finite);
    check("scope: track 3 once it sounds", synth_scope_read(sb, SCOPE_LEN, &hz) && hz > 255.0f && hz < 268.0f);
    /* its voice ended: nothing to show (the ring's last samples, the release's tail, are not the voice's wave) */
    synth_note_off(S, 1, 1);
    synth_note_off(S, 2, 2);
    for (b = 0; b < 400 && synth_sounding(S, 0, NVOICE); b++)
        block(N, &finite);
    block(N, &finite);
    sprintf(what, "scope_cleared_when_voice_ends: quiet after %d blocks, nothing shown", b);
    check(what, !synth_sounding(S, 0, NVOICE) && !synth_scope_read(sb, SCOPE_LEN, &hz));
    synth_scope_track(S, -1);
    synth_all_off(S, -1);
}

/* MOD VIEW (synth.h synth_mod): the values the screen draws, published once a block for the one track the UI names.
 * A regular LFO waits for a note, a free-running one and the shared LFO move with none (20ed227); the newest of the
 * track's sounding voices is the one published. The UI's side of it is tests/scenarios/modview.xy */
/* the shared LFO's rate is the chunk boundaries the stretches cross, wherever the stretches are cut: the same frames in
 * whole blocks and in stretches of which three cross no boundary end on the same value (a stretch that crossed none
 * used to advance it a chunk, so cut stretches ran it fast: 61 section 2.1) */
static float glfo_after(const uint32_t *cut, int ncut, int reps)
{
    int r, i;
    reset();
    par[NTRK][TP_LTYPE] = 1 + GS_UP;
    par[NTRK][TP_LSPEED] = GL_SYNC_N + 59;     /* free, ~0.45 Hz: a ramp a few seconds long */
    par[NTRK][TP_LAMT] = 127;
    for (r = 0; r < reps; r++)
        for (i = 0; i < ncut; i++)
            synth_prepare(S, cut[i]);
    return synth_glfo_now(S);
}
static void glfo_rate_tests(void)
{
    static const uint32_t whole[] = {256}, cut[] = {200, 20, 20, 16};
    char what[160];
    float a = glfo_after(whole, 1, 40), b = glfo_after(cut, 4, 40);
    memset(par[NTRK], 0, NTP);
    sprintf(what, "glfo_rate: 40 blocks whole %.4f, cut 200/20/20/16 %.4f", (double)a, (double)b);
    check(what, fabs_f(a - b) < 1e-4f && a != 0.0f);
    /* a stretch that crosses no boundary holds the value the voices are on (slot 0, which MOD VIEW shows): 200 frames
     * from a boundary leave the chunk 192..255 sounding, 20 more cross nothing, 44 more cross 256 */
    {
        float held, slot, next;
        glfo_after(whole, 1, 3);
        synth_mod.trk = 0;
        par[NTRK][TP_LX] = 1u;
        synth_prepare(S, 200);
        held = synth_glfo_now(S);
        synth_prepare(S, 20);
        slot = synth_mod.goff;
        sprintf(what, "glfo_hold: no boundary keeps %.4f (now %.4f), slot 0 %.2f", (double)held,
                (double)synth_glfo_now(S), (double)slot);
        check(what, synth_glfo_now(S) == held && fabs_f(slot - held * 127.0f) < 1e-3f);
        synth_prepare(S, 44);
        next = synth_glfo_now(S);
        sprintf(what, "glfo_hold: the next boundary steps it, %.4f -> %.4f", (double)held, (double)next);
        check(what, next != held && fabs_f(synth_mod.goff - next * 127.0f) < 1e-3f);
        synth_mod.trk = 0xFF;
        memset(par[NTRK], 0, NTP);
    }
}

static void mod_tests(void)
{
    int b, finite = 1, stage1 = -1, stage2 = -1;
    float lo, hi, lv;
    const int T = 2;
    char what[96];
    reset();
    sound_default(par[T], EG_HYBRID);
    par[T][TP_CUT] = 64;
    par[T][TP_LTYPE] = LT_WAVE;
    par[T][TP_LDEST] = LD_FILTER;
    par[T][TP_LX] = 0;                     /* the filter module's knob 0: cutoff */
    par[T][TP_LX2] = 0;                    /* a square */
    par[T][TP_LAMT] = 127;                 /* its whole reach */
    par[T][TP_LSPEED] = 3;                 /* a beat at 120 bpm: a quarter second each half */
    synth_mod.trk = (uint8_t)T;
    for (b = 0; b < 20; b++)               /* silent: a regular LFO waits for a note, so nothing to show */
        block(N, &finite);
    sprintf(what, "mod_silent_regular: the knob's cutoff %1.f, stages %d / %d, params %d / %d (nothing moving)",
            (double)synth_mod.cut, synth_mod.ast, synth_mod.fst, synth_mod.lp, synth_mod.gp);
    check(what, finite && synth_mod.cut == 64.0f && synth_mod.ast == 0 && synth_mod.fst == 0 && synth_mod.lp == -1 &&
                    synth_mod.gp == -1);
    synth_note_on(S, T, 60, 100, 0, 1);
    for (b = 0, lo = 0.0f, hi = 0.0f; b < 175; b++) {   /* a note: the square swings the cutoff both ways */
        block(N, &finite);
        lo = b ? (synth_mod.cut < lo ? synth_mod.cut : lo) : synth_mod.cut;
        hi = b ? (synth_mod.cut > hi ? synth_mod.cut : hi) : synth_mod.cut;
    }
    sprintf(what, "mod_note: the square swings the cutoff %1.f..%1.f, param %d", (double)lo, (double)hi,
            synth_mod.lp);
    check(what, finite && hi - lo > 120.0f && synth_mod.lp == TP_CUT);
    sprintf(what, "mod_stages: a note's amp %d / filter %d, levels %.2f / %.2f", synth_mod.ast, synth_mod.fst,
            (double)synth_mod.alv, (double)synth_mod.flv);
    check(what, synth_mod.ast >= 1 && synth_mod.ast <= 4 && synth_mod.fst >= 1 && synth_mod.fst <= 4 &&
                    synth_mod.alv >= 0.0f && synth_mod.alv <= 1.0f && synth_mod.flv >= 0.0f && synth_mod.flv <= 1.0f);
    /* the newest of the track's voices: the second note restarts the stage at its attack while the first holds */
    par[T][TP_A] = 0;
    par[T][TP_D] = 0;
    par[T][TP_S] = 127;
    for (b = 0; b < 400 && synth_mod.ast != 3; b++)
        block(N, &finite);
    stage1 = synth_mod.ast;
    synth_note_on(S, T, 67, 100, 0, 2);
    block(N, &finite);
    stage2 = synth_mod.ast;
    sprintf(what, "mod_newest_voice: %d while the first note holds, %d just after the second starts (3, 1 wanted)",
            stage1, stage2);
    check(what, stage1 == 3 && stage2 == 1);
    synth_all_off(S, -1);
    for (b = 0; b < 200; b++)
        block(N, &finite);
    /* a free-running LFO moves the sound with no note: its offset and its parameter show, the envelopes' don't */
    par[T][TP_LDEST] = LD_FILTER + LD_FREE;
    for (b = 0, lo = 0.0f, hi = 0.0f; b < 175; b++) {
        block(N, &finite);
        lo = b ? (synth_mod.cut < lo ? synth_mod.cut : lo) : synth_mod.cut;
        hi = b ? (synth_mod.cut > hi ? synth_mod.cut : hi) : synth_mod.cut;
    }
    sprintf(what, "mod_silent_free: %.1f .. %.1f knob units with no note, stages %d / %d, param %d", (double)lo,
            (double)hi, synth_mod.ast, synth_mod.fst, synth_mod.lp);
    check(what, finite && hi - lo > 120.0f && synth_mod.ast == 0 && synth_mod.fst == 0 && synth_mod.lp == TP_CUT);
    par[T][TP_LDEST] = LD_FILTER;
    for (b = 0; b < 20; b++)
        block(N, &finite);
    check("mod_silent_regular_again: the knob's cutoff, nothing to show", synth_mod.cut == 64.0f && synth_mod.lp == -1);
    /* the shared LFO (the conductor's row) on this track's cutoff, silent: a square a bar */
    par[NTRK][TP_LTYPE] = 1 + GS_SQUARE;
    par[NTRK][TP_LSPEED] = 4;
    par[NTRK][TP_LAMT] = 127;
    par[NTRK][TP_LDEST] = GD_CUT;
    par[NTRK][TP_LX] = 1u << T;
    for (b = 0, lo = 0.0f, hi = 0.0f, lv = 0.0f; b < 175; b++) {
        block(N, &finite);
        lo = b ? (synth_mod.cut < lo ? synth_mod.cut : lo) : synth_mod.cut;
        hi = b ? (synth_mod.cut > hi ? synth_mod.cut : hi) : synth_mod.cut;
        lv = synth_mod.goff;
    }
    sprintf(what, "mod_silent_shared: %.1f .. %.1f knob units and a tick on %d, no note (its own offset %.1f)",
            (double)lo, (double)hi, synth_mod.gp, (double)lv);
    check(what, finite && hi - lo > 120.0f && synth_mod.gp == TP_CUT && synth_mod.lp == -1);
    /* a pending steal: the voice fading out is still the old note's, so the track it is taken for shows nothing of
     * it (a stolen voice is configured for the new track before its note starts) */
    reset();
    sound_default(par[T], EG_HYBRID);
    par[T][TP_A] = 0;
    par[T][TP_D] = 0;
    par[T][TP_S] = 127;
    synth_limit(S, 1);
    synth_mod.trk = (uint8_t)T;
    synth_note_on(S, T, 60, 100, 0, 1);
    for (b = 0; b < 200; b++)
        block(N, &finite);
    stage1 = synth_mod.ast;
    synth_mod.trk = (uint8_t)(T + 1);
    synth_note_on(S, T + 1, 67, 100, 0, 2);
    block(N, &finite);
    sprintf(what, "mod_steal: the held note at stage %d, the new track's own before its note starts: %d (0 wanted)",
            stage1, synth_mod.ast);
    check(what, stage1 == 3 && synth_mod.ast == 0);
    /* ... and once its own note starts it is the one shown */
    for (b = 0; b < 3; b++)
        block(N, &finite);
    sprintf(what, "mod_steal: the incoming note's own stage %d three blocks in (1 or later)", synth_mod.ast);
    check(what, synth_mod.ast >= 1);
    synth_limit(S, NVOICE);
    synth_all_off(S, -1);
    for (b = 0; b < 200; b++)
        block(N, &finite);
    /* the cutoff's order: the knob plus the local LFO is clamped to the band before the shared LFO is added (pf,
     * then voice_chunk), so a shared LFO at its top reach holds the cutoff at the band's top whatever the local one does
     * (an unclamped sum would sit at the knob's own cutoff through the local LFO's low half) */
    memset(par[NTRK], 0, NTP);
    synth_mod.trk = (uint8_t)T;                 /* (the steal case named the next track) */
    par[T][TP_CUT] = 64;
    par[T][TP_FENV] = 64;
    par[T][TP_LTYPE] = LT_WAVE;
    par[T][TP_LDEST] = LD_FILTER;
    par[T][TP_LX] = 0;
    par[T][TP_LX2] = 0;
    par[T][TP_LAMT] = 0;                        /* (the local one at full down) */
    par[T][TP_LSPEED] = 3;
    par[NTRK][TP_LTYPE] = 1 + GS_SQUARE;
    par[NTRK][TP_LSPEED] = 4;
    par[NTRK][TP_LDEST] = GD_CUT;
    par[NTRK][TP_LX] = 1u << T;
    par[NTRK][TP_LAMT] = 127;                   /* (the shared one at full up) */
    synth_note_on(S, T, 60, 100, 0, 3);
    for (b = 0; b < 12; b++)                    /* (the cutoff's glide, ~10 ms, settles first) */
        block(N, &finite);
    for (b = 0, lo = 128.0f, hi = 0.0f; b < 100; b++) {
        block(N, &finite);
        lo = synth_mod.cut < lo ? synth_mod.cut : lo;
        hi = synth_mod.cut > hi ? synth_mod.cut : hi;
    }
    sprintf(what, "mod_cut_order: the shared LFO at its top holds the cutoff %1.f..%1.f (0: 127)", (double)lo,
            (double)hi);
    check(what, finite && lo > 126.0f && hi < 128.0f);
    synth_all_off(S, -1);
    for (b = 0; b < 200; b++)
        block(N, &finite);
    /* the envelope is added after the shared LFO (voice_subblock), not with the local one inside pf's clamp: with the
     * local LFO at full down the base clamps to 0, and the envelope lifts the cutoff to its own reach */
    memset(par[NTRK], 0, NTP);                  /* (the shared LFO off: the envelope alone lifts it) */
    par[T][TP_LTYPE] = LT_WAVE;
    par[T][TP_LAMT] = 0;                        /* (-100 %: full down) */
    par[T][TP_FENV] = 127;
    par[T][TP_FA] = 0;
    par[T][TP_FD] = 0;
    par[T][TP_FS] = 127;
    synth_note_on(S, T, 60, 100, 0, 4);
    for (b = 0; b < 10; b++)                    /* (the envelope.s attack from 0, and the glide) */
        block(N, &finite);
    for (b = 0, lo = 128.0f; b < 175; b++) {    /* (the lowest the cutoff reaches over a cycle: the local LFO's low half) */
        block(N, &finite);
        lo = synth_mod.cut < lo ? synth_mod.cut : lo;
    }
    sprintf(what, "mod_cut_order: local full down, the envelope lifts it to %1.f (fst %d flv %1.f)", (double)lo, synth_mod.fst, (double)synth_mod.flv);
    check(what, finite && lo > 70.0f && lo < 85.0f);
    synth_all_off(S, -1);
    for (b = 0; b < 200; b++)
        block(N, &finite);
    /* key tracking is in the voice's cutoff, so the published one follows the note (an octave of keytrack at its whole
     * reach is an octave of cutoff: 127 / 8.64385619 knob units) */
    memset(par[NTRK], 0, NTP);
    par[T][TP_FENV] = 64;
    par[T][TP_FS] = 0;
    par[T][TP_KTRK] = 127;
    par[T][TP_LTYPE] = LT_OFF;
    synth_note_on(S, T, 60, 100, 0, 5);
    for (b = 0; b < 20; b++)
        block(N, &finite);
    lo = synth_mod.cut;
    synth_all_off(S, -1);
    for (b = 0; b < 200; b++)
        block(N, &finite);
    synth_note_on(S, T, 72, 100, 0, 6);
    for (b = 0; b < 20; b++)
        block(N, &finite);
    sprintf(what, "mod_cut_keytrack: C4 %1.f, C5 %1.f, an octave apart (14.7 wanted)", (double)lo, (double)synth_mod.cut);
    check(what, finite && synth_mod.cut - lo > 12.0f && synth_mod.cut - lo < 17.0f);
    synth_all_off(S, -1);
    for (b = 0; b < 200; b++)
        block(N, &finite);
    par[T][TP_KTRK] = 64;
    par[T][TP_FENV] = 64;
    par[T][TP_FS] = 0;
    /* a steal's incoming note keeps the age of the voice it took (the oldest), so it still has to win the pick while
     * it fades in: key tracking tells the two apart by the note */
    reset();
    sound_default(par[T], EG_HYBRID);
    par[T][TP_A] = 0;
    par[T][TP_D] = 0;
    par[T][TP_S] = 127;
    par[T][TP_CUT] = 64;
    par[T][TP_KTRK] = 127;
    par[T][TP_FENV] = 64;
    par[T][TP_LTYPE] = LT_OFF;
    synth_limit(S, 2);
    synth_note_on(S, T, 60, 100, 0, 10);
    synth_note_on(S, T, 62, 100, 0, 11);
    for (b = 0; b < 40; b++)
        block(N, &finite);
    synth_note_on(S, T, 72, 100, 0, 12);          /* (both voices busy: this one steals the oldest) */
    for (b = 0; b < 5; b++)                      /* (its 6 ms fade, and its first blocks) */
        block(N, &finite);
    hi = synth_mod.cut;                          /* (as it starts) */
    for (b = 0; b < 20; b++)
        block(N, &finite);
    sprintf(what, "mod_steal_age: started %1.f, after %1.f (0: 79; an older voice, 64..66)",
            (double)hi, (double)synth_mod.cut);
    check(what, finite && hi > 72.0f && hi < 85.0f && synth_mod.cut > 72.0f && synth_mod.cut < 85.0f);
    synth_limit(S, NVOICE);
    par[T][TP_KTRK] = 64;
    synth_all_off(S, -1);
    for (b = 0; b < 200; b++)
        block(N, &finite);
    /* only the named track: another track's values, or none named at all, publishes nothing */
    memset(par[NTRK], 0, NTP);
    synth_mod.trk = (uint8_t)(T + 1);
    for (b = 0; b < 20; b++)
        block(N, &finite);
    sprintf(what, "mod_track: the named track was written (of %d)", synth_mod.of);
    check(what, synth_mod.of == T + 1 && synth_mod.lp == -1);
    synth_mod.trk = 0xFFu;
    synth_mod.of = NTRK;
    for (b = 0; b < 20; b++)
        block(N, &finite);
    check("mod_none: nothing named, nothing written", synth_mod.of == NTRK);
    synth_all_off(S, -1);
    synth_mod.trk = 0xFFu;
    reset();
}

/* switch_engine_held: six held notes retaken on every synth engine in turn (each voice reused by the next engine, its
 * old engine's state left behind): every sample finite, and no round louder than the same chord played on that engine
 * from a fresh synth (a quarter more at most: the old notes' releases overlap) */
static float chord_peak(int eg, uint32_t tag, int fresh, int *finite)
{
    int b, k;
    float pk = 0.0f;
    if (fresh)
        reset();
    sound_default(par[1], eg);
    par[1][TP_VMODE] = VM_POLY;
    for (k = 0; k < 6; k++)
        synth_note_off(S, 1, tag - 6 + (uint32_t)k);
    for (k = 0; k < 6; k++)
        synth_note_on(S, 1, 48 + 4 * k, 110, 0, tag + (uint32_t)k);
    for (b = 0; b < 50; b++) {
        float p = block(N, finite);
        pk = p > pk ? p : pk;
    }
    return pk;
}
static int menv_ok_set(const uint8_t *pp, int lo, int hi)   /* the targets lo..hi (0-based) the sound takes, as a bit mask */
{
    int i, m = 0;
    for (i = lo; i <= hi; i++)
        m |= menv_target_ok(pp, i) << (i - lo);
    return m;
}
static void menv_table_tests(void)
{
    /* the mod envelopes' ids, table and defaults (landing 6b, Task 1): LOOM c45306c's, 15 targets (S2), the target
     * kept where the engine names it a continuous knob (S3) */
    static const int want[15] = {LD_PITCH, TP_E1, TP_E2, TP_E3, TP_E4, TP_X1, TP_X2, TP_X3, TP_X4, TP_CUT, TP_RES,
                                 TP_FENV, TP_KTRK, TP_PAN, TP_HPF};
    static const int def[14] = {0, 0, 64, 0, 64, 64, 0, 0, 0, 64, 0, 64, 64, 0};
    uint8_t pp[NTP];
    char num[16], unit[8];
    int i, e, same = 1, kit_none = 1, pitch_all = 1, defs = 1;
    check("the mod envelopes' ids: TP_DFE0 is the low cut's and fourteen", TP_DFE0 == TP_HPF + 15 && TP_ME0 == TP_HPF + 1);
    check("the second envelope's loop is the last id", TP_ME(1, ME_LOOP) == TP_DFE0 - 1 && TP_ME(0, ME_N) == TP_ME(1, ME_TGT)
                                                        && TP_ME(1, ME_N) == TP_DFE0 && TP_DFE0 + NTP_DFE == TP_S1MODE);
    check("the target table has 15 entries", menv_targets() == 15);
    for (i = 0; i < 15; i++)
        same &= menv_target_par(i) == want[i];
    check("the target table's order: pitch, E1..E4, X1..X4, cutoff, resonance, filter env, keytrack, pan, low cut",
          same && menv_target_par(-1) == LD_NONE && menv_target_par(15) == LD_NONE);
    check("the defaults: target off, attack 0, decay 64, sustain 0, release 64, amount 64, loop off",
          menv_def(0) == 0 && menv_def(1) == 0 && menv_def(2) == 64 && menv_def(3) == 0 && menv_def(4) == 64 &&
              menv_def(5) == 64 && menv_def(6) == 0);
    for (e = 0; e < NENGINE; e++) {
        memset(pp, 0xAA, sizeof pp);
        sound_default(pp, e);
        for (i = 0; i < 14; i++)
            defs &= pp[TP_ME0 + i] == def[i];
        if (e == EG_DRUMLINE || e == EG_MIDI) {
            kit_none &= menv_ok_set(pp, 0, 14) == 0;
        } else if (eg_valid(e)) {
            pitch_all &= menv_target_ok(pp, 0) == 1;
        }
    }
    check("sound_default leaves both envelopes off at menv_def on every engine", defs);
    check("a kit and a MIDI track take no target; every synth engine takes pitch", kit_none && pitch_all);
    check("a target outside the table is refused", !menv_target_ok(pp, -1) && !menv_target_ok(pp, 15));
    {   /* the E and X knobs (targets 1..4, 5..8: bit 0 is E1 .. bit 7 is X4), by engine, as the continuity rule gives */
        sound_default(pp, EG_PM);
        check("pm: E2 (ratio) refused, E1 taken", !menv_target_ok(pp, 2) && menv_target_ok(pp, 1));
        sound_default(pp, EG_PULSE);
        check("pulse: E3 (voices), X1, X2 refused; E1 taken", !menv_target_ok(pp, 3) && !menv_target_ok(pp, 5) &&
                                                               !menv_target_ok(pp, 6) && menv_target_ok(pp, 1));
        sound_default(pp, EG_LOFI);
        check("lofi: of the E and X knobs only E4 and X1 taken", menv_ok_set(pp, 1, 8) == ((1 << 3) | (1 << 4)));
        sound_default(pp, EG_FRAMES);
        check("frames: E1 (table) and X4 (direction) refused", !menv_target_ok(pp, 1) && !menv_target_ok(pp, 8));
        sound_default(pp, EG_H1);
        check("h1: X1..X4 refused", menv_ok_set(pp, 5, 8) == 0);
    }
    sound_default(pp, EG_HYBRID);
    check("hybrid takes the cutoff, resonance, filter env, keytrack, pan and low cut",
          menv_ok_set(pp, 9, 14) == 0x3F);
    pp[TP_ME(0, ME_TGT)] = 10;
    tp_text_par(TP_ME(0, ME_TGT), 10, pp, num, unit);
    check("a target's text on hybrid: 10 reads \"cutoff\"", !strcmp(num, "cutoff"));
    tp_text_par(TP_ME(0, ME_TGT), 0, pp, num, unit);
    check("a target's text: 0 reads \"off\"", !strcmp(num, "off"));
    tp_text_par(TP_ME(1, ME_TGT), 1, pp, num, unit);
    check("a target's text: 1 reads \"pitch\"", !strcmp(num, "pitch"));
    sound_default(pp, EG_PM);
    tp_text_par(TP_ME(0, ME_TGT), 2, pp, num, unit);
    check("a target's text on pm: E1 reads its name", !strcmp(num, tp_info_par(TP_E1, pp)->name));
    tp_text_par(TP_ME(0, ME_TGT), 3, pp, num, unit);
    check("a target's text on pm: E2 (ratio), not this sound's, reads \"-\"", !strcmp(num, "-"));
    check("the envelopes' ranges: target 0..15, times 0..ENV_HI, sustain and amount 0..127, loop 0..1",
          tp_info(TP_ME(0, ME_TGT), EG_PM)->hi == 15 && tp_info(TP_ME(1, ME_A), EG_PM)->hi == ENV_HI &&
              tp_info(TP_ME(1, ME_R), EG_PM)->hi == ENV_HI && tp_info(TP_ME(1, ME_S), EG_PM)->hi == 127 &&
              tp_info(TP_ME(0, ME_AMT), EG_PM)->hi == 127 && tp_info(TP_ME(1, ME_LOOP), EG_PM)->hi == 1);
    check("the low cut keeps its own row (the fourteen reach ME_P, not INS_P)",
          !strcmp(tp_info(TP_HPF, EG_PM)->name, "low cut") && !strcmp(tp_info(TP_ME(0, ME_A), EG_PM)->name, "attack"));
}
/* ---- the mod envelopes in the voice (landing 6b, Task 2: LOOM c45306c's mechanism, our seams S4, S5, S8) ---- */
static int me_ix(int target)                      /* TGT's value for a TP_* (LD_PITCH: -2), 0 none */
{
    int i;
    for (i = 0; i < menv_targets(); i++)
        if (menv_target_par(i) == target)
            return i + 1;
    return 0;
}
static void me_set(int e, int target, int a, int d, int sus, int r, int amt, int loop)
{
    par[0][TP_ME(e, ME_TGT)] = (uint8_t)me_ix(target);
    par[0][TP_ME(e, ME_A)] = (uint8_t)a;
    par[0][TP_ME(e, ME_D)] = (uint8_t)d;
    par[0][TP_ME(e, ME_S)] = (uint8_t)sus;
    par[0][TP_ME(e, ME_R)] = (uint8_t)r;
    par[0][TP_ME(e, ME_AMT)] = (uint8_t)amt;
    par[0][TP_ME(e, ME_LOOP)] = (uint8_t)loop;
}
static void me_off(int e) { par[0][TP_ME(e, ME_TGT)] = 0; }
static void me_pm(void)                           /* a held-note sound: pm, its amp envelope holding, the cutoff at 40 */
{
    reset();
    sound_default(par[0], EG_PM);
    par[0][TP_S] = 127;
    par[0][TP_R] = 127;
    par[0][TP_CUT] = 40;
    par[0][TP_LTYPE] = LT_OFF;
}
static int me_voice(int note)                     /* the voice sounding this note, else -1 */
{
    int i;
    for (i = 0; i < NVOICE; i++)
        if (synth_host_voice_note(S, i) == note)
            return i;
    return -1;
}
static void me_chunks(int n)                      /* n chunks: a render of SY_CHUNK frames each (one voice_chunk) */
{
    int finite = 1;
    while (n-- > 0)
        block(SY_CHUNK, &finite);
}
static float me_level(int vi, int k, int *stage)
{
    float l = -1.0f;
    int st = synth_host_voice_me(S, vi, k, &l);
    if (stage)
        *stage = st;
    return l;
}
static float me_cut(int note) { return synth_host_voice_cfg(S, me_voice(note), SHC_CUT_OCT); }
static float me_secs(int v)                       /* env_seconds (synth.c): 1 ms .. 10 s at 127 */
{
    const float p = (float)v * (1.0f / 127.0f);
    return p < 0.001f ? 0.001f : 0.001f * (float)pow(2.0, (double)(p * 13.2877124f));
}
static uint64_t me_hash_held(void)                /* a held note on track 0 as it stands: every sample's bits */
{
    int b, i;
    uint64_t h = 1469598103934665603ull;
    int finite = 1;
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    synth_note_on(S, 0, 60, 100, 0, 1);
    for (b = 0; b < 40; b++) {
        if (b == 30)
            synth_note_off(S, 0, 1);
        block(N, &finite);
        for (i = 0; i < N; i++) {
            uint32_t u[2];
            int k;
            memcpy(&u[0], &L[i], 4);
            memcpy(&u[1], &R[i], 4);
            for (k = 0; k < 8; k++) {
                h ^= (u[k >> 2] >> (8 * (k & 3))) & 0xFFu;
                h *= 1099511628211ull;
            }
        }
    }
    return h;
}
static uint64_t me_off_hash(void)                 /* a held hybrid note, both envelopes off: every sample's bits */
{
    reset();
    return me_hash_held();
}
/* Review Focus 5 (Task 10): a lofi track holding E1 as a mod envelope's target (a project saved on another engine, or an
 * engine changed under it): the target reads "-" (menv_target_ok) and the voice renders as with the envelope off */
static void menv_lofi_e1_test(void)
{
    uint64_t off, held;
    char num[24], unit[8];
    reset();
    sound_default(par[0], EG_LOFI);
    par[0][TP_ME(0, ME_A)] = 20;
    par[0][TP_ME(0, ME_D)] = 60;
    par[0][TP_ME(0, ME_AMT)] = 127;
    off = me_hash_held();
    par[0][TP_ME(0, ME_TGT)] = (uint8_t)me_ix(TP_E1);
    held = me_hash_held();
    tp_text_par(TP_ME(0, ME_TGT), par[0][TP_ME(0, ME_TGT)], par[0], num, unit);
    check("menv_lofi_e1: T0 lofi holding E1 as its target: the target reads \"-\"", par[0][TP_ME(0, ME_TGT)] && !strcmp(num, "-"));
    check("menv_lofi_e1: ... and the voice renders as with the envelope off (every sample's bits)", held == off);
    par[0][TP_ME(0, ME_TGT)] = (uint8_t)me_ix(TP_X1);
    check("menv_lofi_e1: a target lofi has (X1) does move the render", me_hash_held() != off);
}
/* me_prepare's early-out (an envelope off and was off): a target set, cleared and set again (by the knob, by a lock, across
 * an engine change) makes what a first set made, and the track's cq_gen moves exactly where it did before the early-out:
 * once for a target set, once for a target cleared, never for a block with nothing new (and once for the engine's own
 * change, which is in the voices' key) */
static void me_early_tests(void)
{
    float amt, c0, c2, a1, d0, d2;
    int lo, hi, p, i, ok = 1;
    unsigned g, g0, g1;
    me_pm();
    me_set(0, TP_CUT, 64, 64, 64, 64, 127, 0);
    me_off(0);
    synth_prepare(S, N);
    synth_prepare(S, N);
    p = synth_host_track_me(S, 0, 0, &amt, &lo, &hi, &c0, &c2, &g0);
    synth_prepare(S, N);
    synth_host_track_me(S, 0, 0, &amt, &lo, &hi, &c0, &c2, &g);
    check("menv early-out: both off, blocks go by: no target, cq_gen unmoved", p == LD_NONE && g == g0);
    me_set(0, TP_CUT, 64, 64, 64, 64, 127, 0);
    synth_prepare(S, N);
    p = synth_host_track_me(S, 0, 0, &amt, &lo, &hi, &c0, &c2, &g1);
    a1 = amt; d0 = c0; d2 = c2;
    check("menv early-out: a target set: TP_CUT, amount 127 (+100 % of 0..127), range 0..127, sustain 64/127, cq_gen + 1",
          p == TP_CUT && a1 == 127.0f && lo == 0 && hi == 127 && d2 == 64.0f / 127.0f && g1 == g0 + 1 && d0 > 0.0f && d0 < 1.0f);
    synth_prepare(S, N);
    synth_host_track_me(S, 0, 0, &amt, &lo, &hi, &c0, &c2, &g);
    check("menv early-out: a block with nothing new leaves cq_gen", g == g1);
    for (i = 0; i < 3; i++) {                     /* (the knob: cleared, set again) */
        me_off(0);
        synth_prepare(S, N);
        synth_prepare(S, N);
        p = synth_host_track_me(S, 0, 0, &amt, &lo, &hi, &c0, &c2, &g);
        ok &= p == LD_NONE && g == g1 + 1u + 2u * (unsigned)i;
        me_set(0, TP_CUT, 64, 64, 64, 64, 127, 0);
        synth_prepare(S, N);
        p = synth_host_track_me(S, 0, 0, &amt, &lo, &hi, &c0, &c2, &g);
        ok &= p == TP_CUT && amt == a1 && lo == 0 && hi == 127 && c0 == d0 && c2 == d2 && g == g1 + 2u + 2u * (unsigned)i;
    }
    check("menv early-out: set, cleared, set again three times by the knob: the same values, cq_gen + 1 each way", ok);
    g1 = g;
    /* a lock: the knob's target 0, the lock names it, then lets go */
    me_off(0);
    synth_prepare(S, N);
    synth_lock(S, 0, TP_ME(0, ME_TGT), (int)me_ix(TP_CUT));
    synth_prepare(S, N);
    p = synth_host_track_me(S, 0, 0, &amt, &lo, &hi, &c0, &c2, &g);
    ok = p == TP_CUT && amt == a1 && lo == 0 && hi == 127 && c0 == d0 && c2 == d2 && g == g1 + 2;
    synth_lock(S, 0, TP_ME(0, ME_TGT), LOCK_NONE);
    synth_prepare(S, N);
    p = synth_host_track_me(S, 0, 0, &amt, &lo, &hi, &c0, &c2, &g1);
    ok &= p == LD_NONE && g1 == g + 1;
    synth_lock(S, 0, TP_ME(0, ME_TGT), (int)me_ix(TP_CUT));
    synth_prepare(S, N);
    p = synth_host_track_me(S, 0, 0, &amt, &lo, &hi, &c0, &c2, &g);
    ok &= p == TP_CUT && amt == a1 && c0 == d0 && c2 == d2 && g == g1 + 1;
    synth_lock(S, 0, TP_ME(0, ME_TGT), LOCK_NONE);
    check("menv early-out: a lock names the target, lets go, names it again: the same values, cq_gen + 1 each way", ok);
    /* an engine change: X1 on pm, the pulse pad takes none (no target), pm again (made whole) */
    me_pm();
    me_set(1, TP_X1, 20, 90, 30, 50, 100, 1);
    synth_prepare(S, N);
    p = synth_host_track_me(S, 0, 1, &amt, &lo, &hi, &c0, &c2, &g0);
    a1 = amt; d0 = c0; d2 = c2;
    ok = p == TP_X1 && c2 == 30.0f / 127.0f;
    par[0][TP_ENGINE] = EG_PULSE;
    synth_prepare(S, N);
    p = synth_host_track_me(S, 0, 1, &amt, &lo, &hi, &c0, &c2, &g1);
    ok &= p == LD_NONE && g1 == g0 + 2;          /* (the engine, and the target it takes away) */
    synth_prepare(S, N);
    me_off(1);
    synth_prepare(S, N);
    synth_prepare(S, N);
    par[0][TP_ENGINE] = EG_PM;
    me_set(1, TP_X1, 20, 90, 30, 50, 100, 1);
    synth_prepare(S, N);
    p = synth_host_track_me(S, 0, 1, &amt, &lo, &hi, &c0, &c2, &g);
    ok &= p == TP_X1 && amt == a1 && c0 == d0 && c2 == d2 && g == g1 + 2;
    check("menv early-out: X1 on pm, the pulse pad (none), off, pm again: made whole, the same values", ok);
    /* the early-out's me_in[k][0] = 0xFF is load-bearing: X1 set on lofi's STEP chip (refused: me_p NONE, but me_in holds the
     * byte), cleared, the chip changed to one where X1 is valid, X1 set again: the target must be made, not skipped as "same" */
    reset();
    sound_default(par[0], EG_LOFI);
    par[0][TP_E1] = 100;
    me_set(0, TP_CUT, 64, 64, 64, 64, 127, 0);
    me_set(1, TP_X1, 64, 64, 64, 64, 127, 0);
    synth_prepare(S, N);
    me_off(1);
    synth_prepare(S, N);
    synth_prepare(S, N);
    par[0][TP_E1] = 0;
    synth_prepare(S, N);
    me_set(1, TP_X1, 64, 64, 64, 64, 127, 0);
    synth_prepare(S, N);
    p = synth_host_track_me(S, 0, 1, &amt, &lo, &hi, &c0, &c2, &g);
    check("menv early-out: X1 refused on the STEP chip, cleared, the chip changed, set again: made (me_in's 0xFF)", p == TP_X1);
}
static void menv_tests(void)
{
    int i, st, st0, n, restarts, vi, finite = 1;
    float lv, ref, ref2, a, b, lo, hi;
    char what[128];
    /* off: the voice reads as before the envelopes (the hash is the render at 6c1c9dae, before them; re-recorded at
     * the data-centric render's step 3, the track bus a Q8.24 integer sink: each voice's samples rounded there; and at
     * step 4, synth_render's group sinks Q12.20: the track's post rounded there, half a step 4.77e-7 at most -- was
     * f3996fcb9ada4ba7) */
    {
        const uint64_t h = me_off_hash();
        printf("    the both-off render's hash %016llx\n", (unsigned long long)h);
        check("menv: both off, a held hybrid note renders as it did before (recorded hash)", h == 0xdea5d0a3fe126297ull);   /* (re-pinned 2026-12-17: the cheap-maths sweep;
                                                  * 2026-12-23: the release ends at -60 dB, synth.c AMP_TAIL_END) */
    }
    menv_lofi_e1_test();
    /* the stages */
    me_pm();
    me_set(0, TP_CUT, 64, 64, 40, 64, 127, 0);
    synth_note_on(S, 0, 60, 100, 0, 1);
    vi = me_voice(60);
    for (n = 0, st = ENV_ATTACK; n < 4000 && st == ENV_ATTACK; n++) {
        me_chunks(1);
        (void)me_level(vi, 0, &st);
    }
    ref = me_secs(64) * SY_SR / (float)SY_CHUNK;
    sprintf(what, "menv: attack 64 reaches 1 in env_seconds(64/127) (%d chunks, %.1f expected)", n, (double)ref);
    check(what, st == ENV_DECAY && (float)n >= ref - 1.0f && (float)n <= ref + 2.0f && me_level(vi, 0, 0) == 1.0f);
    for (n = 0; n < 4000 && st != ENV_SUSTAIN; n++) {
        me_chunks(1);
        (void)me_level(vi, 0, &st);
    }
    lv = me_level(vi, 0, &st);
    check("menv: decay lands on sustain 40/127, the stage SUSTAIN", st == ENV_SUSTAIN && lv == 40.0f / 127.0f);
    me_chunks(20);
    check("menv: it stays there", me_level(vi, 0, &st) == 40.0f / 127.0f && st == ENV_SUSTAIN);
    synth_note_off(S, 0, 1);
    (void)me_level(vi, 0, &st);
    check("menv: key up puts it in RELEASE", st == ENV_RELEASE);
    for (n = 0; n < 4000 && st != ENV_OFF; n++) {
        me_chunks(1);
        lv = me_level(vi, 0, &st);
    }
    sprintf(what, "menv: release falls under 0.0001 and the stage is ENV_OFF (%d chunks)", n);
    check(what, st == ENV_OFF && lv == 0.0f && n > 3);
    /* LOOP: with the key held it restarts the attack at sustain */
    me_pm();
    me_set(0, TP_CUT, 20, 40, 40, 64, 127, 1);
    synth_note_on(S, 0, 60, 100, 0, 1);
    vi = me_voice(60);
    st0 = ENV_ATTACK;
    for (n = 0, restarts = 0, a = 1.0f; n < 3000; n++) {
        me_chunks(1);
        lv = me_level(vi, 0, &st);
        if (st0 == ENV_DECAY && st == ENV_ATTACK) {
            restarts++;
            a = lv < a ? lv : a;
        }
        st0 = st;
    }
    sprintf(what, "menv: LOOP, key held: %d restarts of the attack, the lowest level %.3f (sustain 0.315)", restarts,
            (double)a);
    check(what, restarts >= 3 && a < 0.45f && a > 0.3f);
    me_off(0);
    /* the overlay: env 1 on the cutoff at +100 %, attack 0: the voice's cut_oct is the lock at 127's */
    me_pm();
    me_set(0, TP_CUT, 0, 64, 127, 64, 127, 0);
    synth_note_on(S, 0, 60, 100, 0, 1);
    me_chunks(80);
    a = me_cut(60);
    me_pm();
    synth_lock(S, 0, TP_CUT, 127);
    synth_note_on(S, 0, 60, 100, 0, 1);
    me_chunks(80);
    b = me_cut(60);
    me_pm();
    synth_note_on(S, 0, 60, 100, 0, 1);
    me_chunks(80);
    ref = me_cut(60);
    sprintf(what, "menv: env on the cutoff, +100 %% from 40: cut_oct %.4f is the lock at 127's %.4f (the knob's %.4f)",
            (double)a, (double)b, (double)ref);
    check(what, a == b && a > ref + 0.5f);
    /* pitch: +1200 cents */
    me_pm();
    me_set(0, LD_PITCH, 0, 64, 127, 64, 127, 0);
    synth_note_on(S, 0, 60, 100, 0, 1);
    me_chunks(80);
    a = synth_host_voice_cfg(S, me_voice(60), SHC_PITCH_OFF);
    sprintf(what, "menv: env on pitch at +100 %%: c.pitch_off %.1f cents", (double)a);
    check(what, a > 1199.0f && a < 1201.0f);
    /* Review Focus 1: a voice ringing on past an engine change takes no overlay (own == 0) */
    {
        float cut[3], e3[3], ex3[3];
        for (i = 0; i < 3; i++) {                 /* 0: no change of engine; 1: changed, the envelopes on; 2: changed, off */
            me_pm();
            me_set(0, TP_CUT, 100, 64, 127, 64, 127, 0);
            me_set(1, TP_E4, 100, 64, 127, 64, 127, 0);
            if (i == 2) {
                me_off(0);
                me_off(1);
            }
            synth_note_on(S, 0, 60, 100, 0, 1);
            me_chunks(3);
            if (i)
                par[0][TP_ENGINE] = EG_HYBRID;    /* (the track's engine now another's: this voice rings on as pm) */
            me_chunks(80);
            vi = me_voice(60);
            cut[i] = synth_host_voice_cfg(S, vi, SHC_CUT_OCT);
            e3[i] = synth_host_voice_cfg(S, vi, SHC_E3);
            ex3[i] = synth_host_ex(S, vi)[3];
        }
        sprintf(what, "menv: a voice of another engine than its track's takes no overlay (cut %.3f / %.3f, e4 %.3f / %.3f)",
                (double)cut[1], (double)cut[2], (double)e3[1], (double)e3[2]);
        check(what, cut[1] == cut[2] && e3[1] == e3[2] && ex3[1] == ex3[2] && cut[0] > cut[2] + 0.1f &&
                        e3[0] > e3[2] + 0.01f);
    }
    /* Review Focus 2: a stolen note, retrig's second voice, a mono restart, legato, key up */
    me_pm();
    me_set(0, TP_CUT, 0, 40, 102, 64, 127, 0);   /* (sustain 102/127 = 0.8) */
    synth_limit(S, 2);
    synth_note_on(S, 0, 48, 100, 0, 1);
    synth_note_on(S, 0, 55, 100, 0, 2);
    me_chunks(160);
    lv = me_level(me_voice(48), 0, 0);
    check("menv: two held notes sit at sustain 0.8", lv > 0.8f && lv < 0.81f);
    synth_lock(S, 0, TP_ME(0, ME_A), 127);        /* (the third note's attack slow, so a level from 0 stays near 0) */
    synth_note_on(S, 0, 62, 100, 0, 3);
    for (i = 0, n = 0, hi = 0.0f; i < NVOICE; i++)   /* (the stolen voice fades: both of its envelopes in release) */
        if (synth_host_voice_phase(S, i) == 1) {
            n++;
            me_level(i, 0, &st);
            hi = (float)(st == ENV_RELEASE);
            me_level(i, 1, &st0);
            hi *= (float)(st0 == ENV_RELEASE || st0 == ENV_OFF);
        }
    check("menv: a voice stolen mid-sustain has both envelopes in RELEASE during its fade", n == 1 && hi == 1.0f);
    for (n = 0, vi = -1; n < 40 && vi < 0; n++) {
        int j;
        me_chunks(1);
        for (j = 0; j < NVOICE; j++)
            if (synth_host_voice_note(S, j) == 62 && synth_host_voice_phase(S, j) == 0)
                vi = j;
    }
    lv = vi >= 0 ? me_level(vi, 0, &st) : -1.0f;
    sprintf(what, "menv: a note that stole a voice at level 0.8 starts at %.4f in attack", (double)lv);
    check(what, vi >= 0 && st == ENV_ATTACK && lv < 0.05f);
    me_pm();
    me_set(0, TP_CUT, 0, 40, 102, 64, 127, 0);
    par[0][TP_VMODE] = VM_RETRIG;
    synth_note_on(S, 0, 48, 100, 0, 1);
    me_chunks(160);
    synth_lock(S, 0, TP_ME(0, ME_A), 127);
    synth_note_on(S, 0, 55, 100, 0, 2);
    me_chunks(1);
    vi = me_voice(55);
    lv = vi >= 0 ? me_level(vi, 0, &st) : -1.0f;
    sprintf(what, "menv: retrig's second voice starts at %.4f in attack", (double)lv);
    check(what, vi >= 0 && vi != me_voice(48) && st == ENV_ATTACK && lv < 0.05f);
    me_pm();
    me_set(0, TP_CUT, 0, 40, 102, 64, 127, 0);
    par[0][TP_VMODE] = VM_MONO;
    synth_note_on(S, 0, 48, 100, 0, 1);
    me_chunks(160);
    vi = me_voice(48);
    synth_lock(S, 0, TP_ME(0, ME_A), 100);
    synth_note_on(S, 0, 55, 100, 0, 2);
    me_chunks(1);
    lv = me_level(vi, 0, &st);
    sprintf(what, "menv: a mono restart keeps the level (%.3f) and attacks from it", (double)lv);
    check(what, me_voice(55) == vi && st == ENV_ATTACK && lv > 0.8f && lv < 0.9f);
    me_pm();
    me_set(0, TP_CUT, 0, 40, 102, 64, 127, 0);
    par[0][TP_VMODE] = VM_LEGATO;
    synth_note_on(S, 0, 48, 100, 0, 1);
    me_chunks(160);
    vi = me_voice(48);
    synth_lock(S, 0, TP_ME(0, ME_A), 100);
    synth_note_on(S, 0, 55, 100, 0, 2);
    me_chunks(5);
    lv = me_level(vi, 0, &st);
    check("menv: a legato note carries the level and the stage on", me_voice(55) == vi && st == ENV_SUSTAIN &&
                                                                          lv > 0.8f && lv < 0.81f);
    synth_note_off(S, 0, 1);
    synth_note_off(S, 0, 2);
    (void)me_level(vi, 0, &st);
    check("menv: key up puts both envelopes in RELEASE", st == ENV_RELEASE);
    /* Review Focus 3: a lock at 120, the envelope at +100 %, an LFO on the cutoff: the voice reads 127, never above */
    me_pm();
    synth_lock(S, 0, TP_CUT, 127);
    synth_note_on(S, 0, 60, 100, 0, 1);
    me_chunks(80);
    ref = me_cut(60);
    me_pm();
    par[0][TP_LTYPE] = LT_WAVE; par[0][TP_LDEST] = LD_FILTER; par[0][TP_LX] = 0; par[0][TP_LAMT] = 100;
    par[0][TP_LSPEED] = 90;
    me_set(0, TP_CUT, 0, 64, 127, 64, 127, 0);
    synth_lock(S, 0, TP_CUT, 120);
    synth_note_on(S, 0, 60, 100, 0, 1);
    me_chunks(40);
    for (n = 0, lo = 1e9f, hi = -1e9f; n < 400; n++) {
        me_chunks(1);
        a = me_cut(60);
        lo = a < lo ? a : lo;
        hi = a > hi ? a : hi;
    }
    sprintf(what, "menv: lock 120 + envelope +100%% + LFO: the cutoff reaches %.4f, never above the 127 lock's %.4f (dips to %.3f)",
            (double)hi, (double)ref, (double)lo);
    check(what, hi <= ref + 1e-5f && hi >= ref - 1e-5f && lo < ref - 0.05f);
    /* Review Focus 4: a lock on the target released mid-note: the next chunk reads the knob plus the envelope */
    me_pm();
    me_set(0, TP_CUT, 0, 40, 64, 64, 127, 0);    /* (sustain 64/127 of +127: +64) */
    par[0][TP_CUT] = 60;
    synth_lock(S, 0, TP_CUT, 40);
    synth_note_on(S, 0, 60, 100, 0, 1);
    me_chunks(200);
    a = me_cut(60);
    synth_lock(S, 0, TP_CUT, LOCK_NONE);
    me_chunks(80);
    b = me_cut(60);
    me_pm();
    par[0][TP_CUT] = 104;
    synth_note_on(S, 0, 60, 100, 0, 1);
    me_chunks(280);
    ref = me_cut(60);
    me_pm();
    par[0][TP_CUT] = 124;
    synth_note_on(S, 0, 60, 100, 0, 1);
    me_chunks(280);
    ref2 = me_cut(60);
    sprintf(what, "menv: lock 40 + 64 reads 104 (%.4f / %.4f); released, knob 60 + 64 reads 124 (%.4f / %.4f)",
            (double)a, (double)ref, (double)b, (double)ref2);
    check(what, a == ref && b == ref2);
    /* a lock on the envelope's own knobs reaches the next block's coefficients (me_prepare reads P2) */
    me_pm();
    me_set(0, TP_CUT, 127, 64, 64, 64, 127, 0);
    synth_note_on(S, 0, 60, 100, 0, 1);
    vi = me_voice(60);
    me_chunks(10);
    a = me_level(vi, 0, 0);
    synth_lock(S, 0, TP_ME(0, ME_A), 0);
    me_chunks(4);
    b = me_level(vi, 0, 0);
    sprintf(what, "menv: a lock on ATTACK: level %.4f after 10 chunks at 127, %.3f 4 chunks after the lock at 0", (double)a,
            (double)b);
    check(what, a < 0.02f && b > 0.5f);
    /* O3's trap: a lock on SUSTAIN moves the level while the envelope sits in sustain */
    me_pm();
    me_set(0, TP_CUT, 0, 40, 64, 64, 127, 0);
    synth_note_on(S, 0, 60, 100, 0, 1);
    vi = me_voice(60);
    me_chunks(200);
    a = me_level(vi, 0, &st);
    synth_lock(S, 0, TP_ME(0, ME_S), 127);
    me_chunks(2);
    b = me_level(vi, 0, 0);
    check("menv: a lock on SUSTAIN moves the level of an envelope sitting in sustain",
          st == ENV_SUSTAIN && a == 64.0f / 127.0f && b == 1.0f);
    /* O2's trap: env 1 on pm's X1 (fm hold, read raw each chunk) holds its offset in c.ex[4] chunk after chunk */
    me_pm();
    check("menv: pm takes X1 (fm hold) as a target", menv_target_ok(par[0], me_ix(TP_X1) - 1));
    synth_note_on(S, 0, 60, 100, 0, 1);
    me_chunks(40);
    ref = synth_host_ex(S, me_voice(60))[4];
    me_pm();
    me_set(0, TP_X1, 0, 40, 64, 64, 127, 0);
    synth_note_on(S, 0, 60, 100, 0, 1);
    vi = me_voice(60);
    me_chunks(200);
    a = synth_host_ex(S, vi)[4];
    for (i = 0, n = 1; i < 30; i++) {
        me_chunks(1);
        n &= synth_host_ex(S, vi)[4] == a;
    }
    sprintf(what, "menv: sustain 64 on X1: c.ex[4] holds %.1f chunk after chunk (the knob's %.1f)", (double)a, (double)ref);
    check(what, n && a > ref + 10.0f);
    (void)finite;
    synth_limit(S, NVOICE);
    me_pm();
}
static void insert2_entry_tests(void)
{
    /* Insert 2 is a bus stage only: a stored byte that names a `voice` entry (ring, tape) -- one a corrupt store can
     * hold, a knob never writes -- must read as no effect, or the slot is a stage synth_bus_out skips and char_prep
     * never reads: a dead Insert 2 the page reports held (the review, 2026-11-30) */
    int e, wrong = 0;
    reset();
    for (e = 0; e < NEF; e++) {
        par[1][TP_I2EF] = (uint8_t)e;
        par[1][TP_I2MIX] = 100;
        synth_prepare(S, N);
        if (efx_slot_ef(synth_slot(S, 1, 1)) != (EFX[e].voice ? EF_OFF : e))
            wrong++;
    }
    par[1][TP_I2EF] = EF_OFF;
    check("Insert 2: a stored `voice` entry (ring, tape) reads as no effect; every bus effect as itself", !wrong);
}
static void switch_engine_tests(void)
{
    int finite = 1, e, round = 0, worst = -1, prev, nsyn = 0;
    float fresh[NENGINE], ratio = 0.0f;
    uint32_t tag = 100;
    for (e = 0; e < NENGINE; e++) {
        fresh[e] = eg_synth(e) ? chord_peak(e, 10, 1, &finite) : 0.0f;
        nsyn += eg_synth(e);
    }
    reset();
    for (e = 0, prev = -1; e < 2 * NENGINE; e++) {   /* (each round against the louder of its engine's fresh chord and
                                                      * the last one's, whose release it overlaps: a quiet engine after a
                                                      * loud one, phys's two modal voices after wheel, is no fault) */
        int eg = e % NENGINE;
        float p, ref;
        if (!eg_synth(eg))
            continue;
        ref = prev >= 0 && fresh[prev] > fresh[eg] ? fresh[prev] : fresh[eg];
        p = chord_peak(eg, tag, 0, &finite) / (ref + 0.05f);
        prev = eg;
        tag += 6;
        if (p > ratio)
            ratio = p, worst = eg;
        round++;
    }
    char what[96];
    sprintf(what, "switch_engine_held: %d rounds, the most %.2f x fresh (%s)", round, (double)ratio,
            worst >= 0 ? EG_NAME[worst] : "-");
    check(what, finite && ratio <= 1.25f && round >= 2 * nsyn);
    synth_all_off(S, -1);
}

static void bench(void)
{
    int e;
    printf("\nbenchmark: 16 voices, lp24, instructions per sample per voice (mean / worst block)\n");
    for (e = 0; e < NENGINE; e++) {
        if (!eg_synth(e))
            continue;
        int t, b, finite = 1;
        uint64_t total = 0, worst = 0;
        reset();
        for (t = 0; t < NTRK; t++) {
            sound_default(par[t], e);
            par[t][TP_FTYPE] = FT_LP24;
            par[t][TP_E3] = 60;
            if (e == EG_HYBRID)                  /* the width across the keys: the voice's pan moves (the dear case) */
                par[t][TP_X3] = 100;
            par[t][TP_LTYPE] = LT_WAVE;
            par[t][TP_LDEST] = LD_FILTER;
            par[t][TP_LX] = 0;
        }
        for (t = 0; t < NVOICE; t++)
            synth_note_on(S, t % NTRK, 48 + t * 2, 100, 0, (uint32_t)t);
        for (b = 0; b < 400; b++) {
            uint64_t i0 = instr_now(), di;
            block(N, &finite);
            di = instr_now() - i0;
            if (b >= 20) {
                total += di;
                if (di > worst)
                    worst = di;
            }
        }
#ifdef __APPLE__
        printf("  %-10s %6.1f / %6.1f   (%d voices sounding)\n", EG_NAME[e], (double)total / (380.0 * N * NVOICE),
               (double)worst / (double)(N * NVOICE), synth_voices_used(S));
#else
        printf("  %-10s %6.3f us / sample / voice (clock)\n", EG_NAME[e],
               (double)total / (380.0 * N * NVOICE) / (double)CLOCKS_PER_SEC * 1e6);
#endif
    }
}

/* ---- the character stage ---- */
static const char *const CT_N[NCT] = {"off", "drive", "fold", "crush", "ring", "tilt", "tape", "sampler"};
/* a held note's RMS (left, blocks 30..90) on track 0 as par[0] stands; its samples into buf when given */
static float held_rms(int note, float *buf, int *finite)
{
    int b, i;
    double e = 0.0;
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    synth_note_on(S, 0, note, 100, 0, 1);
    for (b = 0; b < 90; b++) {
        block(N, finite);
        if (b < 30)
            continue;
        for (i = 0; i < N; i++)
            e += (double)L[i] * (double)L[i];
        if (buf)
            memcpy(buf + (b - 30) * N, L, sizeof L);
    }
    return (float)sqrt(e / (60.0 * N));
}
/* a plain held sound for the stage: an engine's default, the filter open, sustain full */
static void char_sound(int engine, int type, int amt, int tone, int mix)
{
    reset();
    sound_default(par[0], engine);
    par[0][TP_FTYPE] = FT_LP12;
    par[0][TP_CUT] = 127;
    par[0][TP_RES] = 0;
    par[0][TP_S] = 127;
    par[0][TP_VOLUME] = 100;
    par[0][TP_CTYPE] = (uint8_t)type;
    par[0][TP_CAMT] = (uint8_t)amt;
    par[0][TP_CTONE] = (uint8_t)tone;
    par[0][TP_CMIX] = (uint8_t)mix;
}
/* the character stage's level checks want one source with a full, bright sound: the hybrid, the only voice engine left,
 * its decay at its slowest so the note holds its level across the window the checks measure, the filter wide open, no
 * character. A check renders this same source with the stage off and with it on, over the same window, so the piano's
 * own decay is in both halves and what the ratio shows is what the stage did to the level. */
static void char_steady(int type, int amt, int tone, int mix)
{
    char_sound(EG_HYBRID, type, amt, tone, mix);
    par[0][TP_E3] = 0;                           /* the slowest decay: as steady as the one engine left gets */
}
/* the LFO's and the pump's own tests' source: the same hybrid note (slowest decay, the filter open, no character), its
 * amp envelope flat, sounding over the stretch a check measures. The piano is no steady tone - it decays, and over a
 * check's forty blocks its level moves by a factor of about two - so each check measures what it adds over a control
 * run of this same source (src_lo_hi): its own decay is then in both and cancels, where a bare threshold would only
 * have said that the piano decays. */
static void steady_sound(int t)
{
    reset();
    sound_default(par[t], EG_HYBRID);
    par[t][TP_E3] = 0;                           /* the slowest decay */
    par[t][TP_E4] = 127;                         /* the damper: the pedal down, the strings left to ring */
    par[t][TP_A] = 0;
    par[t][TP_S] = 127;
    par[t][TP_R] = 60;
    par[t][TP_FTYPE] = FT_LP12;
    par[t][TP_CUT] = 127;
    par[t][TP_RES] = 0;
    par[t][TP_VOLUME] = 100;
}
/* the shared LFO leaves a held note where it found it: stopped, taken off the track, its amount turned to 0 or sent
 * elsewhere, the note ends at the sound of one it never moved, for each destination a voice's own set-up makes (it once
 * kept the last offset till something else moved) */
static void glfo_release_tests(void)
{
    static const uint8_t DEST[4] = {GD_CUT, GD_RES, GD_PAN, GD_VOL};
    static const char *const DN[4] = {"cutoff", "resonance", "pan", "volume"};
    static const char *const HOW[4] = {"stopped", "off the track", "amount 0", "sent to the pitch at 0"};
    static float ref[2][64 * 256];
    char what[160];
    for (int d = 0; d < 4; d++)
        for (int how = 0; how < 4; how++) {
            float err = 0.0f, pk = 0.0f;
            int finite = 1;
            for (int pass = 0; pass < 2; pass++) {
                uint8_t *g = par[NTRK];
                steady_sound(0);
                par[0][TP_LTYPE] = LT_OFF;
                par[0][TP_CUT] = 70;
                par[0][TP_RES] = 60;
                par[0][TP_S] = 127;
                memset(g, 0, NTP);
                g[TP_LTYPE] = pass ? 1 + GS_SQUARE : LT_OFF;
                g[TP_LSPEED] = 96;
                g[TP_LAMT] = 100;
                g[TP_LDEST] = DEST[d];
                g[TP_LX] = 1;
                synth_note_on(S, 0, 60, 100, 0, 1);
                for (int b = 0; b < 300 + 64; b++) {
                    if (b == 100 && pass) {
                        if (how == 0) g[TP_LTYPE] = LT_OFF;
                        if (how == 1) g[TP_LX] = 2;
                        if (how >= 2) g[TP_LAMT] = 64;      /* (its zero) */
                        if (how == 3) g[TP_LDEST] = GD_PITCH;
                    }
                    block(256, &finite);
                    for (int i = 0; b >= 300 && i < 256; i++) {
                        float *const r0 = &ref[0][(b - 300) * 256 + i], *const r1 = &ref[1][(b - 300) * 256 + i];
                        if (!pass)
                            *r0 = L[i], *r1 = R[i];
                        pk = fm_maxf(pk, fm_maxf(fm_fabsf(*r0), fm_fabsf(*r1)));
                        err = fm_maxf(err, fm_maxf(fm_fabsf(*r0 - L[i]), fm_fabsf(*r1 - R[i])));
                    }
                }
                synth_note_off(S, 0, 1);
            }
            sprintf(what, "the shared LFO on the %s, %s: a held note back at its own sound (%.5f of %.3f)", DN[d], HOW[how],
                    (double)err, (double)pk);
            check(what, finite && pk > 0.01f && err < pk * 0.002f);
        }
    memset(par[NTRK], 0, NTP);
}

/* a held voice keeps no part of its set-up past what made it: a note under an event, against the same note whose set-up is
 * made whole from there on. A send's offset is in the voice's key and in no dry sample, so moving it every block (nudge)
 * makes every part again and changes nothing else: L and R the same to the bit */
enum { HS_KNOB, HS_ENV, HS_INST, HS_HALO, HS_FIRST, HS_N };
static void held_set_run(int how, int nudge, float *out, int *finite)
{
    const int eng = how == HS_KNOB ? EG_PULSE : how == HS_INST || how == HS_HALO ? EG_H1 : EG_HYBRID;
    perf_t *pf = synth_perf(S, 0);
    reset();
    sound_default(par[0], eng);
    par[0][TP_LTYPE] = LT_OFF;
    par[0][TP_S] = 127;
    par[0][TP_CUT] = 70;
    if (eng == EG_H1) {                          /* (TIDE: GLOW is an offset on the cutoff, HALO on the resonance) */
        par[0][TP_X1] = H1_TIDE;
        par[0][TP_E1] = 110;
    }
    if (how == HS_ENV) {                         /* a mod envelope holds the cutoff up */
        int i = 0;
        while (menv_target_par(i) != TP_CUT)
            i++;
        par[0][TP_ME(0, ME_TGT)] = (uint8_t)(i + 1);
        par[0][TP_ME(0, ME_S)] = 127;
        par[0][TP_ME(0, ME_AMT)] = 100;
    }
    if (how == HS_HALO) {                        /* the track's LFO on HALO, too slow for a chunk's step to leave the glide's
                                                  * snap */
        par[0][TP_LTYPE] = LT_WAVE;
        par[0][TP_LDEST] = LD_SYNTH;
        par[0][TP_LX] = 1;
        par[0][TP_LSPEED] = 30;
        par[0][TP_LAMT] = 100;
        par[0][TP_RES] = 60;
    }
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    memset(pf, 0, sizeof *pf);
    if (how == HS_FIRST) {                       /* the performance's offsets, in the first stretch alone */
        pf->cut = -40;
        pf->pan = 30;
    }
    synth_note_on(S, 0, 60, 100, 0, 1);
    for (int b = 0; b < 120; b++) {
        if (b == 1 && how == HS_FIRST)
            pf->cut = pf->pan = 0;
        if (b == 40 && (how == HS_KNOB || how == HS_ENV))
            synth_lock(S, 0, TP_ENGINE, EG_PM);
        if (b == 44 && how == HS_KNOB)
            par[0][TP_E1] = par[0][TP_E1] > 63 ? 10 : 117;
        if (b == 60 && how == HS_KNOB)
            synth_lock(S, 0, TP_ENGINE, LOCK_NONE);
        if (b == 40 && how == HS_INST)
            par[0][TP_X1] = H1_KNOT;
        if (b >= (how == HS_FIRST ? 2 : how == HS_KNOB ? 61 : 41) && nudge)
            pf->send1 = (uint8_t)(1 + (b & 1));
        block(256, finite);
        memcpy(out + 512 * b, L, 256 * sizeof(float));
        memcpy(out + 512 * b + 256, R, 256 * sizeof(float));
    }
    synth_note_off(S, 0, 1);
    memset(pf, 0, sizeof *pf);
}
static void held_set_tests(void)
{
    static const char *const HOW[HS_N] = {"a knob turned while its track played another engine", "a mod envelope its track's engine took away",
                                          "h1's instrument changed", "h1's HALO under a slow LFO",
                                          "offsets of the first stretch alone"};
    static float out[2][120 * 512];
    char what[160];
    for (int how = 0; how < HS_N; how++) {
        int finite = 1, moved = 0;
        float err = 0.0f, pk = 0.0f;
        for (int pass = 0; pass < 2; pass++)
            held_set_run(how, pass, out[pass], &finite);
        for (int i = 0; i < 120 * 512; i++) {
            err = fm_maxf(err, fm_fabsf(out[0][i] - out[1][i]));
            moved |= memcmp(&out[0][i], &out[1][i], sizeof(float)) != 0;
            if (i >= 100 * 512)
                pk = fm_maxf(pk, fm_fabsf(out[1][i]));
        }
        sprintf(what, "a held note's set-up, %s: as made whole (%.5f of %.3f)", HOW[how], (double)err, (double)pk);
        check(what, finite && pk > 0.01f && !moved);
    }
}
/* a voice keeps its own key pan after its track took another engine: felt's X3 and the pulse's E4 are its own engine's bytes
 * (the new engine's mean something else), so it is the note its track never left, to the bit; and a note whose track left
 * before its first chunk, which has no byte of its own, is centred whatever the new engine's say */
static void own_pan_tests(void)
{
    static const uint8_t ENG[2] = {EG_HYBRID, EG_PULSE}, KNOB[2] = {TP_X3, TP_E4};
    static float ref[80 * 512];
    char what[160];
    for (int e = 0; e < 2; e++)
        for (int how = 0; how < 2; how++) {
            const int from = how ? 0 : 20;       /* (the block its track leaves at: 0 before the first is made) */
            int finite = 1, moved = 0;
            float side = 0.0f, pk = 0.0f;
            for (int pass = how; pass < 2; pass++) {
                reset();
                sound_default(par[0], ENG[e]);
                par[0][TP_LTYPE] = LT_OFF;
                par[0][TP_S] = 127;
                par[0][TP_PAN] = 64;
                par[0][KNOB[e]] = 127;
                synth_init(S, par);
                synth_tempo(S, 120.0f);
                synth_note_on(S, 0, 84, 100, 0, 1);
                for (int b = 0; b < 80; b++) {
                    if (pass && b == from) {
                        synth_lock(S, 0, TP_ENGINE, EG_PM);
                        par[0][KNOB[e]] = how ? 100 : 5;
                    }
                    block(256, &finite);
                    for (int i = 0; i < 256; i++) {
                        float *const r = &ref[512 * b + 2 * i];
                        if (!pass)
                            r[0] = L[i], r[1] = R[i];
                        else if (!how)
                            moved |= memcmp(&r[0], &L[i], sizeof(float)) || memcmp(&r[1], &R[i], sizeof(float));
                        side = fm_maxf(side, fm_fabsf(L[i] - R[i]));
                        pk = fm_maxf(pk, fm_maxf(fm_fabsf(L[i]), fm_fabsf(R[i])));
                    }
                }
                synth_note_off(S, 0, 1);
            }
            sprintf(what, "%s's key pan, its track on another engine %s (side %.4f of %.3f)", EG_NAME[ENG[e]],
                    how ? "before its first chunk: centred" : "under it: the note as it was", (double)side, (double)pk);
            check(what, finite && (how ? side == 0.0f : pk > 0.01f && side > 0.01f && !moved));
        }
}

/* the same source with no modulation at all, over the window a check measures: the control that check's own lo / hi
 * are compared with (the LFO off, no pump source, the amp envelope flat). It renders its own note, so it must never be
 * an operand beside a measurement of the running one: the calls are separate statements, in that order. Its frames go
 * into the caller's own finite flag, as a measured window's do, so a control that went non-finite fails that check */
static void src_lo_hi(int note, int skip, int nblocks, int *finite, float *lo, float *hi)
{
    steady_sound(0);
    par[0][TP_LTYPE] = LT_OFF;
    synth_note_on(S, 0, note, 100, 0, 1);
    swing_lo_hi(skip, nblocks, finite, lo, hi);
    synth_note_off(S, 0, 1);
}
/* the pump's schedule once: the source's note, the pump's knobs through their turns, and the blocks the pump's checks
 * read into lv. trig 0 runs it with no duck trigger at all - the same note, LFO and knob turns - so a level compared
 * with that run's shows what the pump added, where the piano's own decay is in both */
static void pump_run(int trig, float *lv)
{
    int b, finite = 1;
    steady_sound(0);
    par[0][TP_LTYPE] = LT_PUMP;
    par[0][TP_LSPEED] = 3;                       /* source: track 4 */
    par[0][TP_LAMT] = 127;
    par[0][TP_LDEST] = 0;                        /* hold 1 ms */
    par[0][TP_LX] = 76;                          /* release about 250 ms */
    synth_note_on(S, 0, 48, 100, 0, 1);
    for (b = 0; b < 40; b++)
        block(N, &finite);
    if (trig)
        synth_duck_trigger(S, 5);
    block(N, &finite);
    lv[1] = block(N, &finite);                   /* another source's trigger */
    if (trig)
        synth_duck_trigger(S, 3);
    block(N, &finite);                           /* (the gain ramps down inside this block) */
    lv[2] = block(N, &finite);                   /* its own source's */
    for (b = 0; b < 172; b++)
        lv[3] = block(N, &finite);               /* a second on: the release's end */
    par[0][TP_LDEST] = 115;                      /* hold about 3 s */
    if (trig)
        synth_duck_trigger(S, 3);
    for (b = 0; b < 172; b++)
        lv[4] = block(N, &finite);               /* a second into a long hold */
    par[0][TP_LDEST] = 0;
    par[0][TP_LX] = 0;                           /* release 1 ms */
    for (b = 0; b < 172 * 4; b++)
        block(N, &finite);                       /* (that hold lets go) */
    if (trig)
        synth_duck_trigger(S, 3);
    block(N, &finite);
    for (b = 0; b < 8; b++)
        lv[5] = block(N, &finite);               /* 46 ms after it: a 1 ms release has let go */
    par[0][TP_LSPEED] = DUCK_METRO;
    par[0][TP_LX] = 76;
    if (trig)
        synth_duck_trigger(S, DUCK_METRO);
    block(N, &finite);
    lv[6] = block(N, &finite);                   /* the metronome */
    par[0][TP_LSPEED] = DUCK_KICK;
    for (b = 0; b < 172 * 4; b++)
        block(N, &finite);                       /* (the metronome's duck lets go) */
    if (trig)
        synth_duck_trigger(S, 3);                /* (a kit track's other hits: not its) */
    block(N, &finite);
    lv[7] = block(N, &finite);
    if (trig)
        synth_duck_trigger(S, DUCK_KICK);
    block(N, &finite);
    lv[8] = block(N, &finite);                   /* a kit's kick */
    synth_note_off(S, 0, 1);
}

/* the energy at hz in n samples (Goertzel), relative to the whole */
static double tone_at(const float *x, int n, double hz)
{
    double w = 2.0 * 3.14159265358979 * hz / 44100.0, c = 2.0 * cos(w), s1 = 0.0, s2 = 0.0, e = 0.0, p;
    int i;
    for (i = 0; i < n; i++) {
        double s0 = (double)x[i] * (0.5 - 0.5 * cos(2.0 * 3.14159265358979 * i / n)) + c * s1 - s2;
        s2 = s1;
        s1 = s0;
        e += (double)x[i] * (double)x[i];
    }
    p = s1 * s1 + s2 * s2 - c * s1 * s2;
    return e > 0.0 ? p / (e * n) : 0.0;
}
static void char_tests(void)
{
    static float buf[60 * N], ref[60 * N];
    char num[16], unit[8], what[96];
    int ty, finite = 1, i, ok;
    float pk, r0, r1;
    uint8_t p[NTP];
    /* texts and tables */
    sound_default(p, EG_HYBRID);
    check("character: off by default, mix 100 %", p[TP_CTYPE] == CT_OFF && p[TP_CMIX] == 127);
    check("Insert 1's knobs: effect amount tone mix", !strcmp(tp_info(TP_CTYPE, EG_HYBRID)->name, "effect") &&
                                                     !strcmp(tp_info(TP_CAMT, EG_HYBRID)->name, "amount") &&
                                                     !strcmp(tp_info(TP_CTONE, EG_HYBRID)->name, "tone") &&
                                                     !strcmp(tp_info(TP_CMIX, EG_HYBRID)->name, "mix"));
    for (ty = 0; ty < NCT; ty++) {
        tp_text(TP_CTYPE, ty, EG_HYBRID, num, unit);
        if (strcmp(num, CT_N[ty]))
            check("character type names", 0);
    }
    p[TP_CTYPE] = CT_RING;
    tp_text_par(TP_CTONE, 48, p, num, unit);
    check("ring: tone 48 is the ratio 1.5:1", !strcmp(num, "1.5:1"));
    p[TP_CTYPE] = CT_DRIVE;
    tp_text_par(TP_CTONE, 127, p, num, unit);
    check("drive: tone 127 is 20 kHz (open)", !strcmp(num, "20.0") && !strcmp(unit, "kHz"));
    tp_text_par(TP_CTONE, 0, p, num, unit);
    check("drive: tone 0 is a 400 Hz low-pass", !strcmp(num, "400") && !strcmp(unit, "Hz"));
    p[TP_CTYPE] = CT_TILT;
    tp_text_par(TP_CAMT, 127, p, num, unit);
    check("tilt: amount 127 is a 6 kHz pivot", !strcmp(num, "6.0") && !strcmp(unit, "kHz"));
    p[TP_LTYPE] = LT_WAVE;
    p[TP_LDEST] = LD_AMP;
    tp_text_par(TP_LX, 3, p, num, unit);
    check("the LFO's voice module, control 4: Insert 1's first knob, by its effect's name", !strcmp(num, "tilt pivot"));
    p[TP_I2EF] = EF_DELAY;
    tp_text_par(TP_LX, 8, p, num, unit);
    check("the LFO's voice module, control 9: Insert 2's third knob (LOOM cb4b5740)", !strcmp(num, "delay tone") &&
                                                                                       tp_info_par(TP_LX, p)->hi == 8);
    p[TP_I2EF] = EF_OFF;
    tp_text_par(TP_LX, 5, p, num, unit);
    check("an insert's knob its effect has not: -", !strcmp(num, "-"));

    /* every type, the knobs at their ends and the middle, a resonant filter, centred and panned: finite,
     * bounded, silent after the release (no retained engine makes a stereo voice: c.stereo's two-channel path is
     * reached by none, so this is the mono voice, its pan moved by the hybrid's X3) */
    ok = 1;
    for (ty = 1; ty < NCT; ty++) {
        int a, t, e;
        for (e = 0; e < 2; e++)
            for (a = 0; a <= 127; a += 127)
                for (t = 0; t <= 128; t += 64) {
                    reset();
                    sound_default(par[0], EG_HYBRID);
                    if (e)
                        par[0][TP_X3] = 100;   /* the width: the note's place in the field */
                    par[0][TP_RES] = 127;
                    par[0][TP_VOLUME] = 127;
                    par[0][TP_CTYPE] = (uint8_t)ty;
                    par[0][TP_CAMT] = (uint8_t)a;
                    par[0][TP_CTONE] = (uint8_t)(t > 127 ? 127 : t);
                    if (!note_test("character", 0, &pk, 0)) {
                        printf("    %s amount %d tone %d: peak %.1f dBFS\n", CT_N[ty], a, t, (double)db(pk));
                        ok = 0;
                    }
                }
    }
    check("character: every type stays finite, bounded, and dies", ok);

    /* the five level-dependent types run on the track's bus (the designed sound change, 2026-11-29): the stage's input
     * is the summed, post-amp, post-pan pair, so it is the track's own quiet sound the character drives, and its
     * makeup lifts that by more than a voice's near-unity signal was lifted. The level claims the per-voice stage met
     * (+-3 dB at mid amount, 6 dB at full) are not a bus stage's; the numbers are printed here every run, and what the
     * bus can be held to is the mid amount's lift staying under 6 dB and the full amount's under 18 -- the makeup's
     * ceiling on this source, which a runaway would break */
    for (ty = CT_DRIVE; ty <= CT_TILT; ty++) {
        int tone = ty == CT_DRIVE ? 127 : 64;
        char_steady(CT_OFF, 64, tone, 127);
        r0 = held_rms(57, ref, &finite);
        char_steady(ty, 64, tone, 127);
        if (ty == CT_TILT)
            par[0][TP_CTONE] = 100;
        r1 = held_rms(57, buf, &finite);
        printf("    %-8s at amount 64: %+.1f dB\n", CT_N[ty], (double)(db(r1) - db(r0)));
        if (ty == CT_FOLD) {
            sprintf(what, "%s at mid amount lifts the track by at most 6 dB", CT_N[ty]);
            check(what, fabs((double)(db(r1) - db(r0))) <= 6.0);
        }
        ok = 0;
        for (i = 0; i < 60 * N; i++)
            ok |= fabs_f(buf[i] - ref[i]) > 1e-3f;
        sprintf(what, "%s changes the sound", CT_N[ty]);
        check(what, ok);
    }
    for (ty = CT_DRIVE; ty <= CT_FOLD; ty++) {   /* and at full amount, a quiet and a loud input */
        float lo0, lo1;
        char_steady(CT_OFF, 127, 127, 127);
        r0 = held_rms(57, 0, &finite);
        par[0][TP_CTYPE] = (uint8_t)ty;
        r1 = held_rms(57, 0, &finite);
        char_steady(CT_OFF, 127, 127, 127);
        par[0][TP_CUT] = 40;                     /* (the filter low: a quieter input) */
        lo0 = held_rms(57, 0, &finite);
        par[0][TP_CTYPE] = (uint8_t)ty;
        lo1 = held_rms(57, 0, &finite);
        printf("    %-8s at amount 127: %+.1f dB (a quiet input %+.1f dB)\n", CT_N[ty], (double)(db(r1) - db(r0)),
               (double)(db(lo1) - db(lo0)));
        sprintf(what, "%s at full amount stays inside the makeup's ceiling (18 dB)", CT_N[ty]);
        check(what, fabs((double)(db(r1) - db(r0))) <= 18.0);
    }

    /* crush: the bits (tone 127) leave few levels; the rate (tone 0) holds samples */
    {
        int nl = 0, held = 0;
        float lv[64];
        char_sound(EG_HYBRID, CT_CRUSH, 127, 127, 127);
        par[0][TP_E4] = 0;                       /* the damper off: the note decays (a steady read of the levels) */
        held_rms(57, buf, &finite);
        r0 = 0.0f;
        for (i = 0; i < 60 * N; i++)
            if (fabs_f(buf[i]) > r0)
                r0 = fabs_f(buf[i]);
        for (i = 40 * N; i < 60 * N && nl < 64; i++) {   /* (the gain ramps have settled by here) */
            int j, seen = 0;
            for (j = 0; j < nl; j++)
                seen |= fabs_f(lv[j] - buf[i]) < r0 * 0.01f;
            if (!seen)
                lv[nl++] = buf[i];
        }
        printf("    crush bits at amount 127: %d levels\n", nl);
        check("crush (bits) quantises: at most 12 levels", nl <= 12);
        char_sound(EG_HYBRID, CT_CRUSH, 127, 0, 127);
        par[0][TP_E4] = 0;
        held_rms(57, buf, &finite);
        for (i = 40 * N + 1; i < 60 * N; i++)
            held += fabs_f(buf[i] - buf[i - 1]) < r0 * 1e-3f;
        printf("    crush rate at amount 127: %.0f %% of samples held\n", 100.0 * held / (20.0 * N));
        check("crush (rate) holds samples: 90 % repeat", held > 18 * N);
    }

    /* ring: a note at A3 times one at 1.5 x: sidebands at 0.5 and 2.5 x (the source is the hybrid: the FM engine whose
     * sine the carrier check was written for is gone, so "takes the carrier" is weaker here than it was) */
    {
        double c, lo, hi, f = 220.0;
        char_sound(EG_HYBRID, CT_RING, 127, 48, 127);
        par[0][TP_E4] = 0;
        par[0][TP_FTYPE] = FT_DYNAMIC;
        held_rms(57, buf, &finite);
        c = tone_at(buf + 20 * N, 32 * N, f);
        lo = tone_at(buf + 20 * N, 32 * N, f * 0.5);
        hi = tone_at(buf + 20 * N, 32 * N, f * 2.5);
        printf("    ring x1.5 on 220 Hz: 220 Hz %.4f, 110 Hz %.4f, 550 Hz %.4f\n", c, lo, hi);
        check("ring makes sidebands (0.5 and 2.5 x) and takes the carrier", lo > c * 20.0 && hi > c * 20.0);
    }

    /* a flat tilt (tone 64) passes the voice as it is: the stage's path (filter, stage, outputs) matches the plain
     * one, every filter type (the mono voice: no retained engine makes a stereo one) */
    {
        int ft;
        float worst = 0.0f;
        {
            for (ft = 0; ft < NFT; ft++) {
                char_sound(EG_HYBRID, CT_OFF, 64, 64, 127);
                par[0][TP_FTYPE] = (uint8_t)ft;
                par[0][TP_CUT] = 90;
                held_rms(57, ref, &finite);
                par[0][TP_CTYPE] = CT_TILT;
                held_rms(57, buf, &finite);
                for (i = 0; i < 60 * N; i++)
                    if (fabs_f(buf[i] - ref[i]) > worst)
                        worst = fabs_f(buf[i] - ref[i]);
            }
        }
        printf("    a flat tilt against off: %g at most\n", (double)worst);
        check("a flat tilt matches off (every filter)", worst < 1e-4f);
    }
    /* the ray: turned by hand while the note sounds (a jump from 8 to 127) it glides (~10 ms): the step between
     * two samples stays the wave's own, where a gain changed between two samples shows the whole change as a click.
     * The change lands where a block starts, so the step that matters is the one across that boundary, and its phase
     * against the modulator's depends on when the hand moved: eight alignments, the worst of them */
    {
        float own = 0.0f, worst = 0.0f, last;
        int b, pre, i;
        for (pre = 0; pre < 8; pre++) {
            float a = 0.0f, w = 0.0f;
            char_sound(EG_HYBRID, CT_RING, 8, 48, 127);
            synth_init(S, par);
            synth_tempo(S, 120.0f);
            synth_note_on(S, 0, 57, 100, 0, 1);
            for (b = 0; b < 8; b++)
                block(N, &finite);             /* the attack past */
            last = L[N - 1];
            for (b = 0; b < 4 + pre; b++) {    /* the amount as it was: what the wave's own step is */
                block(N, &finite);
                for (i = 0; i < N; i++) {
                    float d = fabs_f(L[i] - (i ? L[i - 1] : last));
                    if (d > a)
                        a = d;
                }
                last = L[N - 1];
            }
            par[0][TP_CAMT] = 127;             /* (the note goes on: the amount is all that moves) */
            for (b = 0; b < 3; b++) {
                block(N, &finite);
                for (i = 0; i < N; i++) {
                    float d = fabs_f(L[i] - (i ? L[i - 1] : last));
                    if (d > w)
                        w = d;
                }
                last = L[N - 1];
            }
            if (w > worst)
                worst = w;
            if (a > own)
                own = a;
        }
        printf("    ring amount 8 -> 127 while it sounds: the wave's step %g, the change's %g\n",
               (double)own, (double)worst);
        check("ring: the amount turned while it sounds does not click", worst < own * 3.0f);
    }
    /* mix 0: a bypass, sample for sample; mix 127 is not */
    char_sound(EG_HYBRID, CT_OFF, 100, 64, 127);
    held_rms(60, ref, &finite);
    char_sound(EG_HYBRID, CT_FOLD, 100, 64, 0);
    held_rms(60, buf, &finite);
    check("character mix 0 is bit-identical to off", !memcmp(buf, ref, sizeof buf));
    char_sound(EG_HYBRID, CT_FOLD, 100, 64, 127);
    held_rms(60, buf, &finite);
    check("character mix 100 % differs", memcmp(buf, ref, sizeof buf) != 0);

    /* a lock on the amount and the LFO on it change the sound */
    char_sound(EG_HYBRID, CT_DRIVE, 0, 127, 127);
    held_rms(60, ref, &finite);
    synth_init(S, par);
    synth_lock(S, 0, TP_CAMT, 127);
    synth_note_on(S, 0, 60, 100, 0, 1);
    for (i = 0; i < 60; i++)
        block(N, &finite);
    ok = 0;
    for (i = 0; i < N; i++)
        ok |= fabs_f(L[i] - ref[29 * N + i]) > 1e-3f;
    check("a lock on the character's amount changes the sound", ok);
    char_sound(EG_HYBRID, CT_DRIVE, 0, 127, 127);
    par[0][TP_LTYPE] = LT_WAVE;
    par[0][TP_LSPEED] = 100;
    par[0][TP_LAMT] = 127;
    par[0][TP_LDEST] = LD_AMP + LD_FREE;
    par[0][TP_LX] = 3;
    held_rms(60, buf, &finite);
    check("the LFO on the character's amount changes the sound", memcmp(buf, ref, sizeof buf) != 0);
    check("character renders stay finite", finite);
}

/* 16 voices of the hybrid, its width up and off, lp24, through each character type: instructions per sample
 * per voice */
static void bench_char(void)
{
    int ty, st;
    double off = 0.0;
    for (st = 1; st >= 0; st--)
    for (ty = 0; ty < NCT; ty++) {
        if (ty == 0)
            printf("\nbenchmark: the character stage, 16 voices of the hybrid (%s), lp24 (mean / worst block, + over off)\n",
                   st ? "width up" : "centred");
        int t, b, finite = 1;
        uint64_t total = 0, worst = 0;
        double m;
        reset();
        for (t = 0; t < NTRK; t++) {
            sound_default(par[t], EG_HYBRID);
            par[t][TP_FTYPE] = FT_LP24;
            par[t][TP_X3] = (uint8_t)(st ? 100 : 0);   /* the width: the voice's pan */
            par[t][TP_CTYPE] = (uint8_t)ty;
            par[t][TP_CAMT] = 90;
            par[t][TP_CTONE] = 100;
        }
        for (t = 0; t < NVOICE; t++)
            synth_note_on(S, t % NTRK, 48 + t * 2, 100, 0, (uint32_t)t);
        for (b = 0; b < 400; b++) {
            uint64_t i0 = instr_now(), di;
            block(N, &finite);
            di = instr_now() - i0;
            if (b >= 20) {
                total += di;
                if (di > worst)
                    worst = di;
            }
        }
        m = (double)total / (380.0 * N * NVOICE);
        if (ty == 0)
            off = m;
#ifdef __APPLE__
        printf("  %-10s %6.1f / %6.1f   %+6.1f\n", CT_N[ty], m, (double)worst / (double)(N * NVOICE), m - off);
#else
        (void)off;                                   /* (the instruction counts are macOS's: here a clock) */
        printf("  %-10s %6.3f us / sample / voice (clock)\n", CT_N[ty], m / (double)CLOCKS_PER_SEC * 1e6);
#endif
    }
}

/* a kit's character (char_bus): on the kit's summed pair, off by default and at mix 0, every type finite */
static void kit_char_tests(void)
{
    static float l[4096], r[4096], l0[4096];
    uint8_t p[NTP];
    chbus_t c;
    int i, ty, finite = 1, same;
    sound_default(p, EG_DRUMLINE);
    check("kit character: off by default", p[TP_CTYPE] == CT_OFF);
    for (ty = 0; ty < NCT; ty++) {
        memset(&c, 0, sizeof c);
        p[TP_CTYPE] = (uint8_t)ty;
        p[TP_CAMT] = 100;
        p[TP_CTONE] = 64;
        p[TP_CMIX] = 127;
        for (i = 0; i < 4096; i++) {
            l0[i] = 0.6f * sinf((float)i * (6.2831853f * 110.0f / 44100.0f)) * (float)(4096 - i) / 4096.0f;
            l[i] = l0[i];
            r[i] = -l0[i];
        }
        for (i = 0; i < 4096; i += 256)
            char_bus(&c, p, l + i, r + i, 256, 127);   /* (the mix is the caller's: a kit's slot glides it) */
        same = 1;
        for (i = 0; i < 4096; i++) {
            if (!(l[i] == l[i]) || fabsf(l[i]) > 4.0f || fabsf(r[i]) > 4.0f)
                finite = 0;
            if (l[i] != l0[i] || r[i] != -l0[i])
                same = 0;
        }
        if (ty == CT_OFF)
            check("kit character off: the pair untouched", same);
        else if (same) {
            char w[64];
            snprintf(w, sizeof w, "kit character %d changes the pair", ty);
            check(w, 0);
        }
        if (ty == CT_DRIVE) {                    /* a mix of 0: untouched too */
            memset(&c, 0, sizeof c);
            for (i = 0; i < 4096; i++)
                l[i] = r[i] = l0[i];
            char_bus(&c, p, l, r, 4096, 0);
            for (i = 0, same = 1; i < 4096; i++)
                same &= l[i] == l0[i];
            check("kit character at mix 0: untouched", same);
        }
    }
    check("kit character: every type finite and bounded", finite);
}

/* ---- the hybrid engine (felt) in the synth ----
 * Its capacity (the state is a block each voice owns in the arena, so sixteen voices), its knobs and
 * its preset, and X3's key-spread pan read from the render: a voice's pan is private to synth.c, and the voice is
 * mono, so per sample p = 4/pi atan2(|R|, |L|) - 1 is the voice's pan exactly (L and R are one signal through the
 * pan's two gains). */

#define PAN4_PI (4.0f / 3.14159265358979f)
#define FELT_S01 4410                            /* 0.1 s */
#define FELT_S1 44100                            /* 1 s */
#define REC_N (8 * N)                            /* the pan tests' recording: 2048 frames */

static void felt_track(int t, int width, int mode)
{
    sound_default(par[t], EG_HYBRID);
    par[t][TP_VMODE] = (uint8_t)mode;
    par[t][TP_FTYPE] = FT_DYNAMIC;               /* the filter off: the engine's own sound (its preset's) */
    par[t][TP_X3] = (uint8_t)width;
    par[t][TP_S] = 127;                          /* (the amp envelope's level held at 1: felt_sounds' gain check) */
}

/* Sub 2 on the guitars. Compare complete synth renders so the note seed, a step lock and the
 * handoff to the unmodified string are tested together. */
static void guitar_pick_test(void)
{
    static float audio[4][3][48 * N];
    const int knobs[] = {64, 0, 127, 127};
    for (int g = 0; g < 2; g++) {
        int fin = 1;
        for (int k = 0; k < 4; k++) {
            reset();
            felt_track(0, 0, VM_POLY);
            par[0][TP_E1] = g ? 8 : 1;
            if (k == 3)
                synth_lock(S, 0, TP_X2, 127);
            else
                par[0][TP_X2] = (uint8_t)knobs[k];
            for (int j = 0; j < 3; j++) {
                synth_note_on(S, 0, 52, 100, 0, (uint32_t)j + 1);
                for (int b = 0; b < 48; b++) {
                    block(N, &fin);
                    memcpy(audio[k][j] + b * N, L, sizeof L);
                }
                synth_note_off(S, 0, (uint32_t)j + 1);
            }
        }
        check("guitar pick: Sub 2 is pick, centred and lockable",
              !strcmp(tp_info_par(TP_X2, par[0])->name, "pick") &&
              tp_info_par(TP_X2, par[0])->def == 64 && tp_info_par(TP_X2, par[0])->kind == PK_BIP &&
              !no_lock(par[0], TP_X2));
        check("guitar pick: the resolved instrument rings", fin && hyb_lookup(g ? 9 : 2) &&
              memcmp(audio[0][0] + 24 * N, audio[0][0] + 25 * N, sizeof L));
        check("guitar pick: a step lock reproduces the same strokes",
              !memcmp(audio[2], audio[3], sizeof audio[2]));
        for (int k = 1; k < 3; k++) {
            /* E3 on steel is transposed down from G3. It reaches the string at
             * ~53 ms. Nylon's C3 recording is already ringing by 3 ms. */
            float contact = 0, brush = 0, change = 0;
            int same = 1;
            for (int j = 0; j < 3; j++)
                for (int i = 0; i < 48 * N; i++) {
                    float d = audio[k][j][i] - audio[0][j][i];
                    if (i >= 16 * N || (g && i < 2 * N))
                        same &= d == 0.0f;
                    else if (g ? i < 7 * N : i >= 3 * N)
                        brush += fabs_f(d);
                    else
                        contact += fabs_f(d);
                    if (j && i < 16 * N)
                        change += fabs_f(d - (audio[k][0][i] - audio[0][0][i]));
                }
            check(k == 1 ? "guitar pick: short contact" : "guitar pick: extended scrape",
                  contact > 0.01f && (k == 1 ? brush == 0.0f : brush > 0.01f));
            check("guitar pick: repeated notes vary at fixed velocity", change > 0.01f);
            check("guitar pick: aligned to the pluck, ringing string unchanged", same);
        }
    }
    reset();
}

/* The bank leaves and returns while steel holds a note (a resource write). Run 0 is the clean centre,
 * run 2 a steady scrape. Run 1 scrapes too: note 0 starts without the bank, which returns a block later;
 * note 1 loses it at block 6, mid-scrape; note 2 has it again. */
static void guitar_pick_reload_test(void)
{
    static float audio[3][3][48 * N];
    const int8_t *bank = instr_pick();
    for (int k = 0; k < 3; k++) {
        int fin = 1;
        reset();
        felt_track(0, 0, VM_POLY);
        par[0][TP_E1] = 8;
        par[0][TP_X2] = k ? 127 : 64;
        hyb_pick_set(k == 1 ? 0 : bank);
        for (int j = 0; j < 3; j++) {
            if (k == 1 && j == 2)
                hyb_pick_set(bank);
            synth_note_on(S, 0, 52, 100, 0, (uint32_t)j + 1);
            for (int b = 0; b < 48; b++) {
                if (k == 1 && j == 0 && b == 1)
                    hyb_pick_set(bank);
                if (k == 1 && j == 1 && b == 6)
                    hyb_pick_set(0);
                block(N, &fin);
                memcpy(audio[k][j] + b * N, L, sizeof L);
            }
            synth_note_off(S, 0, (uint32_t)j + 1);
        }
    }
    hyb_pick_set(bank);
    check("guitar pick reload: a note started without the bank stays clean when it returns",
          bank && !memcmp(audio[1][0], audio[0][0], sizeof audio[0][0]) &&
          memcmp(audio[2][0], audio[0][0], sizeof audio[0][0]));
    check("guitar pick reload: the scrape stops with the bank, the string rings on unchanged",
          !memcmp(audio[1][1], audio[2][1], 6 * N * sizeof(float)) &&
          memcmp(audio[2][1] + 6 * N, audio[0][1] + 6 * N, 4 * N * sizeof(float)) &&
          !memcmp(audio[1][1] + 6 * N, audio[0][1] + 6 * N, 42 * N * sizeof(float)));
    check("guitar pick reload: the next strike scrapes again",
          !memcmp(audio[1][2], audio[2][2], sizeof audio[1][2]) && memcmp(audio[1][2], audio[0][2], sizeof audio[1][2]));
    reset();
}

/* the rendered pan of one frame: -9 when nothing sounds there */
static float pan_of(float l, float r)
{
    float al = fabs_f(l), ar = fabs_f(r);
    if (al + ar <= 0.0f)
        return -9.0f;
    return PAN4_PI * (float)atan2((double)ar, (double)al) - 1.0f;
}

/* the median of the rendered pan over samples [from, to) of the last block; -9 when none of them sounds */
static float pan_med(int from, int to)
{
    static float p[N];
    int n = 0, i, j;
    for (i = from; i < to && i < N; i++) {
        float v = pan_of(L[i], R[i]);
        if (v > -8.0f)
            p[n++] = v;
    }
    if (n == 0)
        return -9.0f;
    for (i = 1; i < n; i++) {                    /* (an insertion sort: a block's worth at most) */
        float v = p[i];
        for (j = i - 1; j >= 0 && p[j] > v; j--)
            p[j + 1] = p[j];
        p[j + 1] = v;
    }
    return p[n / 2];
}

/* the note's hyb_par_t as voice_chunk hands it over: E2..E4, X1..X4 in the struct's declaration order */
static void hyb_par_of(const uint8_t *q, hyb_par_t *o)
{
    o->tone = q[TP_E2];
    o->decay = q[TP_E3];
    o->damper = q[TP_E4];
    o->stretch = q[TP_X1];
    o->motion = q[TP_X2];
    o->width = q[TP_X3];
    o->hammer = q[TP_X4];
}

/* the render's next n frames, the left channel's RMS */
static double rms_frames(int n, int *finite)
{
    double s = 0.0;
    int i, j;
    for (i = 0; i < n; i += N) {
        int m = n - i < N ? n - i : N;
        block((uint32_t)m, finite);
        for (j = 0; j < m; j++)
            s += (double)L[j] * (double)L[j];
    }
    return sqrt(s / (double)n);
}

/* a felt note at velocity 100 sounds, finite, and at the level the engine alone gives it through the synth's chain */
static void felt_sounds_test(void)
{
    static hyb_voice_t hv;
    static hyb_work_t hw;
    static smp_cache_t hc;
    static float mono[SY_CHUNK];
    const hyb_set_t *set;
    hyb_par_t hp;
    double sa = 0.0, sb = 0.0;
    float ra, rb, vel, vg, err, res;
    int i, j, fin = 1;
    char what[128];

    reset();
    felt_track(0, 40, VM_POLY);
    synth_note_on(S, 0, 60, 100, 0, 1);
    for (i = 0; i < FELT_S01; i += N) {
        int m = FELT_S01 - i < N ? FELT_S01 - i : N;
        block((uint32_t)m, &fin);
        for (j = 0; j < m; j++)
            sa += (double)L[j] * (double)L[j];
    }
    ra = (float)sqrt(sa / FELT_S01);
    set = hyb_resolve(HYB_ID_PIANO + par[0][TP_E1]);
    hyb_par_of(par[0], &hp);
    smp_cache_reset(&hc);
    hyb_start(&hv, set, 60, 100, &hp, 60.0f, 0);
    for (i = 0; i < FELT_S01; i += SY_CHUNK) {
        int m = FELT_S01 - i < SY_CHUNK ? FELT_S01 - i : SY_CHUNK;
        hyb_render(&hv, &hw, &hc, &hp, 60.0f, 1, mono, m);
        for (j = 0; j < m; j++)
            sb += (double)mono[j] * (double)mono[j];
    }
    rb = (float)sqrt(sb / FELT_S01);
    /* the synth's own gain: velocity, volume (squared), the track's level, the pan (the filter off, no LFO) */
    vel = 100.0f * (1.0f / 127.0f);
    res = (float)par[0][TP_RES] * (1.0f / 127.0f);   /* (the resonance's trim, in vg even with the filter off) */
    vg = (0.25f + 0.75f * vel * vel) * (100.0f * (1.0f / 127.0f)) * (100.0f * (1.0f / 127.0f)) * tp_level_gain(100) *
         (100.0f * (1.0f / 127.0f)) * (1.0f - 0.6f * res) * 0.70710678f;
    err = 20.0f * log10f((ra + 1e-9f) / (rb * vg + 1e-9f));
    snprintf(what, sizeof what, "felt_sounds: a felt note sounds, finite, the engine's level (%+.2f dB of it)",
             (double)err);
    check(what, fin && set != 0 && ra > 0.01f && fabs_f(err) <= 0.5f);
    synth_note_off(S, 0, 1);
}

/* felt's calls span sub-blocks (AHEAD_EG): a released note, its damper ending it, renders the same frames as with a
 * call a sub-block (synth_ahead_off): started 23 frames into a chunk, so its turns (once a chunk of its own) fall
 * inside calls, in blocks of 64 and of 37 (calls that start inside a sub-block). (Its end changes no frame either way:
 * the envelope goes off after the sub-block of its last sample, as with a call a sub-block, for the voice's state) */
extern uint32_t synth_ahead_off;
static float felt_bs[2][44100];
static void felt_block_size_test(void)
{
    static const uint32_t sizes[2] = {64, 37};
    int fin = 1, z, off, same = 1, ended = 1;
    uint32_t n = 44100, i, first = 0;
    char what[128];
    for (z = 0; z < 2; z++) {
        for (off = 0; off < 2; off++) {
            synth_ahead_off = off ? 1u << EG_HYBRID : 0u;
            reset();
            felt_track(0, 40, VM_POLY);
            block(23, &fin);                     /* (the note 23 frames into a chunk: its turns inside the calls) */
            synth_note_on(S, 0, 60, 100, 0, 1);
            for (i = 0; i < n;) {
                uint32_t m = n - i < sizes[z] ? n - i : sizes[z];
                if (i < 13230 && i + m > 13230)  /* (the key up at 0.3 s, on a block's start) */
                    m = 13230 - i;
                if (i == 13230)
                    synth_note_off(S, 0, 1);
                block(m, &fin);
                memcpy(&felt_bs[off][i], L, m * sizeof *L);
                i += m;
            }
            ended &= felt_bs[off][n - 1] == 0.0f;
        }
        for (i = 0; i < n && same; i++)
            if (felt_bs[0][i] != felt_bs[1][i])
                same = 0, first = i;
    }
    synth_ahead_off = 0u;
    snprintf(what, sizeof what, "felt_blocks: a call a stretch renders a call a sub-block's frames%s, the note ended",
             same ? "" : " (NOT)");
    if (!same)
        printf("  (first differing frame %u: %g / %g)\n", first, (double)felt_bs[0][first], (double)felt_bs[1][first]);
    check(what, fin && same && ended);
}

/* the seams the capacity and policy fixtures read (docs/superpowers/plans/2026-11-16-sixteen-voices.md, Task 0): the
 * note a sounding voice plays, a track's voices over all NVOICE, and the measured cost load_add reads (only timed
 * rendering fills it otherwise), so a fixture can seed the load prediction. (2026-11-17: the sample engine went, so the
 * notes are the hybrid's - held, they sound for seconds, which is all these seams read) */
static void seams_cost_seed(void)               /* track 0: two held notes; track 1: one, released */
{
    int b, fin = 1;

    reset();
    sound_default(par[0], EG_HYBRID);
    sound_default(par[1], EG_HYBRID);
    par[0][TP_S] = 127;
    par[1][TP_S] = 127;                          /* (held: the release has a level to fall from) */
    synth_note_on(S, 0, 48, 100, 0, 11);
    synth_note_on(S, 0, 52, 100, 0, 12);         /* (two notes: below the track's share) */
    synth_note_on(S, 1, 60, 100, 0, 13);
    for (b = 0; b < 2; b++)
        block(N, &fin);
    synth_note_off(S, 1, 13);                    /* the only valid release (its fade is not a steal) */
    for (b = 0; b < 2; b++)
        block(N, &fin);
    synth_host_track_cost(S, 0, 100.0f);         /* (11.03: 80 + 11.03 over LOAD_ADMIT and over the ring's margin M) */
}

static void seams_test(void)
{
    int b, fin = 1, i, n, notes = 0, seen[128];
    uint32_t steals;

    /* identity: three notes on two tracks, and -1 for every voice that is not sounding */
    reset();
    sound_default(par[0], EG_HYBRID);
    sound_default(par[1], EG_HYBRID);
    synth_note_on(S, 0, 40, 100, 0, 1);
    synth_note_on(S, 1, 52, 100, 0, 2);
    synth_note_on(S, 0, 45, 100, 0, 3);
    for (b = 0; b < 2; b++)
        block(N, &fin);
    memset(seen, 0, sizeof seen);
    for (i = 0; i < NVOICE; i++) {
        n = synth_host_voice_note(S, i);
        if (n > 0 && n < 128) {
            seen[n]++;
            notes++;
        }
    }
    check("seams: each sounding voice reports its note, once",
          fin && synth_voices_used(S) == 3 && notes == 3 && seen[40] == 1 && seen[45] == 1 && seen[52] == 1);
    check("seams: a track's voices, by track",
          synth_host_track_owned(S, 0) == 2 && synth_host_track_owned(S, 1) == 1 && synth_host_track_owned(S, 2) == 0);
    /* over all NVOICE, not [0, max_voices): the limit bounds allocation, not the reading */
    synth_limit(S, 1);
    check("seams: a voice past max_voices is still its track's",
          synth_host_track_owned(S, 0) == 2 && synth_host_track_owned(S, 1) == 1);
    synth_limit(S, NVOICE);

    /* the cost seam: 80 % predicted plus the seeded 11.03 % is over LOAD_ADMIT, so the release is taken */
    seams_cost_seed();
    synth_load_hint(S, 80, 0);
    steals = synth_load_steals;
    synth_note_on(S, 0, 55, 100, 0, 14);
    check("seams: the seeded cost makes the note take the release", synth_load_steals == steals + 1);

    /* the same seed under the ring's margin (M, LOAD_ADMIT_RING): 80 + 11.03 is over it, so the release is taken */
    seams_cost_seed();
    synth_load_hint(S, 80, 1);
    steals = synth_load_steals;
    synth_note_on(S, 0, 55, 100, 0, 14);
    check("seams: the ring's margin makes the note take the release", synth_load_steals == steals + 1);

    /* under M with the ring's spare: (M - 20) + 11.03 is under M, so the free voice is taken and the release kept */
    seams_cost_seed();
    synth_load_hint(S, (uint32_t)(LOAD_ADMIT_RING - 20.0f), 1);
    steals = synth_load_steals;
    synth_note_on(S, 0, 55, 100, 0, 14);
    check("seams: the ring's spare admits the free voice under M", synth_load_steals == steals);
}

/* sixteen voices: the hybrid's state is a block each voice owns (synth.c's arena, vx[NVOICE][VOICE_EXTRA]), so a
 * fourth note no longer caps the engine and no track's notes are cut for want of a slot. Sixteen, not eighteen:
 * eighteen asks victim-policy questions this change must not answer */
static void felt_capacity_test(void)
{
    int fin = 1, t, k, b, i, n, felt = 0, notes = 0, seen[128];
    uint32_t tag = 1;
    char what[160];

    reset();
    for (t = 0; t < 4; t++)
        felt_track(t, 40, VM_POLY);
    for (t = 0; t < 4; t++)
        for (k = 0; k < 4; k++)                  /* (distinct pitches: a duplicate cannot pass) */
            synth_note_on(S, t, 40 + 2 * (t * 4 + k), 100, 0, tag++);
    for (b = 0; b < 4; b++)
        block(N, &fin);
    memset(seen, 0, sizeof seen);
    for (i = 0; i < NVOICE; i++) {
        felt += synth_host_voice_engine(S, i) == EG_HYBRID;
        n = synth_host_voice_note(S, i);
        if (n >= 0 && n < 128) {
            seen[n]++;
            notes++;
        }
    }
    for (k = 0, n = 0; k < 128; k++)
        n += seen[k] == 1;
    snprintf(what, sizeof what, "felt_capacity: four tracks x four notes = %d voices (%d hybrid, %d distinct notes)",
             synth_voices_used(S), felt, n);
    check(what, fin && synth_voices_used(S) == NVOICE && felt == NVOICE && notes == NVOICE && n == NVOICE);
    synth_all_off(S, -1);
}

/* ---- the voices' policy (docs/superpowers/plans/2026-11-16-sixteen-voices.md, Task 2) ----
 * What a note's start prefers: a free voice (never cut for the per-track share), then the quietest releasing voice
 * (never a held note cut for the load), then the asking track's own oldest sounding voice, then the oldest sounding
 * voice of all. Identities are read after the fades, never during them; a natural release expiry is never a steal. */

static int note_census(int *seen)                /* seen[128] filled; the number of voices reporting a note */
{
    int i, n = 0;
    memset(seen, 0, 128 * sizeof *seen);
    for (i = 0; i < NVOICE; i++) {
        int k = synth_host_voice_note(S, i);
        if (k >= 0) {
            seen[k]++;
            n++;
        }
    }
    return n;
}

static void free_capacity_test(void)
{
    int b, fin = 1, i, k, distinct = 0, seen[128];

    reset();
    felt_track(0, 40, VM_POLY);
    for (k = 0; k < 9; k++)                      /* (nine: past the old cap of four and past a share of six) */
        synth_note_on(S, 0, 55 + 2 * k, 100, 0, (uint32_t)k + 1);
    for (b = 0; b < 4; b++)
        block(N, &fin);
    i = note_census(seen);
    for (k = 0; k < 128; k++)
        distinct += seen[k] == 1;
    check("free_capacity: nine keys on one felt track with the pool free take nine voices",
          fin && synth_voices_used(S) == 9 && synth_host_track_owned(S, 0) == 9 && i == 9 && distinct == 9);
    synth_all_off(S, -1);
}

static void contention_test(void)
{
    int b, fin = 1, i, distinct = 0, seen[128], missed = 0, gone = 0;

    reset();
    felt_track(0, 40, VM_POLY);
    felt_track(1, 40, VM_POLY);
    for (i = 0; i < 8; i++)                      /* (track 1 first, the pool free: eight voices) */
        synth_note_on(S, 1, 60 + 2 * i, 100, 0, (uint32_t)i + 1);
    for (b = 0; b < 4; b++)
        block(N, &fin);
    for (i = 0; i < 8; i++)                      /* (then track 0: the other eight) */
        synth_note_on(S, 0, 41 + 2 * i, 100, 0, (uint32_t)i + 100);
    for (b = 0; b < 4; b++)
        block(N, &fin);
    synth_note_on(S, 0, 80, 100, 0, 999);        /* (its ninth: the pool is full, so track 0 trims itself) */
    for (b = 0; b < 8; b++)
        block(N, &fin);
    note_census(seen);
    for (i = 0; i < 128; i++)
        distinct += seen[i] == 1;
    for (i = 0; i < 8; i++)                      /* (all eight of track 1's notes are still there) */
        missed += seen[60 + 2 * i] != 1;
    for (i = 0; i < 8; i++)                      /* (and exactly one of track 0's eight is gone) */
        gone += seen[41 + 2 * i] == 0;
    check("contention: at a full pool the asking track trims itself, not the other one",
          fin && synth_voices_used(S) == NVOICE && synth_host_track_owned(S, 0) == 8 &&
          synth_host_track_owned(S, 1) == 8 && seen[80] == 1 && distinct == NVOICE && missed == 0 && gone == 1);
    synth_all_off(S, -1);
}

static void seventeenth_note_test(void)
{
    int b, fin = 1, t, k, distinct = 0, gone = 0, doubled = 0, seen[128];
    uint32_t tag = 1;

    reset();
    for (t = 0; t < 4; t++)
        felt_track(t, 40, VM_POLY);
    for (t = 0; t < 4; t++)
        for (k = 0; k < 4; k++)                  /* (sixteen held, four a track: under the share) */
            synth_note_on(S, t, 40 + 2 * (t * 4 + k), 100, 0, tag++);
    for (b = 0; b < 4; b++)
        block(N, &fin);
    synth_note_on(S, 0, 72, 100, 0, 999);        /* (the seventeenth, distinct from all sixteen) */
    for (b = 0; b < 8; b++)
        block(N, &fin);
    note_census(seen);
    for (k = 0; k < 16; k++)
        gone += seen[40 + 2 * k] == 0;
    for (k = 0; k < 128; k++) {
        distinct += seen[k] != 0;
        doubled += seen[k] > 1;
    }
    check("seventeenth: the new note sounds, exactly one old note is gone, none is doubled",
          fin && synth_voices_used(S) == NVOICE && seen[72] == 1 && gone == 1 && distinct == NVOICE &&
          doubled == 0);
    synth_all_off(S, -1);
}

static void mass_steal_test(void)
{
    int b, fin = 1, t, k, seen[128];
    uint32_t tag = 1;

    reset();
    for (t = 0; t < 4; t++)
        felt_track(t, 40, VM_POLY);
    for (t = 0; t < 4; t++)
        for (k = 0; k < 4; k++)
            synth_note_on(S, t, 40 + 2 * (t * 4 + k), 100, 0, tag++);
    for (b = 0; b < 4; b++)
        block(N, &fin);
    tag = 100;                                   /* (sixteen new notes in one burst, four a track) */
    for (t = 0; t < 4; t++)
        for (k = 0; k < 4; k++)
            synth_note_on(S, t, 72 + 2 * (t * 4 + k), 100, 0, tag++);
    for (b = 0; b < 8; b++)
        block(N, &fin);
    note_census(seen);
    for (k = 0, t = 1; k < 16; k++) {            /* (the second sixteen, each once; the first sixteen, all gone) */
        t = t && seen[72 + 2 * k] == 1;
        t = t && seen[40 + 2 * k] == 0;
    }
    check("mass_steal: sixteen steals in one fade leave exactly the new sixteen sounding",
          t && fin && synth_voices_used(S) == NVOICE);
    synth_all_off(S, -1);
}

static void lowered_limit_test(void)
{
    static float kept[N], cut[N];
    int b, fin = 1, i, same;

    /* the reference: eight held (four a track, so the share never trims them), eight blocks rendered */
    reset();
    felt_track(0, 40, VM_POLY);
    felt_track(1, 40, VM_POLY);
    for (i = 0; i < 8; i++)
        synth_note_on(S, i / 4, 55 + 2 * i, 100, 0, (uint32_t)i + 1);
    for (b = 0; b < 8; b++)
        block(N, &fin);
    memcpy(kept, L, sizeof kept);
    /* the same, with the limit lowered while they are held: a bound on allocation, not on rendering */
    reset();
    felt_track(0, 40, VM_POLY);
    felt_track(1, 40, VM_POLY);
    for (i = 0; i < 8; i++)
        synth_note_on(S, i / 4, 55 + 2 * i, 100, 0, (uint32_t)i + 1);
    for (b = 0; b < 4; b++)
        block(N, &fin);
    synth_limit(S, 4);
    for (b = 0; b < 4; b++)
        block(N, &fin);
    memcpy(cut, L, sizeof cut);
    for (i = 0, same = 1; i < N; i++)
        same = same && kept[i] == cut[i];
    check("lowered_limit: eight held voices render identically with the limit at 4", same && fin);
    check("lowered_limit: the held voices above the bound are still sounding", synth_voices_used(S) == 8);
    for (i = 0; i < 4; i++)                      /* (four more notes: only the voices inside the bound are retaken) */
        synth_note_on(S, 0, 80 + 2 * i, 100, 0, (uint32_t)i + 100);
    for (b = 0; b < 8; b++)
        block(N, &fin);
    for (i = 4, same = 1; i < 8; i++)
        same = same && synth_host_voice_note(S, i) == 55 + 2 * i;
    check("lowered_limit: the voices above the bound keep their notes", same);
    check("lowered_limit: the new notes were taken inside the bound",
          synth_voices_used(S) == 8 && synth_host_voice_note(S, 0) == 80);
    synth_limit(S, NVOICE);
}

static void engine_reuse_test(void)
{
    static float a[N], c[N];
    int b, fin = 1, i;
    float diff = 0.0f, peak = 0.0f, d;

    /* one voice, reused: a note, then another in its place (the pool at one, so the second takes the voice). Its state
     * must start fresh, not carry the first note's tail. (2026-11-17: this used to switch engines too - felt, a sample
     * note, felt again - and the one voice engine left has no engine to change to) */
    reset();
    synth_limit(S, 1);
    felt_track(0, 40, VM_POLY);
    synth_note_on(S, 0, 61, 100, 0, 1);
    for (b = 0; b < 8; b++)
        block(N, &fin);
    synth_note_on(S, 0, 67, 100, 0, 2);          /* (the one voice takes it...) */
    for (b = 0; b < 8; b++)
        block(N, &fin);
    check("engine_reuse: the second note took the one voice",
          synth_host_voice_engine(S, 0) == EG_HYBRID && synth_host_voice_note(S, 0) == 67 &&
          synth_voices_used(S) == 1);
    memcpy(a, L, sizeof a);
    /* the oracle: the same schedule with the FIRST note at another pitch, so the block holds other bytes when the
     * second one starts. A second note that kept that state - a tail kept across the notes, or hyb_start not called at
     * all - sounds something else and the runs part audibly. The bound covers the few ulps a different history leaves
     * in the voice's dry-gain ramp (measured at 7.5e-8), which is four orders below a kept tail. hybrid_test owns the
     * engine's own side of that guard */
    reset();
    synth_limit(S, 1);
    felt_track(0, 40, VM_POLY);
    synth_note_on(S, 0, 91, 100, 0, 11);
    for (b = 0; b < 8; b++)
        block(N, &fin);
    synth_note_on(S, 0, 67, 100, 0, 12);
    for (b = 0; b < 8; b++)
        block(N, &fin);
    memcpy(c, L, sizeof c);
    for (i = 0; i < N; i++) {
        d = a[i] - c[i];
        d = d < 0.0f ? -d : d;
        diff = d > diff ? d : diff;
        d = a[i] < 0.0f ? -a[i] : a[i];
        peak = d > peak ? d : peak;
    }
    check("engine_reuse: the reused voice starts fresh, not as the note it last held",
          fin && peak > 1e-4f && diff <= 1e-5f);
    synth_limit(S, NVOICE);
}

static void share_vs_load_test(void)
{
    uint32_t steals;
    int b, fin = 1, i, seen[128], missed;

    /* track 0 at its share, a free voice, and track 1's release: the release goes, never a held note */
    reset();
    felt_track(0, 40, VM_POLY);
    felt_track(1, 40, VM_POLY);
    for (i = 0; i < NVOICE_TRK; i++)
        synth_note_on(S, 0, 41 + 2 * i, 100, 0, (uint32_t)i + 1);
    synth_note_on(S, 1, 90, 100, 0, 50);
    for (b = 0; b < 4; b++)
        block(N, &fin);
    synth_note_off(S, 1, 50);                    /* (a releasing tail on another track) */
    for (b = 0; b < 2; b++)
        block(N, &fin);
    synth_host_track_cost(S, 0, 100.0f);         /* (11.03: 80 + 11.03 is over LOAD_ADMIT) */
    synth_load_hint(S, 80, 0);
    steals = synth_load_steals;
    synth_note_on(S, 0, 80, 100, 0, 99);
    for (b = 0; b < 8; b++)
        block(N, &fin);
    note_census(seen);
    for (i = 0, missed = 0; i < NVOICE_TRK; i++)
        missed += seen[41 + 2 * i] != 1;
    check("share_vs_load: over the load, the other track's release goes and the held notes stay",
          synth_load_steals == steals + 1 && missed == 0 && seen[80] == 1 &&
          synth_host_track_owned(S, 0) == NVOICE_TRK + 1 && synth_host_track_owned(S, 1) == 0);
    /* the same with the output ring's spare at 80 %: 91.03 % is over the ring's margin (M = 90), so the release goes */
    reset();
    felt_track(0, 40, VM_POLY);
    felt_track(1, 40, VM_POLY);
    for (i = 0; i < NVOICE_TRK; i++)
        synth_note_on(S, 0, 41 + 2 * i, 100, 0, (uint32_t)i + 1);
    synth_note_on(S, 1, 90, 100, 0, 51);
    for (b = 0; b < 4; b++)
        block(N, &fin);
    synth_note_off(S, 1, 51);
    for (b = 0; b < 2; b++)
        block(N, &fin);
    synth_host_track_cost(S, 0, 100.0f);
    synth_load_hint(S, 80, 1);
    steals = synth_load_steals;
    synth_note_on(S, 0, 80, 100, 0, 99);
    check("share_vs_load: with the ring's spare over M, the other track's release goes and the held notes stay",
          synth_load_steals == steals + 1 && synth_host_track_owned(S, 0) == NVOICE_TRK + 1 &&
          synth_host_track_owned(S, 1) == 0);
    /* under M with the ring's spare: 70 + 11.03 is under 90, so the free voice is admitted and the release kept */
    reset();
    felt_track(0, 40, VM_POLY);
    felt_track(1, 40, VM_POLY);
    for (i = 0; i < NVOICE_TRK; i++)
        synth_note_on(S, 0, 41 + 2 * i, 100, 0, (uint32_t)i + 1);
    synth_note_on(S, 1, 90, 100, 0, 52);
    for (b = 0; b < 4; b++)
        block(N, &fin);
    synth_note_off(S, 1, 52);
    for (b = 0; b < 2; b++)
        block(N, &fin);
    synth_host_track_cost(S, 0, 100.0f);
    synth_load_hint(S, (uint32_t)(LOAD_ADMIT_RING - 20.0f), 1);
    steals = synth_load_steals;
    synth_note_on(S, 0, 80, 100, 0, 99);
    check("share_vs_load: with the ring's spare under M the free voice is admitted, the release kept",
          synth_load_steals == steals && synth_host_track_owned(S, 0) == NVOICE_TRK + 1 &&
          synth_host_track_owned(S, 1) == 1);
    synth_all_off(S, -1);
}

/* the load check's line itself: `pred + add > M` with M = LOAD_ADMIT_RING under the ring's spare. The boundary is a float pair:
 * the largest cost whose prediction at 80 % lands on the line (M, not over it) is admitted, the next float up takes
 * the release. (synth_load_hint takes whole percent, so the float is the cost: load_add is
 * cost * (100 / 544) * LOAD_SHARE, the same product both here and in synth.c) */
static float load_add_of(float cost) { return cost * (100.0f / 544.0f) * LOAD_SHARE; }
static void load_line_test(void)
{
    const float unit = (100.0f / 544.0f) * LOAD_SHARE;
    float c = (LOAD_ADMIT_RING - 80.0f) / unit;
    uint32_t steals;

    while (80.0f + load_add_of(c) > LOAD_ADMIT_RING)
        c = nextafterf(c, 0.0f);
    while (80.0f + load_add_of(nextafterf(c, INFINITY)) <= LOAD_ADMIT_RING)
        c = nextafterf(c, INFINITY);
    seams_cost_seed();
    synth_host_track_cost(S, 0, c);
    synth_load_hint(S, 80, 1);
    steals = synth_load_steals;
    synth_note_on(S, 0, 55, 100, 0, 14);
    check("load line: a prediction exactly at M is admitted, the release kept",
          80.0f + load_add_of(c) == LOAD_ADMIT_RING && synth_load_steals == steals && synth_host_track_owned(S, 1) == 1);
    seams_cost_seed();
    synth_host_track_cost(S, 0, nextafterf(c, INFINITY));
    synth_load_hint(S, 80, 1);
    steals = synth_load_steals;
    synth_note_on(S, 0, 55, 100, 0, 14);
    check("load line: the next float over M takes the release", synth_load_steals == steals + 1);
}

/* a seed like seams_cost_seed, with track 1's release long enough to outlast a block between the seed and the note */
static void fresh_seed(float cost)
{
    int b, fin = 1;

    reset();
    sound_default(par[0], EG_HYBRID);
    sound_default(par[1], EG_HYBRID);
    par[0][TP_S] = 127;
    par[1][TP_S] = 127;
    par[1][TP_R] = 120;
    synth_note_on(S, 0, 48, 100, 0, 11);
    synth_note_on(S, 0, 52, 100, 0, 12);
    synth_note_on(S, 1, 60, 100, 0, 13);
    for (b = 0; b < 2; b++)
        block(N, &fin);
    synth_note_off(S, 1, 13);
    for (b = 0; b < 2; b++)
        block(N, &fin);
    synth_host_track_cost(S, 0, cost);
}

static void fresh_m_test(void)
{
    int fin = 1;
    uint32_t steals;

    /* cost alone (100 -> add 11.03 %): at M - 20 with the ring's spare the free voice is admitted, the release kept */
    fresh_seed(100.0f);
    synth_host_set_fresh_m(S, 0, 0.0f);
    synth_load_hint(S, (uint32_t)(LOAD_ADMIT_RING - 20.0f), 1);
    steals = synth_load_steals;
    synth_note_on(S, 0, 55, 100, 0, 14);
    check("fresh_m: with no start measured, the cost alone admits the free voice under M",
          synth_load_steals == steals && synth_host_track_owned(S, 1) == 1);

    /* fresh_m 200 (add 22.06 %): (M - 20) + 22.06 is over M, so the same note takes the release */
    fresh_seed(100.0f);
    synth_host_set_fresh_m(S, 0, 200.0f);
    synth_load_hint(S, (uint32_t)(LOAD_ADMIT_RING - 20.0f), 1);
    steals = synth_load_steals;
    synth_note_on(S, 0, 55, 100, 0, 14);
    check("fresh_m: a starting voice's measured cost raises the price past M, taking the release",
          synth_load_steals == steals + 1 && synth_host_track_owned(S, 1) == 0);

    /* one note earlier: at M - 12 cost alone admits a note ((M - 12) + 11.03 <= M) and steals on the next; with
     * fresh_m 200 the first note takes the release */
    fresh_seed(100.0f);
    synth_host_set_fresh_m(S, 0, 0.0f);
    synth_load_hint(S, (uint32_t)(LOAD_ADMIT_RING - 12.0f), 1);
    steals = synth_load_steals;
    synth_note_on(S, 0, 55, 100, 0, 14);
    check("fresh_m: cost alone admits the note just under M",
          synth_load_steals == steals && synth_host_track_owned(S, 1) == 1);
    synth_note_on(S, 0, 57, 100, 0, 15);
    check("fresh_m: cost alone steals the next note", synth_load_steals == steals + 1);
    fresh_seed(100.0f);
    synth_host_set_fresh_m(S, 0, 200.0f);
    synth_load_hint(S, (uint32_t)(LOAD_ADMIT_RING - 12.0f), 1);
    steals = synth_load_steals;
    synth_note_on(S, 0, 55, 100, 0, 14);
    check("fresh_m: with a start measured the steal happens one note earlier", synth_load_steals == steals + 1);

    /* max(cost_m, fresh_m): a fresh_m below cost_m does not lower the price ((M - 10) + 11.03 > M steals; fresh_m
     * alone would be (M - 10) + 1.1, admitted) */
    fresh_seed(100.0f);
    synth_host_set_fresh_m(S, 0, 10.0f);
    synth_load_hint(S, (uint32_t)(LOAD_ADMIT_RING - 10.0f), 1);
    steals = synth_load_steals;
    synth_note_on(S, 0, 55, 100, 0, 14);
    check("fresh_m: a fresh_m below cost_m leaves the price at cost_m", synth_load_steals == steals + 1);

    /* the host's setter survives a synth_prepare (no voice has a measured fresh_m) and still drives admission */
    fresh_seed(100.0f);
    synth_host_set_fresh_m(S, 0, 200.0f);
    block(N, &fin);
    synth_load_hint(S, (uint32_t)(LOAD_ADMIT_RING - 20.0f), 1);
    steals = synth_load_steals;
    synth_note_on(S, 0, 55, 100, 0, 14);
    check("fresh_m: the seeded plan value survives synth_prepare and drives admission",
          synth_load_steals == steals + 1 && synth_host_track_owned(S, 1) == 0);

    /* the fold (synth_prepare's fresh_fold): a voice's measured first render sets the plan's value when it has none,
     * then folds in at 1/4, once a measurement (the voice cleared to 0); a voice not sounding is not folded */
    fresh_seed(100.0f);
    synth_host_set_fresh_m(S, 0, 0.0f);
    synth_host_set_voice_fresh_m(S, 0, 40.0f);
    block(N, &fin);
    check("fresh_m fold: the first measurement sets the plan's value", synth_host_fresh_m(S, 0) == 40.0f);
    block(N, &fin);
    check("fresh_m fold: folded once (the voice cleared)", synth_host_fresh_m(S, 0) == 40.0f);
    synth_host_set_voice_fresh_m(S, 0, 80.0f);
    block(N, &fin);
    check("fresh_m fold: the next measurement folds in at 1/4", synth_host_fresh_m(S, 0) == 40.0f + (80.0f - 40.0f) * 0.25f);
    synth_host_set_voice_fresh_m(S, 0, -1.0f);
    block(N, &fin);
    check("fresh_m fold: an owed (unmeasured, -1) voice leaves the plan's value", synth_host_fresh_m(S, 0) == 50.0f);
}

/* the tail trim below the guard (Part 3, Task 10): the quietest release tail goes with retrig's 4 ms fade, counted as a
 * trim (synth_load_trims, not a steal); a voice not in release (a held note), a voice already fading, and an empty
 * pool are never taken */
static void trim_tail_test(void)
{
    int b, fin = 1;
    uint32_t trims;

    /* no sounding voice: nothing to trim */
    reset();
    trims = synth_load_trims;
    check("trim_tail: with no sounding voice it returns 0", synth_trim_tail(S) == 0 && synth_load_trims == trims);

    /* only a held voice: never cut for the load */
    reset();
    felt_track(0, 60, VM_POLY);
    synth_note_on(S, 0, 60, 100, 0, 1);
    for (b = 0; b < 4; b++)
        block(N, &fin);
    trims = synth_load_trims;
    check("trim_tail: a sounding voice not in release is not offered (a held note: returns 0, still held)",
          synth_trim_tail(S) == 0 && synth_load_trims == trims && synth_held_trk(S, 0) == 1 &&
          synth_host_voice_phase(S, 0) == 0 && synth_host_voice_note(S, 0) == 60);

    /* a release tail is taken, counted as a trim, and ends free after retrig's 4 ms fade */
    reset();
    felt_track(0, 60, VM_POLY);
    par[0][TP_R] = 120;
    synth_note_on(S, 0, 60, 100, 0, 2);
    for (b = 0; b < 4; b++)
        block(N, &fin);
    synth_note_off(S, 0, 2);
    for (b = 0; b < 2; b++)
        block(N, &fin);
    trims = synth_load_trims;
    check("trim_tail: a release tail goes, counted as a trim, its phase 3 at retrig's rate",
          synth_trim_tail(S) == 1 && synth_load_trims == trims + 1 && synth_host_voice_phase(S, 0) == 3 &&
          synth_host_voice_note(S, 0) == 60);
    check("trim_tail: a voice already fading is not taken again",
          synth_trim_tail(S) == 0 && synth_load_trims == trims + 1);
    for (b = 0; b < 2; b++)
        block(N, &fin);
    check("trim_tail: the trimmed voice is off within two blocks (the 4 ms fade)",
          synth_host_voice_note(S, 0) < 0 && synth_voices_used(S) == 0);

    /* two release tails: the quieter one goes (the earlier release), the other stays */
    reset();
    felt_track(0, 48, VM_POLY);
    felt_track(1, 60, VM_POLY);
    par[0][TP_R] = par[1][TP_R] = 120;
    synth_note_on(S, 0, 48, 100, 0, 11);
    synth_note_on(S, 1, 60, 100, 0, 12);
    for (b = 0; b < 4; b++)
        block(N, &fin);
    synth_note_off(S, 1, 12);                    /* (track 1 releases first: its tail decays quieter) */
    for (b = 0; b < 32; b++)
        block(N, &fin);
    synth_note_off(S, 0, 11);
    block(N, &fin);
    trims = synth_load_trims;
    check("trim_tail: the quietest release tail is track 1's",
          synth_host_voice_amp(S, 1) < synth_host_voice_amp(S, 0) &&
          synth_host_voice_astage(S, 0) == ENV_RELEASE && synth_host_voice_astage(S, 1) == ENV_RELEASE);
    check("trim_tail: it trims the quieter tail (track 1), the other stays",
          synth_trim_tail(S) == 1 && synth_load_trims == trims + 1 &&
          synth_host_voice_phase(S, 1) == 3 && synth_host_voice_phase(S, 0) == 0 &&
          synth_host_voice_note(S, 1) == 60 && synth_host_voice_note(S, 0) == 48);
    check("trim_tail: the fading voice is not offered again; the next trim takes the other tail",
          synth_trim_tail(S) == 1 && synth_load_trims == trims + 2 && synth_host_voice_phase(S, 0) == 3);
    for (b = 0; b < 2; b++)
        block(N, &fin);
    check("trim_tail: both trimmed voices are off within two blocks", synth_voices_used(S) == 0);
}

static void age0_victim_test(void)
{
    int b, fin = 1, k, unused;

    reset();
    felt_track(0, 40, VM_POLY);
    sound_default(par[1], EG_HYBRID);            /* (a note let go at once, its release short: it ends by itself) */
    par[1][TP_R] = 0;
    synth_note_on(S, 1, 90, 100, 0, 1);          /* (voice 0: another track's, then idle) */
    synth_note_off(S, 1, 1);
    for (k = 0; k < NVOICE_TRK; k++)             /* (track 0 fills the voices above it while 0 still sounds) */
        synth_note_on(S, 0, 41 + 2 * k, 100, 0, (uint32_t)k + 10);
    for (b = 0; b < 400 && synth_host_voice_note(S, 0) >= 0; b++)
        block(N, &fin);                          /* (its tail ends: voice 0 is free, its track not 0) */
    check("age0: voice 0 is idle and was another track's",
          synth_host_voice_note(S, 0) < 0 && synth_host_track_owned(S, 0) == NVOICE_TRK);
    synth_note_on(S, 0, 80, 100, 0, 99);         /* (the new note: the lowest idle voice, never a never-used one) */
    for (b = 0; b < 8; b++)
        block(N, &fin);
    for (k = NVOICE_TRK + 1, unused = 1; k < NVOICE; k++)
        unused = unused && synth_host_voice_note(S, k) < 0;
    check("age0: the note took the lowest idle voice, not a never-used one",
          synth_host_voice_note(S, 0) == 80 && synth_host_track_owned(S, 0) == NVOICE_TRK + 1 && unused);
    synth_all_off(S, -1);
}

/* a jump on E3: the note's whole decay moves */
static void felt_plock_test(void)
{
    double a, c;
    int fin = 1;
    char what[128];

    reset();
    felt_track(0, 40, VM_POLY);
    synth_note_on(S, 0, 60, 100, 0, 1);
    rms_frames(FELT_S1 / 2, &fin);
    a = rms_frames(FELT_S1 / 2, &fin);            /* (the decay's own window: 0.5 .. 1.0 s) */
    reset();
    felt_track(0, 40, VM_POLY);
    synth_lock(S, 0, TP_E3, 127);                 /* E3 (decay) locked its fastest */
    synth_note_on(S, 0, 60, 100, 0, 1);
    rms_frames(FELT_S1 / 2, &fin);
    c = rms_frames(FELT_S1 / 2, &fin);
    snprintf(what, sizeof what, "felt_plock: E3 locked to 127 moves the note's 0.5-1 s RMS by %.1f dB",
             (double)(20.0 * log10(a / (c + 1e-12))));
    check(what, fin && a > 0.0 && c > 0.0 && fabs(20.0 * log10(a / c)) > 3.0);
}

/* the damper is the pedal, read live on notes already ringing: three of them, and each of the three falls 30 dB (read
 * from its own track's stem: the host's solo, on the run where all three ring, so the notes' own sound is what moves) */
static void felt_pedal_test(void)
{
    int fin = 1, i, k;
    double a[3], c[3], d[3], least = 1e9;
    char what[192], fall[3][16];

    for (k = 0; k < 3; k++) {
        reset();
        for (i = 0; i < 3; i++) {
            felt_track(i, 40, VM_POLY);
            par[i][TP_E4] = 127;                  /* the pedal down: released notes are not damped */
            par[i][TP_R] = 127;                   /* (a long amp release: they keep ringing) */
        }
        synth_host_solo = (uint16_t)(1u << k);     /* this one's stem (the other two sound all the same) */
        for (i = 0; i < 3; i++)
            synth_note_on(S, i, 48 + 7 * i, 100, 0, 10 + (uint32_t)i);
        rms_frames(FELT_S01, &fin);
        for (i = 0; i < 3; i++)
            synth_note_off(S, i, 10 + (uint32_t)i);
        rms_frames(2 * FELT_S01, &fin);           /* the release, the pedal still down */
        a[k] = rms_frames(FELT_S01, &fin);
        for (i = 0; i < 3; i++)
            par[i][TP_E4] = 64;                   /* the pedal lifted: the damper as measured */
        rms_frames(FELT_S01 * 32 / 10, &fin);     /* 0.32 s */
        c[k] = rms_frames(FELT_S01 * 8 / 10, &fin);   /* its last 0.08 s */
        /* (a note the damper took to nothing is the strongest fall, not a failure: 20 log10(a / 0) is -inf) */
        d[k] = a[k] <= 0.0 ? -200.0 : c[k] <= 0.0 ? 200.0 : 20.0 * log10(a[k] / c[k]);
        if (d[k] < least)
            least = d[k];
    }
    synth_host_solo = 0xFFFFu;
    for (k = 0; k < 3; k++)
        if (d[k] >= 199.0)
            snprintf(fall[k], sizeof fall[k], "silent");
        else if (d[k] <= -199.0)
            snprintf(fall[k], sizeof fall[k], "never rang");
        else
            snprintf(fall[k], sizeof fall[k], "%+.1f", d[k]);
    snprintf(what, sizeof what, "felt_pedal: the pedal lifted under three ringing notes: %s/%s/%s dB down in 0.4 s",
             fall[0], fall[1], fall[2]);
    check(what, fin && a[0] > 0.0 && a[1] > 0.0 && a[2] > 0.0 && least >= 30.0);
}

/* the engine's names, its knob pages, its preset in the generated table */
static void felt_lists_test(void)
{
    const tp_info_t *i;
    int k, at = -1;
    char what[128];

    check("hybrid_lists: EG_HYBRID is 2, its name is hybrid",
          EG_HYBRID == 2 && EG_HYBRID < NENGINE && !strcmp(EG_NAME[EG_HYBRID], "hybrid"));
    check("felt_lists: its four knobs", !strcmp(EG_KNOB[EG_HYBRID][0], "set") &&
                                            !strcmp(EG_KNOB[EG_HYBRID][1], "tone") &&
                                            !strcmp(EG_KNOB[EG_HYBRID][2], "decay") &&
                                            !strcmp(EG_KNOB[EG_HYBRID][3], "damper"));
    check("felt_lists: its second page (stretch, motion, width, hammer)",
          !strcmp(tp_info(TP_X1, EG_HYBRID)->name, "stretch") && !strcmp(tp_info(TP_X2, EG_HYBRID)->name, "motion") &&
              !strcmp(tp_info(TP_X3, EG_HYBRID)->name, "width") &&
              !strcmp(tp_info(TP_X4, EG_HYBRID)->name, "hammer"));
    check("felt_lists: their defaults (64 64 0 64)",
          tp_info(TP_X1, EG_HYBRID)->def == 64 && tp_info(TP_X2, EG_HYBRID)->def == 64 &&
              tp_info(TP_X3, EG_HYBRID)->def == 0 && tp_info(TP_X4, EG_HYBRID)->def == 64);
    i = tp_info(TP_E1, EG_HYBRID);
    check("felt_lists: E1 picks the set by name (piano, then the hybrid's guitar, bass, flute, trumpet, violin, "
          "ep200, harp, steel and cello: tools/instruments.py)",
          i->kind == PK_NAMES && i->names && i->hi == 9 && !strcmp(i->names[0], "piano") &&
              !strcmp(i->names[1], "guitar") && !strcmp(i->names[2], "bass") && !strcmp(i->names[3], "flute") &&
              !strcmp(i->names[4], "trumpet") && !strcmp(i->names[5], "violin") && !strcmp(i->names[6], "ep200") &&
              !strcmp(i->names[7], "harp") && !strcmp(i->names[8], "steel") &&
              !strcmp(i->names[9], "cello"));
    {
        static const uint8_t DEF[4] = {0, 64, 64, 64};
        uint8_t q[NTP];
        int ok = 1;
        sound_default(q, EG_HYBRID);
        for (k = 0; k < 4; k++)
            ok &= q[TP_E1 + k] == DEF[k];
        check("felt_lists: a new felt track's sound",
              ok && q[TP_ENGINE] == EG_HYBRID && q[TP_X1] == 64 && q[TP_X3] == 0 && q[TP_X4] == 64);
    }
    for (k = 0; k < NPRESETS; k++)
        if (!strcmp(PRESETS[k].name, "grand")) {
            at = k;
            check("felt_lists: \"grand\" is felt's (the generator's map, not EG_FELT)",
                  PRESETS[k].par[TP_ENGINE] == EG_HYBRID);
        }
    snprintf(what, sizeof what, "felt_lists: \"grand\" is preset %d of %d, the hybrid's first", at + 1, NPRESETS);
    check(what, at >= 0 && at == 0 && NPRESETS == 187);
    at = -1;
    for (k = 0; k < NPRESETS; k++)
        if (!strcmp(PRESETS[k].name, "nylon")) {
            at = k;
            check("felt_lists: \"nylon\" is the hybrid's guitar: the hybrid engine, E1 1 (identity 2)",
                  PRESETS[k].par[TP_ENGINE] == EG_HYBRID && PRESETS[k].par[TP_E1] == 1);
        }
    snprintf(what, sizeof what, "felt_lists: \"nylon\" is preset %d of %d, among the guitars after the keys", at + 1, NPRESETS);
    check(what, at == 2);
    at = -1;
    for (k = 0; k < NPRESETS; k++)
        if (!strcmp(PRESETS[k].name, "bass")) {
            at = k;
            check("felt_lists: \"bass\" is the hybrid's upright bass: the hybrid engine, E1 2 (identity 3)",
                  PRESETS[k].par[TP_ENGINE] == EG_HYBRID && PRESETS[k].par[TP_E1] == 2);
        }
    snprintf(what, sizeof what, "felt_lists: \"bass\" is preset %d of %d, after them", at + 1, NPRESETS);
    check(what, at == 4);
}

/* X3's width: the key's place on a ruler 0..127, centred on C4, read from the render */
static void felt_pan_tests(void)
{
    int fin = 1, i;
    float p;
    char what[128];
    static const struct { int width, note; float want; } C[4] = {
        {127, 36, -0.5f}, {127, 84, 0.5f}, {64, 36, -0.252f}, {64, 84, 0.252f}};

    for (i = 0; i < 4; i++) {
        reset();
        felt_track(0, C[i].width, VM_POLY);
        synth_note_on(S, 0, C[i].note, 100, 0, 1);
        for (int b = 0; b < 6; b++)
            block(N, &fin);
        p = pan_med(N - 128, N);
        snprintf(what, sizeof what, "felt_pan: note %d at width %d renders %+.3f (want %+.3f)", C[i].note, C[i].width,
                 (double)p, (double)C[i].want);
        check(what, fabs_f(p - C[i].want) <= 0.01f);
    }
    reset();
    felt_track(0, 0, VM_POLY);
    synth_note_on(S, 0, 84, 100, 0, 1);
    for (i = 0; i < 6; i++)
        block(N, &fin);
    {
        int same = 1;
        for (i = 0; i < N; i++)
            same &= L[i] == R[i];
        check("felt_pan: width 0 is exactly centred (L == R every sample)",
              same && hyb_key_pan(84, 0) == 0.0f && hyb_key_pan(21, 0) == 0.0f && hyb_key_pan(108, 0) == 0.0f);
    }
    {   /* the key's place, not the zone's: 81 and 84 play from the zone rooted at 80 */
        static const int NOTE[3] = {81, 84, 86};
        float pv[3];
        for (i = 0; i < 3; i++) {
            reset();
            felt_track(0, 127, VM_POLY);
            synth_note_on(S, 0, NOTE[i], 100, 0, 1);
            for (int b = 0; b < 6; b++)
                block(N, &fin);
            pv[i] = pan_med(N - 128, N);
        }
        snprintf(what, sizeof what, "felt_pan: 81 %+.3f < 84 %+.3f < 86 %+.3f (two of them one zone)", (double)pv[0],
                 (double)pv[1], (double)pv[2]);
        check(what, pv[0] < pv[1] - 0.02f && pv[1] < pv[2] - 0.02f);
    }
    {   /* the track's pan shifts both keys the same way */
        float lo, hi;
        reset();
        felt_track(0, 127, VM_POLY);
        par[0][TP_PAN] = 80;                     /* +0.25 at the centre */
        synth_note_on(S, 0, 36, 100, 0, 1);
        for (i = 0; i < 6; i++)
            block(N, &fin);
        lo = pan_med(N - 128, N);
        reset();
        felt_track(0, 127, VM_POLY);
        par[0][TP_PAN] = 80;
        synth_note_on(S, 0, 84, 100, 0, 1);
        for (i = 0; i < 6; i++)
            block(N, &fin);
        hi = pan_med(N - 128, N);
        snprintf(what, sizeof what, "felt_pan: the track's pan +0.25 moves the ends to %+.3f and %+.3f", (double)lo,
                 (double)hi);
        check(what, fabs_f(lo + 0.25f) <= 0.01f && fabs_f(hi - 0.75f) <= 0.01f);
    }
    check("felt_pan: the helper's ends (C4 0, C8 +1, A0 -0.8125)",
          hyb_key_pan(60, 127) == 0.0f && fabs_f(hyb_key_pan(108, 127) - 1.0f) <= 1e-6f &&
              fabs_f(hyb_key_pan(21, 127) + 0.8125f) <= 1e-6f);
}

/* the width turned on a held note (X3 in CQ_P): the image moves now, not at the next knob */
static void felt_pan_live_test(void)
{
    int fin = 1, b;
    float p0, p1;
    char what[128];

    reset();
    felt_track(0, 0, VM_POLY);
    synth_note_on(S, 0, 84, 100, 0, 1);
    for (b = 0; b < 6; b++)
        block(N, &fin);
    p0 = pan_med(N - 128, N);
    par[0][TP_X3] = 127;
    block(N, &fin);                              /* one block is four chunks; two chunks is the deadline */
    p1 = pan_med(N - 64, N);
    snprintf(what, sizeof what, "felt_pan_live: 84 held, X3 0 -> 127: %+.3f to %+.3f within two chunks", (double)p0,
             (double)p1);
    check(what, fabs_f(p0) <= 0.01f && fabs_f(p1 - 0.5f) <= 0.01f);
}

/* a hard-left track with the width on: the sum saturates, it never wraps */
static void felt_pan_clamp_test(void)
{
    int fin = 1, i, silent;
    char what[128];

    reset();
    felt_track(0, 127, VM_POLY);
    par[0][TP_PAN] = 0;                          /* -1: hard left */
    synth_note_on(S, 0, 21, 100, 0, 1);
    for (i = 0; i < 6; i++)
        block(N, &fin);
    for (i = 0, silent = 1; i < N; i++)
        silent &= R[i] == 0.0f;
    snprintf(what, sizeof what, "felt_pan_clamp: the track -1 and A0's -0.81: the right side is silent (pan %+.3f)",
             (double)pan_med(N - 128, N));
    check(what, silent);
    reset();
    felt_track(0, 127, VM_POLY);
    par[0][TP_PAN] = 0;
    synth_note_on(S, 0, 108, 100, 0, 1);          /* +1 and -1: centred, not wrapped */
    for (i = 0; i < 6; i++)
        block(N, &fin);
    for (i = 0, silent = 1; i < N; i++)
        silent &= L[i] == R[i];
    check("felt_pan_clamp: C8 at +1 on the hard-left track is centred (L == R)", silent);
}

/* a reused voice (a steal) takes the new key's place: no sweep across the image */
static void felt_pan_voice_test(void)
{
    static float rp[REC_N], pv[REC_N];
    int fin = 1, b, i, n = 0;
    float p, med = 0.0f;
    char what[128];

    reset();
    felt_track(0, 127, VM_POLY);
    synth_limit(S, 1);                           /* (one voice: the second note steals the first) */
    synth_note_on(S, 0, 21, 100, 0, 1);
    for (b = 0; b < 6; b++)
        block(N, &fin);
    p = pan_med(N - 128, N);
    check("felt_pan_voice: 21 held is at -0.81", fabs_f(p + 0.8125f) <= 0.02f);
    synth_note_on(S, 0, 108, 100, 0, 2);
    for (b = 0; b < REC_N / N; b++) {            /* (the steal's 6 ms fade, then the new note) */
        block(N, &fin);
        for (i = 0; i < N; i++)
            rp[b * N + i] = pan_of(L[i], R[i]);
    }
    synth_limit(S, NVOICE);
    for (i = 1024; i < REC_N; i++)               /* (the new note starts inside 6 ms + a sub-block, and 11 ms settle) */
        if (rp[i] > -8.0f)
            pv[n++] = rp[i];
    if (n > 0) {
        for (i = 1; i < n; i++) {
            float v = pv[i];
            int j;
            for (j = i - 1; j >= 0 && pv[j] > v; j--)
                pv[j + 1] = pv[j];
            pv[j + 1] = v;
        }
        med = pv[n / 2];
    }
    snprintf(what, sizeof what, "felt_pan_voice: the reused voice is at %+.3f by 2.3 chunks after it starts (C8 +1)",
             (double)med);
    check(what, n > 0 && fabs_f(med - 1.0f) <= 0.02f);
}

/* a mono leap: the pan steps and the synth's gain smoothing carries it, with no sweep and no stall; and a
 * chord's pan is its voices', so the two keys' renders add */
static void felt_pan_leap_test(void)
{
    static float rp[REC_N];
    static float a1[N], a2[N], b1[N], b2[N], c1[N], c2[N];
    int fin = 1, b, i;
    float p, step = 0.0f;
    char what[128];

    reset();
    felt_track(0, 127, VM_MONO);
    par[0][TP_PORTA] = 0;
    synth_note_on(S, 0, 36, 100, 0, 1);
    for (b = 0; b < 8; b++)
        block(N, &fin);
    check("felt_pan_leap: 36 held is at -0.50", fabs_f(pan_med(N - 128, N) + 0.5f) <= 0.01f);
    synth_note_on(S, 0, 84, 100, 0, 2);           /* (the leap: one voice, no steal) */
    for (b = 0; b < REC_N / N; b++) {
        block(N, &fin);
        for (i = 0; i < N; i++)
            rp[b * N + i] = pan_of(L[i], R[i]);
    }
    for (i = 1; i < REC_N; i++)
        if (rp[i] > -8.0f && rp[i - 1] > -8.0f) {
            float d = fabs_f(rp[i] - rp[i - 1]);
            if (d > step)
                step = d;
        }
    snprintf(what, sizeof what, "felt_pan_leap: 36 -> 84 reads %+.3f at 4 chunks, biggest one-sample step %.3f",
             (double)rp[255], (double)step);
    check(what, fabs_f(rp[255] - 0.5f) <= 0.01f && step < 0.08f);
    for (b = 0; b < 16; b++)                      /* sixteen chunks later: it stays there (no quick-path stall) */
        block(N, &fin);
    p = pan_med(N - 64, N);
    snprintf(what, sizeof what, "felt_pan_leap: and still +0.50 sixteen chunks later (%+.3f)", (double)p);
    check(what, fabs_f(p - 0.5f) <= 0.005f);

    /* a chord of 36 and 84 is the two alone, summed (the pan is each voice's own) */
    reset();
    felt_track(0, 127, VM_POLY);
    synth_note_on(S, 0, 36, 100, 0, 1);
    for (b = 0; b < 8; b++)
        block(N, &fin);
    memcpy(a1, L, sizeof L), memcpy(a2, R, sizeof R);
    reset();
    felt_track(0, 127, VM_POLY);
    synth_note_on(S, 0, 84, 100, 0, 1);
    for (b = 0; b < 8; b++)
        block(N, &fin);
    memcpy(b1, L, sizeof L), memcpy(b2, R, sizeof R);
    reset();
    felt_track(0, 127, VM_POLY);
    synth_note_on(S, 0, 36, 100, 0, 1);
    synth_note_on(S, 0, 84, 100, 0, 2);
    for (b = 0; b < 8; b++)
        block(N, &fin);
    memcpy(c1, L, sizeof L), memcpy(c2, R, sizeof R);
    {
        float worst = 0.0f, pk = 0.0f;
        for (i = 0; i < N; i++) {
            float dl = fabs_f(c1[i] - (a1[i] + b1[i])), dr = fabs_f(c2[i] - (a2[i] + b2[i]));
            if (dl > worst)
                worst = dl;
            if (dr > worst)
                worst = dr;
            if (fabs_f(c1[i]) > pk)
                pk = fabs_f(c1[i]);
        }
        snprintf(what, sizeof what, "felt_pan_leap: the chord of 36 and 84 is the two alone (%g of a peak %g)",
                 (double)worst, (double)pk);
        check(what, finite_f(worst) && pk > 0.0f && worst <= pk * 2e-5f);
    }
}

static void felt_tests(void)
{
    felt_sounds_test();
    felt_block_size_test();
    felt_capacity_test();
    felt_plock_test();
    felt_pedal_test();
    synth_host_tails = TAIL_N;                 /* (and the pool's tails, which the pedal reaches too) */
    felt_pedal_test();
    synth_host_tails = 0;
    felt_lists_test();
    felt_pan_tests();
    felt_pan_live_test();
    felt_pan_clamp_test();
    felt_pan_voice_test();
    felt_pan_leap_test();
}

/* ---- the host's engine spikes (dsp/spike/spike.h): the hook, the block it is given, and the hybrid's return ---- */
typedef struct { float ph, inc; } sps_t;          /* the spike's state, in the voice's own block */
_Static_assert(sizeof(sps_t) <= SPIKE_STATE, "the test spike's state fits a spike's");
static struct { int notes, saw_zero, chunks, zero_chunk; } sps;     /* (the test's own record of what the hook handed it) */

static int all_zero(const void *z, int n)
{
    const unsigned char *p = (const unsigned char *)z;
    int i, any = 0;
    for (i = 0; i < n; i++)
        any |= p[i];
    return any == 0;
}
/* a sine at the note's own hz (a spike's hz is what the voice plays), and it says on the way in whether the block it
 * was handed was still zero: a spike must never be given another engine's bytes */
static void sps_note(void *z, float vel)
{
    sps_t *s = (sps_t *)z;
    (void)vel;
    sps.saw_zero += all_zero(z, SPIKE_STATE);
    sps.notes++;
    s->ph = 0.0f;
    s->inc = 0.0f;
}
static void sps_chunk(void *z, const float e[4], const float x[4], float hz, int n)
{
    sps_t *s = (sps_t *)z;
    (void)e;
    (void)x;
    (void)n;
    sps.zero_chunk += all_zero(z, SPIKE_STATE);   /* (a block the hook just made the spike's is zero) */
    sps.chunks++;
    s->inc = hz * (1.0f / SY_SR);
}
static void sps_run(void *z, float *out, int m)
{
    sps_t *s = (sps_t *)z;
    int i;
    for (i = 0; i < m; i++) {
        s->ph += s->inc;
        if (s->ph >= 1.0f)
            s->ph -= 1.0f;
        out[i] = sinf(6.28318531f * s->ph);
    }
}
static const spike_t SPIKE_SINE = {"test/sine", sps_note, sps_chunk, sps_run, 0};
/* the same sine that keeps its phase through a note (a hybrid's mono restart does not reset its oscillator: retrig_tests'
 * comparison with mono would otherwise be the spike's own phase jump) */
static void sps_note_keep(void *z, float vel)
{
    (void)z;
    (void)vel;
}
static const spike_t SPIKE_SINE_KEEP = {"test/sine-keep", sps_note_keep, sps_chunk, sps_run, 0};

/* the synths's state from new, with the parameters as they are (a knob set before it stays) */
static void reset_keep_par(void)
{
    synth_init(S, par);
    synth_tempo(S, 120.0f);
}

/* n samples of the left output into dst (n a multiple of N) */
static void fill(float *dst, int n, int *fin)
{
    int b, i;
    for (b = 0; b * N < n; b++) {
        block(N, fin);
        for (i = 0; i < N; i++)
            dst[b * N + i] = L[i];
    }
}
/* the frequency of a run, from the zero crossings' two ends (interpolated: a count of whole cycles over 4096 samples
 * is 0.5 %, a fifth of a cent at A4 is 0.03 %) */
static double cross_hz(const float *x, int n)
{
    int i, nc = 0;
    double t0 = 0.0, t1 = 0.0;
    for (i = 1; i < n; i++) {
        if (x[i - 1] < 0.0f && x[i] >= 0.0f) {
            double t = (double)(i - 1) + (double)(-x[i - 1]) / ((double)x[i] - (double)x[i - 1]);
            if (nc == 0)
                t0 = t;
            t1 = t, nc++;
        }
    }
    return nc > 1 && t1 > t0 ? (double)(nc - 1) * (double)SY_SR / (t1 - t0) : 0.0;
}

/* how many samples a voice keeps sounding after its note-off (a cap of 2 s: a spike that never ends one is the
 * failure this reports, not a hang) */
static int release_len(void)
{
    int fin = 1, b, n = 0;
    par[0][TP_R] = 0;                            /* the shortest release the envelope has (1 ms) */
    reset_keep_par();
    synth_note_on(S, 0, 69, 100, 0, 1);
    for (b = 0; b < 16; b++, n += N)
        block(N, &fin);
    synth_note_off(S, 0, 1);
    for (b = 0; b < 2 * 44100 / N && synth_sounding(S, 0, NVOICE); b++, n += N)
        block(N, &fin);
    return synth_sounding(S, 0, NVOICE) ? -1 : n;
}

/* ---- the PM engine (EG_PM, dsp/pm.h; plan docs/superpowers/plans/2026-11-17-pm-pulse-landing.md Task 2) ---- */
/* a hybrid track's sound with its engine byte set to PM and its knobs as `pm epiano`'s frozen bytes (round 1): E2 the
 * ratio's index (1: ratio 1) */
static void pm_track(int t)
{
    sound_default(par[t], EG_HYBRID);
    par[t][TP_ENGINE] = EG_PM;
    par[t][TP_E1] = 64;
    par[t][TP_E2] = 1;
    par[t][TP_E3] = 73;
    par[t][TP_E4] = 82;
    par[t][TP_X1] = 45;
    par[t][TP_A] = 0;
    par[t][TP_D] = 105;
    par[t][TP_S] = 35;
    par[t][TP_R] = 60;
}
static int any_nonzero(const uint8_t *z, int n)
{
    int i;
    for (i = 0; i < n; i++)
        if (z[i])
            return 1;
    return 0;
}
static float max_diff(const float *a, const float *c, int n)
{
    float worst = 0.0f;
    int i;
    for (i = 0; i < n; i++) {
        float d = fabs_f(a[i] - c[i]);
        if (d > worst)
            worst = d;
    }
    return worst;
}
/* how many samples a voice of track 0 keeps sounding after its note-off, the track as it is (R at 0) */
static int release_len_keep(void)
{
    int fin = 1, b, n = 0;
    par[0][TP_R] = 0;
    reset_keep_par();
    synth_note_on(S, 0, 69, 100, 0, 1);
    for (b = 0; b < 16; b++, n += N)
        block(N, &fin);
    synth_note_off(S, 0, 1);
    for (b = 0; b < 2 * 44100 / N && synth_sounding(S, 0, NVOICE); b++, n += N)
        block(N, &fin);
    return synth_sounding(S, 0, NVOICE) ? -1 : n;
}

static void pm_tests(void)
{
    static float a[16384], c[16384];
    static const int NOTE[3] = {33, 69, 105};
    static const double HZ[3] = {55.0, 440.0, 3520.0};
    int fin = 1, b, i, k, n_pm, n_hy;
    char what[200];

    check("ahead: the host's AHEAD_EG is the device's set (eg_meng: the hybrid and PM)", synth_host_ahead_is_meng());

    /* pm_plays: bright 0 is the carrier alone, a sine at the note's pitch */
    for (k = 0; k < 3; k++) {
        double hz, cents;
        reset();
        pm_track(0);
        par[0][TP_E1] = 0;
        par[0][TP_S] = 127;
        reset_keep_par();
        synth_note_on(S, 0, NOTE[k], 100, 0, 1);
        fill(c, 4096, &fin);                     /* (settle: the DC blocker's 5 Hz transient) */
        fill(a, 16384, &fin);
        hz = cross_hz(a, 16384);
        cents = hz > 0.0 ? 1200.0 * log2(hz / HZ[k]) : 1e9;
        snprintf(what, sizeof what, "pm_plays: note %d at bright 0 plays %.3f Hz (%.0f wanted, %.3f cent)", NOTE[k], hz,
                 HZ[k], cents);
        check(what, fin && fabs(cents) <= 0.5);
        synth_all_off(S, -1);
    }
    reset();
    pm_track(0);
    n_pm = release_len_keep();
    reset();
    felt_track(0, 0, VM_POLY);
    n_hy = release_len_keep();
    snprintf(what, sizeof what, "pm_plays: after its release (R 0) the voice ends %d samples in, the hybrid's %d", n_pm,
             n_hy);
    check(what, n_pm > 0 && n_hy > 0 && n_pm <= n_hy + SY_CHUNK && n_pm + SY_CHUNK >= n_hy);

    /* pm_from_hybrid_block: a hybrid note's block, stolen by a PM note, starts PM from zero (never the hybrid's bytes).
     * First the steal: finite, bounded. Then the oracle: the same PM note on a block the hybrid last wrote (its voice
     * ended, then reused) against one on a fresh synth; a block not zeroed for PM (phases, the feedback's last sample,
     * the DC blocker's state from the hybrid's bytes) would part the two by far more than the voice path's few ulps */
    reset();
    synth_limit(S, 1);
    synth_note_on(S, 0, 61, 100, 0, 1);
    for (b = 0; b < 52; b++)                     /* (0.3 s of the hybrid) */
        block(N, &fin);
    check("pm_from_hybrid_block: the hybrid wrote its voice's block", any_nonzero(synth_host_vx(0), 64));
    pm_track(0);
    synth_note_on(S, 0, 67, 100, 0, 2);          /* (the one voice takes it: a steal) */
    fill(c, 8192, &fin);
    {
        float pk = 0.0f;
        for (i = 0; i < 8192; i++)
            if (fabs_f(c[i]) > pk)
                pk = fabs_f(c[i]);
        snprintf(what, sizeof what, "pm_from_hybrid_block: the steal is finite and at most 1.0 (peak %.3f)", (double)pk);
        check(what, fin && pk <= 1.0f && pk > 1e-3f && synth_host_voice_engine(S, 0) == EG_PM);
    }
    synth_all_off(S, -1);
    synth_limit(S, NVOICE);
    reset();
    pm_track(0);
    reset_keep_par();
    synth_note_on(S, 0, 67, 100, 0, 1);
    fill(a, 8192, &fin);
    synth_all_off(S, -1);
    reset();
    synth_limit(S, 1);
    par[0][TP_R] = 0;
    synth_note_on(S, 0, 61, 100, 0, 1);
    for (b = 0; b < 52; b++)
        block(N, &fin);
    synth_note_off(S, 0, 1);
    for (b = 0; b < 400 && synth_sounding(S, 0, NVOICE); b++)
        block(N, &fin);
    pm_track(0);
    synth_note_on(S, 0, 67, 100, 0, 2);          /* (the ended voice, reused: the hybrid's bytes in its block) */
    fill(c, 8192, &fin);
    synth_limit(S, NVOICE);
    snprintf(what, sizeof what, "pm_from_hybrid_block: on the hybrid's old block PM plays as on a fresh one (worst %.3g)",
             (double)max_diff(a, c, 8192));
    check(what, fin && max_diff(a, c, 8192) <= 1e-5f);
    synth_all_off(S, -1);

    /* hybrid_after_pm: a hybrid note on a block PM last wrote is the hybrid's own from its first sample */
    reset();
    synth_note_on(S, 0, 60, 100, 0, 1);
    fill(a, 4096, &fin);
    synth_all_off(S, -1);
    reset();
    synth_limit(S, 1);
    pm_track(0);
    par[0][TP_R] = 0;
    synth_note_on(S, 0, 72, 100, 0, 1);
    for (b = 0; b < 16; b++)
        block(N, &fin);
    synth_note_off(S, 0, 1);
    for (b = 0; b < 400 && synth_sounding(S, 0, NVOICE); b++)
        block(N, &fin);
    sound_default(par[0], EG_HYBRID);
    synth_note_on(S, 0, 60, 100, 0, 2);
    fill(c, 4096, &fin);
    synth_limit(S, NVOICE);
    snprintf(what, sizeof what, "hybrid_after_pm: the hybrid on PM's old block plays its own first 4096 samples (worst %.3g)",
             (double)max_diff(a, c, 4096));
    check(what, fin && !memcmp(a, c, 4096 * sizeof a[0]));
    synth_all_off(S, -1);

    /* tail_keeps_its_engine: a PM note ringing in its release while its track turns to the hybrid (the engine byte and
     * the knobs, as a preset of the other engine leaves them, the envelopes untouched) keeps PM's own knobs: the tail
     * sounds as if nothing had changed, never PM read through the hybrid's tone (64: ratio 7) */
    {
        static float ref[8192];
        int sw;
        for (sw = 0; sw < 2; sw++) {
            reset();
            pm_track(0);
            par[0][TP_R] = 100;                  /* (a long release: the tail rings through the switch) */
            reset_keep_par();
            synth_note_on(S, 0, 57, 100, 0, 1);
            fill(c, 4096, &fin);
            synth_note_off(S, 0, 1);
            fill(c, 1024, &fin);
            if (sw) {
                par[0][TP_ENGINE] = EG_HYBRID;
                par[0][TP_E1] = 0, par[0][TP_E2] = 64, par[0][TP_E3] = 64, par[0][TP_E4] = 64;
                par[0][TP_X1] = 64, par[0][TP_X2] = 64, par[0][TP_X3] = 0, par[0][TP_X4] = 64;
            }
            fill(sw ? c : ref, 8192, &fin);
            synth_all_off(S, -1);
        }
        snprintf(what, sizeof what, "tail_keeps_its_engine: a PM tail through its track's turn to the hybrid (worst %.3g)",
                 (double)max_diff(ref, c, 8192));
        check(what, fin && !memcmp(ref, c, sizeof ref));
    }

    /* pm_ratio_clamp: a saved E2 past the list (a lock, a foreign byte, dsp_hash's 30) plays the last ratio, 7 */
    {
        static const uint8_t E2[4] = {7, 8, 30, 255};
        static float ref[4096];
        int same = 1;
        for (k = 0; k < 4; k++) {
            reset();
            pm_track(0);
            par[0][TP_E2] = E2[k];
            reset_keep_par();
            synth_note_on(S, 0, 57, 100, 0, 1);
            fill(k ? c : ref, 4096, &fin);
            synth_all_off(S, -1);
            if (k)
                same = same && !memcmp(ref, c, sizeof ref);
        }
        check("pm_ratio_clamp: E2 bytes 7, 8, 30 and 255 play ratio 7, the same samples", fin && same);
    }

    /* pm_retrigger: mono, two overlapping notes: each note reaches pm_note once, and the phase runs on (no step). The
     * phases themselves, not only the largest step: the second note's carrier and modulator stand where the first
     * left them plus what note 60 alone advances in the same samples (the control: a fresh voice's block starts at 0,
     * osc_sync), so a restart from 0 fails even where its step would be small */
    {
        uint32_t ic0, im0, ic1, im1, ic_ctl, im_ctl;
        float step;
        reset();
        pm_track(0);
        par[0][TP_VMODE] = VM_MONO;
        reset_keep_par();
        synth_note_on(S, 0, 60, 100, 0, 1);
        fill(c, 4096, &fin);
        ic_ctl = ((const pm_t *)synth_host_vx(0))->ph.i.ic;
        im_ctl = ((const pm_t *)synth_host_vx(0))->ph.i.im;
        synth_all_off(S, -1);

        reset();
        pm_track(0);
        par[0][TP_VMODE] = VM_MONO;
        reset_keep_par();
        synth_host_pm_notes = 0;
        synth_note_on(S, 0, 57, 100, 0, 1);
        fill(a, 4096, &fin);
        ic0 = ((const pm_t *)synth_host_vx(0))->ph.i.ic;
        im0 = ((const pm_t *)synth_host_vx(0))->ph.i.im;
        synth_note_on(S, 0, 60, 100, 0, 2);      /* (the first still held: a mono retrigger) */
        fill(c, 4096, &fin);
        ic1 = ((const pm_t *)synth_host_vx(0))->ph.i.ic;
        im1 = ((const pm_t *)synth_host_vx(0))->ph.i.im;
        step = fabs_f(c[0] - a[4095]);
        for (i = 1; i < 4096; i++)
            if (fabs_f(c[i] - c[i - 1]) > step)
                step = fabs_f(c[i] - c[i - 1]);
        snprintf(what, sizeof what, "pm_retrigger: mono, two notes reach pm_note %u times (2), largest step %.3f (<= 0.5)",
                 (unsigned)synth_host_pm_notes, (double)step);
        check(what, fin && synth_host_pm_notes == 2 && step <= 0.5f && synth_voices_used(S) == 1);
        snprintf(what, sizeof what,
                 "pm_retrigger: the phases run on: carrier %08x = %08x + %08x, modulator %08x = %08x + %08x (the first "
                 "note's own %08x %08x, not 0)",
                 (unsigned)ic1, (unsigned)ic0, (unsigned)ic_ctl, (unsigned)im1, (unsigned)im0, (unsigned)im_ctl,
                 (unsigned)ic0, (unsigned)im0);
        check(what, ic0 != 0u && im0 != 0u && ic1 == ic0 + ic_ctl && im1 == im0 + im_ctl);
        synth_all_off(S, -1);
    }

    /* pm_tie: legato, the sequencer's tie (seq_test t_tie: the next step's on before this one's off): one note
     * reaches pm_note, and the first note's late off leaves the voice held, to another pitch or to the same one; the
     * control, the off with no note after it, releases */
    {
        float held[2], ctl;
        int k;
        for (k = 0; k < 2; k++) {
            reset();
            pm_track(0);
            par[0][TP_VMODE] = VM_LEGATO;
            reset_keep_par();
            synth_host_pm_notes = 0;
            synth_note_on(S, 0, 57, 100, 0, 1);
            fill(a, 4096, &fin);
            synth_note_on(S, 0, k ? 57 : 60, 100, 0, 2);
            synth_note_off(S, 0, 1);
            fill(c, 4096, &fin);
            held[k] = rms_d(c + 3072, 1024) / rms_d(a + 3072, 1024);
            snprintf(what, sizeof what, "pm_tie: legato %s, pm_note %u times (1), the level %.2f of the note's (>= 0.7)",
                     k ? "same note" : "57 to 60", (unsigned)synth_host_pm_notes, (double)held[k]);
            check(what, fin && synth_host_pm_notes == 1 && held[k] >= 0.7f && synth_voices_used(S) == 1);
            synth_all_off(S, -1);
        }
        reset();
        pm_track(0);
        par[0][TP_VMODE] = VM_LEGATO;
        reset_keep_par();
        synth_note_on(S, 0, 57, 100, 0, 1);
        fill(a, 4096, &fin);
        synth_note_off(S, 0, 1);
        fill(c, 4096, &fin);
        ctl = rms_d(c + 3072, 1024) / rms_d(a + 3072, 1024);
        snprintf(what, sizeof what, "pm_tie: the control releases, %.2f of the note's (< 0.5)", (double)ctl);
        check(what, fin && ctl < 0.5f);
        synth_all_off(S, -1);
    }
}

/* ---- the mono retrigger's floor (docs/superpowers/plans/2026-11-24-mono-retrigger-click.md, Task 1) ---- */
/* a note arriving on a mono track while one sounds restarts the amp and filter envelopes from the level they hold; at
 * attack 0 that was back at full within one 16-sample sub-block, a click on every tie. The floor: a
 * restart's attack takes at least RT_FLOOR_S (4 ms), a rise of at most 16 / (0.004 * 44100) = 0.0907 a sub-block */
#define RT_RISE_MAX (16.0f / (0.004f * 44100.0f) * 1.001f)
static void rt_track(const char *preset, int vmode)
{
    reset();
    load_preset(0, preset_k(preset));
    par[0][TP_VMODE] = (uint8_t)vmode;
    reset_keep_par();
}
static int rt_voice(void)                         /* the track's sounding voice */
{
    int vi;
    for (vi = 0; vi < NVOICE; vi++)
        if (synth_host_voice_engine(S, vi) >= 0)
            return vi;
    return -1;
}
/* the largest rise of the voice's amp (flt 0) or filter (flt 1) envelope a 16-sample sub-block, over the 40 sub-blocks
 * after a note-on */
static float rt_rise(int note, uint32_t tag, int flt)
{
    float was, now, most = 0.0f;
    int k, vi, fin = 1;
    synth_note_on(S, 0, note, 100, 0, tag);
    vi = rt_voice();
    was = flt ? synth_host_voice_flt(S, vi) : synth_host_voice_amp(S, vi);
    for (k = 0; k < 40; k++) {
        block(16, &fin);
        now = flt ? synth_host_voice_flt(S, vi) : synth_host_voice_amp(S, vi);
        most = now - was > most ? now - was : most;
        was = now;
    }
    return most;
}
static void retrig_floor_tests(void)
{
    float rise, before, after, lvl;
    char what[128];
    int fin = 1, k, ok, flt;

    /* held: pulse bass mono at its sustains, a second note restarts both attacks: no faster than the floor */
    for (flt = 0; flt < 2; flt++) {
        rt_track("pulse bass", VM_MONO);
        synth_note_on(S, 0, 57, 100, 0, 1);
        for (k = 0; k < 52; k++)
            block(N, &fin);
        rise = rt_rise(60, 2, flt);
        snprintf(what, sizeof what, "retrig_floor: a held voice's restart, its %s envelope rises %.4f a sub-block "
                 "(<= %.4f)", flt ? "filter" : "amp", (double)rise, (double)RT_RISE_MAX);
        check(what, fin && rise <= RT_RISE_MAX);
        synth_all_off(S, -1);
    }

    /* a tie (the note still held) leaves the filter envelope where it is: its re-attack at full was the snap the owner
     * heard on pulse bass (round 2, candidate B); after a release it re-plucks, as a new note does */
    for (k = 0; k < 2; k++) {
        int j, vi;
        float f0;
        rt_track("pulse bass", VM_MONO);
        synth_note_on(S, 0, 57, 100, 0, 1);
        for (j = 0; j < 52; j++)
            block(N, &fin);
        if (k) {
            synth_note_off(S, 0, 1);
            for (j = 0; j < 2; j++)               /* (its release is over in 3) */
                block(N, &fin);
        }
        vi = rt_voice();
        f0 = synth_host_voice_flt(S, vi);
        rise = rt_rise(60, 2, 1);
        lvl = synth_host_voice_flt(S, vi);
        snprintf(what, sizeof what, "retrig_flt: %s, the filter envelope %.3f -> %.3f, rising %.4f a sub-block (%s)",
                 k ? "after a release" : "a tie", (double)f0, (double)lvl, (double)rise,
                 k ? "re-plucks: > 0.02" : "carries on: none");
        check(what, fin && (k ? rise > 0.02f && lvl > f0 : rise == 0.0f && lvl <= f0));
        synth_all_off(S, -1);
    }

    /* Review Focus 1: in the release stage (let go 12 ms before), the restart rises over the floor too */
    rt_track("pulse bass", VM_MONO);
    synth_note_on(S, 0, 57, 100, 0, 1);
    for (k = 0; k < 52; k++)
        block(N, &fin);
    synth_note_off(S, 0, 1);
    for (k = 0; k < 2; k++)
        block(N, &fin);
    rise = rt_rise(60, 2, 0);
    snprintf(what, sizeof what, "retrig_floor: a releasing voice's restart rises %.4f a sub-block (<= %.4f)",
             (double)rise, (double)RT_RISE_MAX);
    check(what, fin && rise <= RT_RISE_MAX);
    synth_all_off(S, -1);

    /* Review Focus 2: three notes 96 samples apart at attack 0: a restart never lowers the level it found */
    rt_track("pulse bass", VM_MONO);
    ok = 1;
    for (k = 0; k < 3; k++) {
        int vi;
        synth_note_on(S, 0, 57 + k, 100, 0, (uint32_t)(10 + k));
        vi = rt_voice();
        before = synth_host_voice_amp(S, vi);
        block(16, &fin);
        after = synth_host_voice_amp(S, vi);
        ok &= after >= before;
        block(80, &fin);
    }
    check("retrig_floor: three quick restarts, each sub-block's level at or above the one before it", fin && ok);
    synth_all_off(S, -1);

    /* Review Focus 3: after a floored restart, silence, then a fresh note at attack 0 is at full within 48 samples */
    for (k = 0; k < 40; k++)
        block(N, &fin);
    synth_note_on(S, 0, 50, 100, 0, 20);
    block(48, &fin);
    lvl = synth_host_voice_amp(S, rt_voice());
    snprintf(what, sizeof what, "retrig_floor: a cold note after it is at %.3f within 48 samples (1.0)", (double)lvl);
    check(what, fin && lvl >= 0.999f);
    synth_all_off(S, -1);

    /* Review Focus 4 (a guard): attack 64, about 100 ms, slower than the floor: the knob's rate stands */
    rt_track("pulse bass", VM_MONO);
    par[0][TP_A] = 64;
    synth_note_on(S, 0, 57, 100, 0, 1);
    for (k = 0; k < 80; k++)
        block(N, &fin);
    rise = rt_rise(60, 2, 0);
    snprintf(what, sizeof what, "retrig_floor: attack 64's restart rises %.4f a sub-block (the knob's 0.0036, not the "
             "floor's)", (double)rise);
    check(what, fin && rise > 0.0030f && rise < 0.0045f);
    synth_all_off(S, -1);
}

/* ---- Play's retrig (landing 7a, spec 4; LOOM befcf7b in our shape) ---- */
/* a fourth mode: mono, every key from zero. The new note starts at once on a second voice while the old one fades over
 * RT_FLOOR_S on the steal fade's ramp (phase 3, fast); a full pool restarts the track's own voice RT_FLOOR_S late
 * (phase 1, fast); a tie keeps the filter envelope. On a sustained sine, so the waveform's own step does not hide the
 * restart's */
#define RG_A2 45                                   /* 110 Hz */
#define RG_E3 52                                   /* 164.81 Hz */
#define RG_RATE (1.0 / (0.004 * 44100.0))            /* the fade's rate a sample (RT_RATE) */
static void rg_track(int t, int vmode)
{
    felt_track(t, 40, vmode);                      /* (the filter off; amp sustain 127) */
    par[t][TP_A] = 95;                             /* ~1 s attack and release (64 is ~100 ms, 127 is 10 s) */
    par[t][TP_R] = 95;
    par[t][TP_FA] = 0;                             /* the filter envelope: a 1 s fall from full */
    par[t][TP_FD] = 95;
    par[t][TP_FS] = 0;
    par[t][TP_FR] = 95;
}
static void rg_begin(void)                         /* a sine on every track, the tracks' knobs as set after it */
{
    reset();
    synth_spike = &SPIKE_SINE_KEEP;
    memset(&sps, 0, sizeof sps);
}
static void rg_end(void)
{
    synth_all_off(S, -1);
    synth_limit(S, NVOICE);
    synth_spike = 0;
}
/* n samples of the left output in 16-sample blocks into dst */
static void rg_run(float *dst, int n, int *fin)
{
    int b, i;
    for (b = 0; b * 16 < n; b++) {
        block(16, fin);
        for (i = 0; i < 16 && b * 16 + i < n; i++)
            dst[b * 16 + i] = L[i];
    }
}
/* the phrase: A2 held about 1.5 s (full sustain), then the second key E3 (second: 0 none; 1 tag 2, a tie) and n
 * samples. out[0] is the last sample before the key; *peak is the old note's level there */
static void rg_phrase(int vmode, int second, float *out, int n, float *peak)
{
    int fin = 1, b, i;
    rg_begin();
    rg_track(0, vmode);
    reset_keep_par();
    synth_note_on(S, 0, RG_A2, 100, 0, 1);
    for (b = 0; b < 258; b++)
        block(N, &fin);
    *peak = 0.0f;
    for (i = 0; i < N; i++)
        *peak = fabs_f(L[i]) > *peak ? fabs_f(L[i]) : *peak;
    out[0] = L[N - 1];
    if (second)
        synth_note_on(S, 0, RG_E3, 100, 0, 2);
    rg_run(out + 1, n, &fin);
    rg_end();
}
static float rg_step(const float *x, int n)        /* the largest sample-to-sample step, x[0] the sample before */
{
    float m = 0.0f;
    int i;
    for (i = 1; i <= n; i++)
        m = fabs_f(x[i] - x[i - 1]) > m ? fabs_f(x[i] - x[i - 1]) : m;
    return m;
}
/* the energy above 8 kHz in the 2 ms windows (88 samples) of x[1..], a one-pole high-pass: 45 §7's measure */
static void rg_hp(const float *x, int windows, double *e)
{
    const double a = 1.0 / (1.0 + 6.2831853 * 8000.0 / 44100.0);
    double y = 0.0;
    int i, w;
    for (w = 0; w < windows; w++) {
        e[w] = 0.0;
        for (i = 0; i < 88; i++) {
            const int k = 1 + w * 88 + i;
            y = a * (y + (double)x[k] - (double)x[k - 1]);
            e[w] += y * y;
        }
    }
}
/* ---- a steal (synth.c voice_take, STEAL_RATE; LOOM fdd5480): the old note fades in 6 ms from full level, sooner from a
 * quieter one (1.5 ms at least), and the note starts as a free voice's, no fade-in. A gate engine's tail, a driven one and
 * a lifted track's may be loud at a low level: 6 ms whole. One voice in the pool, so the second note takes the first's
 * tail ---- */
#define ST_RATE (1.0 / (0.0015 * 44100.0))           /* the shortest fade's rate a sample (STEAL_RATE / STEAL_MIN) */
#define ST_SUBS 17                                   /* 6 ms, in sub-blocks: 264.6 samples */
typedef struct {
    float step, near;                            /* the largest sample step from the key on; up to the note's start */
    float before;                                /* and over the tail's 512 samples before the key */
    float quiet;                                 /* the tail's amp level at the key */
    int start, fadein, fast;                     /* sub-blocks to the note's start; its gain was then under 1; the flag at the key */
} swap_t;
/* e: the engine; ins, k1: Insert 1 and its amount on both notes (k1 < 0: -k1, on the new note's track alone); gate: lofi's STEP; at: the tail's level at the second
 * key; atk: the notes' attack; pool: 1 the note takes the tail, 2 it has a free voice beside it; e2: the tail's engine (on track 1) */
static int swap_lift, swap_send;                 /* synth_lift's word through the run; both tracks' FX I send */
static swap_t swap_run(int e, int e2, int ins, int k1, int gate, float at, int pool, int atk)
{
    swap_t o = {0};
    float was, steps[32] = {0};
    int b, i, t, fin = 1, vi;
    reset();
    for (t = 0; t < 2; t++) {
        sound_default(par[t], t ? e2 : e);
        if (gate && t) {
            par[t][TP_E1] = CF_STEP;
            par[t][TP_E2] = CW_PLS;
            par[t][TP_E3] = 2;
        }
        par[t][TP_S] = 127;
        par[t][TP_A] = (uint8_t)atk;
        par[t][TP_R] = 70;
        par[t][TP_CTYPE] = (uint8_t)(t && k1 < 0 ? CT_OFF : ins);
        par[t][TP_CAMT] = (uint8_t)(k1 < 0 ? -k1 : k1);
        par[t][TP_CTONE] = 127;
        par[t][TP_CMIX] = 127;
        par[t][TP_SEND1] = (uint8_t)swap_send;
    }
    reset_keep_par();
    synth_lift(S, swap_lift);
    synth_limit(S, pool);
    synth_note_on(S, 1, 45, 100, 0, 1);
    for (b = 0; b < 40; b++)
        block(N, &fin);
    synth_note_off(S, 1, 1);
    was = 0.0f;
    for (b = 0; b < 40000 && synth_host_voice_amp(S, 0) > at; b++) {
        block(16, &fin);
        for (i = 0; i < 16; i++) {
            const float d = fabs_f(L[i] - was);
            steps[b % 32] = i && steps[b % 32] > d ? steps[b % 32] : d;
            was = L[i];
        }
    }
    for (b = 0; b < 32; b++)
        o.before = steps[b] > o.before ? steps[b] : o.before;
    o.quiet = synth_host_voice_amp(S, 0);
    synth_note_on(S, 0, 52, 100, 0, 2);
    vi = pool > 1 ? 1 : 0;
    o.fast = synth_host_voice_fast(S, vi);
    o.start = -1;
    for (b = 0; b < 128; b++) {                  /* 46 ms */
        block(16, &fin);
        if (o.start < 0 && synth_host_voice_phase(S, vi) != 1)
            o.start = b;
        o.fadein |= o.start >= 0 && synth_host_voice_sg(S, vi) != 1.0f;
        for (i = 0; i < 16; i++) {
            const float d = fabs_f(L[i] - was);
            o.step = d > o.step ? d : o.step;
            if (o.start < 0 && d > o.near)
                o.near = d;
            was = L[i];
        }
    }
    if (!fin)
        o.step = 1e9f;
    synth_limit(S, NVOICE);
    synth_lift(S, 0);
    par[0][TP_CTYPE] = par[1][TP_CTYPE] = CT_OFF;
    par[0][TP_SEND1] = par[1][TP_SEND1] = 0;
    return o;
}
static void quiet_steal_tests(void)
{
    char what[240];
    for (int e = 0; e < NENGINE; e++) {
        if (!eg_synth(e))
            continue;
        const swap_t q = swap_run(e, e, 0, 0, 0, 0.0099f, 1, 0), f = swap_run(e, e, 0, 0, 0, 0.0099f, 2, 0),
                     l = swap_run(e, e, 0, 0, 0, 0.6f, 1, 0),
                     h = swap_run(e, e, 0, 0, 0, 2.0f, 1, 0);   /* (2: at the key's release, the level whole) */
        snprintf(what, sizeof what, "quiet_steal: engine %d, a tail at %.4f: the note at sub-block %d, at "
                 "%.4f at %d, at %.4f at %d; no fade-in", e, (double)q.quiet, q.start, (double)l.quiet, l.start,
                 (double)h.quiet, h.start);
        check(what, q.start >= 4 && q.start <= 6 && l.start > q.start && l.start < h.start && h.start >= ST_SUBS - 2 &&
                    h.start <= ST_SUBS && !q.fadein && !l.fadein && !h.fadein);
        snprintf(what, sizeof what, "quiet_steal: engine %d, the largest step %.5f, a free voice's %.5f; while the tail "
                 "fades %.5f", e, (double)q.step, (double)f.step, (double)q.near);
        check(what, q.step <= 1.1f * f.step + q.quiet * (float)ST_RATE);
        {   /* (under a slow attack nothing hides the tail's end: no step past its own and the fade's slope) */
            const swap_t w = swap_run(e, e, 0, 0, 0, 0.0099f, 1, 90);
            snprintf(what, sizeof what, "quiet_steal: engine %d, a slow attack: while the tail fades the largest step "
                     "%.6f, its own before %.6f", e, (double)w.near, (double)w.before);
            check(what, !w.fadein && w.near <= 1.02f * w.before + w.quiet * (float)ST_RATE);
        }
    }
    {
        const swap_t q = swap_run(EG_HYBRID, EG_LOFI, 0, 0, 1, 0.005f, 1, 0);
        check("quiet_steal: STEP's tail, full through its gate's release, takes the 6 ms whole", q.fast == 0 && q.start == ST_SUBS && !q.fadein);
    }
    {
        const swap_t q = swap_run(EG_PULSE, EG_PULSE, CT_DRIVE, 127, 0, 0.005f, 1, 0),
                     f = swap_run(EG_PULSE, EG_PULSE, CT_DRIVE, 127, 0, 0.005f, 2, 0);
        snprintf(what, sizeof what, "quiet_steal: through a full drive the tail takes the 6 ms whole (largest step %.5f, a free "
                 "voice's %.5f)", (double)q.step, (double)f.step);
        check(what, q.fast == 0 && q.start == ST_SUBS && !q.fadein);
    }
    for (int c = 0; c < 3; c++) {                /* (behind a lifting master; a lifting FX I, sent to and not) */
        swap_lift = c ? SL_FX1 : SL_MASTER;
        swap_send = c == 1 ? 40 : 0;
        const swap_t q = swap_run(EG_PULSE, EG_PULSE, 0, 0, 0, 0.005f, 1, 0);
        swap_lift = swap_send = 0;
        snprintf(what, sizeof what, "quiet_steal: %s: the note at sub-block %d", c == 0 ? "a lifting master: 6 ms whole" :
                 c == 1 ? "a lifting FX I the track sends to: the same" : "one it does not send to: sooner", q.start);
        check(what, !q.fadein && (c < 2 ? q.fast == 0 && q.start == ST_SUBS : q.fast == 3 && q.start <= 6));
    }
    {   /* (the tail plays its last through the new note's track: a pad's, undriven, under a note on a driven one) */
        const swap_t q = swap_run(EG_PULSE, EG_PULSE, CT_DRIVE, -127, 0, 0.0099f, 1, 0),
                     f = swap_run(EG_PULSE, EG_PULSE, CT_DRIVE, -127, 0, 0.0099f, 2, 0);
        snprintf(what, sizeof what, "quiet_steal: an undriven tail taken by a note through a full drive: the largest step "
                 "%.5f, a free voice's %.5f; while the tail fades %.5f", (double)q.step, (double)f.step, (double)q.near);
        check(what, q.fast == 3 && !q.fadein && q.step <= 1.1f * f.step && q.near < 0.5f * f.step);
    }
}

/* a voice is sounding: its engine reads */
static int rg_on(int vi) { return synth_host_voice_engine(S, vi) >= 0; }
static void retrig_tests(void)
{
    static float rt[1200], mo[1200], po[1200], st[1200], base[1200];
    float peak, peak_m, peak_s, step_r, step_m, step_s, slope;
    double hr[4], hm[4], hs[4];
    int fin = 1, i, k, vi, nv, ok;
    char what[200];

    check("retrig: the Play page's mode is named, the range 0..NVM - 1",
          VM_RETRIG == 3 && tp_info(TP_VMODE, EG_HYBRID)->hi == NVM - 1 &&
              !strcmp(tp_info(TP_VMODE, EG_HYBRID)->names[VM_RETRIG], "retrig"));

    /* (a) no step above mono's but for the fade's slope; the 8 kHz windows for the record */
    rg_phrase(VM_RETRIG, 1, rt, 1024, &peak);
    rg_phrase(VM_MONO, 1, mo, 1024, &peak_m);
    step_r = rg_step(rt, 512);
    step_m = rg_step(mo, 512);
    slope = peak * (float)RG_RATE;
    snprintf(what, sizeof what, "retrig_a: the largest step %.5f, mono's %.5f plus the fade's slope %.5f (old level %.3f)",
             (double)step_r, (double)step_m, (double)slope, (double)peak);
    check(what, fin && peak > 0.1f && step_r <= step_m + slope);
    /* the stolen voice's steal fade, for the record: one voice, a poly note takes it */
    rg_begin();
    rg_track(0, VM_POLY);
    reset_keep_par();
    synth_limit(S, 1);
    synth_note_on(S, 0, RG_A2, 100, 0, 1);
    for (i = 0; i < 258; i++)
        block(N, &fin);
    peak_s = 0.0f;
    for (i = 0; i < N; i++)
        peak_s = fabs_f(L[i]) > peak_s ? fabs_f(L[i]) : peak_s;
    st[0] = L[N - 1];
    synth_note_on(S, 0, RG_E3, 100, 0, 2);
    rg_run(st + 1, 1024, &fin);
    rg_end();
    step_s = rg_step(st, 512);
    rg_hp(rt, 4, hr);
    rg_hp(mo, 4, hm);
    rg_hp(st, 4, hs);
    printf("    retrig: the largest step at the key %.5f; its 8 kHz high-passed 2 ms windows %.3g %.3g %.3g %.3g\n",
           (double)step_r, hr[0], hr[1], hr[2], hr[3]);
    printf("    mono:   the largest step at the key %.5f; its 8 kHz high-passed 2 ms windows %.3g %.3g %.3g %.3g\n",
           (double)step_m, hm[0], hm[1], hm[2], hm[3]);
    printf("    steal:  the largest step at the key %.5f; its 8 kHz high-passed 2 ms windows %.3g %.3g %.3g %.3g\n",
           (double)step_s, hs[0], hs[1], hs[2], hs[3]);

    /* (b) the onset is not delayed: the new note's samples are a poly note's; the old voice's gain falls over
     * RT_FLOOR_S and the voice is free */
    rg_phrase(VM_POLY, 0, base, 256, &peak);
    rg_phrase(VM_POLY, 1, po, 256, &peak);
    rg_phrase(VM_RETRIG, 1, rt, 256, &peak);
    {
        double err = 0.0, np = 0.0;
        /* (sounding: past four times the group's rounding -- synth_render sums at FQ_GRP, half a step a render, so
         * newr's residue of the faded old note, rt less base times g, is up to 2^-(FQ_GRP + 1) twice, 2^-FQ_GRP, where
         * it was ~0 with float sums: the old 1e-7 read that residue as the onset) */
        const double audible = 4.0 / (double)FQ_ONE(FQ_GRP);
        int first_p = -1, first_r = -1;
        for (i = 0; i < 128; i++) {
            const double g = 1.0 - (double)(i + 1) * RG_RATE;
            const double newp = (double)po[1 + i] - (double)base[1 + i];
            const double newr = (double)rt[1 + i] - (double)base[1 + i] * g;
            err = fabs(newp - newr) > err ? fabs(newp - newr) : err;
            np = fabs(newp) > np ? fabs(newp) : np;
            if (first_p < 0 && fabs(newp) > audible)
                first_p = i;
            if (first_r < 0 && fabs(newr) > audible)
                first_r = i;
        }
        snprintf(what, sizeof what, "retrig_b: the new note's samples are a poly note's over 128 (error %.2g of %.2g), "
                 "first sounding at %d and %d", err, np, first_p, first_r);
        check(what, np > 1e-4 && err <= 1e-5 && first_p >= 0 && first_p == first_r);
    }
    {
        int gone = -1, stays = 1, was_old;
        rg_begin();
        rg_track(0, VM_RETRIG);
        reset_keep_par();
        synth_note_on(S, 0, RG_A2, 100, 0, 1);
        for (k = 0; k < 258; k++)
            block(N, &fin);
        was_old = synth_host_mono_voice(S, 0);
        synth_note_on(S, 0, RG_E3, 100, 0, 2);
        nv = synth_host_mono_voice(S, 0);
        ok = nv != was_old && nv >= 0 && rg_on(was_old) && rg_on(nv) && synth_host_voice_phase(S, was_old) == 3 &&
             synth_host_voice_fast(S, was_old) == 1 && synth_host_voice_amp(S, nv) == 0.0f &&
             synth_host_voice_phase(S, nv) == 0 && synth_host_voice_sg(S, nv) == 1.0f;
        check("retrig_b: at the key the old voice fades (phase 3, fast), the new one starts from amp 0, its gain 1", ok);
        for (k = 1; k <= 24; k++) {
            block(16, &fin);
            if (gone < 0 && !rg_on(was_old))
                gone = k;
            if (gone >= 0 && (rg_on(was_old) || synth_host_voice_sg(S, was_old) != 0.0f ||
                              synth_host_voice_phase(S, was_old) != 0 || synth_host_voice_fast(S, was_old) != 0))
                stays = 0;
        }
        snprintf(what, sizeof what, "retrig_b: the old voice's gain reaches 0 and the voice is free after %d sub-blocks "
                 "(<= 13), and stays so; the new note sounds", gone);
        check(what, fin && gone > 0 && gone <= 13 && stays && rg_on(nv) && synth_host_voice_amp(S, nv) > 0.0f);
        /* MOD VIEW's voice for the track is the new note's (its amp level), not the fading one's */
        rg_end();
        rg_begin();
        rg_track(0, VM_RETRIG);
        reset_keep_par();
        synth_mod.trk = 0;
        synth_note_on(S, 0, RG_A2, 100, 0, 1);
        for (k = 0; k < 258; k++)
            block(N, &fin);
        synth_note_on(S, 0, RG_E3, 100, 0, 2);
        block(16, &fin);
        snprintf(what, sizeof what, "retrig_e: MOD VIEW shows the new note (amp level %.3f, the old one's is 1)",
                 (double)synth_mod.alv);
        check(what, synth_mod.alv < 0.5f);
        synth_mod.trk = 0xFF;
        rg_end();
    }

    /* (c) a tie keeps the filter envelope; a key after a release starts it from 0 */
    for (k = 0; k < 2; k++) {
        float f0, f1, f2;
        int stage0;
        rg_begin();
        rg_track(0, VM_RETRIG);
        reset_keep_par();
        synth_note_on(S, 0, RG_A2, 100, 0, 1);
        for (i = 0; i < 17; i++)
            block(N, &fin);
        if (k) {
            synth_note_off(S, 0, 1);
            for (i = 0; i < 4; i++)
                block(N, &fin);
        }
        vi = synth_host_mono_voice(S, 0);
        f0 = synth_host_voice_flt(S, vi);
        stage0 = synth_host_voice_fstage(S, vi);
        synth_note_on(S, 0, RG_E3, 100, 0, 2);
        nv = synth_host_mono_voice(S, 0);
        f1 = synth_host_voice_flt(S, nv);
        block(16, &fin);
        f2 = synth_host_voice_flt(S, nv);
        if (!k)
            snprintf(what, sizeof what, "retrig_c: a tie, the new voice's filter level %.4f is the old one's %.4f (stage %d "
                     "kept, not restarted), then %.4f", (double)f1, (double)f0, synth_host_voice_fstage(S, nv),
                     (double)f2);
        else
            snprintf(what, sizeof what, "retrig_c: after a release the filter starts from 0 (%.4f, was %.4f), then %.4f",
                     (double)f1, (double)f0, (double)f2);
        check(what, fin && nv != vi && (k ? f0 > 0.05f && f1 == 0.0f && f2 > 0.0f && f2 <= RT_RISE_MAX
                                          : f0 > 0.2f && f1 == f0 && synth_host_voice_fstage(S, nv) == stage0 &&
                                            stage0 != 1 && f2 <= f0 && f2 > 0.9f * f0));
        rg_end();
    }

    /* (d) the full pool: three voices, the track's own and two held notes on another track */
    {
        const int pool = 3;
        int notes[3], steals, b, gone, p2, t_other;
        float f0;
        /* d1: a tie's fall and restart on its own voice, ~4 ms late, glided, the filter kept */
        rg_begin();
        rg_track(0, VM_RETRIG);
        rg_track(1, VM_POLY);
        par[0][TP_PORTA] = 60;
        reset_keep_par();
        synth_limit(S, pool);
        synth_note_on(S, 0, RG_A2, 100, 0, 1);
        synth_note_on(S, 1, 60, 100, 0, 11);
        synth_note_on(S, 1, 62, 100, 0, 12);
        for (b = 0; b < 51; b++)
            block(N, &fin);
        vi = synth_host_mono_voice(S, 0);
        for (i = 0; i < pool; i++)
            notes[i] = synth_host_voice_note(S, i);
        f0 = synth_host_voice_flt(S, vi);
        steals = (int)synth_load_steals;
        synth_note_on(S, 0, RG_E3, 100, 0, 2);
        ok = synth_voices_used(S) == pool && synth_host_mono_voice(S, 0) == vi && synth_host_voice_phase(S, vi) == 1 &&
             synth_host_voice_fast(S, vi) == 2;
        for (i = 0; i < pool; i++)
            ok = ok && (i == vi || synth_host_voice_note(S, i) == notes[i]);
        check("retrig_d: a full pool: the track's own voice falls (phase 1, fast, a tie) and no other track's note moves", ok);
        for (gone = 0, p2 = 0, b = 1; b <= 40; b++) {
            block(16, &fin);
            p2 |= synth_host_voice_phase(S, vi) == 2;
            if (!gone && synth_host_voice_phase(S, vi) == 0 && synth_host_voice_note(S, vi) == RG_E3)
                gone = b;
        }
        ok = gone >= 11 && gone <= 14 && !p2;
        snprintf(what, sizeof what, "retrig_d: the new note starts after %d sub-blocks (about 4 ms: 11..14), with no 15 ms "
                 "fade-in (phase 2 seen: %d)", gone, p2);
        check(what, fin && ok);
        for (b = 0; b < 4; b++)
            block(16, &fin);
        ok = 1;
        for (i = 0; i < pool; i++)
            ok = ok && (i == vi || synth_host_voice_note(S, i) == notes[i]);
        check("retrig_d: the other tracks' notes stay, and synth_load_steals does not move",
              ok && (int)synth_load_steals == steals && synth_voices_used(S) == pool);
        rg_end();

        /* the start itself: its gain 1 at once, its glide kept from the old note, last_pitch the new one, the filter */
        rg_begin();
        rg_track(0, VM_RETRIG);
        rg_track(1, VM_POLY);
        par[0][TP_PORTA] = 60;
        reset_keep_par();
        synth_limit(S, pool);
        synth_note_on(S, 0, RG_A2, 100, 0, 1);
        synth_note_on(S, 1, 60, 100, 0, 11);
        synth_note_on(S, 1, 62, 100, 0, 12);
        for (b = 0; b < 51; b++)
            block(N, &fin);
        vi = synth_host_mono_voice(S, 0);
        f0 = synth_host_voice_flt(S, vi);
        synth_note_on(S, 0, RG_E3, 100, 0, 2);
        for (b = 0; b < 40 && !(synth_host_voice_phase(S, vi) == 0 && synth_host_voice_note(S, vi) == RG_E3); b++)
            block(16, &fin);
        {
            const float pc = synth_host_voice_pitch_cur(S, vi), fl = synth_host_voice_flt(S, vi);
            snprintf(what, sizeof what, "retrig_d: its gain %.2f at once, glide kept (pitch %.2f between 45 and 52), "
                     "last pitch %.1f, tie: the filter %.3f of %.3f, stage %d", (double)synth_host_voice_sg(S, vi),
                     (double)pc, (double)synth_host_last_pitch(S, 0), (double)fl, (double)f0,
                     synth_host_voice_fstage(S, vi));
            check(what, fin && synth_host_voice_sg(S, vi) == 1.0f && pc > 45.0f && pc < 51.9f &&
                            synth_host_last_pitch(S, 0) == (float)RG_E3 && synth_host_voice_fast(S, vi) == 0 &&
                            fl <= f0 && fl > 0.9f * f0 && synth_host_voice_fstage(S, vi) != 1);
        }
        rg_end();

        /* d2: a second key during the fall replaces the pending note; the last note-off releases it */
        rg_begin();
        rg_track(0, VM_RETRIG);
        rg_track(1, VM_POLY);
        reset_keep_par();
        synth_limit(S, pool);
        synth_note_on(S, 0, RG_A2, 100, 0, 1);
        synth_note_on(S, 1, 60, 100, 0, 11);
        synth_note_on(S, 1, 62, 100, 0, 12);
        for (b = 0; b < 51; b++)
            block(N, &fin);
        vi = synth_host_mono_voice(S, 0);
        synth_note_on(S, 0, RG_E3, 100, 0, 2);
        for (b = 0; b < 5; b++)
            block(16, &fin);
        ok = synth_host_voice_phase(S, vi) == 1;
        synth_note_on(S, 0, 67, 100, 0, 3);
        for (b = 0; b < 40; b++)
            block(16, &fin);
        ok = ok && synth_host_voice_phase(S, vi) == 0 && synth_host_voice_note(S, vi) == 67 &&
             synth_host_track_owned(S, 0) == 1 && synth_voices_used(S) == pool;
        check("retrig_d: a second key during the fall replaces the pending note: one voice, the second's, plays after it",
              fin && ok);
        synth_note_off(S, 0, 1);
        synth_note_off(S, 0, 2);
        for (b = 0; b < 4; b++)
            block(N, &fin);
        ok = rg_on(vi) && synth_host_voice_fstage(S, vi) != 4;          /* (the earlier keys' offs: still held) */
        synth_note_off(S, 0, 3);
        for (b = 0; b < 400; b++)
            block(N, &fin);
        check("retrig_d: its note-off releases it: nothing of the track sounds after the release",
              ok && synth_host_track_owned(S, 0) == 0 && synth_voices_used(S) == pool - 1);
        rg_end();

        /* a key during its voice's phase 1 (the track's first note on a full pool, a steal) and phase 2 */
        rg_begin();
        rg_track(0, VM_RETRIG);
        rg_track(1, VM_POLY);
        rg_track(2, VM_POLY);
        reset_keep_par();
        synth_limit(S, pool);
        synth_note_on(S, 1, 60, 100, 0, 11);
        synth_note_on(S, 1, 62, 100, 0, 12);
        synth_note_on(S, 2, 64, 100, 0, 21);
        for (b = 0; b < 51; b++)
            block(N, &fin);
        synth_note_on(S, 0, RG_A2, 100, 0, 1);       /* (no voice of its own: it takes the oldest, a steal) */
        vi = synth_host_mono_voice(S, 0);
        for (i = 0; i < pool; i++)
            notes[i] = synth_host_voice_note(S, i);
        ok = synth_host_voice_phase(S, vi) == 1;
        block(16, &fin);
        synth_note_on(S, 0, 55, 100, 0, 2);         /* during phase 1: the pending note is replaced */
        for (b = 0; b < 400 && !(synth_host_voice_phase(S, vi) == 0 && synth_host_voice_amp(S, vi) > 0.0f); b++)
            block(16, &fin);
        ok = ok && synth_host_voice_phase(S, vi) == 0 && synth_host_voice_note(S, vi) == 55;
        check("retrig_d: a key in a steal's phase 1 replaces its pending note (55 sounds)", fin && ok);
        t_other = synth_host_track_owned(S, 1) + synth_host_track_owned(S, 2);
        synth_note_on(S, 0, RG_E3, 100, 0, 3);       /* it sounds: the fallback on the full pool */
        ok = synth_host_mono_voice(S, 0) == vi && synth_host_voice_phase(S, vi) == 1 &&
             synth_host_voice_fast(S, vi) == 2 &&
             synth_host_track_owned(S, 1) + synth_host_track_owned(S, 2) == t_other && synth_host_track_owned(S, 0) == 1;
        for (b = 0; b < 40; b++)
            block(16, &fin);
        ok = ok && synth_host_voice_note(S, vi) == RG_E3 && synth_host_voice_phase(S, vi) == 0 &&
             synth_host_track_owned(S, 0) == 1 &&
             synth_host_track_owned(S, 1) + synth_host_track_owned(S, 2) == t_other;
        check("retrig_d: a key once the steal's note sounds takes no other track's voice: the fallback on its own, E3 sounds", fin && ok);
        synth_note_off(S, 0, 1);
        synth_note_off(S, 0, 2);
        synth_note_off(S, 0, 3);
        for (b = 0; b < 400; b++)
            block(N, &fin);
        check("retrig_d: nothing on the track sounds after the last note-off's release",
              synth_host_track_owned(S, 0) == 0 && synth_host_track_owned(S, 1) + synth_host_track_owned(S, 2) == t_other);
        rg_end();

        /* every voice fading: another track's note takes one as an ordinary steal (no fade-in, its glide from its own
         * track's last pitch, its filter from 0). limit 1: the fallback voice; limit 2: a retrig fade (phase 3) */
        for (k = 1; k <= 2; k++) {
            float fl, pc;
            rg_begin();
            rg_track(0, VM_RETRIG);
            rg_track(1, VM_POLY);
            par[1][TP_R] = 0;
            par[1][TP_FA] = 95;                       /* (a slow filter attack: its start from 0 shows) */
            par[1][TP_FD] = 95;
            par[1][TP_PORTA] = 60;
            reset_keep_par();
            synth_limit(S, k);
            synth_note_on(S, 1, 40, 100, 0, 11);       /* (T2's last pitch 40, then gone) */
            synth_note_off(S, 1, 11);
            for (b = 0; b < 40; b++)
                block(N, &fin);
            synth_note_on(S, 0, RG_A2, 100, 0, 1);
            for (b = 0; b < 51; b++)
                block(N, &fin);
            synth_note_on(S, 0, RG_E3, 100, 0, 2);     /* (k 2: a free voice, so a fade; k 1: the fallback) */
            if (k == 2) {
                block(80, &fin);
                synth_note_on(S, 0, 67, 100, 0, 3);    /* (no free voice now: the fallback on the new voice) */
            }
            ok = synth_voices_used(S) == k;
            for (i = 0; i < k; i++)
                ok = ok && synth_host_voice_phase(S, i) != 0;
            check("retrig_d: every voice fading (a fade and a fallback, or a fallback)", ok);
            synth_note_on(S, 1, 70, 100, 0, 12);
            vi = synth_host_mono_voice(S, 1);
            for (i = 0, nv = -1; i < k; i++)
                nv = synth_host_voice_trk(S, i) == 1 ? i : nv;
            ok = nv >= 0 && synth_host_voice_phase(S, nv) == 1 && synth_host_voice_fast(S, nv) == 3;
            check("retrig_d: another track's note takes one as an ordinary steal (phase 1, fast a steal's)", ok);
            for (b = 0; b < 120 && synth_host_voice_note(S, nv) != 70; b++)
                block(16, &fin);
            ok = b <= ST_SUBS + 1 && synth_host_voice_phase(S, nv) == 0 && synth_host_voice_sg(S, nv) == 1.0f &&
                 synth_host_voice_fast(S, nv) == 0;
            pc = synth_host_voice_pitch_cur(S, nv);
            fl = synth_host_voice_flt(S, nv);
            snprintf(what, sizeof what, "retrig_d: k %d, it starts at full gain, no glide from the retrig "
                     "track's note (pitch %.2f, an ordinary steal's), its filter envelope starts from 0 (%.4f)", k, (double)pc,
                     (double)fl);
            check(what, fin && ok && pc == 70.0f && fl < 0.05f);
            rg_end();
        }
    }

    /* (e) keys within a fade */
    rg_begin();
    rg_track(0, VM_RETRIG);
    reset_keep_par();
    synth_note_on(S, 0, RG_A2, 100, 0, 1);
    for (k = 0; k < 258; k++)
        block(N, &fin);
    synth_note_on(S, 0, RG_E3, 100, 0, 2);
    {
        const int v0 = 0, v1 = synth_host_mono_voice(S, 0);
        float sg0;
        block(88, &fin);                              /* 2 ms */
        sg0 = synth_host_voice_sg(S, v0);
        synth_note_on(S, 0, 67, 100, 0, 3);
        nv = synth_host_mono_voice(S, 0);
        ok = nv != v0 && nv != v1 && synth_host_voice_phase(S, v0) == 3 && synth_host_voice_phase(S, v1) == 3 &&
             synth_voices_used(S) == 3;
        block(16, &fin);
        ok = ok && synth_host_voice_sg(S, v0) < sg0 && synth_host_voice_sg(S, v0) > 0.0f;
        check("retrig_e: a second key 2 ms after the first leaves the first fade running and takes a third voice", fin && ok);
        synth_note_off(S, 0, 1);
        block(16, &fin);
        check("retrig_e: a note-off for the first key does not reach its fading voice",
              synth_host_voice_fstage(S, v0) != 4 && synth_host_voice_phase(S, v0) != 0);
    }
    rg_end();
    rg_begin();
    rg_track(0, VM_RETRIG);
    reset_keep_par();
    synth_note_on(S, 0, RG_A2, 100, 0, 1);
    for (k = 0; k < 258; k++)
        block(N, &fin);
    synth_note_on(S, 0, RG_E3, 100, 0, 2);
    synth_note_on(S, 0, 67, 100, 0, 3);              /* the same tick: the unheard second voice restarts in place */
    nv = synth_host_mono_voice(S, 0);
    block(16, &fin);
    check("retrig_e: two keys in the same tick take one voice (the second restarts the unheard first in place)",
          fin && synth_voices_used(S) == 2 && synth_host_voice_note(S, nv) == 67 && synth_host_voice_phase(S, 0) == 3);
    rg_end();
}

/* ---- PM's index on a re-strike (the mono retrigger plan, Task 2) ---- */
/* a mono restart used to snap the index from where its fall had taken it back to the knob's at the next chunk
 * boundary, one step; pm_restrike ramps it across the chunk instead: 8-sample pieces, each moving it an
 * eighth of the way, the first at the old index. A note (pm_note) still snaps, as before */
static void pm_restrike_tests(void)
{
    static const float x[4] = {64.0f, 64.0f, 0.0f, 0.0f};
    float out[64], fallen, full, was, most = 0.0f;
    pm_t z;
    int k, ok = 1;
    char what[160];
    memset(&z, 0, sizeof z);
    pm_note(&z, 0.8f);
    pm_ctl(PM_INT, &z, 0.5f, 0.5f, 1.0f, 0.3f, x, 110.0f, 64);
    full = z.I;
    pm_run(&z, out, 64);
    for (k = 0; k < 60; k++) {                    /* the fall: 60 chunks */
        pm_ctl(PM_INT, &z, 0.5f, 0.5f, 1.0f, 0.3f, x, 110.0f, 64);
        pm_run(&z, out, 64);
    }
    fallen = z.I;
    pm_restrike(&z, 0.8f);
    pm_ctl(PM_INT, &z, 0.5f, 0.5f, 1.0f, 0.3f, x, 110.0f, 64);
    ok &= z.I == fallen;                          /* the chunk starts where the index was */
    was = z.I;
    for (k = 0; k < 8; k++) {
        pm_run(&z, out + 8 * k, 8);
        most = fabsf(z.I - was) > most ? fabsf(z.I - was) : most;
        was = z.I;
    }
    snprintf(what, sizeof what, "pm_restrike: from the fallen %.3f to the knob's %.3f across the chunk, %.4f at most a "
             "piece (<= %.4f), at it by the end", (double)fallen, (double)full, (double)most,
             (double)((full - fallen) / 8.0f * 1.001f));
    check(what, ok && full - fallen > 0.05f && most <= (full - fallen) / 8.0f * 1.001f && fabsf(z.I - full) < 1e-4f);
    /* the next chunk is an ordinary one: no ramp left over */
    pm_ctl(PM_INT, &z, 0.5f, 0.5f, 1.0f, 0.3f, x, 110.0f, 64);
    check("pm_restrike: the chunk after it has no ramp (I_step 0)", z.I_step == 0.0f);
    /* a note still snaps */
    for (k = 0; k < 60; k++) {
        pm_ctl(PM_INT, &z, 0.5f, 0.5f, 1.0f, 0.3f, x, 110.0f, 64);
        pm_run(&z, out, 64);
    }
    pm_note(&z, 0.8f);
    pm_ctl(PM_INT, &z, 0.5f, 0.5f, 1.0f, 0.3f, x, 110.0f, 64);
    check("pm_restrike: a note (pm_note) still snaps to the knob's index", fabsf(z.I - full) < 1e-6f);
    /* the voice: e-bass mono, a second note while the first sounds is a re-strike; a note from silence is not */
    {
        float buf[4096];
        int fin = 1;
        rt_track("e-bass", VM_MONO);
        synth_host_pm_notes = synth_host_pm_restrikes = 0;
        synth_note_on(S, 0, 45, 100, 0, 1);
        fill(buf, 4096, &fin);
        synth_note_on(S, 0, 48, 100, 0, 2);
        fill(buf, 4096, &fin);
        snprintf(what, sizeof what, "pm_restrike: e-bass mono, two notes overlapping: %u notes (2), %u re-strikes (1)",
                 (unsigned)synth_host_pm_notes, (unsigned)synth_host_pm_restrikes);
        check(what, fin && synth_host_pm_notes == 2 && synth_host_pm_restrikes == 1);
        synth_all_off(S, -1);

        /* two notes at once on a mono track (a step's chord): the second restarts a voice whose cold start has not
         * reached the engine yet, so the engine sees one note, still a cold one (no ramp from the block's old index) */
        rt_track("e-bass", VM_MONO);
        synth_host_pm_notes = synth_host_pm_restrikes = 0;
        synth_note_on(S, 0, 45, 100, 0, 1);
        synth_note_on(S, 0, 48, 100, 0, 2);
        fill(buf, 4096, &fin);
        snprintf(what, sizeof what, "pm_restrike: e-bass mono, two notes at once: %u notes (1), %u re-strikes (0)",
                 (unsigned)synth_host_pm_notes, (unsigned)synth_host_pm_restrikes);
        check(what, fin && synth_host_pm_notes == 1 && synth_host_pm_restrikes == 0);
        synth_all_off(S, -1);
    }
}

/* ---- the pulse engine (EG_PULSE, dsp/pulse.h; the landing plan's Task 3) ---- */
/* the frequency of a run near f0, from its fundamental's phase: the run demodulated at f0 in blocks of 2048, and the
 * phase's slope from block to block. (Zero crossings cannot see a naive pulse at 3,520 Hz width 0.05: its high part is
 * 0.63 of a sample, so some periods hold no high sample at all and a crossing is missed; the fundamental is still
 * there, at its pitch). share, when given: the fundamental's power over the run's AC power, so a caller can say the
 * pitch was read off a fundamental that is there */
static double demod_hz(const float *x, int n, double f0, double *share)
{
    int nb = n / 2048, b, i;
    double ph0 = 0.0, prev = 0.0, unwrap = 0.0, slope, fund = 0.0, sum = 0.0, sq = 0.0;
    for (b = 0; b < nb; b++) {
        double re = 0.0, im = 0.0, ph, amp;
        for (i = 0; i < 2048; i++) {
            double w = 2.0 * 3.14159265358979 * f0 * (double)(b * 2048 + i) / (double)SY_SR;
            re += (double)x[b * 2048 + i] * cos(w);
            im -= (double)x[b * 2048 + i] * sin(w);
            sum += (double)x[b * 2048 + i];
            sq += (double)x[b * 2048 + i] * (double)x[b * 2048 + i];
        }
        amp = 2.0 * sqrt(re * re + im * im) / 2048.0;
        fund += 0.5 * amp * amp;                 /* (a sine of amplitude amp holds amp^2 / 2 of power) */
        ph = atan2(im, re);
        if (b == 0)
            ph0 = prev = ph;
        else {
            double d = ph - prev;
            while (d > 3.14159265358979)
                d -= 2.0 * 3.14159265358979;
            while (d < -3.14159265358979)
                d += 2.0 * 3.14159265358979;
            unwrap += d;
            prev = ph;
        }
    }
    (void)ph0;
    if (share) {                                     /* the fundamental's share of the run's AC power */
        double ac = sq / (double)(nb * 2048) - (sum / (double)(nb * 2048)) * (sum / (double)(nb * 2048));
        *share = ac > 0.0 ? (fund / (double)nb) / ac : 0.0;
    }
    slope = unwrap / (double)(nb - 1);               /* radians a block */
    return f0 + slope * (double)SY_SR / (2.0 * 3.14159265358979 * 2048.0);
}
static void pulse_track(int t, int e1)
{
    int k;
    sound_default(par[t], EG_HYBRID);
    par[t][TP_ENGINE] = EG_PULSE;
    par[t][TP_E1] = (uint8_t)e1;
    for (k = 1; k < 4; k++)                      /* (a pulse track's E2..E4 and X page as choosing the engine leaves
                                                  * them, 0: the hybrid's bytes would be the pad's detune and voices) */
        par[t][TP_E1 + k] = 0;
    for (k = 0; k < 4; k++)
        par[t][TP_X1 + k] = 0;
    par[t][TP_FTYPE] = FT_DYNAMIC;               /* (the filter off: the edges themselves cross zero) */
    par[t][TP_S] = 127;
}
static void pulse_tests(void)
{
    static float a[16384], c[16384];
    static const int NOTE[3] = {33, 69, 105};
    static const double HZ[3] = {55.0, 440.0, 3520.0};
    static const int WIDTH[2] = {0, 127};        /* (E1: 0.5, a square; 0.05, the narrowest) */
    int fin = 1, b, k, w, n_pu, n_hy;
    char what[200];

    check("ahead: the host's AHEAD_EG is the device's set (eg_meng: the hybrid, PM, the pulse, lofi, frames)",
          synth_host_ahead_is_meng() && eg_meng(EG_PULSE));
    /* pulse_plays: the note's pitch at either end of the width */
    for (w = 0; w < 2; w++)
        for (k = 0; k < 3; k++) {
            double hz, cents, share;
            reset();
            pulse_track(0, WIDTH[w]);
            reset_keep_par();
            synth_note_on(S, 0, NOTE[k], 100, 0, 1);
            fill(c, 4096, &fin);
            fill(a, 16384, &fin);
            hz = demod_hz(a, 16384, HZ[k], &share);
            cents = hz > 0.0 ? 1200.0 * log2(hz / HZ[k]) : 1e9;
            /* (and the fundamental at the strength a pulse of that width holds, 2 sin^2(pi d) / (pi^2 d (1 - d)) of
             * its AC power: 8 / pi^2 = 0.811 for the square, 0.104 at 0.05, within 5 %: a pitch read off leakage or
             * another note's partial has no such share) */
            double d = w ? 0.05 : 0.5, sd = sin(3.14159265358979 * d);
            double want = 2.0 * sd * sd / (3.14159265358979 * 3.14159265358979 * d * (1.0 - d));
            snprintf(what, sizeof what,
                     "pulse_plays: note %d, width %s plays %.3f Hz (%.0f wanted, %.3f cent), the fundamental %.3f of the "
                     "power (%.3f)",
                     NOTE[k], w ? "0.05" : "0.5", hz, HZ[k], cents, share, want);
            check(what, fin && fabs(cents) <= 0.5 && fabs(share / want - 1.0) <= 0.05);
            synth_all_off(S, -1);
        }
    reset();
    pulse_track(0, 0);
    n_pu = release_len_keep();
    reset();
    felt_track(0, 0, VM_POLY);
    n_hy = release_len_keep();
    snprintf(what, sizeof what, "pulse_plays: after its release (R 0) the voice ends %d samples in, the hybrid's %d", n_pu,
             n_hy);
    check(what, n_pu > 0 && n_hy > 0 && n_pu <= n_hy + SY_CHUNK && n_pu + SY_CHUNK >= n_hy);

    /* pulse_from_hybrid_block: as PM's, a stolen hybrid block starts the pulse from zero */
    reset();
    synth_limit(S, 1);
    synth_note_on(S, 0, 61, 100, 0, 1);
    for (b = 0; b < 52; b++)
        block(N, &fin);
    check("pulse_from_hybrid_block: the hybrid wrote its voice's block", any_nonzero(synth_host_vx(0), 64));
    pulse_track(0, 40);
    par[0][TP_FTYPE] = FT_LP24;
    synth_note_on(S, 0, 67, 100, 0, 2);
    fill(c, 8192, &fin);
    {
        float pk = 0.0f;
        int i;
        for (i = 0; i < 8192; i++)
            if (fabs_f(c[i]) > pk)
                pk = fabs_f(c[i]);
        snprintf(what, sizeof what, "pulse_from_hybrid_block: the steal is finite and at most 1.0 (peak %.3f)", (double)pk);
        check(what, fin && pk <= 1.0f && pk > 1e-3f && synth_host_voice_engine(S, 0) == EG_PULSE);
    }
    synth_all_off(S, -1);
    synth_limit(S, NVOICE);
    reset();
    pulse_track(0, 40);
    par[0][TP_FTYPE] = FT_LP24;
    reset_keep_par();
    synth_note_on(S, 0, 67, 100, 0, 1);
    fill(a, 8192, &fin);
    synth_all_off(S, -1);
    reset();
    synth_limit(S, 1);
    par[0][TP_R] = 0;
    synth_note_on(S, 0, 61, 100, 0, 1);
    for (b = 0; b < 52; b++)
        block(N, &fin);
    synth_note_off(S, 0, 1);
    for (b = 0; b < 400 && synth_sounding(S, 0, NVOICE); b++)
        block(N, &fin);
    pulse_track(0, 40);
    par[0][TP_FTYPE] = FT_LP24;
    synth_note_on(S, 0, 67, 100, 0, 2);
    fill(c, 8192, &fin);
    synth_limit(S, NVOICE);
    snprintf(what, sizeof what, "pulse_from_hybrid_block: on the hybrid's old block the pulse plays as on a fresh one (worst %.3g)",
             (double)max_diff(a, c, 8192));
    check(what, fin && max_diff(a, c, 8192) <= 1e-5f);
    synth_all_off(S, -1);

    /* hybrid_after_pulse: a hybrid note on a block the pulse last wrote is the hybrid's own from its first sample */
    reset();
    synth_note_on(S, 0, 60, 100, 0, 1);
    fill(a, 4096, &fin);
    synth_all_off(S, -1);
    reset();
    synth_limit(S, 1);
    pulse_track(0, 40);
    par[0][TP_R] = 0;
    synth_note_on(S, 0, 72, 100, 0, 1);
    for (b = 0; b < 16; b++)
        block(N, &fin);
    synth_note_off(S, 0, 1);
    for (b = 0; b < 400 && synth_sounding(S, 0, NVOICE); b++)
        block(N, &fin);
    sound_default(par[0], EG_HYBRID);
    synth_note_on(S, 0, 60, 100, 0, 2);
    fill(c, 4096, &fin);
    synth_limit(S, NVOICE);
    snprintf(what, sizeof what, "hybrid_after_pulse: the hybrid on the pulse's old block plays its own first 4096 samples (worst %.3g)",
             (double)max_diff(a, c, 4096));
    check(what, fin && !memcmp(a, c, 4096 * sizeof a[0]));
    synth_all_off(S, -1);
}

/* ---- the pulse grows into the pad (docs/superpowers/plans/2026-11-18-pulse-pad.md Task 2; spec
 * docs/superpowers/specs/2026-11-18-pulse-pad-design.md §4-§5): every new knob at 0 is today's loop, the stack's osc 1
 * keeps today's phase, the others are seeded ---- */
static const pulse_pad_t *pad_of(int vi) { return (const pulse_pad_t *)synth_host_vx(vi); }
static int pad_plain(int vi) { return pad_of(vi)->plain; }   /* osc 1 alone: every new knob at 0 */
static void pad_track(int t, int e1, int detune, int voices)
{
    pulse_track(t, e1);
    par[t][TP_E2] = (uint8_t)detune;
    par[t][TP_E3] = (uint8_t)(voices - 1);
}
static float largest_step(const float *x, int a, int b)
{
    float m = 0.0f;
    int i;
    for (i = a + 1; i < b; i++)
        if (fabs_f(x[i] - x[i - 1]) > m)
            m = fabs_f(x[i] - x[i - 1]);
    return m;
}
static double pad_rms(const float *x, int n)
{
    double e = 0.0;
    int i;
    for (i = 0; i < n; i++)
        e += (double)x[i] * (double)x[i];
    return sqrt(e / (double)n);
}
static void pulse_pad_tests(void)
{
    static float a[44032], c[44032];
    static const int NOTE[3] = {33, 69, 105};
    static const double HZ[3] = {55.0, 440.0, 3520.0};
    int fin = 1, n, k, i, b;
    char what[200];

    { /* pad_ratio: 2^(cents/1200) without libm, within 0.01 cent over +-50 */
        double worst = 0.0;
        float cc;
        for (cc = -50.0f; cc <= 50.0f; cc += 0.5f) {
            double err = fabs(1200.0 * log2((double)pulse_cents_ratio(cc)) - (double)cc);
            if (err > worst)
                worst = err;
        }
        snprintf(what, sizeof what, "pad_ratio: within 0.01 cent over +-50 (worst %.5f)", worst);
        check(what, worst <= 0.01);
    }
    for (n = 1; n <= PULSE_NSTACK; n++) { /* pad_offsets: osc 1 at 0, the rest in pairs, an even n's odd one at +1 */
        const float *const s = PULSE_PLACE_AT(n);
        int ok = 1, j, plus1 = 0, sum_ok;
        double sum = 0.0;
        ok = s[0] == 0.0f;
        for (k = 0; k < n; k++) {
            ok &= s[k] >= -1.0f && s[k] <= 1.0f;
            plus1 += s[k] == 1.0f;
            sum += (double)s[k];
            for (j = 0; j < k; j++)
                ok &= s[j] != s[k];
        }
        sum_ok = n & 1 ? fabs(sum) < 1e-6 : fabs(sum - 1.0) < 1e-6 && plus1 == 1;
        snprintf(what, sizeof what, "pad_offsets: n %d: s[0] 0, distinct, in [-1,1], pairs (sum %.3f)", n, sum);
        check(what, ok && sum_ok);
    }
    for (n = 1; n <= PULSE_NSTACK; n += 2) /* pad_pitch: E2 0, the stack at the note */
        for (k = 0; k < 3; k++) {
            double hz, cents, share;
            reset();
            pad_track(0, 0, 0, n);
            reset_keep_par();
            synth_note_on(S, 0, NOTE[k], 100, 0, 1);
            fill(c, 4096, &fin);
            fill(a, 16384, &fin);
            hz = demod_hz(a, 16384, HZ[k], &share);
            cents = hz > 0.0 ? 1200.0 * log2(hz / HZ[k]) : 1e9;
            {   /* (E2 0: every oscillator on osc 1's own step, exactly; the demodulator reads the sum, whose fundamental
                 * the seeded phases partly cancel: at 55 Hz its leakage then reads up to ~0.6 cent, so 1 there) */
                const pulse_pad_t *g = pad_of(0);
                int same = 1, j;
                for (j = 1; j < n; j++)
                    same &= g->inc[j] == g->z.inc_i;
                snprintf(what, sizeof what,
                         "pad_pitch: %d voices, note %d plays %.3f Hz (%.3f cent), the fundamental %.3f of the power "
                         "(>= 0.05), steps %s",
                         n, NOTE[k], hz, cents, share, same ? "osc 1's" : "DIFFER");
                /* (the share as the seeded phases leave the sum: 0.81 for one voice, 0.18, 0.07 and 0.47 for 3, 5 and 7;
                 * the floor says the pitch is read off a fundamental that is there, not off leakage) */
                check(what, fin && same && fabs(cents) <= (k ? 0.5 : 1.0) && share >= 0.05);
            }
            synth_all_off(S, -1);
        }
    { /* pad_level: 1..7 voices at E2 64, lp24 open: each within 1 dB of one voice */
        double r1 = 0.0;
        for (n = 1; n <= PULSE_NSTACK; n++) {
            double r, dbv;
            reset();
            pad_track(0, 0, 64, n);
            par[0][TP_FTYPE] = FT_LP24;
            par[0][TP_CUT] = 127;
            reset_keep_par();
            synth_note_on(S, 0, 57, 100, 0, 1);
            fill(c, 4096, &fin);
            fill(a, 44032, &fin);
            r = pad_rms(a, 44032);
            if (n == 1)
                r1 = r;
            dbv = 20.0 * log10(r / r1);
            snprintf(what, sizeof what, "pad_level: %d voices at %.2f dB of one (RMS %.4f)", n, dbv, r);
            check(what, fin && r > 1e-3 && fabs(dbv) <= 1.0);
            synth_all_off(S, -1);
        }
    }
    { /* pad_seeded: the same render twice is the same; seven seeded phases are not seven times one pulse */
        reset();
        pad_track(0, 0, 0, 7);
        reset_keep_par();
        synth_note_on(S, 0, 57, 100, 0, 1);
        fill(a, 8192, &fin);
        synth_all_off(S, -1);
        reset();
        pad_track(0, 0, 0, 7);
        reset_keep_par();
        synth_note_on(S, 0, 57, 100, 0, 1);
        fill(c, 8192, &fin);
        synth_all_off(S, -1);
        check("pad_seeded: two renders are bit-equal", fin && !memcmp(a, c, 8192 * sizeof a[0]));
        reset();
        pad_track(0, 0, 0, 1);
        reset_keep_par();
        synth_note_on(S, 0, 57, 100, 0, 1);
        fill(c, 8192, &fin);
        synth_all_off(S, -1);
        for (i = 0; i < 8192; i++)
            c[i] *= 2.64575131f;                     /* (seven in phase at 1/sqrt 7 each) */
        snprintf(what, sizeof what, "pad_seeded: seven seeded voices are not seven in phase (worst %.3f)",
                 (double)max_diff(a, c, 8192));
        check(what, max_diff(a, c, 8192) > 0.1f);
    }
    { /* pad_back_to_zero: unison 7 to all-zero mid-note: no step past what either loop makes, osc 1's phase whole */
        float before, after, sw;
        uint32_t inc, p;
        reset();
        pad_track(0, 0, 40, 7);
        reset_keep_par();
        synth_note_on(S, 0, 57, 100, 0, 1);
        fill(a, 8192, &fin);
        check("pad_back_to_zero: the stack sounds", !pad_plain(0));
        par[0][TP_E2] = 0;
        par[0][TP_E3] = 0;
        fill(c, 8192, &fin);
        check("pad_back_to_zero: osc 1 alone again", pad_plain(0));
        inc = pad_of(0)->z.inc_i;
        p = pad_of(0)->z.ph.i.p;
        before = largest_step(a, 0, 8192);
        after = largest_step(c, 0, 8192);
        sw = fabs_f(c[0] - a[8191]);
        for (i = 1; i < SY_CHUNK * 2 && i < 8192; i++)
            if (fabs_f(c[i] - c[i - 1]) > sw)
                sw = fabs_f(c[i] - c[i - 1]);
        snprintf(what, sizeof what, "pad_back_to_zero: the switch's step %.3f within the loops' own (%.3f, %.3f)",
                 (double)sw, (double)before, (double)after);
        check(what, fin && sw <= (before > after ? before : after) + 1e-6f);
        snprintf(what, sizeof what, "pad_back_to_zero: osc 1's phase is 16384 steps whole (%08x, %08x)", (unsigned)p,
                 (unsigned)(inc * 16384u));
        check(what, p == inc * 16384u);
        synth_all_off(S, -1);
    }
    { /* pad_from_other_block: a hybrid block stolen into the pad plays as a fresh one, from zero */
        reset();
        pad_track(0, 40, 50, 5);
        par[0][TP_FTYPE] = FT_LP24;
        reset_keep_par();
        synth_note_on(S, 0, 67, 100, 0, 1);
        fill(a, 8192, &fin);
        synth_all_off(S, -1);
        reset();
        synth_limit(S, 1);
        par[0][TP_R] = 0;
        synth_note_on(S, 0, 61, 100, 0, 1);
        for (b = 0; b < 52; b++)
            block(N, &fin);
        synth_note_off(S, 0, 1);
        for (b = 0; b < 400 && synth_sounding(S, 0, NVOICE); b++)
            block(N, &fin);
        pad_track(0, 40, 50, 5);
        par[0][TP_FTYPE] = FT_LP24;
        synth_note_on(S, 0, 67, 100, 0, 2);
        fill(c, 8192, &fin);
        synth_limit(S, NVOICE);
        snprintf(what, sizeof what, "pad_from_other_block: on the hybrid's old block the pad plays as on a fresh one (worst %.3g)",
                 (double)max_diff(a, c, 8192));
        check(what, fin && max_diff(a, c, 8192) <= 1e-5f && pad_of(0)->live == 0x1Eu);
        synth_all_off(S, -1);
    }
    { /* pad_mono_retrigger: mono, the same note again: every phase runs on, nothing re-seeded */
        uint16_t live;
        uint32_t inc;
        reset();
        pad_track(0, 0, 30, 7);
        par[0][TP_VMODE] = VM_MONO;
        par[0][TP_FTYPE] = FT_DYNAMIC;
        reset_keep_par();
        synth_note_on(S, 0, 57, 100, 0, 1);
        fill(a, 4096, &fin);
        live = pad_of(0)->live;
        synth_note_off(S, 0, 1);
        synth_note_on(S, 0, 57, 100, 0, 2);
        fill(a, 4096, &fin);
        inc = pad_of(0)->z.inc_i;
        snprintf(what, sizeof what, "pad_mono_retrigger: osc 1 ran on (%08x), the seeds kept (%04x)",
                 (unsigned)pad_of(0)->z.ph.i.p, (unsigned)pad_of(0)->live);
        check(what, fin && pad_of(0)->z.ph.i.p == inc * 8192u && pad_of(0)->live == live && live == 0x7Eu &&
                        synth_voices_used(S) == 1);
        synth_all_off(S, -1);
    }
    { /* pad_lfo_detune: E2's byte 0, an LFO on E2: one oscillator is osc 1 alone all along, with no step past its own */
        int plain = 1;
        float lim;
        reset();
        pad_track(0, 0, 0, 1);
        par[0][TP_LTYPE] = LT_WAVE;
        par[0][TP_LDEST] = LD_SYNTH;
        par[0][TP_LX] = 1;
        par[0][TP_LAMT] = 127;
        par[0][TP_LSPEED] = 100;                     /* (free, a few Hz) */
        reset_keep_par();
        synth_note_on(S, 0, 57, 100, 0, 1);
        for (b = 0; b * N < 44032; b++) {
            block(N, &fin);
            for (i = 0; i < N; i++)
                a[b * N + i] = L[i];
            plain &= pad_plain(0);
        }
        reset();
        pulse_track(0, 0);
        reset_keep_par();
        synth_note_on(S, 0, 57, 100, 0, 1);
        fill(c, 44032, &fin);
        lim = largest_step(c, 0, 44032);
        snprintf(what, sizeof what, "pad_lfo_detune: osc 1 alone %d; the largest step %.3f (the LFO off: %.3f)", plain,
                 (double)largest_step(a, 0, 44032), (double)lim);
        check(what, fin && plain && largest_step(a, 0, 44032) <= lim + 1e-6f);
        synth_all_off(S, -1);
    }
}

/* ---- the pulse pad's spread (the plan's Task 3, as the owner's blind round of 2026-11-18 settled it): E4 places each
 * voice in the image by its slot, a mono voice panned; the engine's samples are E4 0's ---- */
static void pad_lr(float *l, float *r, int n, int *fin)
{
    int b, i;
    for (b = 0; b * N < n; b++) {
        block(N, fin);
        for (i = 0; i < N; i++) {
            l[b * N + i] = L[i];
            r[b * N + i] = R[i];
        }
    }
}
static void pulse_spread_tests(void)
{
    static float a[16384], c[16384], d[16384], e[16384];
    static const uint8_t CH[4] = {48, 52, 55, 59};
    int fin = 1, i, k;
    char what[200];

    { /* pad_spread_place: the slots' places, -1 1 -0.5 0.5 times E4 / 127 */
        check("pad_spread_place: E4 127: slots 0..3 at -1, 1, -0.5, 0.5; E4 0 centred",
              pulse_note_pan(0, 127) == -1.0f && pulse_note_pan(1, 127) == 1.0f && pulse_note_pan(2, 127) == -0.5f &&
                  pulse_note_pan(3, 127) == 0.5f && pulse_note_pan(5, 127) == 1.0f && pulse_note_pan(1, 0) == 0.0f);
    }
    { /* pad_spread_chord: a four-note chord at E4 0 is centred (L == R); at E4 127 the image is wide, every voice mono */
        double lr = 0.0, ll = 0.0, rr = 0.0, corr;
        reset();
        pad_track(0, 0, 40, 7);
        reset_keep_par();
        for (k = 0; k < 4; k++)
            synth_note_on(S, 0, CH[k], 100, 0, (uint32_t)(1 + k));
        pad_lr(a, c, 16384, &fin);
        check("pad_spread_chord: E4 0: L == R", fin && !memcmp(a, c, 16384 * sizeof a[0]));
        synth_all_off(S, -1);
        reset();
        pad_track(0, 0, 40, 7);
        par[0][TP_E4] = 127;
        reset_keep_par();
        for (k = 0; k < 4; k++)
            synth_note_on(S, 0, CH[k], 100, 0, (uint32_t)(1 + k));
        pad_lr(d, e, 16384, &fin);
        for (i = 4096; i < 16384; i++) {
            lr += (double)d[i] * (double)e[i];
            ll += (double)d[i] * (double)d[i];
            rr += (double)e[i] * (double)e[i];
        }
        corr = lr / sqrt(ll * rr);
        snprintf(what, sizeof what, "pad_spread_chord: E4 127: L/R correlation %.3f (< 0.9)", corr);
        check(what, fin && corr < 0.9);
        synth_all_off(S, -1);
    }
    { /* pad_spread_engine: E4 changes only the pan: the mid (L + R at a centred pan law) of one voice keeps the
       * engine's own samples, so a voice at E4 127 sums to E4 0's up to the pan law's gain */
        reset();
        pad_track(0, 30, 0, 1);
        reset_keep_par();
        synth_note_on(S, 0, 57, 100, 0, 1);
        pad_lr(a, c, 8192, &fin);
        synth_all_off(S, -1);
        reset();
        pad_track(0, 30, 0, 1);
        par[0][TP_E4] = 127;
        reset_keep_par();
        synth_note_on(S, 0, 57, 100, 0, 1);
        pad_lr(d, e, 8192, &fin);
        synth_all_off(S, -1);
        {
            double worst = 0.0;
            for (i = 0; i < 8192; i++) {   /* slot 0, hard left: L = x * vg, R = 0; centred: L = R = x * vg / sqrt 2 */
                double want = (double)a[i] * 1.41421356, got = (double)d[i] + (double)e[i];
                if (fabs(got - want) > worst)
                    worst = fabs(got - want);
            }
            snprintf(what, sizeof what, "pad_spread_engine: one voice at E4 127 is E4 0's voice, panned (worst %.2g)", worst);
            check(what, fin && worst < 1e-4 && pad_plain(0));
        }
    }
}

/* ---- the pulse pad's X page (the plan's Task 4; spec §4.1): osc 2 and osc 3 at their own intervals, ring ---- */
static double amp_at(const float *x, int n, double f)   /* |the DFT at f| over the run, as a sine's amplitude */
{
    double re = 0.0, im = 0.0;
    int i;
    for (i = 0; i < n; i++) {
        double w = 2.0 * 3.14159265358979 * f * (double)i / (double)SY_SR;
        re += (double)x[i] * cos(w);
        im -= (double)x[i] * sin(w);
    }
    return 2.0 * sqrt(re * re + im * im) / (double)n;
}
static void pulse_x_tests(void)
{
    static float a[44032], c[44032];
    int fin = 1, k, i;
    char what[200];

    for (k = 0; k < 2; k++) { /* pad_osc2_interval / pad_osc3_interval: +12 sounds an octave up, at its pitch */
        double hz, cents, a1, a2;
        reset();
        pad_track(0, 0, 0, 1);
        par[0][k ? TP_X2 : TP_X1] = 37;          /* (+12: byte 25 is 0 semitones) */
        reset_keep_par();
        synth_note_on(S, 0, 57, 100, 0, 1);
        fill(c, 4096, &fin);
        fill(a, 16384, &fin);
        hz = demod_hz(a, 16384, 440.0, 0);
        cents = hz > 0.0 ? 1200.0 * log2(hz / 440.0) : 1e9;
        a1 = amp_at(a, 16384, 220.0);
        a2 = amp_at(a, 16384, 440.0);
        snprintf(what, sizeof what, "pad_osc%d_interval: +12 plays %.3f Hz (%.3f cent), %.2f of the note's fundamental",
                 k + 2, hz, cents, a2 / a1);
        check(what, fin && fabs(cents) <= 0.5 && a2 >= 0.5 * a1);
        synth_all_off(S, -1);
        /* at 0 semitones with E2 127 (osc 2 at +25 cents, osc 3 at -25) the two beat: 0.1 s envelope's spread */
        reset();
        pad_track(0, 0, 127, 1);
        par[0][k ? TP_X2 : TP_X1] = 25;
        par[0][TP_FTYPE] = FT_LP24;
        par[0][TP_CUT] = 40;
        reset_keep_par();
        synth_note_on(S, 0, 57, 100, 0, 1);
        fill(c, 4096, &fin);
        fill(a, 44032, &fin);
        {
            double lo = 1e9, hi = 0.0;
            for (i = 0; i + 4410 <= 44032; i += 4410) {
                double r = pad_rms(a + i, 4410);
                lo = r < lo ? r : lo;
                hi = r > hi ? r : hi;
            }
            snprintf(what, sizeof what, "pad_osc%d_interval: 0 semitones, E2 127: they beat (%.1f dB)", k + 2,
                     20.0 * log10(hi / lo));
            check(what, fin && 20.0 * log10(hi / lo) > 3.0);
        }
        synth_all_off(S, -1);
    }
    for (k = 0; k < 2; k++) { /* pad_ring_dc: ring at 127 with osc 2 at +5: no DC, square or narrow */
        double m = 0.0;
        reset();
        pad_track(0, k ? 100 : 0, 0, 1);
        par[0][TP_X1] = 30;
        par[0][TP_X3] = 127;
        reset_keep_par();
        synth_note_on(S, 0, 57, 100, 0, 1);
        fill(c, 4096, &fin);
        fill(a, 44032, &fin);
        for (i = 0; i < 44032; i++)
            m += (double)a[i];
        m /= 44032.0;
        snprintf(what, sizeof what, "pad_ring_dc: E1 %d, ring 127: mean %.5f (a partial period's, < 0.01)", k ? 100 : 0, m);
        check(what, fin && fabs(m) < 0.01 && pad_rms(a, 44032) > 0.05);
        synth_all_off(S, -1);
    }
    { /* pad_ring_on: ring changes the sound (osc 2's term is the product) */
        reset();
        pad_track(0, 0, 0, 1);
        par[0][TP_X1] = 32;
        reset_keep_par();
        synth_note_on(S, 0, 57, 100, 0, 1);
        fill(a, 8192, &fin);
        synth_all_off(S, -1);
        reset();
        pad_track(0, 0, 0, 1);
        par[0][TP_X1] = 32;
        par[0][TP_X3] = 127;
        reset_keep_par();
        synth_note_on(S, 0, 57, 100, 0, 1);
        fill(c, 8192, &fin);
        synth_all_off(S, -1);
        snprintf(what, sizeof what, "pad_ring_on: ring 127 against 0 with osc 2 at +7 (worst %.3f)", (double)max_diff(a, c, 8192));
        check(what, fin && max_diff(a, c, 8192) > 0.1f);
    }
    { /* pad_ring_off: with osc 2 off, ring is nothing: today's bits */
        reset();
        pad_track(0, 20, 0, 1);
        reset_keep_par();
        synth_note_on(S, 0, 57, 100, 0, 1);
        fill(a, 8192, &fin);
        synth_all_off(S, -1);
        reset();
        pad_track(0, 20, 0, 1);
        par[0][TP_X3] = 127;
        reset_keep_par();
        synth_note_on(S, 0, 57, 100, 0, 1);
        fill(c, 8192, &fin);
        synth_all_off(S, -1);
        check("pad_ring_off: osc 2 off, ring 127 is bit-equal to ring 0", fin && !memcmp(a, c, 8192 * sizeof a[0]));
    }
}

/* ---- the pulse pad's saw and noise (the plan's Task 5; spec §4.1): X4 morphs every oscillator to a rising saw, X2's
 * last entry is noise at -12 dB ---- */
static void pulse_saw_tests(void)
{
    static float a[44032], c[44032];
    int fin = 1, i;
    char what[200];

    { /* pad_saw: X4 127, one voice, no filter: a rising saw on osc 1's phase, zero mean */
        double sxy = 0.0, sxx = 0.0, syy = 0.0, m = 0.0, corr;
        uint32_t inc;
        reset();
        pad_track(0, 40, 0, 1);
        par[0][TP_X4] = 127;
        par[0][TP_FTYPE] = FT_DYNAMIC;
        reset_keep_par();
        synth_note_on(S, 0, 57, 100, 0, 1);
        fill(a, 44032, &fin);
        inc = pad_of(0)->z.inc_i;
        for (i = 8192; i < 44032; i++) {
            const double y = (double)(int32_t)((uint32_t)i * inc - 0x80000000u) * (1.0 / 2147483648.0);
            sxy += (double)a[i] * y;
            sxx += (double)a[i] * (double)a[i];
            syy += y * y;
            m += (double)a[i];
        }
        corr = sxy / sqrt(sxx * syy);
        m /= 44032.0 - 8192.0;
        snprintf(what, sizeof what, "pad_saw: X4 127 is a rising saw on osc 1's phase (corr %.4f, mean %.5f)", corr, m);
        check(what, fin && corr >= 0.99 && fabs(m) < 0.01);
        synth_all_off(S, -1);
    }
    { /* pad_noise: X2 50 adds a noise at 0.25 (uniform: RMS 0.25/sqrt 3 of the square's 1), white, repeatable */
        double r1 = 0.0, rn = 0.0, ac = 0.0, db1;
        static float b[44032];
        for (i = 0; i < 2; i++) {
            reset();
            pad_track(0, 0, 0, 1);
            par[0][TP_FTYPE] = FT_DYNAMIC;
            par[0][TP_X2] = i ? 50 : 0;
            par[0][TP_X4] = 1;                   /* (the pad loop on in both, so the square's bits are the same) */
            reset_keep_par();
            synth_note_on(S, 0, 57, 100, 0, 1);
            fill(i ? c : a, 44032, &fin);
            synth_all_off(S, -1);
        }
        reset();
        pad_track(0, 0, 0, 1);
        par[0][TP_FTYPE] = FT_DYNAMIC;
        par[0][TP_X2] = 50;
        par[0][TP_X4] = 1;
        reset_keep_par();
        synth_note_on(S, 0, 57, 100, 0, 1);
        fill(b, 44032, &fin);
        synth_all_off(S, -1);
        for (i = 8192; i < 44032; i++) {
            const double nz = (double)c[i] - (double)a[i], nz1 = (double)c[i - 1] - (double)a[i - 1];
            r1 += (double)a[i] * (double)a[i];
            rn += nz * nz;
            ac += nz * nz1;
        }
        ac /= rn;
        db1 = 10.0 * log10(rn / r1) - 20.0 * log10(0.25 / sqrt(3.0));
        snprintf(what, sizeof what, "pad_noise: %.2f dB from 0.25/sqrt 3 of the square, lag-1 %.3f, repeatable", db1, ac);
        check(what, fin && fabs(db1) <= 1.0 && fabs(ac) < 0.1 && !memcmp(b, c, 44032 * sizeof b[0]));
    }
}

/* ---- the pulse pad's cap: the pulse's voices together stay
 * inside a budget of estimated cost; a heavy patch's new note past it takes the oldest pulse voice ---- */
static void pad_max_track(int t)
{
    pad_track(t, 0, 64, 7);
    par[t][TP_X1] = 32;
    par[t][TP_X2] = 37;
    par[t][TP_X3] = 64;
    par[t][TP_X4] = 64;
    par[t][TP_FTYPE] = FT_LP24;
}
static int pulse_sounding(void)
{
    int k, n = 0;
    for (k = 0; k < NVOICE; k++)
        n += synth_host_voice_engine(S, k) == EG_PULSE;
    return n;
}
static void pulse_cap_tests(void)
{
    static const uint8_t KEYS[4][4] = {{48, 52, 55, 59}, {50, 53, 57, 60}, {62, 65, 69, 72}, {64, 67, 71, 74}};
    int fin = 1, t, j, b, n;
    char what[200];
    { /* pad_cap_cost: the estimates (tenths of a tick a sample) the budget adds up */
        const int reed = pulse_voice_cost(0, 0, 0, 0, 0), u7 = pulse_voice_cost(6, 0, 0, 0, 0),
                  mx = pulse_voice_cost(6, 32, 37, 64, 64);
        snprintf(what, sizeof what, "pad_cap_cost: one voice %d, unison 7 %d, the fullest pad %d; budget %d", reed, u7, mx,
                 PULSE_BUDGET);
        check(what, reed == 150 && u7 > reed && mx > u7 && 16 * u7 <= PULSE_BUDGET && 15 * mx <= PULSE_BUDGET &&
                        16 * mx > PULSE_BUDGET);
    }
    for (b = 0; b < 2; b++) { /* pad_cap_light / pad_cap_heavy: sixteen notes on four pulse tracks */
        reset();
        for (t = 0; t < 4; t++) {
            if (b)
                pad_max_track(t);
            else
                pulse_track(t, 0);
        }
        reset_keep_par();
        for (t = 0; t < 4; t++)
            for (j = 0; j < 4; j++)
                synth_note_on(S, t, KEYS[t][j], 100, 0, (uint32_t)(1 + t * 4 + j));
        for (j = 0; j < 40; j++)
            block(N, &fin);                      /* (the steals' fades done) */
        n = pulse_sounding();
        snprintf(what, sizeof what, "pad_cap_%s: sixteen notes, %d pulse voices sounding (%s)", b ? "heavy" : "light", n,
                 b ? "15: the budget" : "16: under it");
        check(what, fin && n == (b ? 15 : 16));
        if (b) {   /* the newest note sounds: the cap took the oldest, not the asking one */
            int newest = 0, k;
            for (k = 0; k < NVOICE; k++)
                newest |= synth_host_voice_engine(S, k) == EG_PULSE && synth_host_voice_note(S, k) == KEYS[3][3];
            check("pad_cap_heavy: the last note struck sounds (the oldest pulse voice gave way)", newest);
            /* pad_cap_restrike: the chords let go and struck again in their release (measure_load's sixteen, bar to
             * bar): each note takes a tail, and the last finds every tail fading for a note; it must not take a free
             * voice (the device's first run read 16 here) */
            for (t = 0; t < 4; t++)
                for (j = 0; j < 4; j++)
                    synth_note_off(S, t, (uint32_t)(1 + t * 4 + j));
            block(N, &fin);
            for (t = 0; t < 4; t++)
                for (j = 0; j < 4; j++)
                    synth_note_on(S, t, KEYS[t][j], 100, 0, (uint32_t)(101 + t * 4 + j));
            for (j = 0; j < 40; j++)
                block(N, &fin);
            n = pulse_sounding();
            snprintf(what, sizeof what, "pad_cap_restrike: sixteen notes struck again in the tails, %d pulse voices (15)",
                     n);
            check(what, fin && n == 15);
        }
        synth_all_off(S, -1);
    }
}

/* ---- the lofi engine (EG_LOFI, dsp/lofi.h; the landing plan's Task 3): their chip's panel — the five chips, the five
 * waves, the four duties, the tone; X1 the crush, X2 the wave RAM's table, X3 STEP's divider ---- */
#define LOFI_LEN (60 * N)                        /* (held_rms's buf: sixty blocks of samples, blocks 30..90) */
/* a lofi track's sound: the panel's four E bytes as given (sound_default leaves the X page at 0) */
static void lofi_track(int t, int e1, int e2, int e3, int e4)
{
    sound_default(par[t], EG_LOFI);
    par[t][TP_E1] = (uint8_t)e1;
    par[t][TP_E2] = (uint8_t)e2;
    par[t][TP_E3] = (uint8_t)e3;
    par[t][TP_E4] = (uint8_t)e4;
}
/* n held-note renders, every one of them different from every other's, bit for bit */
static int lofi_distinct(const float (*r)[LOFI_LEN], int n)
{
    int i, j;
    for (i = 0; i < n; i++)
        for (j = i + 1; j < n; j++)
            if (!memcmp(r[i], r[j], sizeof r[0]))
                return 0;
    return 1;
}
/* where a release ends the voice (synth.c AMP_TAIL_END): the amp envelope's at -60 dB, on every engine; a gate engine's
 * (lofi's STEP: the level is its gate's timer and the note sounds full through it) and the filter envelope's at
 * env_step's own -80 dB. In sub-blocks, so every level the envelope takes is seen */
static void release_end_test(void)
{
    char what[200];
    for (int e = 0; e < NENGINE; e++) {
        int fin = 1, b, st = -1;
        float lo = 1.0f, flo = 1.0f, lv, last = 0.0f;
        if (!eg_synth(e))
            continue;
        const int step = e == EG_LOFI;           /* (its other four chips are ordinary: the pass below) */
        for (int gate = 0; gate <= step; gate++) {
            reset();
            sound_default(par[0], e);
            if (gate)
                lofi_track(0, CF_STEP, CW_NOIS, 1, 127);
            else if (step)
                lofi_track(0, CF_4BIT, CW_NOIS, 1, 127);
            par[0][TP_S] = 127;
            par[0][TP_R] = 75;
            par[0][TP_FS] = 127;                 /* (the filter's envelope falls faster: its own end is seen first) */
            par[0][TP_FR] = 50;
            reset_keep_par();
            synth_note_on(S, 0, 60, 100, 0, 1);
            for (b = 0; b < 20; b++)
                block(N, &fin);
            synth_note_off(S, 0, 1);
            lo = flo = 1.0f;
            for (b = 0; b < 40000 && (st = synth_host_voice_astage(S, 0)) >= 0; b++) {
                lv = synth_host_voice_amp(S, 0);
                if (st == ENV_RELEASE && lv > 0.0f && lv < lo)
                    lo = lv, last = last_rms;
                lv = synth_host_voice_flt(S, 0);
                if (lv > 0.0f && lv < flo)
                    flo = lv;
                block(16, &fin);
            }
            snprintf(what, sizeof what, "release_end: engine %d%s ends from level %.6f, the filter's envelope from %.6f",
                     e, gate ? " (STEP, a gate)" : "", (double)lo, (double)flo);
            if (gate)
                check(what, fin && st < 0 && lo < 0.00011f && last > 0.01f);   /* (and it still sounds at that level) */
            else
                check(what, fin && st < 0 && lo >= 0.001f && lo < 0.0011f && flo < 0.0002f);
        }
    }
    /* an insert that lifts what is quiet (efx.h EF_LIFTS) keeps the -80 dB end, on either insert; the others do not */
    for (int ef = 1; ef < NEF; ef++)
        for (int w = 0; w < 2; w++) {
            const int lift = ef == EF_DRIVE || ef == EF_FOLD || ef == EF_AUTOWAH || ef == EF_RAT || ef == EF_RUMBLE ||
                             ef == EF_TILT;
            int fin = 1, b;
            float lo = 1.0f, lv;
            reset();
            par[0][TP_R] = 60;
            par[0][TP_CTYPE] = par[0][TP_I2EF] = EF_OFF;   /* (reset leaves Insert 2 as the last pass set it) */
            par[0][w ? TP_I2EF : TP_CTYPE] = (uint8_t)ef;
            reset_keep_par();
            synth_note_on(S, 0, 60, 100, 0, 1);
            block(N, &fin);
            synth_note_off(S, 0, 1);
            for (b = 0; b < 40000 && synth_host_voice_astage(S, 0) >= 0; b++) {
                lv = synth_host_voice_amp(S, 0);
                if (lv > 0.0f && lv < lo)
                    lo = lv;
                block(16, &fin);
            }
            if (!fin || (lift ? lo > 0.00011f : lo < 0.001f || lo > 0.0011f)) {
                snprintf(what, sizeof what, "release_end: %s on insert %d ends from level %.6f", EF_NAME[ef], w + 1, (double)lo);
                check(what, 0);
            }
        }
    par[0][TP_CTYPE] = par[0][TP_I2EF] = EF_OFF;
    check("release_end: drive, fold, autowah, rat, rumble and tilt keep the -80 dB end on either insert, every other effect ends at -60", 1);
    /* and so does a lift after the voices (synth_lift): the master's every voice, a send's those of a track sending there */
    for (int l = 0; l < 8; l++)
        for (int sd = 0; sd < 4; sd++) {
            const int keep = (l & SL_MASTER) || ((l & SL_FX1) && (sd & 1)) || ((l & SL_FX2) && (sd & 2));
            int fin = 1, b;
            float lo = 1.0f, lv;
            reset();
            par[0][TP_R] = 60;
            par[0][TP_CTYPE] = par[0][TP_I2EF] = EF_OFF;
            par[0][TP_SEND1] = sd & 1 ? 40 : 0;
            par[0][TP_SEND2] = sd & 2 ? 40 : 0;
            reset_keep_par();
            synth_lift(S, l);
            synth_note_on(S, 0, 60, 100, 0, 1);
            block(N, &fin);
            synth_note_off(S, 0, 1);
            for (b = 0; b < 40000 && synth_host_voice_astage(S, 0) >= 0; b++) {
                lv = synth_host_voice_amp(S, 0);
                if (lv > 0.0f && lv < lo)
                    lo = lv;
                block(16, &fin);
            }
            snprintf(what, sizeof what, "release_end: a lift after the voices (%s%s%s), sends %d %d: ends from %.6f",
                     l & SL_MASTER ? "master " : "", l & SL_FX1 ? "FX I " : "", l & SL_FX2 ? "FX II" : "",
                     par[0][TP_SEND1], par[0][TP_SEND2], (double)lo);
            check(what, fin && (keep ? lo < 0.00011f : lo >= 0.001f && lo < 0.0011f));
        }
    par[0][TP_SEND1] = par[0][TP_SEND2] = 0;
    synth_lift(S, 0);
}

static void lofi_tests(void)
{
    static float a[LOFI_LEN], c[LOFI_LEN], r[5][LOFI_LEN];
    int fin = 1, k, b;
    float pk = 0.0f, ra, rc;
    char what[200];

    /* lofi_plays: a lofi track sounds, and its voice ends in its release */
    reset();
    lofi_track(0, CF_4BIT, CW_PLS, 1, 127);
    check("lofi_plays: a lofi track sounds (peak > 0) and dies in its release",
          note_test("lofi", 0, &pk, 0) && pk > 0.0f);
    printf("    lofi       peak %6.1f dBFS\n", (double)db(pk));

    /* lofi_waves: E2's five are five sounds */
    for (k = 0; k <= CW_WRAM; k++) {
        lofi_track(0, CF_4BIT, k, 1, 127);
        held_rms(60, r[k], &fin);
    }
    check("lofi_waves: E2 0..4 (pulse, tri, saw, noise, wram) are five different renders", fin && lofi_distinct(r, 5));

    /* lofi_chips: E1's four are four sounds. A triangle: their STEP is a 32-step 4-bit staircase of that wave, so the
     * fourth cannot sound like a depth (STEP's pulse at E3 1 is the depths' 25 % by the same bytes) */
    for (k = 0; k <= CF_STEP; k++) {
        lofi_track(0, k, CW_TRI, 1, 127);
        held_rms(60, r[k], &fin);
    }
    check("lofi_chips: E1 0..3 (4bit, 4b/2, 8bit, step) are four different renders", fin && lofi_distinct(r, 4));

    /* lofi_duty: E3's four are four pulse widths (the wave a pulse) */
    for (k = 0; k < 4; k++) {
        lofi_track(0, CF_4BIT, CW_PLS, k, 127);
        held_rms(60, r[k], &fin);
    }
    check("lofi_duty: E3 0..3 are four pulse widths", fin && lofi_distinct(r, 4));

    /* lofi_tone: E4 0 is a ~1 kHz one-pole on the held sample, 127 transparent */
    lofi_track(0, CF_4BIT, CW_PLS, 1, 0);
    ra = held_rms(60, a, &fin);
    lofi_track(0, CF_4BIT, CW_PLS, 1, 127);
    rc = held_rms(60, c, &fin);
    check("lofi_tone: E4 0 and E4 127 are two sounds", fin && ra > 0.0f && rc > 0.0f && memcmp(a, c, sizeof a));

    /* lofi_crush: X1's hold (1 + crush/8) and, past 64, its three bits */
    lofi_track(0, CF_4BIT, CW_TRI, 1, 127);
    par[0][TP_X1] = 0;
    ra = held_rms(60, a, &fin);
    par[0][TP_X1] = 100;
    rc = held_rms(60, c, &fin);
    check("lofi_crush: X1 0 (no hold) and 100 (held 13, three bits) are two sounds",
          fin && ra > 0.0f && rc > 0.0f && memcmp(a, c, sizeof a));

    /* lofi_clamp: a loose byte (a project or a lock past the list) plays its nearest value — the same samples as the
     * value itself, so nothing indexed past a table: E1 90 is step, X2 200 the last of the sixteen tables. E1 90 is
     * compared at E3 2 on a pulse, where STEP's 50 % and the depths' 37.5 % are the two sounds, so the list E3's
     * names come from (tp_info_par, the lineup's check) and the duty the engine plays cannot disagree */
    lofi_track(0, CF_STEP, CW_PLS, 2, 127);
    ra = held_rms(60, a, &fin);
    lofi_track(0, 90, CW_PLS, 2, 127);
    rc = held_rms(60, c, &fin);
    lofi_track(0, CF_4BIT, CW_PLS, 2, 127);
    held_rms(60, r[0], &fin);
    check("lofi_clamp: E1 90 plays step (the list's last): STEP's 50 %, not the depths' 37.5 %",
          fin && ra > 0.0f && rc > 0.0f && !memcmp(a, c, sizeof a) && memcmp(a, r[0], sizeof a));
    lofi_track(0, CF_4BIT, CW_WRAM, 1, 127);
    par[0][TP_X2] = 15;
    ra = held_rms(60, a, &fin);
    par[0][TP_X2] = 200;
    rc = held_rms(60, c, &fin);
    check("lofi_clamp: X2 200 plays table 15 (stair), never past CHIP_WRAM",
          fin && ra > 0.0f && !memcmp(a, c, sizeof a));

    /* lofi_e1_stored: a stored E1 byte from before the `1bit` position's drop (2026-11-21) read as
     * the panel's position: E1's five were 4bit 4b/2 8bit 1bit step, so a stored 4 is `step` (3) and every other byte
     * is held to 0..3 (lofi_e1_load, synth.c - what a user preset, a project and the dump apply where a stored sound
     * enters a track). The map is idempotent, which is what makes it safe: a project saved from now on holds 3 for
     * STEP, and 3 loads as STEP, so nothing saved now moves on a reload. Its one loss is that an old 1-bit byte (3)
     * plays STEP - the depth was dropped as worth nothing on the ear and no factory preset uses it. The render is the
     * migration's whole safety claim: a stored 4 sounds exactly as `step` does, and not as a depth */
    check("lofi_e1_stored: a stored 4 (the old `step`) is step, 3 is step too, and a loose byte is held to 0..3",
          lofi_e1_load(EG_LOFI, 4) == CF_STEP && lofi_e1_load(EG_LOFI, CF_STEP) == CF_STEP &&
              lofi_e1_load(EG_LOFI, 90) == CF_STEP && lofi_e1_load(EG_LOFI, 200) == CF_STEP &&
              lofi_e1_load(EG_LOFI, 2) == CF_8BIT && lofi_e1_load(EG_LOFI, 1) == CF_4B2 &&
              lofi_e1_load(EG_LOFI, -1) == CF_4BIT);
    check("lofi_e1_stored: twice is once - 3 loads as 3, and so does the 4 beside it (a STEP save and an old 1-bit byte)",
          lofi_e1_load(EG_LOFI, lofi_e1_load(EG_LOFI, CF_STEP)) == CF_STEP &&
              lofi_e1_load(EG_LOFI, lofi_e1_load(EG_LOFI, 4)) == CF_STEP);
    check("lofi_e1_stored: another engine's E1 is none of its business",
          lofi_e1_load(EG_PULSE, 4) == 4 && lofi_e1_load(EG_HYBRID, 200) == 200);
    {
        const uint8_t *sl = preset_par("step lead");
        check("lofi_e1_stored: \"step lead\"'s own byte is step (3), and loading it back leaves it there",
              sl[TP_E1] == CF_STEP && lofi_e1_load(EG_LOFI, sl[TP_E1]) == CF_STEP);
    }
    lofi_track(0, CF_STEP, CW_PLS, 2, 127);
    ra = held_rms(60, a, &fin);
    lofi_track(0, lofi_e1_load(EG_LOFI, 4), CW_PLS, 2, 127);   /* (a project or a preset saved before the drop) */
    rc = held_rms(60, c, &fin);
    lofi_track(0, CF_4BIT, CW_PLS, 2, 127);
    held_rms(60, r[0], &fin);
    check("lofi_e1_stored: a stored E1 4 renders STEP's 50 %, not the depths' 37.5 %, bit for bit",
          fin && ra > 0.0f && !memcmp(a, c, sizeof a) && memcmp(a, r[0], sizeof a));

    /* lofi_nyquist: a note past 20 kHz — 127 is 12.5 kHz, the octave's +1 makes it 25 kHz, where pulse_inc_of's 0.45
     * cap holds the increment — is finite and bounded: a 12.5 % pulse at the loudest the panel offers (full scale on
     * its narrow duty) stays well inside twice full scale */
    reset();
    lofi_track(0, CF_4BIT, CW_PLS, 0, 127);
    par[0][TP_OCT] = 3;
    par[0][TP_FTYPE] = FT_DYNAMIC;                /* (a synth voice: the filter bypassed, the engine's own output) */
    reset_keep_par();
    synth_note_on(S, 0, 127, 100, 0, 1);
    pk = 0.0f;
    for (b = 0; b < 40; b++) {
        float p = block(N, &fin);
        pk = p > pk ? p : pk;
    }
    snprintf(what, sizeof what, "lofi_nyquist: note 127 at the octave +1 (25 kHz) is finite and bounded (peak %.3f)",
             (double)pk);
    check(what, fin && pk > 0.0f && pk < 4.0f);
    synth_all_off(S, -1);
}

/* ---- STEP (the landing plan's Task 4): their staircase owns the amplitude, our ADSR is a gate ----
 * E1 step is a mode: fifteen levels of amplitude, stepped by a 240 Hz clock, over the tone-filtered sample; the ADSR
 * holds the amplitude at full while the key is down, its release is a timer, and a one-shot staircase that reaches
 * vol 0 ends the voice while the key is still down. The panel and the kernel are lofi.h's (chip_test); what is
 * measured here is the voice path (cfg_t's amp_gate, spec §7). */
/* an ADSR that still moves after block 30 (0.17 s): a ~1.4 s decay to half, so a shape-shaped amplitude is not flat
 * across a window there and a gate is */
static void lofi_step_adsr(void)
{
    par[0][TP_A] = 0;
    par[0][TP_D] = 100;
    par[0][TP_S] = 64;
}
/* the slot a note is sounding on, -1 none */
static int lofi_slot(int note)
{
    int i;
    for (i = 0; i < NVOICE; i++)
        if (synth_host_voice_note(S, i) == note)
            return i;
    return -1;
}
static void lofi_step_tests(void)
{
    static float a[4 * N], c[4 * N];
    int slot_a[NVOICE], slot_b[NVOICE];
    int fin = 1, b, k, same = 1;
    float lo, hi, clo, chi, held, lastfull;
    char what[200];

    /* lofi_step_gate: STEP's amplitude is their staircase (const: vol held at 15), so a held note is flat past block
     * 30 where the same panel on chip 4bit, with the same ADSR, swings. The wave is their noise, whose own level is
     * steady block to block - a pulse or the triangle's block RMS moves a few percent with where the block falls in
     * the cycle, which is more than the 0.5 % the gate's flatness is asked for */
    reset();
    lofi_track(0, CF_STEP, CW_NOIS, 1, 127);
    lofi_step_adsr();
    reset_keep_par();
    synth_note_on(S, 0, 60, 100, 0, 1);
    swing_lo_hi(30, 100, &fin, &lo, &hi);
    synth_all_off(S, -1);
    reset();
    lofi_track(0, CF_4BIT, CW_NOIS, 1, 127);
    lofi_step_adsr();
    reset_keep_par();
    synth_note_on(S, 0, 60, 100, 0, 2);
    swing_lo_hi(30, 100, &fin, &clo, &chi);
    synth_all_off(S, -1);
    snprintf(what, sizeof what, "lofi_step_gate: STEP flat past block 30 (%.5f..%.5f), 4bit's ADSR swinging (%.5f..%.5f)",
             (double)lo, (double)hi, (double)clo, (double)chi);
    check(what, fin && hi > 0.0f && hi - lo < 0.005f * hi && clo < 0.9f * chi);

    /* lofi_step_oneshot: d7 (a step every 7 frames: vol 0 at frame 105, 0.44 s) ends the voice while the key is down,
     * and nothing sounds after it: the end is applied in the call it falls in (lf_run's ENV_OFF, chunk-granular), so
     * the block the voice is found gone in is that one, and the render after it must be silence - a run that played on
     * past vol 0, its buffer's stale samples and the voice still sounding, would show here */
    reset();
    lofi_track(0, CF_STEP, CW_PLS, 1, 127);
    par[0][TP_X3] = 8;
    reset_keep_par();
    synth_note_on(S, 0, 60, 100, 0, 1);
    for (b = 0; b < 172 && synth_sounding(S, 0, NVOICE); b++)   /* 1 s, or the block the end falls in */
        block(N, &fin);
    snprintf(what, sizeof what, "lofi_step_oneshot: d7 reaches vol 0 at 0.44 s, the voice after 1 s is %s",
             synth_sounding(S, 0, NVOICE) ? "still sounding" : "gone");
    check(what, fin && !synth_sounding(S, 0, NVOICE));
    block(N, &fin);
    snprintf(what, sizeof what, "lofi_step_oneshot: ... and the block after the end is silent (rms %g)",
             (double)last_rms);
    check(what, fin && !synth_sounding(S, 0, NVOICE) && last_rms == 0.0f);
    synth_all_off(S, -1);

    /* lofi_step_loop: l8 loops - fifteen steps 8 frames apart, back to 15 after 0 - so the voice goes on */
    reset();
    lofi_track(0, CF_STEP, CW_PLS, 1, 127);
    par[0][TP_X3] = 24;
    reset_keep_par();
    synth_note_on(S, 0, 60, 100, 0, 1);
    for (b = 0; b < 345; b++)                /* 2 s */
        block(N, &fin);
    check("lofi_step_loop: l8 returns to 15 from 0, so the voice still sounds after 2 s",
          fin && synth_sounding(S, 0, NVOICE));
    synth_all_off(S, -1);

    /* lofi_step_const: const never steps - the same voice still sounds at 2 s, and flat (the ADSR would have moved) */
    reset();
    lofi_track(0, CF_STEP, CW_NOIS, 1, 127); /* (X3 0: const) */
    lofi_step_adsr();
    reset_keep_par();
    synth_note_on(S, 0, 60, 100, 0, 1);
    swing_lo_hi(30, 100, &fin, &lo, &hi);    /* blocks 30..130: the gate's window (the ADSR would have moved) */
    for (b = 0; b < 215; b++)                /* blocks 130..345: two seconds */
        block(N, &fin);
    snprintf(what, sizeof what, "lofi_step_const: const never steps: sounding at 2 s and flat (%.5f..%.5f)",
             (double)lo, (double)hi);
    check(what, fin && synth_sounding(S, 0, NVOICE) && hi > 0.0f && hi - lo < 0.005f * hi);
    synth_all_off(S, -1);

    /* lofi_step_release: the release is the gate's timer - the envelope's release still runs and ends the voice, but
     * the level it would have faded along is pinned at full: the last block still sounding at the key's up is the held
     * one's, and the voice is gone well inside the second the check allows */
    reset();
    lofi_track(0, CF_STEP, CW_NOIS, 1, 127);
    par[0][TP_R] = 40;                       /* 40 ms */
    reset_keep_par();
    synth_note_on(S, 0, 60, 100, 0, 1);
    for (b = 0; b < 40; b++)
        block(N, &fin);
    held = last_rms;
    synth_note_off(S, 0, 1);
    lastfull = 0.0f;
    for (b = 0; b < 172; b++) {
        block(N, &fin);
        if (!synth_sounding(S, 0, NVOICE))
            break;
        lastfull = last_rms;                 /* (the last block the release filled) */
    }
    snprintf(what, sizeof what,
             "lofi_step_release: gone after block %d of the key up, the last full one %.4f of the held %.4f",
             b, (double)lastfull, (double)held);
    check(what, fin && !synth_sounding(S, 0, NVOICE) && b < 172 && lastfull > 0.99f * held &&
                   lastfull < 1.01f * held);
    synth_all_off(S, -1);

    /* lofi_step_gate_zeroed (spec §7): a STEP note leaves amp_gate set in the voice's cfg, and cfg is never cleared,
     * so the next note on that voice must find it 0 again (voice_chunk's write, right before eng_chunk). Run A: every
     * voice plays a STEP note, then the same track is the pulse and plays sixteen notes; run B: those sixteen on a
     * fresh synth. The two renders are the same bits, on the same voice slots - without the same slots the case proves
     * nothing about voice_chunk's zeroing */
    reset();
    lofi_track(0, CF_STEP, CW_PLS, 1, 127);
    reset_keep_par();
    for (k = 0; k < NVOICE; k++)
        synth_note_on(S, 0, 48 + k, 100, 0, (uint32_t)(1 + k));
    for (b = 0; b < 8; b++)
        block(N, &fin);                      /* (a few chunks: the STEP chunk raises the gate on every voice) */
    for (k = 0; k < NVOICE; k++)
        slot_a[k] = lofi_slot(48 + k);
    for (k = 0; k < NVOICE; k++)
        synth_note_off(S, 0, (uint32_t)(1 + k));
    for (b = 0; b < 400 && synth_sounding(S, 0, NVOICE); b++)
        block(N, &fin);
    sound_default(par[0], EG_PULSE);         /* the same track as the pulse, an ADSR a leaked gate would flatten,
                                              * and no synth_init between: the voices keep their STEP cfg */
    lofi_step_adsr();
    for (k = 0; k < NVOICE; k++)
        synth_note_on(S, 0, 48 + k, 100, 0, (uint32_t)(1 + k));
    for (b = 0; b < 8; b++)
        block(N, &fin);                      /* (the step's state a voice brings in has settled by here) */
    for (k = 0; k < NVOICE; k++)
        slot_b[k] = lofi_slot(48 + k);
    for (b = 0; b < 4; b++) {
        block(N, &fin);
        memcpy(a + b * N, L, sizeof L);
    }
    synth_all_off(S, -1);
    reset_keep_par();                        /* run B: the same notes, the same slots, a fresh synth */
    for (k = 0; k < NVOICE; k++)
        synth_note_on(S, 0, 48 + k, 100, 0, (uint32_t)(1 + k));
    for (b = 0; b < 8; b++)
        block(N, &fin);
    for (b = 0; b < 4; b++) {
        block(N, &fin);
        memcpy(c + b * N, L, sizeof L);
    }
    for (k = 0; k < NVOICE; k++)
        same &= slot_a[k] >= 0 && slot_a[k] == slot_b[k];
    snprintf(what, sizeof what,
             "lofi_step_gate_zeroed: sixteen pulse notes after sixteen STEP notes render their own bits (%s slot)",
             same ? "same" : "DIFFERENT");
    check(what, fin && same && !memcmp(a, c, sizeof a));
    synth_all_off(S, -1);
}

/* ---- frames (engine 7): the fork's five lifetime sequences, through the public note path ---- */
/* The goldens (tests/host/frames_ref/golden/life_*.f32) are the fork's own oscillator samples, so the comparison needs
 * the same point on this side: synth_host_wt_tap takes every sample eng_run writes for a frames voice — before the
 * filter, the character stage and the pan. The knobs are the reference's one set (frames_ref.c's LIFE_KNOBS) and the
 * call sizes its manifest's (life.txt: 7, 37 and 64 samples, each clipped to the chunk), so these are the sequences
 * the bytes were frozen from: cold an idle slot, reuse this engine after a note came and went, cross another engine's
 * block on the slot, steal a warm start on a sounding voice (the note sounding at 1184), mono a VM_MONO
 * retrigger at 512.
 *
 * The state is read too, because it is the part the bytes cannot say. wt_sync's case (synth_host_wt_case) is the block
 * a note left, taken before that chunk's own wt_chunk stepped the scan envelope and consumed a -1: the live block
 * (synth_host_vx) cannot show a warm steal's o[11] or mono's untouched level, because the chunk that applies a case is
 * the chunk that advances it. */
#define WT_SEQ 2048                            /* life.txt's n */
static const uint8_t WT_KNOBS[8] = {0, 40, 0, 0, 64, 60, 64, 0};   /* frames_ref.c's LIFE_KNOBS */
/* the engine's own numbers, restated here rather than read from app/dsp/frames.h (which synth.c, included above, already
 * brings): synth.c's SUB (the sub-block the envelopes and the steal's fade step at) and
 * STEAL_RATE, its BRIGHT_SLEW (glide_to's chunk's share), and frames.h's WT_CHUNK_S and env_seconds */
#define WT_SUB 16
#define WT_STEAL_RATE (1.0f / (0.006f * SY_SR))
#define WT_SLEW 0.13f
#define WT_CHUNK_S ((float)SY_CHUNK / SY_SR)
static float wt_env_secs(float p) { return p < 0.001f ? 0.001f : 0.001f * exp2f(p * 13.2877124f); }
/* one sub-block's fade step from the gain the sub-block starts at: synth.c voice_subblock's, from full level (a
 * constant step, then the last sub-block exactly to zero), one additive step a sample (out_mono) */
static float wt_fade_step(float g)
{
    return g > WT_STEAL_RATE * (float)WT_SUB ? -WT_STEAL_RATE : -g / (float)WT_SUB;
}
/* life.txt's steal sounds at 1184, frozen with the fork's 15 ms fade from 512 and its warm start. Here a warm start is
 * retrig's fallback (a one-voice pool), its fade 4 ms, so the key comes that much later, and the bytes are the same: the
 * engine never sees the fade. A steal proper is a cold start (cross_live, and frames_steal_cold) */
#define WT_ONSET 1184
#define WT_FADE 272                            /* (6 ms, up to a sub-block) */
#define WT_TAKE (WT_ONSET - WT_FADE)
#define WT_RETRIG (WT_ONSET - 208)               /* (4 ms, and the sub-block its rounding takes) */
static float wt_tap[WT_SEQ], wt_gold[WT_SEQ], wt_other[WT_SEQ];

static void wt_untap(void)                     /* (a sequence's pre-state is not its golden) */
{
    int vi;
    for (vi = 0; vi < NVOICE; vi++)
        synth_host_wt_tap(vi, 0, 0);
}

static int wt_voice(void)                      /* the one voice playing frames, -1 when not exactly one */
{
    int vi, at = -1, n = 0;
    for (vi = 0; vi < NVOICE; vi++)
        if (synth_host_voice_engine(S, vi) == EG_FRAMES)
            at = vi, n++;
    return n == 1 ? at : -1;
}

/* track 0: this engine, the sequences' eight bytes, and the amp envelope held (the note must sound for the render) */
static void wt_track(int vmode)
{
    int k;
    sound_default(par[0], EG_FRAMES);
    par[0][TP_VMODE] = (uint8_t)vmode;
    par[0][TP_S] = 127;
    for (k = 0; k < 4; k++) {
        par[0][TP_E1 + k] = WT_KNOBS[k];
        par[0][TP_X1 + k] = WT_KNOBS[4 + k];
    }
}

/* n samples in calls of `call` samples (0: life.txt's 7, 37 and 64 cycled), each clipped to the chunk as the
 * reference's runner clips them — the sizes this voice path really produces. dst: the mix's left channel, if wanted */
static void wt_drive_mix(int n, int call, float *dst)
{
    static const int calls[3] = {7, 37, 64};
    int fin = 1, i = 0, ci = 0;
    while (i < n) {
        int m = call ? call : calls[ci++ % 3], left = SY_CHUNK - i % SY_CHUNK;
        if (m > left)
            m = left;
        if (m > n - i)
            m = n - i;
        block((uint32_t)m, &fin);
        if (dst)
            memcpy(dst + i, L, (size_t)m * sizeof L[0]);
        i += m;
    }
}
static void wt_drive(int n, int call) { wt_drive_mix(n, call, 0); }

static void wt_until_silent(void)              /* a released note's tail: chunks until no voice sounds */
{
    int fin = 1, n;
    for (n = 0; n < 1024 && synth_sounding(S, 0, NVOICE); n++)
        block(SY_CHUNK, &fin);
}

/* a note on this engine that came and went: the slot idle, its block the engine's own (life.txt's `frames` pre-state) */
static void wt_before_frames(int vmode)
{
    reset();
    wt_untap();
    wt_track(vmode);
    synth_note_on(S, 0, 55, 100, 0, 1);
    wt_drive(256, 0);
    synth_note_off(S, 0, 1);
    wt_until_silent();
}

/* the fork's golden for a sequence, into wt_gold: exactly n samples, so a file with a byte appended to it fails here
 * rather than in a comparison that reads only the first n (tests/host/frames_ref/run.c's own check, the same shape) */
static int wt_golden(const char *name)
{
    char path[256];
    FILE *f;
    size_t got;
    int extra, bad;
    snprintf(path, sizeof path, "tests/host/frames_ref/golden/life_%s.f32", name);
    f = fopen(path, "rb");
    if (!f)
        return 0;
    got = fread(wt_gold, 1, sizeof wt_gold, f);
    extra = fgetc(f);
    bad = ferror(f);
    fclose(f);
    return got == sizeof wt_gold && extra == EOF && !bad;
}

/* the slot's samples against the fork's: the same bytes, compared as bytes (memcmp: a float == would call -0 and +0
 * the same, and the goldens' own bytes are the contract). The scan for the first difference runs only to say where a
 * comparison that failed did so */
static int wt_same(const char *name, int vi)
{
    const char *want = (const char *)(const void *)wt_gold, *got = (const char *)(const void *)wt_tap;
    int n = synth_host_wt_tapped(vi), at = 0, bytes;
    if (!wt_golden(name)) {
        printf("    %s: no golden in tests/host/frames_ref/golden (or not exactly %d samples)\n", name, WT_SEQ);
        return 0;
    }
    if (n > WT_SEQ)
        n = WT_SEQ;
    bytes = n * (int)sizeof wt_tap[0];
    if (memcmp(want, got, (size_t)bytes) == 0 && n == WT_SEQ)
        return 1;
    while (at < bytes && at < (int)sizeof wt_gold && want[at] == got[at])
        at++;
    printf("    %s: %d samples tapped, the first difference at sample %d", name, n, at / (int)sizeof wt_tap[0]);
    if (at < bytes)
        printf(" (the fork %g, here %g)", (double)wt_gold[at / (int)sizeof wt_tap[0]],
               (double)wt_tap[at / (int)sizeof wt_tap[0]]);
    printf("\n");
    return 0;
}

/* the case a note took, off the block wt_sync left (synth_host_wt_case): the 13 o[] then ex[13], ex[14] */
static const float *wt_case(int vi) { return synth_host_wt_case(vi); }

/* cold: the block cleared, the four sentinels (o[6], o[11], ex[13], ex[14]) and the scan envelope from 0 */
static int wt_case_cold(int vi)
{
    const float *s = wt_case(vi);
    int k, ok;
    if (!s)
        return 0;
    ok = s[6] == -1.0f && s[11] == -1.0f && s[13] == -1.0f && s[14] == -1.0f && s[7] == 0.0f && s[8] == 1.0f;
    for (k = 0; k < 13; k++)
        if (k != 6 && k != 7 && k != 8 && k != 11)
            ok &= s[k] == 0.0f;
    return ok;
}

/* a warm start: the block kept (no sentinel written) and the scan envelope's restart alone */
static int wt_case_steal(int vi)
{
    const float *s = wt_case(vi);
    return s && s[7] == 0.0f && s[8] == 1.0f && s[11] != -1.0f;
}

/* mono: o[8] = 1 alone — every other o[] word is the one the block had */
static int wt_case_mono(int vi, const float *was)
{
    const float *s = wt_case(vi);
    int k, ok;
    if (!s || !was)
        return 0;
    ok = s[8] == 1.0f;
    for (k = 0; k < 13; k++)
        if (k != 8)
            ok &= s[k] == was[k];
    return ok;
}

static void wt_blocks(float b[NVOICE][13])     /* every slot's live block, before a note */
{
    int vi;
    for (vi = 0; vi < NVOICE; vi++)
        memcpy(b[vi], synth_host_vx(vi), 13 * sizeof b[vi][0]);
}

/* the steal sequence: note 60, then note 67 at 512 on a one-voice pool (so the take is the fade), into wt_tap */
static int wt_steal(int call)
{
    int vi;
    reset();
    wt_untap();
    wt_track(VM_RETRIG);
    synth_limit(S, 1);
    synth_note_on(S, 0, 60, 127, 0, 1);
    vi = wt_voice();
    if (vi >= 0)
        synth_host_wt_tap(vi, wt_tap, WT_SEQ);
    wt_drive(WT_RETRIG, call);
    synth_note_on(S, 0, 67, 127, 0, 2);
    wt_drive(WT_SEQ - WT_RETRIG, call);
    synth_limit(S, NVOICE);
    return vi;
}

/* a cold start and a mono retrigger at the same sample (0 -> 1, nothing rendered between them) against the oracle the
 * fork's own path gives: the final note ALONE, which is a cold start too. The retrigger adds o[8] = 1 to a block the
 * cold start cleared, so the two are one state and must render the same bytes. `pre`: start from this engine's own
 * block on a silent slot (a reused slot, which a lost clear keeps sounding), else a fresh one; `off`: the sample the
 * notes land on (7: mid-chunk, where the note's chunk is the mid-chunk configuration). A pair compared with a cold
 * start of the OTHER note hides a lost clear; this oracle cannot. */
static int wt_queued_pair(int pre, int off)
{
    static float oracle[WT_SEQ];
    int vi, vj, n, ok, ok_case;
    char what[224];

    if (pre)
        wt_before_frames(VM_MONO);
    else {
        reset();
        wt_untap();
        wt_track(VM_MONO);
    }
    if (off)
        wt_drive(off, 0);
    synth_note_on(S, 0, 60, 127, 0, 2);        /* the cold start, queued: nothing renders before the next line */
    synth_note_on(S, 0, 64, 127, 0, 3);        /* the mono retrigger over it */
    vi = wt_voice();
    if (vi >= 0)
        synth_host_wt_tap(vi, wt_tap, WT_SEQ);
    wt_drive(WT_SEQ, 0);
    n = synth_host_wt_tapped(vi);
    ok_case = wt_case_cold(vi);                /* (read before the oracle's arm clears the slot's case again) */
    if (pre)
        wt_before_frames(VM_MONO);
    else {
        reset();
        wt_untap();
        wt_track(VM_MONO);
    }
    if (off)
        wt_drive(off, 0);
    synth_note_on(S, 0, 64, 127, 0, 4);
    vj = wt_voice();
    if (vj >= 0)
        synth_host_wt_tap(vj, oracle, WT_SEQ);
    wt_drive(WT_SEQ, 0);
    ok = vi >= 0 && vj == vi && ok_case && wt_case_cold(vj) && n == WT_SEQ && synth_host_wt_tapped(vj) == n &&
         !memcmp(wt_tap, oracle, (size_t)n * sizeof wt_tap[0]);
    snprintf(what, sizeof what, "frames_mono_pair(%s, %d in): a mono retrigger over a queued cold start is the final "
             "note's cold start - slot %d, the cold case, %d samples %s", pre ? "reused slot" : "fresh slot", off, vi, n,
             ok ? "the same bytes" : "DIFFERENT");
    check(what, ok);
    return ok;
}

/* cross_live: the hybrid still sounding when a frames note arrives on its voice (a steal at WT_TAKE). The fork has no
 * hybrid, so this is RESON-8's own half of `cross`, and its control is RESON-8's: the same sequence without the frames
 * note (the track's engine changed at the same sample, no note played).
 *   - over the fade the live run's samples are the control's TIMES the fade's gain for that sample, from the steal's own
 *     schedule (wt_fade_step): a tail at the wrong level fails at the first sample that differs, not merely
 *     one that stays inside a bound;
 *   - at the takeover (1184, the fade's own sample in life.txt) the frames voice's raw samples are a cold start's, bit
 *     for bit (the oracle: the same note on a silent slot from the same sample), so nothing of the hybrid's block
 *     reached the engine — and its CASE is read before the oracle's run can take the slot's again;
 *   - from there the output is the oracle's: the note a free voice's, at full gain from its first sample.
 * A frames-only tap cannot see a changed hybrid tail; the control's own samples can. */
#define WT_LIVE 2560                           /* (the hybrid to WT_TAKE, its fade, then the note) */
static float wt_live[WT_LIVE], wt_ctrl[WT_LIVE], wt_orc[WT_LIVE];

static void wt_cross_live(void)
{
    int vi = -1, vj = -1, i, ok, ok_case_live, ok_case, taken;
    char what[240];

    /* the live run: a held hybrid note, then at WT_TAKE the track's engine and the note that steals the voice. The hybrid's
     * note is 60 because its key pan is (note - 60) / 48 x the width: at 60 there is none, so the voice's dry gains
     * settle exactly where the frames note's pan puts them. A key pan (note 55, the width at its default: 4 %) is a
     * factor of its own, ramping away over the takeover's first 400 samples, and this check is about the takeover */
    reset();
    wt_untap();
    sound_default(par[0], EG_HYBRID);
    par[0][TP_S] = 127;
    synth_limit(S, 1);                         /* (one voice: the frames note takes the hybrid's) */
    synth_note_on(S, 0, 60, 127, 0, 1);
    for (i = 0; i < NVOICE; i++)
        if (synth_host_voice_engine(S, i) == EG_HYBRID)
            vi = i;
    wt_drive_mix(WT_TAKE, 0, wt_live);
    wt_track(VM_POLY);                         /* the track's engine now (its X3 is the hybrid's width, 64, too) */
    if (vi >= 0)
        synth_host_wt_tap(vi, wt_tap, WT_SEQ);
    synth_note_on(S, 0, 72, 127, 0, 2);
    wt_drive_mix(WT_LIVE - WT_TAKE, 0, wt_live + WT_TAKE);
    taken = synth_host_wt_tapped(vi);
    ok_case_live = wt_case_cold(vi);            /* (the live takeover's case, before any other run arms the slot) */

    /* the control: the same two stretches, no frames note */
    reset();
    wt_untap();
    sound_default(par[0], EG_HYBRID);
    par[0][TP_S] = 127;
    synth_limit(S, 1);
    synth_note_on(S, 0, 60, 127, 0, 1);
    wt_drive_mix(WT_TAKE, 0, wt_ctrl);
    wt_track(VM_POLY);
    wt_drive_mix(WT_LIVE - WT_TAKE, 0, wt_ctrl + WT_TAKE);
    synth_limit(S, NVOICE);

    /* the oracle: the final note alone, cold, from the takeover's sample (so its chunk phase is the takeover's) */
    reset();
    wt_untap();
    wt_track(VM_POLY);
    synth_limit(S, 1);
    wt_drive_mix(WT_ONSET, 0, wt_orc);
    synth_note_on(S, 0, 72, 127, 0, 2);
    vj = wt_voice();
    if (vj >= 0)
        synth_host_wt_tap(vj, wt_other, WT_SEQ);
    wt_drive_mix(WT_LIVE - WT_ONSET, 0, wt_orc + WT_ONSET);
    synth_limit(S, NVOICE);
    ok_case = wt_case_cold(vj);

    /* the fade-out: every sample of the tail is the control's, times the gain that sample's sub-block leaves it */
    {
        float g = 1.0f, step = 0.0f, d, worst = 0.0f, pk = 0.0f;
        int at = -1;
        for (i = WT_TAKE; i < WT_ONSET; i++) {
            if ((i - WT_TAKE) % WT_SUB == 0)
                step = wt_fade_step(g);
            g += step;
            d = wt_live[i] - wt_ctrl[i] * g;
            if (d < 0.0f)
                d = -d;
            if (!(d <= pk * 4e-6f + 2.0f / FQ_ONE(FQ_TRK) + 2.0f / FQ_ONE(FQ_GRP)) && at < 0)
                                                            /* (a NaN is not "within": it is a difference. The floor:
                                                             * the track bus's Q9.23 rounds a voice's contribution by
                                                             * half a step, 2^-24, in either render, so the two differ
                                                             * by 2^-23 at most, and the group's sink (synth_render's,
                                                             * FQ_GRP) rounds the track's by 2^-(FQ_GRP + 1), 2^-FQ_GRP
                                                             * between the two; the floor is twice each) */
                at = i;
            if (!(d <= worst))
                worst = d;
            if ((wt_ctrl[i] < 0.0f ? -wt_ctrl[i] : wt_ctrl[i]) > pk)
                pk = (wt_ctrl[i] < 0.0f ? -wt_ctrl[i] : wt_ctrl[i]);
        }
        snprintf(what, sizeof what, "frames_cross_live: the hybrid's tail over the fade is the control's times the "
                 "fade's own gain (slot %d, %d samples, worst %.2g of a peak %.2f%s)", vi, WT_ONSET - WT_TAKE,
                 (double)worst, (double)pk, at < 0 ? "" : " — NOT");
        /* isfinite(pk): the tolerance is scaled to the control's peak, so an infinite (or NaN) peak makes every
         * difference "within" it and the comparison cannot fail */
        check(what, at < 0 && isfinite(pk) && pk > 0.05f);
    }
    /* the takeover: the frames voice's raw samples are a cold start's, and so is the output from the takeover's own sample
     * (its gain 1 at once, its dry gains from 0 as a free voice's) */
    ok = vi >= 0 && vj == vi && taken == WT_LIVE - WT_ONSET && ok_case_live && ok_case &&
         !memcmp(wt_tap, wt_other, (size_t)taken * sizeof wt_tap[0]);
    {
        float d, worst = 0.0f, pk = 0.0f, tol;
        int at = -1;
        for (i = WT_ONSET; i < WT_LIVE; i++)                       /* (the bound the tolerance is scaled to) */
            if ((wt_orc[i] < 0.0f ? -wt_orc[i] : wt_orc[i]) > pk)
                pk = (wt_orc[i] < 0.0f ? -wt_orc[i] : wt_orc[i]);
        tol = pk * 4e-6f;         /* (the hybrid's voice summed before it: a rounding) */
        /* an infinite or NaN peak makes pk AND the tolerance infinite, so every difference would be "within" it: the
         * final check refuses a bound it cannot trust (a NaN/inf oracle sample is not a pass) */
        if (!isfinite(pk) || !isfinite(tol))
            at = WT_ONSET;
        for (i = WT_ONSET; i < WT_LIVE; i++) {
            d = wt_live[i] - wt_orc[i];
            if (d < 0.0f)
                d = -d;
            if (!(d <= tol) && at < 0)                            /* (a NaN is not "within": it is a difference) */
                at = i;
            if (!(d <= worst))
                worst = d;
        }
        snprintf(what, sizeof what, "frames_cross_live: the takeover at %d is a cold start's samples (bit for bit, %d) "
                 "and its output from %d on the cold start's "
                 "(worst %.2g of a peak %.2f%s)", WT_ONSET, taken, WT_ONSET, (double)worst, (double)pk,
                 at < 0 ? "" : " — NOT");
        check(what, ok && at < 0 && isfinite(pk) && isfinite(tol) && pk > 0.01f);
    }
}

static void frames_life_tests(void)
{
    static float pre[NVOICE][13], snap[WT_CASE_N];
    int vi, vj, ok;
    char what[256];

    /* cold: an idle slot, note 60 */
    reset();
    wt_untap();
    wt_track(VM_POLY);
    synth_note_on(S, 0, 60, 127, 0, 1);
    vi = wt_voice();
    if (vi >= 0)
        synth_host_wt_tap(vi, wt_tap, WT_SEQ);
    wt_drive(WT_SEQ, 0);
    ok = vi >= 0 && synth_host_voice_engine(S, vi) == EG_FRAMES && wt_case_cold(vi) && wt_same("cold", vi);
    snprintf(what, sizeof what, "frames_cold: an idle slot, note 60: slot %d, engine frames, the cold case's block "
             "(the sentinels, the envelope from 0), the fork's %d samples", vi, WT_SEQ);
    check(what, ok);
    vj = vi;                                   /* (the slot the five sequences reuse, life.txt's) */

    /* reuse: this engine, a note that came and went (!v_sounding: the predicate's second arm) */
    wt_before_frames(VM_POLY);
    synth_note_on(S, 0, 64, 127, 0, 2);
    vi = wt_voice();
    if (vi >= 0)
        synth_host_wt_tap(vi, wt_tap, WT_SEQ);
    wt_drive(WT_SEQ, 0);
    ok = vi == vj && wt_case_cold(vi) && wt_same("reuse", vi);
    snprintf(what, sizeof what, "frames_reuse: this engine after silence, note 64: slot %d, the cold case (the block "
             "cleared of the old note), the fork's samples", vi);
    check(what, ok);

    /* cross: another engine's block on the slot (eng != v->engine: the predicate's first arm) */
    reset();
    wt_untap();
    sound_default(par[0], EG_HYBRID);
    par[0][TP_S] = 127;
    synth_note_on(S, 0, 55, 100, 0, 1);
    wt_drive(256, 0);
    synth_note_off(S, 0, 1);
    wt_until_silent();
    wt_track(VM_POLY);
    synth_note_on(S, 0, 67, 127, 0, 2);
    vi = wt_voice();
    if (vi >= 0)
        synth_host_wt_tap(vi, wt_tap, WT_SEQ);
    wt_drive(WT_SEQ, 0);
    ok = vi == vj && wt_case_cold(vi) && wt_same("cross", vi);
    snprintf(what, sizeof what, "frames_cross: the hybrid's block reused, note 67: slot %d, the cold case (the block "
             "cleared of the other engine's bytes), the fork's samples", vi);
    check(what, ok);
    /* the RESON-8 control the fork cannot have: the same pre-state and the same 2048 samples, no frames note — no
     * frames sample exists there, so the ones cross compared are the note's and not a tail of the hybrid's */
    reset();
    wt_untap();
    sound_default(par[0], EG_HYBRID);
    par[0][TP_S] = 127;
    synth_note_on(S, 0, 55, 100, 0, 1);
    wt_drive(256, 0);
    synth_note_off(S, 0, 1);
    wt_until_silent();
    wt_track(VM_POLY);
    wt_drive(WT_SEQ, 0);
    synth_all_off(S, -1);
    ok = wt_voice() < 0 && synth_host_track_owned(S, 0) == 0;
    for (vi = 0; vi < NVOICE; vi++)
        ok &= synth_host_wt_tapped(vi) == 0;
    snprintf(what, sizeof what, "frames_cross_control: the same hybrid pre-state and render with no frames note plays "
             "no frames sample at all");
    check(what, ok);

    /* steal: a warm start on a sounding voice (retrig's fallback), the note sounding at 1184 */
    vi = wt_steal(0);
    ok = vi == vj && wt_case_steal(vi) && wt_same("steal", vi);
    snprintf(what, sizeof what, "frames_steal: retrig's fallback at %d (sounding at 1184): slot %d, the block kept "
             "(o[7] 0, o[8] 1, o[11] %.1f), the fork's samples", WT_RETRIG, vi, vi >= 0 && wt_case(vi) ? (double)wt_case(vi)[11] : 0.0);
    check(what, ok);

    /* a steal proper, the same engine on both notes: a cold start, the block cleared */
    reset();
    wt_untap();
    wt_track(VM_POLY);
    synth_limit(S, 1);
    synth_note_on(S, 0, 60, 127, 0, 1);
    vi = wt_voice();
    wt_drive(WT_TAKE, 0);
    synth_note_on(S, 0, 67, 127, 0, 2);
    wt_drive(WT_SEQ - WT_TAKE, 0);
    synth_limit(S, NVOICE);
    check("frames_steal_cold: a poly steal of a sounding frames voice starts its note cold, as a free voice's",
          vi == vj && synth_host_voice_note(S, vi) == 67 && wt_case_cold(vi));

    /* mono: two VM_MONO notes, the retrigger at 512 */
    reset();
    wt_untap();
    wt_track(VM_MONO);
    synth_note_on(S, 0, 60, 127, 0, 1);
    vi = wt_voice();
    if (vi >= 0)
        synth_host_wt_tap(vi, wt_tap, WT_SEQ);
    wt_drive(512, 0);
    wt_blocks(pre);
    synth_note_on(S, 0, 67, 127, 0, 2);         /* (the mono guard holds: its block is kept, o[8] = 1) */
    wt_drive(WT_SEQ - 512, 0);
    ok = vi == vj && wt_case_mono(vi, pre[vj]) && wt_same("mono", vi);
    snprintf(what, sizeof what, "frames_mono: a VM_MONO retrigger at 512 keeps slot %d's block (o[8] = 1, o[7] %.3f "
             "kept), the fork's samples", vi, vi >= 0 && wt_case(vi) ? (double)wt_case(vi)[7] : 0.0);
    check(what, ok);

    /* a mono retrigger when the scan envelope is AT REST (o[8] = 0, the level at 1): the goldens' 78 ms attack is
     * still rising when their retrigger lands, so the fixture cannot show the case's o[8] = 1 at all — here the
     * write is the difference between the envelope staying at rest and restarting, and the level must be kept */
    reset();
    wt_untap();
    wt_track(VM_MONO);
    par[0][TP_X1] = 64;
    par[0][TP_X2] = 0;                         /* (the attack at once: the envelope saturates in the first chunk) */
    par[0][TP_X3] = 127;                       /* (a decay that holds) */
    synth_note_on(S, 0, 60, 127, 0, 1);
    {   /* (a slot of its own: `vi` is the slot the later checks compare theirs with, so a guard that fires here must
         * not disturb them) */
        int mr = wt_voice();
        if (mr < 0) {                          /* (no voice to read: a named failure, not an index off the array) */
            check("frames_mono_from_rest: the note sounds on one frames voice", 0);
        } else {
            wt_drive(3 * SY_CHUNK, 0);
            wt_blocks(pre);
            synth_note_on(S, 0, 67, 127, 0, 2);
            wt_drive(SY_CHUNK, 0);
            ok = pre[mr][8] == 0.0f && pre[mr][7] > 0.9f && wt_case_mono(mr, pre[mr]);
            snprintf(what, sizeof what, "frames_mono_from_rest: a retrigger with the scan envelope at rest (o[7] "
                     "%.3f, o[8] %.0f before it) sets o[8] = 1 and keeps the level", (double)pre[mr][7],
                     (double)pre[mr][8]);
            check(what, ok);
        }
    }

    /* 0 -> 1: a cold start and a mono retrigger on the same slot, with no render between. The fork's eng_init runs when
     * the cold note is TAKEN, so a retrigger landing before the start has been applied must not discard it: the block
     * is the cold attempt's (cleared, the sentinels, the envelope from 0), not the previous occupant's */
    wt_queued_pair(0, 7);                      /* (a fresh slot, 7 samples into a chunk: the mid-chunk config) */
    wt_queued_pair(1, 7);                      /* (a reused slot: this engine's own block, which a lost clear keeps) */

    /* the call sizes and the ahead path move no sample (the kernel reads the chunk's values and its own state): the
     * steal at 7, 37 and 64 samples a call, and with AHEAD off (a sub-block a call) */
    {
        static const int size[3] = {7, 37, 64};
        int z;
        for (z = 0; z < 3; z++) {
            vj = wt_steal(size[z]);
            snprintf(what, sizeof what, "frames_calls: the steal in calls of %d samples is the fork's bytes (slot %d)",
                     size[z], vj);
            check(what, vj == vi && wt_same("steal", vj));
        }
        synth_ahead_off = 1u << EG_FRAMES;
        vj = wt_steal(0);
        synth_ahead_off = 0u;
        snprintf(what, sizeof what, "frames_ahead: the steal with the ahead path off (a sub-block a call) is the "
                 "fork's bytes (slot %d)", vj);
        check(what, vj == vi && wt_same("steal", vj));
    }

    /* release: the scan envelope is the voice's, not the amp envelope's — a released note's keeps rising to 1 and
     * holds there (the fork's own note: a release does not stop it) */
    reset();
    wt_untap();
    wt_track(VM_POLY);
    par[0][TP_X1] = 64;
    par[0][TP_X2] = 60;                        /* (a 78 ms attack) */
    par[0][TP_X3] = 127;                       /* (a decay that holds: the envelope stays at 1) */
    par[0][TP_R] = 127;                        /* (a 10 s amp release: the voice outlives the attack) */
    synth_note_on(S, 0, 60, 127, 0, 1);
    vi = wt_voice();
    wt_drive(512, 0);
    synth_note_off(S, 0, 1);
    {
        const float *b = (const float *)synth_host_vx(vi);
        float was = b[7];
        int fin = 1, up = 0, held = 0, k;
        for (k = 0; k < 128; k++) {
            block(SY_CHUNK, &fin);
            b = (const float *)synth_host_vx(vi);
            up += b[7] > was;
            was = b[7];
            if (b[7] >= 1.0f && b[8] == 0.0f) {
                block(SY_CHUNK, &fin);
                held = ((const float *)synth_host_vx(vi))[7] > 0.99f;
                break;
            }
        }
        snprintf(what, sizeof what, "frames_release: a released note's scan envelope rises over %d chunks to 1.0 and "
                 "holds (%.3f a chunk later)", up, (double)((const float *)synth_host_vx(vi))[7]);
        check(what, fin && vi >= 0 && up >= 40 && held);
    }

    /* legato: a held legato note writes no case at all — the block's level, its position and the case stay — while
     * the scan glides to its new knob. Both are computed, not bounded: each chunk's position is the position
     * glide_to's own step gives (WT_SLEW of the way to the knob, plus the envelope's offset) and the level is the
     * decay the Sub page's coefficient gives (frames.h wt_sub's exp of a chunk over the knob's time), so a slower
     * glide or a decay left out fails at the chunk it first changes */
    reset();
    wt_untap();
    wt_track(VM_LEGATO);
    par[0][TP_X1] = 64;                        /* (the scan envelope's depth: the position sits on the level) */
    par[0][TP_X2] = 60;
    par[0][TP_X3] = 127;                       /* (a decay that holds: its coefficient is a chunk's own) */
    synth_note_on(S, 0, 60, 127, 0, 1);
    vi = wt_voice();
    wt_drive(54 * SY_CHUNK, 0);                /* (the attack saturates: 78 ms) */
    if (vi < 0) {
        check("frames_legato: the note sounds on one frames voice", 0);
    } else {
        int fin = 1, k, bad = -1, bad_lvl = 0;
        float pos[4], lvl0, lvl, e2, off, decay, want, seen;
        pos[0] = ((const float *)synth_host_vx(vi))[9];
        lvl0 = ((const float *)synth_host_vx(vi))[7];
        lvl = lvl0;
        memcpy(snap, synth_host_wt_case(vi), sizeof snap);
        /* the state the three chunks are computed from: the scan's knob and the envelope's offset (ex[10] = X1 / 127) */
        off = (float)par[0][TP_X1] * (1.0f / 127.0f);
        e2 = pos[0] / (float)(WT_FRAMES - 1) - off * lvl;
        decay = expf(-6.9f * WT_CHUNK_S / wt_env_secs((float)par[0][TP_X3] * (1.0f / 127.0f)));
        par[0][TP_E2] = 80;                    /* the scan's knob: frames' E_GLIDE is E2..E4, so it glides */
        synth_note_on(S, 0, 64, 127, 0, 2);    /* (held: the legato continuation runs no voice_begin) */
        for (k = 1; k <= 3; k++) {
            block(SY_CHUNK, &fin);
            pos[k] = ((const float *)synth_host_vx(vi))[9];
            e2 += ((float)par[0][TP_E2] * (1.0f / 127.0f) - e2) * WT_SLEW;   /* (glide_to: a chunk's share) */
            lvl *= decay;                                                  /* (wt_chunk: the decay, before the scan) */
            want = (e2 + off * lvl) * (float)(WT_FRAMES - 1);
            if (!(pos[k] - want <= 1e-3f && pos[k] - want >= -1e-3f) && bad < 0)   /* (a NaN is a difference) */
                bad = k;
        }
        {   /* the level the same coefficient leaves: exp(-6.9 (a chunk / the knob's time)), three times */
            seen = ((const float *)synth_host_vx(vi))[7];
            bad_lvl = !(seen - lvl <= 1e-5f * lvl && seen - lvl >= -1e-5f * lvl);   /* (a NaN is a difference) */
        }
        ok = bad < 0 && !bad_lvl && pos[1] > pos[0] && ((const float *)synth_host_vx(vi))[12] == 1.0f &&
             !memcmp(snap, synth_host_wt_case(vi), sizeof snap);
        snprintf(what, sizeof what, "frames_legato: a held legato keeps o[7] (%.4f -> %.4f, the decay's %.4f; no case "
                 "written) while the scan is where glide_to's step puts it (%.3f -> %.3f -> %.3f -> %.3f, computed)%s",
                 (double)lvl0, (double)seen, (double)lvl, (double)pos[0], (double)pos[1], (double)pos[2],
                 (double)pos[3], ok ? "" : " — NOT");
        check(what, fin && ok);
    }
    wt_cross_live();
    synth_all_off(S, -1);
}

/* the Sub page's numbers, read off the voice's own block (synth_host_vx: frames.h wt_t, o[9] the scan's frame position
 * in frames, 0..WT_FRAMES - 1). A knob's byte, the track's LFO and the scan envelope all reach the scan, and add. Each
 * term has a number of its own, and none of them is taken from the path it judges: the knob's and the envelope's are
 * the byte's share of the table's travel, and the LFO's is the same LFO measured on a full-range knob that is not the
 * scan (wt_lfo_bytes), carried in by the knob's own ratio. A lock is its own case: pf() adds the LFO to the LOCK when
 * there is one, so the envelope rides the lock and the page's byte is not read at all. The note is a fresh one (its
 * knobs are at their bytes at once, synth.c's E_GLIDE is skipped) and one chunk is rendered, the chunk that builds the
 * Sub page's coefficients and steps the envelope */
static const float *wt_of(int vi) { return (const float *)synth_host_vx(vi); }

/* a frames note on track 0, the amp envelope held flat, the Sub page's bytes, the scan knob and the track's LFO as
 * given (lfo_amt < 0: no LFO; a wave LFO, a square, on the synth module's knob 1 = the scan, restarting on the note);
 * the voice's block one chunk later, or 0 when no frames voice sounds */
static const float *wt_scan_run(int x1, int x2, int x4, int scan, int lfo_amt, int lock)
{
    int fin = 1, vi;
    reset();
    sound_default(par[0], EG_FRAMES);
    par[0][TP_A] = 0;
    par[0][TP_S] = 127;
    par[0][TP_E2] = (uint8_t)scan;
    par[0][TP_X1] = (uint8_t)x1;
    par[0][TP_X2] = (uint8_t)x2;
    par[0][TP_X3] = 0;
    par[0][TP_X4] = (uint8_t)x4;
    if (lfo_amt >= 0) {
        par[0][TP_LTYPE] = LT_WAVE;
        par[0][TP_LSPEED] = 0;
        par[0][TP_LAMT] = (uint8_t)lfo_amt;
        par[0][TP_LDEST] = LD_SYNTH;
        par[0][TP_LX] = 1;
        par[0][TP_LX2] = 0;                    /* (VSHAPE_N's square: one value a half cycle, the first chunk's +1) */
    }
    synth_lock(S, 0, TP_E2, lock);
    synth_note_on(S, 0, 60, 127, 0, 1);
    vi = wt_voice();
    if (vi < 0)
        return 0;
    block(SY_CHUNK, &fin);
    return wt_of(vi);
}

/* the same square LFO's offset in knob units (bytes), measured where it is not the scan: a frames track whose LFO moves
 * the cutoff (LD_FILTER, LX 0 - a knob of the whole 0..127, the travel the scan's has), as MOD VIEW publishes it
 * (synth.h synth_mod.loff, the parameter's own units for the parameter the LFO moves; lp says which one it resolved).
 * Nothing of the frames scan is in this number: it is what the scan's own LFO term is judged against */
static int wt_lfo_bytes(int amt, float *bytes)
{
    int fin = 1, ok;
    reset();
    sound_default(par[0], EG_FRAMES);
    par[0][TP_A] = 0;
    par[0][TP_S] = 127;
    par[0][TP_LTYPE] = LT_WAVE;
    par[0][TP_LSPEED] = 0;
    par[0][TP_LAMT] = (uint8_t)amt;
    par[0][TP_LDEST] = LD_FILTER;
    par[0][TP_LX] = 0;
    par[0][TP_LX2] = 0;                            /* (VSHAPE_N's square: one value a half cycle) */
    synth_mod.trk = 0;
    synth_note_on(S, 0, 60, 127, 0, 1);
    if (wt_voice() < 0) {
        synth_mod.trk = 0xFFu;
        return 0;
    }
    block(SY_CHUNK, &fin);
    *bytes = synth_mod.loff;
    ok = synth_mod.lp == TP_CUT && fin;
    synth_mod.trk = 0xFFu;
    return ok;
}

/* the LFO's random shape (VSHAPE_N 4, the 101's sample and hold): a fresh value each cycle, held between wraps. Read as
 * the cutoff LFO's offset (synth_mod.loff) at each chunk, fastest rate: the random shape keeps one value for many
 * chunks and takes a new one at a wrap, the saw (shape 3) moves every chunk, and the new shape's value stays in the
 * amount's reach */
static void lfo_random_tests(void)
{
    enum { NB = 400 };
    float rv[NB], sv[NB];
    int shape, i, fin, rdiff = 0, rchg = 0, schg = 0, inrange = 1;
    char what[256];

    for (shape = 3; shape <= 4; shape++) {
        float *o = shape == 4 ? rv : sv;
        reset();
        sound_default(par[0], EG_FRAMES);
        par[0][TP_A] = 0;
        par[0][TP_S] = 127;
        par[0][TP_LTYPE] = LT_WAVE;
        par[0][TP_LSPEED] = 127;                   /* (30 Hz: a cycle is many chunks) */
        par[0][TP_LAMT] = 127;
        par[0][TP_LDEST] = LD_FILTER;
        par[0][TP_LX] = 0;
        par[0][TP_LX2] = (uint8_t)shape;
        synth_mod.trk = 0;
        synth_note_on(S, 0, 60, 127, 0, 1);
        for (i = 0; i < NB; i++) {
            fin = 1;
            block(SY_CHUNK, &fin);
            o[i] = synth_mod.loff;
        }
        synth_mod.trk = 0xFFu;
    }
    for (i = 1; i < NB; i++) {
        rchg += rv[i] != rv[i - 1];
        schg += sv[i] != sv[i - 1];
    }
    for (i = 0; i < NB; i++) {
        inrange &= rv[i] >= -128.0f && rv[i] <= 128.0f;
        rdiff += rv[i] != rv[0];
    }
    snprintf(what, sizeof what, "lfo_random: %d changes in %d chunks (held between wraps), the saw's %d, %d values off the first",
             rchg, NB, schg, rdiff);
    check(what, inrange && rchg >= 3 && rchg < NB / 4 && schg > NB / 2 && rdiff > 0);
}

static void frames_scan_tests(void)
{
    const float last = (float)(WT_FRAMES - 1), knob = 40.0f / 127.0f * last, env = 64.0f / 127.0f * last;
    const float near = 1e-3f;
    const float *b;
    float k = -1.0f, lfo = -1.0f, lfo_b = -1.0f, solo = -1.0f, lk = -1.0f, le = -1.0f, all = -1.0f, pair = -1.0f;
    float lk_env = -1.0f;
    int ok;
    char what[256];

    b = wt_scan_run(0, 0, 0, 40, -1, LOCK_NONE);      /* (X1 0, X2 0, X4 up, scan 40: no LFO, no lock) */
    if (b)
        k = b[9];
    ok = fabs_f(k - knob) <= near;
    snprintf(what, sizeof what, "frames_scan_knob: scan 40, nothing else: o[9] %.4f of the knob's %.4f frames",
             (double)k, (double)knob);
    check(what, ok);

    /* the LFO's term, from outside the scan: the same LFO's offset on the cutoff (a full-range knob), carried into
     * frames by the knob's own ratio (k frames for 40 bytes). A scan that took only part of the LFO's offset — or an
     * offset of its own — fails the two checks below, whatever it reports for itself */
    ok = wt_lfo_bytes(72, &lfo_b);
    lfo = lfo_b * (k / 40.0f);
    snprintf(what, sizeof what, "frames_scan_lfo_ref: the same square LFO moves a full-range knob %.4f bytes, so the "
             "scan's term is %.4f frames", (double)lfo_b, (double)lfo);
    check(what, ok && lfo_b > 0.0f && lfo > 0.0f && lfo < last);

    b = wt_scan_run(0, 0, 0, 0, 72, LOCK_NONE);       /* (the scan at 0: nothing but the LFO is in the position) */
    if (b)
        solo = b[9];
    ok = fabs_f(solo - lfo) <= near;
    snprintf(what, sizeof what, "frames_scan_lfo: the scan where the LFO alone puts it: o[9] %.4f of the %.4f frames "
             "its %.4f bytes are", (double)solo, (double)lfo, (double)lfo_b);
    check(what, ok);

    b = wt_scan_run(0, 0, 0, 40, 72, LOCK_NONE);      /* (the knob and the LFO: the two terms, unsaturated) */
    if (b)
        pair = b[9];
    ok = fabs_f(pair - k - lfo) <= near && pair > k && pair < last;
    snprintf(what, sizeof what, "frames_scan_lfo_add: scan 40 and the LFO: o[9] %.4f = the knob's %.4f + the LFO's "
             "%.4f", (double)pair, (double)k, (double)lfo);
    check(what, ok);

    b = wt_scan_run(64, 0, 0, 40, -1, LOCK_NONE);     /* (the envelope's own 64/127 of the travel, on the knob) */
    if (b)
        le = b[9];
    ok = fabs_f(le - k - env) <= near && le > k;
    snprintf(what, sizeof what, "frames_scan_env: X1 64, an attack at once: o[9] %.4f of the knob's %.4f + the "
             "envelope's %.4f frames", (double)le, (double)k, (double)env);
    check(what, ok);

    b = wt_scan_run(64, 0, 0, 40, 72, LOCK_NONE);     /* (all three: the sum, and it fits the table) */
    if (b)
        all = b[9];
    ok = fabs_f(all - k - lfo - env) <= near && all > le && all < last;
    snprintf(what, sizeof what, "frames_scan_sum: the knob, the LFO and the envelope: o[9] %.4f = %.4f + %.4f + "
             "%.4f, inside the table's %.0f frames", (double)all, (double)k, (double)lfo, (double)env, (double)last);
    check(what, ok);

    /* a lock, not the knob: the page's byte is 100 and the lock 20, so the scan is the lock's and the envelope rides it */
    b = wt_scan_run(0, 0, 0, 100, -1, 20);
    if (b)
        lk = b[9];
    ok = fabs_f(lk - 20.0f / 127.0f * last) <= near;
    snprintf(what, sizeof what, "frames_scan_lock: scan 100 with a lock at 20: o[9] %.4f of the lock's %.4f frames",
             (double)lk, (double)(20.0f / 127.0f * last));
    check(what, ok);
    b = wt_scan_run(64, 0, 0, 100, -1, 20);
    if (b)
        lk_env = b[9];
    ok = fabs_f(lk_env - lk - env) <= near;
    snprintf(what, sizeof what, "frames_scan_lock_env: the envelope rides the lock: o[9] %.4f = the lock's %.4f + "
             "%.4f, not the page's byte", (double)lk_env, (double)lk, (double)env);
    check(what, ok);

    synth_all_off(S, -1);
}

/* the engine's two pages as the metadata says them, through BOTH APIs: sound_default and the screen take their rows
 * from tp_info, the LFO's and the lock editor's names from tp_info_par, so a row written in one place only - or a field
 * that disagrees between them - leaves one reader with another range, kind or default. The bytes are checked too: an
 * out-of-range E1 or direction byte must be named as the engine plays it (frames_fit, frames.h wt_prep / wt_sub), and
 * sound_default must write the page's four zeros over whatever the buffer held */
static void frames_pages_tests(void)
{
    static const char *const NAME[4] = {"scan env", "attack", "decay", "direction"};
    static const uint8_t KIND[4] = {PK_PCT, PK_MS, PK_MS, PK_NAMES};
    static const uint8_t HI[4] = {127, 127, 127, 1};
    uint8_t p[NTP];
    char num[16], unit[8];
    int k, ok;
    char what[200];

    memset(p, 0xAA, sizeof p);
    sound_default(p, EG_FRAMES);
    ok = p[TP_ENGINE] == EG_FRAMES;
    for (k = 0; k < 4; k++) {
        const tp_info_t *a = tp_info(TP_X1 + k, EG_FRAMES), *c = tp_info_par(TP_X1 + k, p);
        if (!a || !c) {
            ok = 0;
            continue;
        }
        ok &= !strcmp(a->name, NAME[k]) && a->lo == 0 && a->hi == HI[k] && a->def == 0 && a->kind == KIND[k];
        ok &= !strcmp(a->name, c->name) && a->lo == c->lo && a->hi == c->hi && a->def == c->def && a->kind == c->kind &&
              a->names == c->names;
        ok &= p[TP_X1 + k] == 0;                   /* (0xAA over it: the four defaults, all 0) */
    }
    k = TP_X4;
    ok &= tp_info(k, EG_FRAMES)->names && !strcmp(tp_info(k, EG_FRAMES)->names[0], "up") &&
          !strcmp(tp_info(k, EG_FRAMES)->names[1], "down");
    snprintf(what, sizeof what, "frames_pages: X1..X4 scan env %% / attack ms / decay ms / direction up|down, tp_info "
             "and tp_info_par the same, sound_default's four over 0xAA");
    check(what, ok);

    /* E1: the table, the nine by name, both APIs, and a byte past them named as the engine plays it (wt_prep clamps it
     * to the tables this build has) */
    ok = tp_info(TP_E1, EG_FRAMES)->kind == PK_NAMES && tp_info(TP_E1, EG_FRAMES)->hi == 8 &&
         !strcmp(tp_info(TP_E1, EG_FRAMES)->names[0], "shapes") && !strcmp(tp_info(TP_E1, EG_FRAMES)->names[8], "chirp") &&
         tp_info_par(TP_E1, p)->names == tp_info(TP_E1, EG_FRAMES)->names;
    tp_text(TP_E1, 127, EG_FRAMES, num, unit);
    ok &= !strcmp(num, "chirp");
    tp_text_par(TP_E1, 127, p, num, unit);
    ok &= !strcmp(num, "chirp");
    check("frames_pages_e1: the table's nine by name (chirp the last), a byte past them is chirp in both texts", ok);

    /* the direction: 0 up, any other byte down - what wt_sub reads - in both texts */
    tp_text(TP_X4, 2, EG_FRAMES, num, unit);
    ok = !strcmp(num, "down");
    snprintf(what, sizeof what, "frames_pages_x4: a stored direction of 2 names \"%s\" in tp_text", num);
    tp_text_par(TP_X4, 2, p, num, unit);
    ok &= !strcmp(num, "down");
    snprintf(what + strlen(what), sizeof what - strlen(what), " and \"%s\" in tp_text_par (0 is \"", num);
    tp_text(TP_X4, 0, EG_FRAMES, num, unit);
    ok &= !strcmp(num, "up");
    snprintf(what + strlen(what), sizeof what - strlen(what), "%s\")", num);
    check(what, ok);
}

/* ---- lp+bp (FT_LPBP): the lp12 stage's low-pass with its band-pass mixed in at 0.6 (h1's ECLIPSE) ---- */
/* one hybrid note three times, the filter lp12, bp12 and lp+bp: the stage's state does not depend on which output
 * is taken, so lp+bp's samples are lp + (bp - lp) * 0.6 of the other two's; the amp and the pan after the filter are
 * linear, hence a tolerance and not bytes */
static void lpbp_is_the_mix(void)
{
    static float out[3][N];
    static const uint8_t FT[3] = {FT_LP12, FT_BP12, FT_LPBP};
    int pass, b, i, finite = 1, ok = 1;
    for (pass = 0; pass < 3; pass++) {
        reset();
        sound_default(par[0], EG_HYBRID);
        par[0][TP_RES] = 90; par[0][TP_CUT] = 60; par[0][TP_FENV] = 64; par[0][TP_KTRK] = 64;
        par[0][TP_LTYPE] = LT_OFF; par[0][TP_CTYPE] = CT_OFF;
        par[0][TP_SEND1] = par[0][TP_SEND2] = 0; par[0][TP_PAN] = 64;
        par[0][TP_FTYPE] = FT[pass];
        synth_note_on(S, 0, 48, 100, 0, 1);
        for (b = 0; b < 40; b++)
            block(N, &finite);
        memcpy(out[pass], L, sizeof L);
    }
    for (i = 0; i < N; i++) {
        float lp = out[0][i], bp = out[1][i], want = lp + (bp - lp) * 0.6f;
        if (fabs_f(out[2][i] - want) > 1e-5f * (1.0f + fabs_f(lp) + fabs_f(bp)))
            ok = 0;
    }
    printf("    lp+bp: rms lp %.4f bp %.4f lp+bp %.4f\n", (double)rms_d(out[0], N), (double)rms_d(out[1], N),
           (double)rms_d(out[2], N));
    check("lpbp_is_the_mix: lp+bp is lp + (bp - lp) * 0.6, sample for sample", ok && finite);
    check("lpbp_is_the_mix: it sounds, and is neither lp12 nor bp12",
          rms_d(out[2], N) > 0.0f && memcmp(out[2], out[0], sizeof out[0]) && memcmp(out[2], out[1], sizeof out[1]));
}

/* ---- VOX (engine 6): the seam on the voice path, its knobs and its note kinds ---- */
/* the host's view of a VOX voice's notes: synth_host_vox_notes returns the last kind taken (VOX_FRESH, VOX_RESTRIKE,
 * VOX_LEGATO; -1 none) and writes n[0..2], the counts of fresh, re-strike and legato since its last fresh note */
static void vox_seam_tests(void)
{
    static const char *const KN[4] = {"vowel", "body", "effort", "vibrato"};
    uint8_t p[NTP];
    int k, ok = 1;
    check("vox_roster: EG_VOX is 6, NENGINE 9, named vox, offered, a voice engine",
          EG_VOX == 6 && NENGINE == 9 && EG_OFFERED == 0x1FFu && !strcmp(EG_NAME[EG_VOX], "vox") &&
              ((EG_OFFERED >> EG_VOX) & 1u) && eg_valid(EG_VOX) && eg_synth(EG_VOX) && eg_meng(EG_VOX));
    for (k = 0; k < 4; k++)
        ok &= !strcmp(EG_KNOB[EG_VOX][k], KN[k]);
    check("vox_lists: EG_KNOB[EG_VOX] is vowel body effort vibrato", ok);
    ok = 1;
    for (k = 0; k < 4; k++) {
        const tp_info_t *i = tp_info(TP_E1 + k, EG_VOX);
        ok &= !strcmp(i->name, KN[k]) && i->lo == 0 && i->hi == (k == 1 ? VOX_BODY_HI : 127) && i->def == 64 &&
              i->kind == PK_NN;
    }
    {
        char num[16], unit[16];
        tp_text(TP_E2, 200, EG_VOX, num, unit);
        ok &= !strcmp(num, "156");
        tp_text(TP_E2, 128, EG_VOX, num, unit);
        ok &= !strcmp(num, "100");
        tp_text(TP_E2, 127, EG_VOX, num, unit);
        ok &= !strcmp(num, "99");
    }
    check("vox_lists: E1..E4 vowel body effort vibrato, 0..127 (body 0..200), default 64", ok);
    check("vox_lists: X1 air 0..127 at 0, X2 human 0..127 at 64, X3 soft and X4 close 0..127 at 0",
          !strcmp(tp_info(TP_X1, EG_VOX)->name, "air") && tp_info(TP_X1, EG_VOX)->lo == 0 &&
              tp_info(TP_X1, EG_VOX)->hi == 127 && tp_info(TP_X1, EG_VOX)->def == 0 &&
              tp_info(TP_X1, EG_VOX)->kind == PK_NN && !strcmp(tp_info(TP_X2, EG_VOX)->name, "human") &&
              tp_info(TP_X2, EG_VOX)->lo == 0 && tp_info(TP_X2, EG_VOX)->hi == 127 &&
              tp_info(TP_X2, EG_VOX)->def == 64 && tp_info(TP_X2, EG_VOX)->kind == PK_NN &&
              !strcmp(tp_info(TP_X3, EG_VOX)->name, "soft") && tp_info(TP_X3, EG_VOX)->lo == 0 &&
              tp_info(TP_X3, EG_VOX)->hi == 127 && tp_info(TP_X3, EG_VOX)->def == 0 &&
              !strcmp(tp_info(TP_X4, EG_VOX)->name, "close") && tp_info(TP_X4, EG_VOX)->lo == 0 &&
              tp_info(TP_X4, EG_VOX)->hi == 127 && tp_info(TP_X4, EG_VOX)->def == 0);
    sound_default(p, EG_VOX);
    check("vox_lists: sound_default(vox) is vowel..vibrato 64, air 0, human 64, the X page ordinary and lockable, poly",
          p[TP_ENGINE] == EG_VOX && p[TP_E1] == 64 && p[TP_E2] == 64 && p[TP_E3] == 64 && p[TP_E4] == 64 &&
              p[TP_X1] == 0 && p[TP_X2] == 64 && p[TP_X3] == 0 && p[TP_X4] == 0 && p[TP_VMODE] == VM_POLY &&
              p[TP_OCT] == 2 && !no_lock(p, TP_X1) && !no_lock(p, TP_X2) &&
              !strcmp(tp_info_par(TP_X1, p)->name, "air") && !strcmp(tp_info_par(TP_X2, p)->name, "human"));
    ok = 1;
    for (k = TP_E1; k <= TP_E4; k++) {
        const int ix = me_ix(k);
        ok &= ix > 0 && menv_target_ok(p, ix - 1);
    }
    for (k = TP_X1; k <= TP_X4; k++) {
        const int ix = me_ix(k);
        ok &= ix > 0 && menv_target_ok(p, ix - 1);
    }
    check("vox_lists: every VOX knob is a mod-envelope target (E1..E4, air, human, soft, close)", ok);
}
/* the note kinds through synth_note_on / synth_note_off: legato, re-strike and fresh, on the engine's o[] slots */
static void vox_nk_track(int vmode)
{
    reset();
    sound_default(par[0], EG_VOX);
    par[0][TP_VMODE] = (uint8_t)vmode;
    reset_keep_par();
}
/* a held VOX note for n chunks from the track's set-up: the least and the most of knob k as its voice took it, in bytes */
static void vox_range(int k, int n, float *lo, float *hi)
{
    int fin = 1, b;
    *lo = 1e9f;
    *hi = -1e9f;
    reset_keep_par();
    synth_note_on(S, 0, 60, 100, 0, 1);
    for (b = 0; b < n; b++) {
        block(SY_CHUNK, &fin);
        const float x = synth_host_voice_cfg(S, me_voice(60), SHC_E0 + k) * 127.0f;
        *lo = fm_minf(*lo, x);
        *hi = fm_maxf(*hi, x);
    }
}
/* BODY past 127 (VOX_BODY_HI), and what moves it: from 127 or less nothing passes 127, from past it all reaches 200; the depth
 * is a 127-step knob's; the ceiling is the track's own value, its lock's first, and not what an envelope made of it */
static void vox_body_tests(void)
{
    static const struct { int body, amt; float lo, hi; } L4[3] = {{120, 127, -1.0f, 127.0f}, {180, 127, 52.0f, 200.0f}, {150, 80, 0.0f, 200.0f}};
    float lo, hi, lo2, hi2;
    int k, fin = 1, ok;
    char what[200];
    for (k = 0; k < 3; k++) {
        vox_nk_track(VM_POLY);
        par[0][TP_E2] = (uint8_t)L4[k].body;
        vox_range(1, 4, &lo, &hi);
        ok = fabs_f(hi - (float)L4[k].body) < 0.01f && fabs_f(lo - hi) < 0.01f;
        par[0][TP_LTYPE] = LT_WAVE; par[0][TP_LDEST] = LD_SYNTH; par[0][TP_LX] = 1;
        par[0][TP_LAMT] = (uint8_t)L4[k].amt; par[0][TP_LSPEED] = 80;
        vox_range(1, 1400, &lo, &hi);
        if (k < 2)
            ok &= fabs_f(hi - L4[k].hi) < 0.5f && lo > L4[k].lo;
        else                                     /* (amount 80: 16 / 63 of 127 either side, not of 200) */
            ok &= fabs_f(hi - 150.0f - 127.0f * 16.0f / 63.0f) < 1.5f && fabs_f(150.0f - lo - 127.0f * 16.0f / 63.0f) < 1.5f;
        snprintf(what, sizeof what, "vox_body: %d by hand, and under an LFO at %d it moves %.1f..%.1f", L4[k].body, L4[k].amt,
                 (double)lo, (double)hi);
        check(what, ok);
    }
    vox_nk_track(VM_POLY);                       /* an envelope up at half, from 100 and from 150: 127's depth */
    for (k = 0; k < 2; k++) {
        par[0][TP_E2] = (uint8_t)(k ? 130 : 100);
        me_set(0, TP_E2, 0, 64, 127, 64, k ? 96 : 127, 0);
        vox_range(1, 60, &lo, &hi);
        snprintf(what, sizeof what, "vox_body: an envelope from %d reaches %.1f", k ? 130 : 100, (double)hi);
        check(what, fabs_f(hi - (k ? 130.0f + 127.0f * 32.0f / 63.0f : 127.0f)) < 1.0f);
    }
    par[0][TP_E2] = 180;                         /* the envelope takes BODY to 100, the LFO's top on it is not cut at 127 */
    me_set(0, TP_E2, 0, 64, 127, 64, 24, 0);     /* (-40 / 63 of 127: -80.6) */
    par[0][TP_LTYPE] = LT_WAVE; par[0][TP_LDEST] = LD_SYNTH; par[0][TP_LX] = 1; par[0][TP_LAMT] = 96; par[0][TP_LSPEED] = 80;
    vox_range(1, 1400, &lo, &hi);
    snprintf(what, sizeof what, "vox_body: 180, an envelope down to 99 and an LFO of 65 on it: up to %.1f, not cut at 127", (double)hi);
    check(what, hi > 155.0f);
    for (k = 0; k < 2; k++) {                    /* a lock's value sets the ceiling, not the knob's under it */
        vox_nk_track(VM_POLY);
        par[0][TP_E2] = (uint8_t)(k ? 180 : 64);
        par[0][TP_LTYPE] = LT_WAVE; par[0][TP_LDEST] = LD_SYNTH; par[0][TP_LX] = 1; par[0][TP_LAMT] = 127; par[0][TP_LSPEED] = 80;
        reset_keep_par();
        synth_lock(S, 0, TP_E2, k ? 64 : 180);
        synth_note_on(S, 0, 60, 100, 0, 1);
        hi2 = 0.0f;
        for (int b = 0; b < 1400; b++) {
            block(SY_CHUNK, &fin);
            hi2 = fm_maxf(hi2, synth_host_voice_cfg(S, me_voice(60), SHC_E1) * 127.0f);
        }
        snprintf(what, sizeof what, "vox_body: knob %d, a step's lock at %d: the LFO reaches %.1f", k ? 180 : 64, k ? 64 : 180, (double)hi2);
        check(what, fin && fabs_f(hi2 - (k ? 127.0f : 200.0f)) < 0.5f);
    }
    ok = 1;                                      /* soft and close reach the kernel: by the knob, a lock, an envelope and the LFO */
    for (k = 0; k < 8; k++) {
        const int p = k & 1 ? TP_X4 : TP_X3;
        const vox_t *z;
        vox_nk_track(VM_POLY);
        if (k / 2 == 0)
            par[0][p] = 90;
        if (k / 2 == 2)
            me_set(0, p, 0, 64, 127, 64, 127, 0);
        if (k / 2 == 3) {
            par[0][TP_LTYPE] = LT_WAVE; par[0][TP_LDEST] = LD_SYNTH; par[0][TP_LX] = (uint8_t)(k & 1 ? 7 : 6);
            par[0][TP_LAMT] = 127; par[0][TP_LSPEED] = 80;
        }
        reset_keep_par();
        if (k / 2 == 1)
            synth_lock(S, 0, p, 90);
        synth_note_on(S, 0, 60, 100, 0, 1);
        lo2 = 0.0f;
        for (int b = 0; b < 700; b++) {
            block(SY_CHUNK, &fin);
            z = (const vox_t *)synth_host_vx(me_voice(60));
            lo2 = z ? fm_maxf(lo2, k & 1 ? z->f.ec : z->f.es) : lo2;
        }
        ok &= lo2 > (k / 2 < 2 ? 0.70f : 0.9f) && lo2 <= 1.0f && !no_lock(par[0], p);
    }
    check("vox_body: soft and close reach the voice by the knob, a lock, an envelope and the LFO", fin && ok);
}
static uint64_t vox_hash_f(uint64_t h, const float *x, int n)
{
    const uint8_t *b = (const uint8_t *)x;
    for (int i = 0; i < n * 4; i++)
        h = (h ^ b[i]) * 1099511628211ull;
    return h;
}
/* the same phrases on a PM track, as they made before the legato hook existed (pinned on 74d00edd) */
static uint64_t vox_pm_phrase(int which)
{
    static const int VMODE[4] = {VM_LEGATO, VM_MONO, VM_RETRIG, VM_CARRY};
    uint64_t h = 1469598103934665603ull;
    int b, finite = 1;
    reset();
    sound_default(par[0], EG_PM);
    par[0][TP_VMODE] = (uint8_t)VMODE[which];
    reset_keep_par();
    if (which == 0) {                             /* a held legato change, then the release back to the held key */
        synth_note_on(S, 0, 60, 100, 0, 1);
        for (b = 0; b < 30; b++) { block(N, &finite); h = vox_hash_f(h, L, N); }
        synth_note_on(S, 0, 64, 100, 0, 2);
        for (b = 0; b < 30; b++) { block(N, &finite); h = vox_hash_f(h, L, N); }
        synth_note_off(S, 0, 2);
        for (b = 0; b < 30; b++) { block(N, &finite); h = vox_hash_f(h, L, N); }
    } else if (which == 1) {                      /* a mono re-strike */
        synth_note_on(S, 0, 45, 100, 0, 1);
        for (b = 0; b < 30; b++) { block(N, &finite); h = vox_hash_f(h, L, N); }
        synth_note_on(S, 0, 48, 100, 0, 2);
        for (b = 0; b < 30; b++) { block(N, &finite); h = vox_hash_f(h, L, N); }
    } else if (which == 2) {                      /* retrig's second key while heard */
        synth_note_on(S, 0, 60, 100, 0, 1);
        for (b = 0; b < 30; b++) { block(N, &finite); h = vox_hash_f(h, L, N); }
        synth_note_on(S, 0, 64, 100, 0, 2);
        for (b = 0; b < 30; b++) { block(N, &finite); h = vox_hash_f(h, L, N); }
    } else {                                      /* carry's retune of a sounding voice */
        synth_note_on(S, 0, 60, 100, 0, (1u << TAG_CID_SHIFT) | 1u);
        for (b = 0; b < 30; b++) { block(N, &finite); h = vox_hash_f(h, L, N); }
        synth_note_on(S, 0, 67, 100, 0, (2u << TAG_CID_SHIFT) | 2u);
        for (b = 0; b < 30; b++) { block(N, &finite); h = vox_hash_f(h, L, N); }
    }
    synth_all_off(S, -1);
    return finite ? h : 0;
}
static void vox_kind_tests(void)
{
    int fin = 1, b, k, vi, vi0, vi1, n[3], n0[3], ok;
    const vox_t *z;
    char what[256];

    /* legato mode: a second key while the first is held, a third, then the release back to the held key */
    vox_nk_track(VM_LEGATO);
    synth_note_on(S, 0, 60, 100, 0, 1);
    for (b = 0; b < 4; b++) block(N, &fin);
    vi = me_voice(60);
    ok = vi >= 0 && synth_host_vox_notes(S, vi, n) == VOX_FRESH && n[0] == 1 && n[1] == 0 && n[2] == 0;
    synth_note_on(S, 0, 64, 100, 0, 2);
    for (b = 0; b < 2; b++) block(N, &fin);
    ok &= synth_host_vox_notes(S, vi, n) == VOX_LEGATO && n[0] == 1 && n[1] == 0 && n[2] == 1 && me_voice(64) == vi;
    synth_note_on(S, 0, 67, 100, 0, 3);
    for (b = 0; b < 2; b++) block(N, &fin);
    ok &= synth_host_vox_notes(S, vi, n) == VOX_LEGATO && n[2] == 2 && me_voice(67) == vi;
    synth_note_off(S, 0, 3);
    for (b = 0; b < 2; b++) block(N, &fin);
    ok &= synth_host_vox_notes(S, vi, n) == VOX_LEGATO && n[0] == 1 && n[1] == 0 && n[2] == 3 &&
          synth_host_voice_note(S, vi) == 64 && synth_voices_used(S) == 1;
    check("vox_kinds: legato mode: a held second key, a third, releasing back to the held key: three legato changes",
          fin && ok);

    /* legato mode after the amp's release: a re-strike on the same voice */
    vox_nk_track(VM_LEGATO);
    par[0][TP_R] = 100;                           /* a long release: the voice is still in ENV_RELEASE */
    reset_keep_par();
    synth_note_on(S, 0, 60, 100, 0, 1);
    for (b = 0; b < 4; b++) block(N, &fin);
    vi = me_voice(60);
    synth_note_off(S, 0, 1);
    block(N, &fin);
    ok = vi >= 0 && synth_host_voice_astage(S, vi) == ENV_RELEASE && synth_host_vox_notes(S, vi, n) == VOX_FRESH &&
         n[0] == 1 && n[1] == 0 && n[2] == 0;
    synth_note_on(S, 0, 64, 100, 0, 2);
    block(N, &fin);
    ok &= me_voice(64) == vi && synth_host_vox_notes(S, vi, n) == VOX_RESTRIKE && n[0] == 1 && n[1] == 1 && n[2] == 0;
    check("vox_kinds: legato mode after the amp's release: a re-strike on the same voice", fin && ok);

    /* mono mode, a second key after a render: a re-strike on the same voice */
    vox_nk_track(VM_MONO);
    synth_note_on(S, 0, 45, 100, 0, 1);
    for (b = 0; b < 4; b++) block(N, &fin);
    vi = me_voice(45);
    synth_note_on(S, 0, 48, 100, 0, 2);
    for (b = 0; b < 2; b++) block(N, &fin);
    ok = vi >= 0 && me_voice(48) == vi && synth_host_vox_notes(S, vi, n) == VOX_RESTRIKE && n[0] == 1 && n[1] == 1 &&
         n[2] == 0;
    check("vox_kinds: mono mode, a second key after a render: a re-strike on the same voice", fin && ok);

    /* mono mode, a re-strike off a chunk boundary (257 frames rendered: pos 1): the pending note's chunk
     * configuration runs before its first vox_run, so the new pitch and restarted gestures take effect at once and
     * the 63 frames left in the chunk sound */
    {
        static float raw[SY_CHUNK];
        static uint8_t rawk[SY_CHUNK];
        float pk = 0.0f;
        int i;
        vox_nk_track(VM_MONO);
        synth_note_on(S, 0, 45, 100, 0, 1);
        block(256, &fin);
        block(1, &fin);
        vi = me_voice(45);
        ok = vi >= 0 && synth_host_vox_notes(S, vi, n) == VOX_FRESH && n[0] == 1 && n[1] == 0 && n[2] == 0;
        synth_note_on(S, 0, 48, 100, 0, 2);
        synth_host_raw = raw;
        synth_host_raw_k = rawk;
        synth_host_raw_n = synth_host_raw_nk = 0;
        block(63, &fin);
        synth_host_raw = 0;
        z = vi >= 0 ? (const vox_t *)synth_host_vx(vi) : 0;
        for (i = 0; i < (int)synth_host_raw_n && i < (int)SY_CHUNK; i++)
            if (fabs_f(raw[i]) > pk)
                pk = fabs_f(raw[i]);
        ok &= z && z->ta && z->tb && z->inc != 0u && synth_host_vox_notes(S, vi, n) == VOX_RESTRIKE && n[0] == 1 &&
              n[1] == 1 && n[2] == 0 && synth_host_voice_note(S, vi) == 48 && synth_host_raw_n == 63 && pk > 0.01f;
        if (z) {
            const double f = (double)z->inc * 22050.0 / 4294967296.0;   /* MIDI 48 with its scoop: 125..131 Hz */
            ok &= f > 120.0 && f < 132.0;
        }
        snprintf(what, sizeof what, "vox_kinds: mono re-strike at frame 257 (pos 1): the glottal table is latched, the new "
                 "pitch is applied and the 63 frames sound (raw peak %.4f)", (double)pk);
        check(what, fin && ok);
    }

    /* mono mode: A and B before the first render, then B released back to A and C pressed before the next render: the
     * legato change marks the sounding voice in o[3], so C is a re-strike, not a fresh note, and keeps B's counters */
    vox_nk_track(VM_MONO);
    synth_note_on(S, 0, 60, 100, 0, 1);
    synth_note_on(S, 0, 64, 90, 0, 2);
    for (b = 0; b < 2; b++) block(N, &fin);
    vi = me_voice(64);
    ok = vi >= 0 && synth_host_vox_notes(S, vi, n) == VOX_FRESH && n[0] == 1 && n[1] == 0 && n[2] == 0 &&
         synth_host_voice_note(S, vi) == 64;
    synth_note_off(S, 0, 2);
    synth_note_on(S, 0, 67, 100, 0, 3);
    for (b = 0; b < 2; b++) block(N, &fin);
    ok &= me_voice(67) == vi && synth_host_voice_note(S, vi) == 67 &&
          synth_host_vox_notes(S, vi, n) == VOX_RESTRIKE && n[0] == 1 && n[1] == 1 && n[2] == 0;
    check("vox_kinds: mono mode, B released back to A and C pressed before the next render: a re-strike, not a fresh "
          "note", fin && ok);

    /* mono / retrig mode, a second key before the first note has rendered: one fresh note with the newer note and
     * velocity, no re-strike counted */
    for (k = 0; k < 2; k++) {
        vox_nk_track(k ? VM_RETRIG : VM_MONO);
        synth_note_on(S, 0, 60, 100, 0, 1);
        synth_note_on(S, 0, 64, 90, 0, 2);
        for (b = 0; b < 2; b++) block(N, &fin);
        vi = me_voice(64);
        z = vi >= 0 ? (const vox_t *)synth_host_vx(vi) : 0;
        ok = vi >= 0 && synth_host_voice_note(S, vi) == 64 && z->f.vel == 90 &&
             synth_host_vox_notes(S, vi, n) == VOX_FRESH && n[0] == 1 && n[1] == 0 && n[2] == 0 &&
             synth_voices_used(S) == 1 && synth_host_voice_vel(S, vi) > 90.0f / 127.0f - 0.001f;
        snprintf(what, sizeof what, "vox_kinds: %s mode, a second key before the first rendered: one fresh note with the "
                 "second key's note and velocity (vel %u), no re-strike", k ? "retrig" : "mono",
                 (unsigned)(z ? z->f.vel : 0));
        check(what, fin && ok);
    }

    /* legato mode, a change before the first render: the waiting fresh note is kept, with the newer note and
     * velocity, no legato counted */
    vox_nk_track(VM_LEGATO);
    synth_note_on(S, 0, 60, 100, 0, 1);
    synth_note_on(S, 0, 64, 90, 0, 2);
    for (b = 0; b < 2; b++) block(N, &fin);
    vi = me_voice(64);
    z = vi >= 0 ? (const vox_t *)synth_host_vx(vi) : 0;
    check("vox_kinds: a legato change before the first render keeps the waiting fresh note (the newer note 64 and "
          "velocity 90), no legato counted",
          fin && vi >= 0 && synth_host_voice_note(S, vi) == 64 && z->f.vel == 90 &&
              synth_host_vox_notes(S, vi, n) == VOX_FRESH && n[0] == 1 && n[1] == 0 && n[2] == 0 &&
              synth_voices_used(S) == 1);

    /* retrig mode, a second key while the voice is heard: a fresh note on another voice, the first's counts unchanged */
    vox_nk_track(VM_RETRIG);
    synth_note_on(S, 0, 60, 100, 0, 1);
    for (b = 0; b < 6; b++) block(N, &fin);
    vi0 = me_voice(60);
    ok = vi0 >= 0 && synth_host_vox_notes(S, vi0, n0) == VOX_FRESH && n0[0] == 1 && n0[1] == 0 && n0[2] == 0;
    synth_note_on(S, 0, 64, 100, 0, 2);
    for (b = 0; b < 4; b++) block(N, &fin);
    vi1 = me_voice(64);
    ok &= vi1 >= 0 && vi1 != vi0 && synth_host_vox_notes(S, vi1, n) == VOX_FRESH && n[0] == 1 && n[1] == 0 &&
          n[2] == 0;
    synth_host_vox_notes(S, vi0, n);
    snprintf(what, sizeof what, "vox_kinds: retrig mode, a second key while the voice is heard: a fresh note on voice %d "
             "(the first, %d, unchanged: %d %d %d)", vi1, vi0, n[0], n[1], n[2]);
    ok &= n[0] == n0[0] && n[1] == n0[1] && n[2] == n0[2];
    check(what, fin && ok);

    /* retrig with the pool full: a fresh note on the same voice after its fall (a distinct velocity, and vox_t.vel
     * after the fall, so a new kernel attack is told apart from merely updating the voice's metadata) */
    vox_nk_track(VM_RETRIG);
    synth_limit(S, 1);
    synth_note_on(S, 0, 60, 100, 0, 1);
    for (b = 0; b < 6; b++) block(N, &fin);
    vi = me_voice(60);
    ok = vi >= 0 && synth_host_vox_notes(S, vi, n) == VOX_FRESH && n[0] == 1;
    synth_note_on(S, 0, 64, 90, 0, 2);
    for (b = 0; b < 80 && !(synth_host_voice_phase(S, vi) == 0 && synth_host_voice_note(S, vi) == 64); b++)
        block(16, &fin);
    z = vi >= 0 ? (const vox_t *)synth_host_vx(vi) : 0;
    ok &= z && z->f.vel == 90 && synth_host_voice_note(S, vi) == 64 && synth_host_voice_phase(S, vi) == 0 &&
          synth_host_vox_notes(S, vi, n) == VOX_FRESH && n[0] == 1 && n[1] == 0 && n[2] == 0 &&
          synth_voices_used(S) == 1;
    snprintf(what, sizeof what, "vox_kinds: retrig with the pool full: a fresh note on the same voice after its fall "
             "(note 64, vel %u)", (unsigned)(z ? z->f.vel : 0));
    check(what, fin && ok);
    synth_limit(S, NVOICE);
    synth_all_off(S, -1);

    /* carry mode, a carried chord note: one legato change on the carried voice */
    vox_nk_track(VM_CARRY);
    synth_note_on(S, 0, 60, 100, 0, (1u << TAG_CID_SHIFT) | 1u);
    for (b = 0; b < 6; b++) block(N, &fin);
    vi = me_voice(60);
    ok = vi >= 0 && synth_host_vox_notes(S, vi, n) == VOX_FRESH && n[0] == 1 && n[1] == 0 && n[2] == 0;
    synth_note_on(S, 0, 67, 100, 0, (2u << TAG_CID_SHIFT) | 2u);
    for (b = 0; b < 2; b++) block(N, &fin);
    ok &= me_voice(67) == vi && synth_host_vox_notes(S, vi, n) == VOX_LEGATO && n[0] == 1 && n[1] == 0 && n[2] == 1;
    check("vox_kinds: carry mode, a carried chord note: one legato change on the carried voice", fin && ok);

    /* the hook's three call sites are VOX's alone: the same phrases on a PM track are the bytes they made before the
     * hook existed */
    {
        static const uint64_t PIN[4] = {0x917751DC5BB88730ull, 0x64F29352DDD4FB69ull, 0x2F47A4A6829C7280ull,
                                        0x31B12E51942D224Bull};
        static const char *const NM[4] = {"legato change and return", "mono re-strike", "retrig second key",
                                          "carry retune"};
        for (k = 0; k < 4; k++) {
            const uint64_t got = vox_pm_phrase(k);
            snprintf(what, sizeof what, "vox_hook_off_pm: the %s phrase on a PM track is the pre-hook bytes (%016llX)",
                     NM[k], (unsigned long long)got);
            check(what, got == PIN[k]);
        }
    }
}

/* the pitch a vox_t's phase increment makes, in MIDI cents (the twin's chunk_trace cents) */
static double vox_pitch_cents(uint32_t inc)
{
    const double f0 = (double)inc * 22050.0 / 4294967296.0;
    return 1200.0 * log2(f0) + 6900.0 - 1200.0 * log2(440.0);
}

/* Review focus 3 through the synth API: a legato change and the return to the held key have no scoop and dip the
 * vibrato by half (the same note's legato against the held note), and a mono re-strike is the voice's event 1 at
 * seed + 1 from the twin's two-event phrase, its audio continuing the old note's state without a click. The causal
 * traces are the twin's (tests/fixtures/vox_ref.json) at the synth's voice 0 seed */
static void vox_gesture_tests(void)
{
    static double tr[VOX_LEGATO_N], trh[VOX_LEGATO_N], trs[VOX_LEGATO_N], trr[VOX_RESTRIKE_SYNTH_N];
    int fin = 1, c, vi, bad = 0, ok = 1, n[3];
    const vox_t *z;
    double worst = 0.0, worst_h = 0.0, worst_s = 0.0, worst_r = 0.0, worst_pre = 0.0, max_dip = 0.0;
    char what[256];

    /* a legato change 57 -> 64 and the release back to the held 57 */
    vox_nk_track(VM_LEGATO);
    par[0][TP_PORTA] = 0;                         /* the twin's causal default: no portamento */
    reset_keep_par();
    synth_note_on(S, 0, 57, VOX_LEGATO_VEL, 0, 1);
    block(SY_CHUNK, &fin);
    vi = me_voice(57);
    z = vi >= 0 ? (const vox_t *)synth_host_vx(vi) : 0;
    ok &= vi == 0 && z != 0;
    if (z)
        tr[0] = vox_pitch_cents(z->inc);
    for (c = 1; c < VOX_LEGATO_N; c++) {
        if (c == VOX_LEGATO_CHANGE)
            synth_note_on(S, 0, 64, VOX_LEGATO_VEL, 0, 2);
        else if (c == VOX_LEGATO_RET)
            synth_note_off(S, 0, 2);
        block(SY_CHUNK, &fin);
        if (z)
            tr[c] = vox_pitch_cents(z->inc);
    }
    ok &= vi >= 0 && z && z->evn == 3u && synth_host_vox_notes(S, vi, n) == VOX_LEGATO && n[0] == 1 && n[1] == 0 &&
          n[2] == 2;

    /* the same note held, and a legato to the same note 57 at the change */
    vox_nk_track(VM_LEGATO);
    par[0][TP_PORTA] = 0;
    reset_keep_par();
    synth_note_on(S, 0, 57, VOX_LEGATO_VEL, 0, 1);
    block(SY_CHUNK, &fin);
    vi = me_voice(57);
    z = vi >= 0 ? (const vox_t *)synth_host_vx(vi) : 0;
    ok &= vi == 0 && z != 0;
    for (c = 0; c < VOX_LEGATO_N; c++) {
        if (c > 0)
            block(SY_CHUNK, &fin);
        if (z)
            trh[c] = vox_pitch_cents(z->inc);
    }
    vox_nk_track(VM_LEGATO);
    par[0][TP_PORTA] = 0;
    reset_keep_par();
    synth_note_on(S, 0, 57, VOX_LEGATO_VEL, 0, 1);
    block(SY_CHUNK, &fin);
    vi = me_voice(57);
    z = vi >= 0 ? (const vox_t *)synth_host_vx(vi) : 0;
    ok &= vi == 0 && z != 0;
    if (z)
        trs[0] = vox_pitch_cents(z->inc);
    for (c = 1; c < VOX_LEGATO_N; c++) {
        if (c == VOX_LEGATO_CHANGE)
            synth_note_on(S, 0, 57, VOX_LEGATO_VEL, 0, 2);
        block(SY_CHUNK, &fin);
        if (z)
            trs[c] = vox_pitch_cents(z->inc);
    }

    for (c = 0; c < VOX_LEGATO_N; c++) {
        double e = fabs(tr[c] - (double)VOX_LEGATO_CENTS[c]);
        if (e > worst)
            worst = e;
        if (!(e <= 0.5))
            bad++;
        e = fabs(trh[c] - (double)VOX_LEGATO_HELD_CENTS[c]);
        if (e > worst_h)
            worst_h = e;
        if (!(e <= 0.5))
            bad++;
        e = fabs(trs[c] - (double)VOX_LEGATO_SAME_CENTS[c]);
        if (e > worst_s)
            worst_s = e;
        if (!(e <= 0.5))
            bad++;
        if (c < VOX_LEGATO_CHANGE) {
            e = fabs(tr[c] - trh[c]);
            if (e > worst_pre)
                worst_pre = e;
            e = fabs(trs[c] - trh[c]);
            if (e > worst_pre)
                worst_pre = e;
        } else if (c < VOX_LEGATO_CHANGE + 620) {
            /* the dip: the same-note legato's pitch comes off the held note's through the vibrato's half-depth */
            const double d = fabs(trs[c] - trh[c]);
            if (d > max_dip)
                max_dip = d;
        }
    }
    snprintf(what, sizeof what, "vox_legato: the change and return, the held note and the same-note legato are the "
             "twin's causal traces (worst %.3f / %.3f / %.3f cents; before the change %.3f; the dip %.2f cents)",
             worst, worst_h, worst_s, worst_pre, max_dip);
    check(what, fin && ok && bad == 0 && worst_pre <= 0.5 && max_dip > 1.0);

    /* mono mode re-strike: the voice's second event (seed SYNTH_SEED + 1), the twin's two-event phrase (fresh 45,
     * re-strike 48 at chunk 201) */
    vox_nk_track(VM_MONO);
    synth_note_on(S, 0, VOX_RESTRIKE_SYNTH_MIDI0, VOX_RESTRIKE_SYNTH_VEL, 0, 1);
    block(SY_CHUNK, &fin);
    vi = me_voice(VOX_RESTRIKE_SYNTH_MIDI0);
    z = vi >= 0 ? (const vox_t *)synth_host_vx(vi) : 0;
    ok = vi == 0 && z != 0;
    {
        float d0[5] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f}, d1[5] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
        int draws_differ = 0;
        if (z) {
            d0[0] = z->m.vdl;
            d0[1] = z->m.vfd;
            d0[2] = z->m.vph;
            d0[3] = z->sc;
            d0[4] = z->sd;
        }
        for (c = 0; c < VOX_RESTRIKE_SYNTH_CHUNK - 1; c++)
            block(SY_CHUNK, &fin);
        synth_note_on(S, 0, VOX_RESTRIKE_SYNTH_MIDI, VOX_RESTRIKE_SYNTH_VEL, 0, 2);
        for (c = 0; c < VOX_RESTRIKE_SYNTH_N; c++) {
            block(SY_CHUNK, &fin);
            if (z) {
                trr[c] = vox_pitch_cents(z->inc);
                if (c == 0) {
                    d1[0] = z->m.vdl;
                    d1[1] = z->m.vfd;
                    d1[2] = z->m.vph;
                    d1[3] = z->sc;
                    d1[4] = z->sd;
                    draws_differ = d1[0] != d0[0] || d1[1] != d0[1] || d1[2] != d0[2] || d1[3] != d0[3] ||
                                   d1[4] != d0[4];
                }
            }
        }
        ok &= vi >= 0 && me_voice(VOX_RESTRIKE_SYNTH_MIDI) == vi &&
              synth_host_voice_note(S, vi) == VOX_RESTRIKE_SYNTH_MIDI &&
              synth_host_vox_notes(S, vi, n) == VOX_RESTRIKE && n[1] == 1 && z && z->evn == 2u;
        snprintf(what, sizeof what, "vox_restrike: the two attacks draw different onset/vibrato/scoop parameters "
                 "(vdl %g->%g, vfd %g->%g, vph %g->%g, sc %g->%g, sd %g->%g)", (double)d0[0], (double)d1[0],
                 (double)d0[1], (double)d1[1], (double)d0[2], (double)d1[2], (double)d0[3], (double)d1[3],
                 (double)d0[4], (double)d1[4]);
        check(what, fin && draws_differ);
    }
    /* mono re-strike no click: the raw engine output across the event keeps its sample-to-sample steps near the
     * steady signal's; the old reset dropped from the old note's sample to zero at this phase (a 6x step) */
    {
        enum { RC = 54 };
        static float ev[40 * SY_CHUNK], raw[SYNTH_HOST_RAW_MAX];
        static uint8_t rawk[SYNTH_HOST_RAW_MAX];
        double steady = 0.0, event = 0.0, step_ratio;
        int i;
        vox_nk_track(VM_MONO);
        synth_note_on(S, 0, 45, 100, 0, 1);
        for (c = 0; c < RC; c++) {
            synth_host_raw = raw;
            synth_host_raw_k = rawk;
            synth_host_raw_n = synth_host_raw_nk = 0;
            block(SY_CHUNK, &fin);
            synth_host_raw = 0;
            if (c >= RC - 20)
                memcpy(ev + (c - (RC - 20)) * SY_CHUNK, raw, SY_CHUNK * sizeof(float));
        }
        synth_note_on(S, 0, 48, 100, 0, 2);
        for (c = 0; c < 20; c++) {
            synth_host_raw = raw;
            synth_host_raw_k = rawk;
            synth_host_raw_n = synth_host_raw_nk = 0;
            block(SY_CHUNK, &fin);
            synth_host_raw = 0;
            memcpy(ev + (20 + c) * SY_CHUNK, raw, SY_CHUNK * sizeof(float));
        }
        for (i = 1; i < 20 * SY_CHUNK; i++) {
            const double d = fabs((double)ev[i] - (double)ev[i - 1]);
            if (d > steady)
                steady = d;
        }
        for (i = 30 * SY_CHUNK; i < 40 * SY_CHUNK; i++) {
            const double d = fabs((double)ev[i] - (double)ev[i - 1]);
            if (d > steady)
                steady = d;
        }
        for (i = 20 * SY_CHUNK - 1; i < 22 * SY_CHUNK; i++) {
            const double d = fabs((double)ev[i] - (double)ev[i - 1]);
            if (d > event)
                event = d;
        }
        step_ratio = event / steady;
        snprintf(what, sizeof what, "vox_restrike: mono re-strike raw step %.4f across the event, %.3f times the "
                 "steady %.4f", event, step_ratio, steady);
        check(what, fin && steady > 0.0 && step_ratio <= 1.5);
    }
    for (c = 0; c < VOX_RESTRIKE_SYNTH_N; c++) {
        const double e = fabs(trr[c] - (double)VOX_RESTRIKE_SYNTH_CENTS[c]);
        if (e > worst_r)
            worst_r = e;
        if (!(e <= 0.5))
            bad++;
    }
    snprintf(what, sizeof what, "vox_restrike: mono mode's re-strike is the voice's event 1 at seed+1 (MIDI %d, "
             "worst %.3f cents)", VOX_RESTRIKE_SYNTH_MIDI, worst_r);
    check(what, fin && ok && worst_r <= 0.5);
}

/* a voice with a character through every filter: its loops take two and four samples a turn (synth.c char_loop's tape,
 * out_mono), so the odd samples of a stretch split anywhere are theirs too -- the bytes of one 256-frame stretch */
static void char_split_tests(void)
{
    static float cs_l[N], cs_r[N], lref[N], rref[N];
    static const int CT[2] = {CT_TAPE, CT_RING}, piece[6] = {1, 6, 13, 43, 78, 115};
    int c, f, pass, b, k, j, fin = 1;
    char what[120];
    for (c = 0; c < 2; c++)
        for (f = 0; f < NFT; f++) {
            int same = 1;
            for (pass = 0; pass < 2; pass++) {
                reset();
                sound_default(par[0], EG_PM);
                par[0][TP_FTYPE] = (uint8_t)f;
                par[0][TP_CTYPE] = (uint8_t)CT[c];
                par[0][TP_CAMT] = 80;
                par[0][TP_CTONE] = 60;
                par[0][TP_CMIX] = 100;
                par[0][TP_PAN] = (uint8_t)(f & 1 ? 40 : 90);   /* (either side the louder) */
                reset_keep_par();
                synth_note_on(S, 0, 57, 100, 0, 1);
                synth_note_on(S, 0, 64, 110, 0, 2);
                for (b = 0; b < 40; b++) {           /* the first moving gains, then steady ones */
                    if (pass == 0) {
                        block(N, &fin);
                    } else {
                        memset(L, 0, sizeof L); memset(R, 0, sizeof R);
                        memset(S1, 0, sizeof S1); memset(S2, 0, sizeof S2);
                        for (k = 0, j = 0; k < 6; k++) {
                            synth_prepare(S, (uint32_t)piece[k]);
                            synth_render(S, 0, NVOICE, L + j, R + j, S1 + j, S2 + j, (uint32_t)piece[k]);
                            j += piece[k];
                        }
                    }
                    if (b != 1 && b != 39)
                        continue;
                    if (pass == 0) {
                        memcpy(b == 1 ? cs_l : lref, L, sizeof lref);
                        memcpy(b == 1 ? cs_r : rref, R, sizeof rref);
                    } else
                        same &= !memcmp(b == 1 ? cs_l : lref, L, sizeof lref) &&
                                !memcmp(b == 1 ? cs_r : rref, R, sizeof rref);
                }
            }
            snprintf(what, sizeof what, "character %d on filter %d: a stretch split in six renders the bytes of one", CT[c], f);
            check(what, fin && same && fabs_f(lref[100]) + fabs_f(rref[100]) + fabs_f(lref[7]) > 0.0f);
        }
}

/* Review focus 2: a VOX track renders the same samples ahead and in SUB sub-blocks, on either core of the host's
 * two-core run, with a stretch split at frames 1, 7 and 63 */
static void vox_chord(void)
{
    reset();
    sound_default(par[0], EG_VOX);
    reset_keep_par();
    synth_note_on(S, 0, 57, 100, 0, 1);
    synth_note_on(S, 0, 60, 90, 0, 2);
    synth_note_on(S, 0, 64, 110, 0, 3);
    synth_note_on(S, 0, 67, 80, 0, 4);
}
static void vox_render_tests(void)
{
    static float lref[N], rref[N], l2[N], r2[N], g0[4][N], g1[4][N];
    static const int piece[4] = {1, 6, 56, 193};  /* 256 split at frames 1, 7 and 63 */
    int fin = 1, i, k, j, ok, same = 1, pass;

    vox_chord();                                  /* the reference: one 256-frame block, the ahead path on */
    block(N, &fin);
    memcpy(lref, L, sizeof lref);
    memcpy(rref, R, sizeof rref);

    synth_ahead_off = 1u << EG_VOX;               /* a sub-block a call */
    vox_chord();
    block(N, &fin);
    synth_ahead_off = 0u;
    ok = !memcmp(L, lref, sizeof lref) && !memcmp(R, rref, sizeof rref);
    check("vox_render: a sub-block a call (the ahead path off) renders the bytes of the whole-call path", fin && ok);

    vox_chord();                                  /* the stretch split at frames 1, 7 and 63 */
    memset(L, 0, sizeof L); memset(R, 0, sizeof R); memset(S1, 0, sizeof S1); memset(S2, 0, sizeof S2);
    for (k = 0, j = 0; k < 4; k++) {
        synth_prepare(S, (uint32_t)piece[k]);
        synth_render(S, 0, NVOICE, L + j, R + j, S1 + j, S2 + j, (uint32_t)piece[k]);
        j += piece[k];
    }
    ok = j == (int)N && !memcmp(L, lref, sizeof lref) && !memcmp(R, rref, sizeof rref);
    check("vox_render: a stretch split at frames 1, 7 and 63 (1 + 6 + 56 + 193) renders the bytes of one 256-frame "
          "stretch", fin && ok);

    /* the two cores: the voices split between core 1 (0..2) and core 0 (2..16), each into its own group sink, joined by
     * the integer adds, against the all-on-one render */
    for (pass = 0; pass < 2; pass++) {
        vox_chord();
        memset(L, 0, sizeof L); memset(R, 0, sizeof R); memset(S1, 0, sizeof S1); memset(S2, 0, sizeof S2);
        synth_prepare(S, N);
        if (pass == 0) {
            synth_render(S, 0, NVOICE, L, R, S1, S2, N);
        } else {
            memset(g0, 0, sizeof g0);
            memset(g1, 0, sizeof g1);
            synth_render_on(S, 1, 0, 2, &(fq_sink_t){g1[0], g1[1], g1[2], g1[3], FQ_GRP, FQ_SND}, N);
            synth_render_on(S, 0, 2, NVOICE, &(fq_sink_t){g0[0], g0[1], g0[2], g0[3], FQ_GRP, FQ_SND}, N);
            for (j = 0; j < 4; j++) {
                for (i = 0; i < N; i++)
                    fq_add(&g0[j][i], fq_get(&g1[j][i]));
                fq_settle(g0[j], j < 2 ? FQ_GRP : FQ_SND, N);
            }
            for (i = 0; i < N; i++) {
                L[i] += g0[0][i];
                R[i] += g0[1][i];
                S1[i] += g0[2][i];
                S2[i] += g0[3][i];
            }
        }
        if (pass == 0) {
            memcpy(l2, L, sizeof l2);
            memcpy(r2, R, sizeof r2);
        } else
            same = !memcmp(l2, L, sizeof l2) && !memcmp(r2, R, sizeof r2);
    }
    check("vox_render: four VOX voices on either core of the two-core run sum to the all-on-one samples, byte for byte",
          same && fin);
}

/* ---- h1 (engine 8): on the roster, its second page, and the bytes it clamps ---- */
/* X1 is the instrument (X1's order is saved: TIDE 0, KNOT 1, later ones appended), X2 that instrument's algorithm, X3
 * and X4 unused. A byte beyond the instruments plays the last one; an algorithm byte plays the nearest kept algorithm at
 * or below it (a slot cut by the 80 % line is named "-" and keeps its number), else the lowest kept: nothing renumbers */
static void h1_roster_tests(void)
{
    h1_inst_t cut = h1_tide;                     /* (a host-only TIDE whose sixth algorithm was cut) */
    const char *algo[H1_NALGO];
    int k;
    check("h1_roster: EG_H1 is 7, named h1, offered, a voice engine",
          EG_H1 == 8 && NENGINE == 9 && !strcmp(EG_NAME[EG_H1], "h1") && ((EG_OFFERED >> EG_H1) & 1u) && eg_synth(EG_H1) &&
              eg_meng(EG_H1));
    check("h1_x_page: X1 the instrument (0..H1_NINST-1), X3 and X4 unused",
          tp_info(TP_X1, EG_H1)->hi == H1_NINST - 1 && !strcmp(tp_info(TP_X1, EG_H1)->name, "inst") &&
              tp_info(TP_X1, EG_H1)->kind == PK_NAMES && !strcmp(tp_info(TP_X2, EG_H1)->name, "algo") &&
              tp_info(TP_X3, EG_H1)->hi == tp_info(TP_X3, EG_H1)->lo && tp_info(TP_X4, EG_H1)->hi == tp_info(TP_X4, EG_H1)->lo);
    for (k = 0; k < H1_NALGO; k++)
        algo[k] = h1_tide.algo[k];
    algo[5] = "-";
    memcpy(cut.algo, algo, sizeof algo);
    check("h1_clamp: an instrument byte past the count is the last; an algorithm byte the nearest kept at or below it",
          h1_clamp_inst(200) == H1_NINST - 1 && h1_clamp_inst(0) == 0 && h1_clamp_inst(1) == 1 &&
              h1_clamp_algo(H1_INST[H1_TIDE], 9) == 6 && h1_clamp_algo(H1_INST[H1_KNOT], 255) == 7 &&
              h1_clamp_algo(H1_INST[H1_TIDE], 3) == 3 && h1_clamp_algo(&cut, 5) == 4 && h1_clamp_algo(&cut, 0) == 0 &&
              h1_clamp_algo(&cut, 6) == 6);
}

/* the Engine page names its knobs by the instrument (X1), and X2 lists that instrument's algorithms: both through
 * tp_info_par (the page, the reader, the lock editor, the host's names) */
static void h1_names_tests(void)
{
    uint8_t p[NTP];
    const tp_info_t *x2;
    int k, ok = 1;
    sound_default(p, EG_H1);
    p[TP_X1] = H1_KNOT;
    ok &= !strcmp(tp_info_par(TP_E1, p)->name, "bloom") && !strcmp(tp_info_par(TP_E4, p)->name, "warp");
    for (k = 0; k < 4; k++)
        ok &= tp_info_par(TP_E1 + k, p)->def == (h1_knot.knob0[k] * 127 + 50) / 100 && tp_info_par(TP_E1 + k, p)->hi == 127;
    x2 = tp_info_par(TP_X2, p);
    ok &= x2->hi == 7 && x2->kind == PK_NAMES && !strcmp(x2->names[0], "pure") && !strcmp(x2->names[7], "void");
    p[TP_X1] = H1_TIDE;
    ok &= !strcmp(tp_info_par(TP_E1, p)->name, "glow") && !strcmp(tp_info_par(TP_X2, p)->names[0], "moon");
    for (k = 0; k < 4; k++)
        ok &= tp_info_par(TP_E1 + k, p)->def == (h1_tide.knob0[k] * 127 + 50) / 100;
    p[TP_X1] = 200;                              /* (a byte past the instruments: the last one's, as the engine plays it) */
    ok &= !strcmp(tp_info_par(TP_E1, p)->name, H1_INST[H1_NINST - 1]->knob[0]);
    p[TP_X1] = H1_TIDE;                          /* (FOG gone from TIDE before the engine shipped: X2 closes up, comet
                                                  * 5 and abyss 6, each X2 position mapped to h1's own algorithm) */
    ok &= !strcmp(tp_info_par(TP_X2, p)->names[5], "comet") && !strcmp(tp_info_par(TP_X2, p)->names[6], "abyss") &&
          tp_info_par(TP_X2, p)->hi == 6 && h1_tide.hidx[4] == 4 && h1_tide.hidx[5] == 6 && h1_tide.hidx[6] == 7;
    check("h1_names: E1..E4 and X2 named by the instrument (KNOT bloom..warp, pure..void; TIDE glow, moon), defaults its "
          "knob0 x 127 / 100", ok);
    ok = 1;
    p[TP_X1] = H1_PIP;                           /* PIP (X1 2): shape..crunch at 44 25 64 0, its eight algorithms */
    ok &= !strcmp(tp_info_par(TP_E1, p)->name, "shape") && !strcmp(tp_info_par(TP_E2, p)->name, "wobble") &&
          !strcmp(tp_info_par(TP_E3, p)->name, "zap") && !strcmp(tp_info_par(TP_E4, p)->name, "crunch");
    ok &= tp_info_par(TP_E1, p)->def == 44 && tp_info_par(TP_E2, p)->def == 25 && tp_info_par(TP_E3, p)->def == 64 &&
          tp_info_par(TP_E4, p)->def == 0;
    x2 = tp_info_par(TP_X2, p);
    ok &= x2->hi == 7 && !strcmp(x2->names[0], "pulse") && !strcmp(x2->names[2], "pwm") && !strcmp(x2->names[7], "duo");
    check("h1_names: PIP's E1..E4 shape, wobble, zap, crunch at 44 25 64 0; X2 its eight, pulse..duo", ok);
    static const char *const knobs[] = {"fold", "heat", "lean", "sub"};
    static const int defaults[] = {44, 64, 0, 38};
    static const char *const algos[] = {"molten", "acid", "square", "growl", "reed", "hollow", "shred", "quake", "hoover"};
    p[TP_X1] = H1_LAVA;
    ok = 1;
    for (k = 0; k < 4; k++) {
        const tp_info_t *info = tp_info_par(TP_E1 + k, p);
        ok &= !strcmp(info->name, knobs[k]) && info->def == defaults[k];
    }
    x2 = tp_info_par(TP_X2, p);
    ok &= x2->hi == 8 && x2->kind == PK_NAMES;
    for (k = 0; k < x2->hi + 1 && k < H1_NALGO; k++)
        ok &= !strcmp(x2->names[k], algos[k]);
    check("h1_names: LAVA's knob defaults and all nine algorithm names", ok);
    static const char *const tknobs[] = {"chorus", "tape", "glare", "drive"};
    static const int tdefaults[] = {57, 25, 70, 32};
    static const char *const talgos[] = {"cruise", "keys", "slap", "brass", "mall", "lead", "arcade", "night"};
    p[TP_X1] = H1_TURBO;
    ok = 1;
    for (k = 0; k < 4; k++) {
        const tp_info_t *info = tp_info_par(TP_E1 + k, p);
        ok &= !strcmp(info->name, tknobs[k]) && info->def == tdefaults[k];
    }
    x2 = tp_info_par(TP_X2, p);
    ok &= x2->hi == 7 && x2->kind == PK_NAMES;
    for (k = 0; k < 8; k++)
        ok &= !strcmp(x2->names[k], talgos[k]);
    check("h1_names: TURBO's E1..E4 chorus, tape, glare, drive at 57 25 70 32; X2 its eight, cruise..night", ok);
    static const char *const kknobs[] = {"mallet", "ripple", "linger", "sink"};
    static const int kdefaults[] = {64, 38, 64, 10};
    static const char *const kalgos[] = {"pan", "tongue", "kalimba", "marimba", "drops", "gamelan", "bowl", "rain"};
    p[TP_X1] = H1_KOI;
    ok = 1;
    for (k = 0; k < 4; k++) {
        const tp_info_t *info = tp_info_par(TP_E1 + k, p);
        ok &= !strcmp(info->name, kknobs[k]) && info->def == kdefaults[k];
    }
    x2 = tp_info_par(TP_X2, p);
    ok &= x2->hi == 7 && x2->kind == PK_NAMES;
    for (k = 0; k < 8; k++)
        ok &= !strcmp(x2->names[k], kalgos[k]);
    check("h1_names: KOI's E1..E4 mallet, ripple, linger, sink at 64 38 64 10; X2 its eight, pan..rain", ok);
    static const char *const uknobs[] = {"ratio", "depth", "fuzz", "tail"};
    static const int udefaults[] = {25, 57, 10, 57};
    static const char *const ualgos[] = {"keys", "bell", "bass", "brass", "organ", "glass", "metal", "chaos"};
    p[TP_X1] = H1_URCHIN;
    ok = 1;
    for (k = 0; k < 4; k++) {                    /* (h1's knob0 20 45 8 45, as the byte round(knob0 x 127 / 100)) */
        const tp_info_t *info = tp_info_par(TP_E1 + k, p);
        ok &= !strcmp(info->name, uknobs[k]) && info->def == udefaults[k] && info->hi == 127;
    }
    x2 = tp_info_par(TP_X2, p);
    ok &= x2->hi == 7 && x2->kind == PK_NAMES;
    for (k = 0; k < 8; k++)
        ok &= !strcmp(x2->names[k], ualgos[k]);
    check("h1_names: URCHIN's E1..E4 ratio, depth, fuzz, tail at 25 57 10 57; X2 its eight, keys..chaos", ok);
    static const char *const nknobs[] = {"slide", "shake", "press", "dry"};
    static const int ndefaults[] = {44, 38, 64, 13};
    static const char *const nalgos[] = {"brush", "reed", "flute", "erhu", "whistle", "theremin", "fuzz", "glitch"};
    p[TP_X1] = H1_INK;
    ok = 1;
    for (k = 0; k < 4; k++) {                    /* (h1's knob0 35 30 50 10, as the byte round(knob0 x 127 / 100)) */
        const tp_info_t *info = tp_info_par(TP_E1 + k, p);
        ok &= !strcmp(info->name, nknobs[k]) && info->def == ndefaults[k] && info->hi == 127;
    }
    x2 = tp_info_par(TP_X2, p);
    ok &= x2->hi == 7 && x2->kind == PK_NAMES;
    for (k = 0; k < 8; k++)
        ok &= !strcmp(x2->names[k], nalgos[k]);
    check("h1_names: INK's E1..E4 slide, shake, press, dry at 44 38 64 13; X2 its eight, brush..glitch", ok);
    static const char *const hknobs[] = {"fog", "dread", "shiver", "depth"};
    static const int hdefaults[] = {44, 38, 25, 38};
    static const char *const halgos[] = {"seance", "crypt", "wraith", "static", "choir", "bells", "deep", "void"};
    p[TP_X1] = H1_HAUNT;
    ok = 1;
    for (k = 0; k < 4; k++) {                    /* (h1's knob0 35 30 20 30, as the byte round(knob0 x 127 / 100)) */
        const tp_info_t *info = tp_info_par(TP_E1 + k, p);
        ok &= !strcmp(info->name, hknobs[k]) && info->def == hdefaults[k] && info->hi == 127;
    }
    x2 = tp_info_par(TP_X2, p);
    ok &= x2->hi == 7 && x2->kind == PK_NAMES;
    for (k = 0; k < 8; k++)
        ok &= !strcmp(x2->names[k], halgos[k]);
    check("h1_names: HAUNT's E1..E4 fog, dread, shiver, depth at 44 38 25 38; X2 its eight, seance..void", ok);
    static const char *const oknobs[] = {"sweep", "spin", "shimmer", "gravity"};
    static const int odefaults[] = {70, 38, 44, 19};
    static const char *const oalgos[] = {"nebula", "drift", "pulsar", "comet", "quasar", "radio", "warp", "hole"};
    p[TP_X1] = H1_ORBIT;
    ok = 1;
    for (k = 0; k < 4; k++) {                    /* (h1's knob0 55 30 35 15, as the byte round(knob0 x 127 / 100)) */
        const tp_info_t *info = tp_info_par(TP_E1 + k, p);
        ok &= !strcmp(info->name, oknobs[k]) && info->def == odefaults[k] && info->hi == 127;
    }
    x2 = tp_info_par(TP_X2, p);
    ok &= x2->hi == 7 && x2->kind == PK_NAMES;
    for (k = 0; k < 8; k++)
        ok &= !strcmp(x2->names[k], oalgos[k]);
    check("h1_names: ORBIT's E1..E4 sweep, spin, shimmer, gravity at 70 38 44 19; X2 its eight, nebula..hole", ok);
}

/* ---- h1 (engine 8): the adapter on the voice path ---- */
/* h1's block, note and render on our voice (synth.c h1_sync / h1_run, dsp/h1/h1_eng.h): the raw samples of a voice
 * (synth_host_h1_tap: before h1's gain, the filter and the rest of the voice path) must be h1's own, byte for byte —
 * against the goldens of h1's frozen code (tests/host/h1_ref) for a single note, and against h1_oracle (H1_INST driven
 * as h1's voice path drives it, h1_ref.c's loop) for the sequences no golden holds. Every note's r1 and r2 are forced
 * (synth_host_h1_next) and its idx is the voice's own vi, which the oracle is told */
#define H1_SEQ 4096                       /* (the phrase these tests play; a case replays at its own length, up to
                                           * H1C_FRAMES) */
static float h1_tap[H1C_FRAMES], h1_gold[H1C_FRAMES], h1_want[H1_SEQ], h1_tap2[H1_SEQ];
static h1c_t h1_rows[H1C_MAX];
static int h1_nrows = -1;

static const h1c_t *h1_row(const char *name)
{
    int i;
    if (h1_nrows < 0)
        h1_nrows = h1c_read("tests/host/h1_ref/cases.txt", h1_rows, H1C_MAX);
    for (i = 0; i < h1_nrows; i++)
        if (!strcmp(h1_rows[i].name, name))
            return &h1_rows[i];
    return 0;
}

static int h1_gold_read(const char *name, float *dst, int n)   /* exactly n samples, as the reference wrote them */
{
    char path[256];
    FILE *f;
    int got, extra;
    snprintf(path, sizeof path, "tests/host/h1_ref/golden/%s.f32", name);
    f = fopen(path, "rb");
    if (!f)
        return 0;
    got = (int)fread(dst, sizeof(float), (size_t)n, f);
    extra = fgetc(f) != EOF;
    fclose(f);
    return got == n && !extra;
}

static void h1_untap(void)
{
    int vi;
    for (vi = 0; vi < NVOICE; vi++)
        synth_host_h1_tap(vi, 0, 0);
}

static int h1_voice(int trk)                      /* the one h1 voice of a track, -1 when not exactly one */
{
    int vi, at = -1, n = 0;
    for (vi = 0; vi < NVOICE; vi++)
        if (synth_host_voice_engine(S, vi) == EG_H1 && synth_host_voice_trk(S, vi) == trk)
            at = vi, n++;
    return n == 1 ? at : -1;
}

/* track t on h1: the instrument, its algorithm, the four knob bytes; the amp envelope held open, the voice mono when
 * asked (a retrigger keeps the voice) */
static void h1_track(int t, int inst, int algo, const int k[4], int vmode)
{
    int i;
    sound_default(par[t], EG_H1);
    par[t][TP_X1] = (uint8_t)inst;
    par[t][TP_X2] = (uint8_t)algo;
    for (i = 0; i < 4; i++)
        par[t][TP_E1 + i] = (uint8_t)k[i];
    par[t][TP_A] = 0;
    par[t][TP_S] = 127;
    par[t][TP_VMODE] = (uint8_t)vmode;
}

/* KOI's: h1's knob0 (the defaults) and the two algorithms these tests play (h1's numbers, koi.c's enum) */
static const int KOI_K[4] = {64, 38, 64, 10};
enum { KOI_PAN = 0, KOI_RAIN = 7 };

/* URCHIN's: h1's knob0 (the defaults, 20 45 8 45) and the algorithms these tests play (urchin.c's enum: h1's own
 * numbers) */
static const int URCHIN_K[4] = {25, 57, 10, 57};
enum { URCHIN_KEYS = 0, URCHIN_BELL = 1, URCHIN_BRASS = 3, URCHIN_ORGAN = 4, URCHIN_METAL = 6, URCHIN_CHAOS = 7 };

/* INK's: h1's knob0 (35 30 50 10, as (knob0 x 127 + 50) / 100) and the algorithms these tests play (ink.c's enum: h1's
 * own numbers) */
static const int INK_K[4] = {44, 38, 64, 13};
enum { INK_BRUSH = 0, INK_REED = 1, INK_FLUTE = 2, INK_ERHU = 3, INK_WHISTLE = 4, INK_THEREMIN = 5, INK_FUZZ = 6,
       INK_GLITCH = 7 };

/* a note's own fields, as the oracle and the adapter must both see them */
typedef struct {
    int at, inst, algo, note, idx;
    float r1, r2;
    int warm;                                     /* 1: the voice sounded (h1's env >= 0.001), 0: a cold start */
} h1o_note_t;

/* the oracle: notes[] on one h1 voice as h1's own voice path plays them (h1_ref.c's loop), with h1's rule for a voice
 * the instrument changed on (h1 core/synth.c:247-255: zeroed but idx). k: the knob bytes throughout. h1's ink_last --
 * where a cold note's stroke starts -- is h1's own write at every note (core/inst_ink.c's `ink_last = v->target`),
 * which the adapter moved to the note's request (synth_note_stroke); here it is tracked as the requests come: the
 * instrument's own start (last_init) before the first note, each note's target after it. A track's word is reset only
 * by the prepare that sees an X1 change, which no sequence here spans; the clocks are zero, as INK's track's are (it
 * has none) */
static void h1_oracle(const h1o_note_t *notes, int nn, const int k[4], float *out, int n)
{
    union { uint8_t b[H1_PAR_MAX]; f32 f; uint64_t a; } par_;
    h1_voice_t v;
    h1_blk_t b;
    f32 buf[H1_CTRL];
    const h1_inst_t *in = H1_INST[notes[0].inst];
    f32 last = in->last_init ? in->last_init[0] : 0.0f, clk[H1_NCLK] = {0.0f, 0.0f, 0.0f, 0.0f};
    int f = 0, i, j = 0;
    memset(&par_, 0, sizeof par_);
    memset(&v, 0, sizeof v);
    memset(&b, 0, sizeof b);
    b.sr = H1C_SR;
    b.isr = 1.0f / H1C_SR;
    b.moved = H1_MOVED_ALL;                       /* (every block makes what its knobs make, as h1's do) */
    for (i = 0; i < 4; i++)
        b.k[i] = (f32)k[i] * (1.0f / 127.0f);
    while (f < n) {                               /* a block a time; a note anywhere starts a new one there (the adapter's
                                                   * rule: the rest of the block it lands in is never heard) */
        const h1o_note_t *nt = j < nn && notes[j].at == f ? &notes[j++] : 0;
        int m = n - f < H1_CTRL ? n - f : H1_CTRL;
        if (j < nn && notes[j].at - f < m)
            m = notes[j].at - f;
        if (nt) {
            if (H1_INST[nt->inst] != in) {
                memset(&v, 0, sizeof v);
                memset(&par_, 0, sizeof par_);
                in = H1_INST[nt->inst];
            }
            b.algo = nt->algo;
        }
        b.step = (f32)H1_CTRL * b.isr;
        if (nt && in->seed)                      /* (the track's clocks and its stroke's start, at the note before the
                                                   * block, as the adapter's h1_sync seeds them) */
            in->seed(par_.b, clk, last);
        in->block(par_.b, &b);
        if (nt) {
            v.idx = (uint8_t)nt->idx;
            v.pitch = v.target = (f32)nt->note;
            v.r1 = nt->r1;
            v.r2 = nt->r2;
            v.gate = 1;
            v.age = 0.0f;
            v.env = nt->warm ? 1.0f : 0.0f;
            in->note(&v, par_.b, &b);
            last = (f32)nt->note;                 /* (h1's ink_last = v->target, at every note) */
        }
        in->render(&v, par_.b, &b, buf, H1_CTRL);
        v.age += (f32)H1_CTRL * b.isr;
        memcpy(out + f, buf, (size_t)m * sizeof buf[0]);
        f += m;
    }
}

static int h1_same(const float *a, const float *b, int n, int *at)   /* byte for byte; *at the first that differs */
{
    int i;
    for (i = 0; i < n; i++)
        if (memcmp(&a[i], &b[i], sizeof a[i])) {
            if (at)
                *at = i;
            return 0;
        }
    if (at)
        *at = -1;
    return 1;
}

/* a golden case through the voice path: one note at `off` samples into the block, the voice's tap from the note on,
 * driven in calls of `call` (h1_any_split), the case's r1/r2 forced and its idx the voice's; an `off@` row lets the key
 * go at its frame, the track's release at 127 (the default's ~18 ms would free the voice before the row ends); a
 * `retrig@` row and an `algo@` row play a second note at theirs on a mono track (the voice kept: h1's warm note) */
static int h1_case_on_path(const char *name, int off, int call, char *why, int nwhy)
{
    const h1c_t *c = h1_row(name);
    int vi, at = -1, n;
    if (!c || !h1_gold_read(name, h1_gold, c->frames)) {
        snprintf(why, (size_t)nwhy, "%s: no row or golden", name);
        return 0;
    }
    reset();
    h1_untap();
    h1_track(0, c->inst, c->algo, c->k, c->ev == H1C_RETRIG || c->ev == H1C_ALGO ? VM_MONO : VM_POLY);
    if (c->ev == H1C_OFF)
        par[0][TP_R] = 127;
    if (off)
        wt_drive(off, call);
    synth_host_h1_next(c->idx, c->r1, c->r2);
    synth_note_on(S, 0, c->note, c->vel, 0, 1);
    vi = h1_voice(0);
    if (vi != c->idx) {
        snprintf(why, (size_t)nwhy, "%s: the note took voice %d, the case's idx is %d", name, vi, c->idx);
        return 0;
    }
    synth_host_h1_tap(vi, h1_tap, c->frames);
    if (c->ev == H1C_RETRIG || c->ev == H1C_ALGO) {
        wt_drive(c->ev_at, call);
        if (c->ev == H1C_ALGO)                        /* (X2 moved before the note: the adapter's h1_sync reads the
                                                       * new algorithm for it, as h1's driver sets b.algo first) */
            par[0][TP_X2] = (uint8_t)c->ek[0];
        synth_host_h1_next(c->idx, c->r2, c->r1);     /* (the second note's own pair: the row's, swapped) */
        synth_note_on(S, 0, c->note, c->vel, 0, 2);   /* (the mono retrigger: the same voice, warm) */
        wt_drive(c->frames - c->ev_at, call);
    } else if (c->ev == H1C_OFF) {
        wt_drive(c->ev_at, call);
        synth_note_off(S, 0, 1);                  /* (h1's voice_off: the gate 0 from the next block) */
        wt_drive(c->frames - c->ev_at, call);
    } else
        wt_drive(c->frames, call);
    n = synth_host_h1_tapped(vi);
    if (n != c->frames || !h1_same(h1_tap, h1_gold, c->frames, &at)) {
        snprintf(why, (size_t)nwhy, "%s: %d samples tapped, first difference at %d (%g, golden %g)", name, n, at,
                 at >= 0 ? (double)h1_tap[at] : 0.0, at >= 0 ? (double)h1_gold[at] : 0.0);
        return 0;
    }
    snprintf(why, (size_t)nwhy, "%s: %d samples byte for byte", name, n);
    return 1;
}

/* a pair of notes on one mono voice, the second at `at` after the track's X1/X2 moved to inst2/algo2, against the
 * oracle; pre: a pulse note first on the same slot (another engine's bytes in the block) */
static int h1_pair_on_path(int inst, int algo, int inst2, int algo2, int pre, char *why, int nwhy)
{
    static const int K[4] = {70, 40, 60, 30};
    h1o_note_t nt[2] = {{0, inst, algo, 60, 0, 0.25f, 0.75f, 0}, {2048, inst2, algo2, 64, 0, 0.5f, 0.125f, 1}};
    int vi, at = -1;
    reset();
    h1_untap();
    synth_limit(S, 1);                            /* (one voice: the pulse's slot is the h1 note's) */
    if (pre) {
        sound_default(par[0], EG_PULSE);
        par[0][TP_A] = 0;
        par[0][TP_S] = 127;
        synth_note_on(S, 0, 48, 100, 0, 1);
        wt_drive(512, 64);
        synth_note_off(S, 0, 1);
        wt_until_silent();
    }
    h1_track(0, inst, algo, K, VM_MONO);
    synth_host_h1_next(0, nt[0].r1, nt[0].r2);
    synth_note_on(S, 0, nt[0].note, 100, 0, 2);
    vi = h1_voice(0);
    if (vi != 0) {
        synth_limit(S, NVOICE);
        snprintf(why, (size_t)nwhy, "the note took voice %d, not 0", vi);
        return 0;
    }
    synth_host_h1_tap(vi, h1_tap, H1_SEQ);
    wt_drive(nt[1].at, 64);
    par[0][TP_X1] = (uint8_t)inst2;              /* (the track moved: the next note is the new instrument's) */
    par[0][TP_X2] = (uint8_t)algo2;
    synth_host_h1_next(0, nt[1].r1, nt[1].r2);
    synth_note_on(S, 0, nt[1].note, 100, 0, 3);
    wt_drive(H1_SEQ - nt[1].at, 64);
    synth_limit(S, NVOICE);
    nt[1].warm = inst2 == inst;                   /* (a voice the instrument changed on is zeroed: a cold start) */
    h1_oracle(nt, 2, K, h1_want, H1_SEQ);
    if (synth_host_h1_tapped(vi) != H1_SEQ || !h1_same(h1_tap, h1_want, H1_SEQ, &at)) {
        snprintf(why, (size_t)nwhy, "%d samples tapped, first difference at %d (%g, the oracle %g)", synth_host_h1_tapped(vi),
                 at, at >= 0 ? (double)h1_tap[at] : 0.0, at >= 0 ? (double)h1_want[at] : 0.0);
        return 0;
    }
    snprintf(why, (size_t)nwhy, "%d samples byte for byte", H1_SEQ);
    return 1;
}

static int h1_hook_ok, h1_hook_calls;
static void h1_hook(int vi, const void *par_, int size)   /* the par note() reads: what a fresh block() writes */
{
    union { uint8_t b[H1_PAR_MAX]; f32 f; uint64_t a; } want;
    const synth_t *s = S;
    h1_blk_t b;
    int i, t = synth_host_voice_trk(s, vi), inst = h1_clamp_inst(par[t][TP_X1]);
    memset(&want, 0, sizeof want);
    memset(&b, 0, sizeof b);
    b.algo = H1_INST[inst]->hidx[h1_clamp_algo(H1_INST[inst], par[t][TP_X2])];
    b.sr = H1C_SR;
    b.isr = 1.0f / H1C_SR;
    b.moved = H1_MOVED_ALL;
    b.step = (f32)H1_CTRL * b.isr;
    for (i = 0; i < 4; i++)
        b.k[i] = (f32)par[t][TP_E1 + i] * (1.0f / 127.0f);
    H1_INST[inst]->block(want.b, &b);
    h1_hook_calls++;
    h1_hook_ok &= size == H1_INST[inst]->par_size && !memcmp(par_, want.b, (size_t)size);
    for (i = 0, b.k[0] = 0.0f; i < size; i++)    /* (never zeros: a par no block wrote) */
        b.k[0] += (float)((const uint8_t *)par_)[i];
    h1_hook_ok &= b.k[0] > 0.0f;
}

static void h1_adapter_tests(void)
{
    static const int KA[4] = {20, 90, 10, 100}, KB[4] = {110, 5, 80, 0};
    char why[200], what[320];
    int ok, vi, vj, at = -1, i;

    /* the kernel, through the voice path, a note at the block's start, driven a chunk at a time */
    {
        static const char *const CASE[4] = {"tide_a0_n60", "tide_a3_n60", "knot_a0_n60", "knot_a3_n60"};
        for (i = 0; i < 4; i++) {
            ok = h1_case_on_path(CASE[i], 0, 64, why, sizeof why);
            snprintf(what, sizeof what, "h1_matches_kernel: %s", why);
            check(what, ok);
        }
    }
    /* any split: the note lands mid-chunk, the block is rendered in calls of 1, 7, 16, 64 and 333 samples (each clipped
     * to its chunk, as the voice path's callers do), and the tap is h1's in every one */
    {
        static const int CALL[5] = {1, 7, 16, 64, 333};
        for (i = 0; i < 5; i++) {
            ok = h1_case_on_path("knot_a0_n60", 37, CALL[i], why, sizeof why);
            snprintf(what, sizeof what, "h1_any_split: calls of %d, the note at 37: %s", CALL[i], why);
            check(what, ok);
        }
    }
    /* the warm restart: a mono retrigger on a sounding voice keeps its phases (h1's env >= 0.001) */
    ok = h1_case_on_path("tide_a0_retrig", 0, 64, why, sizeof why);
    snprintf(what, sizeof what, "h1_retrig_warm: %s", why);
    check(what, ok);
    ok = h1_case_on_path("knot_a0_retrig", 0, 64, why, sizeof why);
    snprintf(what, sizeof what, "h1_retrig_warm: %s", why);
    check(what, ok);

    /* a fresh block: another engine's bytes, then another instrument's (both directions), always zeroed and cold; an
     * algorithm change keeps the voice (warm, its phases) */
    ok = h1_pair_on_path(H1_TIDE, 0, H1_TIDE, 0, 1, why, sizeof why);
    snprintf(what, sizeof what, "h1_fresh_block: a pulse note, then TIDE on its slot: %s", why);
    check(what, ok);
    ok = h1_pair_on_path(H1_TIDE, 0, H1_KNOT, 1, 0, why, sizeof why);
    snprintf(what, sizeof what, "h1_fresh_block: TIDE, then KNOT on the same voice: %s", why);
    check(what, ok);
    ok = h1_pair_on_path(H1_KNOT, 2, H1_TIDE, 0, 0, why, sizeof why);
    snprintf(what, sizeof what, "h1_fresh_block: KNOT, then TIDE on the same voice (r1, r2 placed): %s", why);
    check(what, ok);
    ok = h1_pair_on_path(H1_TIDE, 0, H1_TIDE, 3, 0, why, sizeof why);
    snprintf(what, sizeof what, "h1_fresh_block: TIDE algo 0, then algo 3, warm (no zeroing): %s", why);
    check(what, ok);

    /* the par note() reads is the block's for that note, never zeros */
    reset();
    h1_untap();
    h1_track(0, H1_KNOT, 4, KA, VM_POLY);
    h1_hook_ok = 1;
    h1_hook_calls = 0;
    synth_host_h1_on_note = h1_hook;
    synth_note_on(S, 0, 60, 100, 0, 1);
    wt_drive(256, 64);
    h1_track(0, H1_TIDE, 6, KB, VM_POLY);
    synth_note_on(S, 0, 67, 100, 0, 2);
    wt_drive(256, 64);
    synth_host_h1_on_note = 0;
    check("h1_note_after_block: the par note() reads is a fresh block()'s for the note (two notes, two instruments)",
          h1_hook_ok && h1_hook_calls == 2);

    /* two tracks on one instrument, different knobs, together: each as it is alone */
    reset();
    h1_untap();
    h1_track(0, H1_TIDE, 1, KA, VM_POLY);
    h1_track(1, H1_TIDE, 1, KB, VM_POLY);
    synth_note_on(S, 0, 60, 100, 0, 1);
    synth_note_on(S, 1, 60, 100, 0, 2);
    vi = h1_voice(0);
    vj = h1_voice(1);
    if (vi >= 0)
        synth_host_h1_tap(vi, h1_tap, H1_SEQ);
    if (vj >= 0)
        synth_host_h1_tap(vj, h1_tap2, H1_SEQ);
    synth_host_h1_next(vi, 0.25f, 0.5f);         /* (too late for these notes: they were made above; next only) */
    wt_drive(H1_SEQ, 64);
    {
        h1o_note_t a = {0, H1_TIDE, 1, 60, vi, 0, 0, 0}, b = a;
        const float *z;
        ok = vi >= 0 && vj >= 0 && synth_host_h1_tapped(vi) == H1_SEQ && synth_host_h1_tapped(vj) == H1_SEQ;
        /* (their r1, r2: the adapter's own draws, read back from each voice's block) */
        z = ok ? synth_host_h1_r(vi) : 0;
        if (z) {
            a.r1 = z[0];
            a.r2 = z[1];
        }
        z = ok ? synth_host_h1_r(vj) : 0;
        if (z) {
            b.r1 = z[0];
            b.r2 = z[1];
            b.idx = vj;
        }
        h1_oracle(&a, 1, KA, h1_want, H1_SEQ);
        ok &= h1_same(h1_tap, h1_want, H1_SEQ, &at);
        h1_oracle(&b, 1, KB, h1_want, H1_SEQ);
        ok &= h1_same(h1_tap2, h1_want, H1_SEQ, &at);
        check("h1_two_tracks: two tracks on TIDE, different knobs, together: each as alone (the oracle's)", ok);
    }

    /* a steal: a sounding TIDE voice taken by a new note (one voice) fades the old note, then starts the new one cold
     * (our steal fades the old note out before the new one starts: there is nothing sounding to restart warm) — and,
     * as h1 does for a voice its instrument keeps, the rest of the voice stands (its oscillators, its wander, its noise).
     * The tap, armed after the first note, records from the next note the voice takes: the new one */
    reset();
    h1_untap();
    synth_limit(S, 1);
    h1_track(0, H1_TIDE, 0, KA, VM_POLY);
    synth_host_h1_next(0, 0.125f, 0.875f);
    synth_note_on(S, 0, 60, 100, 0, 1);
    wt_drive(1024, 64);
    synth_host_h1_tap(0, h1_tap, H1_SEQ);
    synth_host_h1_next(0, 0.375f, 0.625f);
    synth_note_on(S, 0, 67, 100, 0, 2);
    {
        static float want[1024 + H1_SEQ];
        int fin = 1, n, from;
        h1o_note_t c[2] = {{0, H1_TIDE, 0, 60, 0, 0.125f, 0.875f, 0}, {0, H1_TIDE, 0, 67, 0, 0.375f, 0.625f, 0}};
        for (i = 0; i < H1_SEQ; i += 64)
            block(64, &fin);
        n = synth_host_h1_tapped(0);
        from = 1024 + H1_SEQ - n;                 /* (where the new note began: after the steal's fade) */
        c[1].at = from;
        h1_oracle(c, 2, KA, want, 1024 + H1_SEQ);
        ok = fin && synth_sounding(S, 0, NVOICE) && n > H1_SEQ / 2 && h1_same(h1_tap, want + from, n, &at);
        synth_limit(S, NVOICE);
        snprintf(what, sizeof what, "h1_steal: a stolen TIDE voice: finite, sounding, the new note h1's cold start on the "
                 "voice (%d samples from %d, first difference %d)", n, from, at);
        check(what, ok);
    }

    /* TIDE's GLOW is the track's cutoff, not a filter inside the instrument: two voices identical but for E1 make the
     * same raw samples (the tap, before our filter) and a different sound after it */
    {
        static float mix[2][H1_SEQ], raw[2][H1_SEQ];
        static const int E1[2] = {25, 102};
        int pass;
        for (pass = 0; pass < 2; pass++) {
            int k4[4] = {E1[pass], 32, 44, 38};
            reset();
            h1_untap();
            h1_track(0, H1_TIDE, 0, k4, VM_POLY);
            synth_host_h1_next(0, 0.25f, 0.5f);
            synth_note_on(S, 0, 48, 100, 0, 1);
            synth_host_h1_tap(0, raw[pass], H1_SEQ);
            wt_drive_mix(H1_SEQ, 64, mix[pass]);
        }
        ok = synth_host_h1_tapped(0) == H1_SEQ && h1_same(raw[0], raw[1], H1_SEQ, &at) &&
             memcmp(mix[0], mix[1], sizeof mix[0]) != 0;
        snprintf(what, sizeof what, "h1_glow_is_cutoff: TIDE with E1 25 and 102: the same raw samples (first difference "
                 "%d), a different sound after the filter", at);
        check(what, ok);
    }

    /* the two cores: h1 voices split across both render the same sum as on one */
    {
        static float lw[N], rw[N];
        int pass, fin = 1, same = 1, heard = 0;
        for (pass = 0; pass < 3; pass++) {   /* (one core; two; two without RAIN's note-off, which must differ) */
            int b;
            reset();
            h1_track(0, H1_TIDE, 2, KA, VM_POLY);
            h1_track(1, H1_KNOT, 5, KB, VM_POLY);
            h1_track(2, H1_PIP, 2, KA, VM_POLY);  /* (PIP's PWM: the track's clock, read by voices on both cores) */
            h1_track(3, H1_LAVA, 1, KA, VM_POLY);
            h1_track(4, H1_LAVA, 8, KB, VM_POLY);
            h1_track(5, H1_TURBO, 0, KA, VM_POLY);    /* (TURBO's tape: the track's wow, read on both cores) */
            h1_track(6, H1_KOI, KOI_PAN, KB, VM_POLY);      /* (KOI: a PAN note, then RAIN's, each with its water) */
            h1_track(7, H1_INK, INK_BRUSH, KB, VM_POLY);    /* (INK's BRUSH, the sixteenth: the stroke from the track's
                                                             * word, on the far side of the split from KOI's PAN) */
            synth_note_on(S, 5, 57, 100, 0, 13);
            synth_note_on(S, 6, 62, 100, 0, 14);
            synth_note_on(S, 5, 61, 100, 0, 15);
            synth_note_on(S, 3, 40, 100, 0, 9);
            synth_note_on(S, 4, 48, 100, 0, 10);
            synth_note_on(S, 3, 44, 100, 0, 11);
            synth_note_on(S, 4, 52, 100, 0, 12);
            synth_note_on(S, 0, 60, 100, 0, 1);
            synth_note_on(S, 0, 64, 100, 0, 2);
            synth_note_on(S, 1, 67, 100, 0, 3);
            synth_note_on(S, 1, 72, 100, 0, 4);
            for (i = 0; i < 3; i++)               /* (PIP's four are three: INK's BRUSH note takes the fourth) */
                synth_note_on(S, 2, 55 + 4 * i, 100, 0, (uint32_t)(5 + i));
            synth_note_on(S, 7, 67, 100, 0, 8);
            for (b = 0; b < 40; b++) {
                if (b == 1) {                     /* (X2 to RAIN after the PAN note's block: the sixteenth voice) */
                    par[6][TP_X2] = KOI_RAIN;
                    synth_note_on(S, 6, 69, 100, 0, 16);
                }
                if (b == 20 && pass < 2)          /* (RAIN let go: its gate 0, read by a voice on whichever core) */
                    synth_note_off(S, 6, 16);
                memset(L, 0, sizeof L);
                memset(R, 0, sizeof R);
                memset(S1, 0, sizeof S1);
                memset(S2, 0, sizeof S2);
                synth_prepare(S, N);
                if (pass == 0)
                    synth_render(S, 0, NVOICE, L, R, S1, S2, N);
                else {                            /* (the engine's way: each core into its own integer sinks at the
                                                   * group's scales, joined by an integer add, settled once) */
                    static float g0[4][N], g1[4][N];
                    int j;
                    memset(g0, 0, sizeof g0);
                    memset(g1, 0, sizeof g1);
                    synth_render_on(S, 1, 0, 2, &(fq_sink_t){g1[0], g1[1], g1[2], g1[3], FQ_GRP, FQ_SND}, N);
                    synth_render_on(S, 0, 2, NVOICE, &(fq_sink_t){g0[0], g0[1], g0[2], g0[3], FQ_GRP, FQ_SND}, N);
                    for (j = 0; j < 4; j++) {
                        for (i = 0; i < N; i++)
                            fq_add(&g0[j][i], fq_get(&g1[j][i]));
                        fq_settle(g0[j], j < 2 ? FQ_GRP : FQ_SND, N);
                    }
                    for (i = 0; i < N; i++) {
                        L[i] += g0[0][i];
                        R[i] += g0[1][i];
                        S1[i] += g0[2][i];
                        S2[i] += g0[3][i];
                    }
                }
                for (i = 0; i < N; i++)
                    fin &= L[i] == L[i] && R[i] == R[i];
            }
            if (pass == 0) {
                memcpy(lw, L, sizeof lw);
                memcpy(rw, R, sizeof rw);
            } else if (pass == 1)
                same = !memcmp(lw, L, sizeof lw) && !memcmp(rw, R, sizeof rw);
            else
                heard = memcmp(lw, L, sizeof lw) || memcmp(rw, R, sizeof rw);
        }
        check("h1_two_cores: sixteen h1 voices (TIDE, KNOT, PIP's three, LAVA, TURBO, KOI's PAN and RAIN, RAIN let go "
              "half way, and INK's BRUSH for URCHIN's KEYS, alone on the other side of the split from KOI's), each "
              "group whole on one core, sum as all on one, byte for byte (the split's determinism), and the note-off "
              "is heard",
              fin && same && heard);
    }
}

/* ---- h1's PIP (X1 2): its kernel on the voice path, the track's clock, CRUNCH on the Character ---- */
const void *synth_host_h1_par(int vi);           /* (synth.c, the host's: a voice's h1 parameters) */
float pip_host_pwm_ph(const void *par);          /* (pip.c, the host's: PWM's phase in them) */

static void h1_pip_tests(void)
{
    static float mix[2][H1_SEQ], alone[2][H1_SEQ];
    static const char *const CASE[5] = {"pip_a0_n60", "pip_a2_n60", "pip_a2_retrig", "pip_a5_n60", "pip_a6_n60"};
    static const int KP[4] = {44, 25, 64, 0};
    char why[200], what[320];
    int ok, i, pass, vi, vj, at = -1;

    /* the kernel through the voice path, byte for byte, PWM's phase from the track's clock (the retrigger's too) */
    for (i = 0; i < 5; i++) {
        ok = h1_case_on_path(CASE[i], 0, 64, why, sizeof why);
        snprintf(what, sizeof what, "h1_pip_voicepath: %s", why);
        check(what, ok);
    }

    /* two tracks on PIP's PWM, SHAPE 20 and 110 (two sweep rates), together: each as alone, byte for byte */
    for (pass = 0; pass < 3; pass++) {
        int ka[4] = {20, 25, 64, 0}, kb[4] = {110, 25, 64, 0};
        reset();
        h1_untap();
        h1_track(0, H1_PIP, 2, ka, VM_POLY);
        h1_track(1, H1_PIP, 2, kb, VM_POLY);
        if (pass != 2)
            synth_note_on(S, 0, 60, 100, 0, 1);
        if (pass != 1)
            synth_note_on(S, 1, 67, 100, 0, 2);
        vi = h1_voice(0);
        vj = h1_voice(1);
        if (vi >= 0)
            synth_host_h1_tap(vi, pass ? alone[0] : mix[0], H1_SEQ);
        if (vj >= 0)
            synth_host_h1_tap(vj, pass ? alone[1] : mix[1], H1_SEQ);
        wt_drive(H1_SEQ, 64);
    }
    ok = h1_same(mix[0], alone[0], H1_SEQ, &at) && h1_same(mix[1], alone[1], H1_SEQ, &at) &&
         memcmp(mix[0], mix[1], sizeof mix[0]) != 0;
    snprintf(what, sizeof what, "h1_pip_two_tracks: two tracks on PIP's pwm, SHAPE 20 and 110: each as alone (first "
             "difference %d)", at);
    check(what, ok);

    /* a second note on a sounding PWM track starts in phase with the first (h1: one phase for the instrument) */
    reset();
    h1_untap();
    h1_track(0, H1_PIP, 2, KP, VM_POLY);
    synth_note_on(S, 0, 60, 100, 0, 1);
    wt_drive(8 * N, 64);
    vi = h1_voice(0);
    synth_note_on(S, 0, 67, 100, 0, 2);
    wt_drive(8 * N, 64);
    for (vj = -1, i = 0; i < NVOICE; i++)
        if (i != vi && synth_host_voice_engine(S, i) == EG_H1 && synth_host_voice_trk(S, i) == 0)
            vj = i;
    {
        float a = vi >= 0 ? pip_host_pwm_ph(synth_host_h1_par(vi)) : -1.0f;
        float b = vj >= 0 ? pip_host_pwm_ph(synth_host_h1_par(vj)) : -2.0f, d = fabs_f(a - b);
        if (d > 0.5f)
            d = 1.0f - d;                         /* (phases in turns: across the wrap) */
        snprintf(what, sizeof what, "h1_pip_in_phase: two notes on one PWM track, 2048 samples apart: phases %.4f "
                 "and %.4f", (double)a, (double)b);
        check(what, vi >= 0 && vj >= 0 && d < 0.002f && a > 0.0f);
    }

    /* CRUNCH is the track's Character amount: on crush and on drive it moves the sound; on off, nothing */
    {
        static const uint8_t CT[3] = {CT_CRUSH, CT_OFF, CT_DRIVE};
        static float m4[2][H1_SEQ];
        int c, same[3] = {0, 0, 0}, loud = 1;
        for (c = 0; c < 3; c++) {
            for (pass = 0; pass < 2; pass++) {
                int k4[4] = {44, 25, 64, pass ? 127 : 0};
                reset();
                h1_untap();
                h1_track(0, H1_PIP, 0, k4, VM_POLY);
                par[0][TP_CTYPE] = CT[c];
                par[0][TP_CAMT] = 0;
                par[0][TP_CTONE] = 64;
                par[0][TP_CMIX] = 127;
                synth_note_on(S, 0, 60, 100, 0, 1);
                wt_drive_mix(H1_SEQ, 64, m4[pass]);
            }
            same[c] = !memcmp(m4[0], m4[1], sizeof m4[0]);
            if (c == 0)
                loud = rms_d(m4[1], H1_SEQ) > 1e-3f;
        }
        check("h1_crunch_is_character: CRUNCH 0 and 127 differ on crush (and 127 sounds), differ on drive, and are the "
              "same with the Character off", !same[0] && loud && !same[2] && same[1]);
    }

    /* a voice that played TIDE takes a PIP NOISE note: zeroed, cold, its register from 1 — as a fresh synth's note */
    for (pass = 0; pass < 2; pass++) {
        static const int KT[4] = {70, 32, 44, 38};
        reset();
        h1_untap();
        synth_limit(S, 1);
        if (pass) {
            h1_track(0, H1_TIDE, 0, KT, VM_POLY);
            synth_note_on(S, 0, 48, 100, 0, 1);
            wt_drive(1024, 64);
            synth_note_off(S, 0, 1);
            wt_until_silent();
        }
        h1_track(0, H1_PIP, 6, KP, VM_POLY);
        synth_note_on(S, 0, 60, 100, 0, 2);
        synth_host_h1_tap(0, pass ? alone[0] : mix[0], H1_SEQ);
        wt_drive(H1_SEQ, 64);
        synth_limit(S, NVOICE);
    }
    ok = synth_host_h1_tapped(0) == H1_SEQ && h1_same(mix[0], alone[0], H1_SEQ, &at);
    snprintf(what, sizeof what, "h1_pip_fresh: a voice that played TIDE, then PIP's noise: as a fresh note (first "
             "difference %d)", at);
    check(what, ok);
}

/* ---- h1's LAVA: voice path, elapsed tempo, and track clock ownership ---- */
void lava_host_phases(const void *par, f32 phase[2]);

typedef union { uint8_t bytes[H1_PAR_MAX]; f32 align; } h1_test_par_t;
static h1_test_par_t h1_note_par;
static int h1_note_vi, h1_note_size;
static const int LAVA_K[4] = {44, 64, 0, 38};

static void h1_capture_note(int vi, const void *p, int size)
{
    h1_note_vi = vi;
    h1_note_size = size;
    memcpy(h1_note_par.bytes, p, (size_t)size);
}

static h1_blk_t h1_test_block(const int k[4], int algo, float bpm)
{
    h1_blk_t b = {.algo = algo, .sr = H1C_SR, .isr = 1.0f / H1C_SR, .bpm = bpm, .moved = H1_MOVED_ALL};
    b.step = (float)H1_CTRL * b.isr;
    for (int i = 0; i < 4; i++)
        b.k[i] = (float)k[i] * (1.0f / 127.0f);
    return b;
}

static float h1_phase_distance(float a, float b)
{
    float d = fabs_f(a - b);
    return d > 0.5f ? fabs_f(1.0f - d) : d;
}

static void h1_lava_tempo_change(void)
{
    enum { CALL = 100, CHANGE = 20 * CALL, END = 40 * CALL };
    const h1_inst_t *in = &h1_lava;
    h1_test_par_t held = {0}, join = {0};
    float clk[H1_NCLK] = {0}, phase[2], corrected[3];
    h1_blk_t b = h1_test_block(LAVA_K, 7, 120.0f);
    int vi[3], joins = 0, seed_ok = 1, finite = 1, clock_at = 0;

    reset();
    h1_track(0, H1_LAVA, 7, LAVA_K, VM_POLY);
    synth_note_on(S, 0, 48, 100, 0, 1);
    vi[0] = h1_voice(0);
    synth_host_h1_on_note = h1_capture_note;
    for (int at = 0; at < END; at += CALL) {
        if (at == CHANGE)
            synth_tempo(S, 140.0f);
        int joining = at == CHANGE || at == CHANGE + 7 * CALL;
        if (joining)
            synth_note_on(S, 0, 55 + joins, 100, 0, (uint32_t)(2 + joins));
        block(CALL, &finite);
        if (!joining)
            continue;
        for (; clock_at + H1_CTRL <= at; clock_at += H1_CTRL)
            in->clock(clk, b.k, b.step, clock_at + H1_CTRL <= CHANGE ? 120.0f : 140.0f);
        for (int i = 0; i < H1_NCLK; i++)
            seed_ok &= clk[i] == synth_host_h1clk(S, 0, i);
        b.bpm = 140.0f;
        in->seed(join.bytes, clk, 0.0f);
        in->block(join.bytes, &b);
        seed_ok &= h1_note_size == in->par_size && !memcmp(join.bytes, h1_note_par.bytes, in->par_size);
        vi[++joins] = h1_note_vi;
    }
    synth_host_h1_on_note = 0;
    for (int at = 0; at < END; at += H1_CTRL) {
        b.bpm = at < CHANGE ? 120.0f : 140.0f;
        in->block(held.bytes, &b);
    }
    check("h1_lava_tempo_change: held voice matched the tempo replay", finite &&
          !memcmp(held.bytes, synth_host_h1_par(vi[0]), in->par_size));
    check("h1_lava_tempo_change: joiners matched completed clock steps", seed_ok &&
          vi[0] != vi[1] && vi[0] != vi[2] && vi[1] != vi[2]);
    for (int i = 0; i < 3; i++) {
        lava_host_phases(synth_host_h1_par(vi[i]), phase);
        corrected[i] = phase[0] - (float)(H1_CTRL - synth_host_h1_half(vi[i])) * b.isr * (140.0f / 60.0f);
    }
    check("h1_lava_tempo_change: the three phases agree within 0.002 turns",
          h1_phase_distance(corrected[0], corrected[1]) < 0.002f &&
          h1_phase_distance(corrected[0], corrected[2]) < 0.002f);
}

/* a track's cost (t->cost_m) is written in synth_prepare only: the cost_m of the track's highest-index sounding voice that
 * has one, else unchanged -- not by whichever voice rendered last */
static void track_cost_last_by_index(void)
{
    int fin = 1, a = -1, b = -1, i, k;
    reset();
    for (k = 0; k < 3; k++)
        synth_note_on(S, 2, (uint8_t)(48 + 7 * k), 100, 0, (uint32_t)(1 + k));
    block(N, &fin);
    for (i = 0; i < NVOICE; i++)
        if (synth_host_voice_last_trk(S, i) == 2 && synth_host_voice_engine(S, i) >= 0) {
            if (a < 0)
                a = i;
            b = i;
        }
    check("track_cost_last_by_index: two sounding voices on track 2", a >= 0 && b > a);
    synth_host_set_cost(S, a, 10.0f);
    synth_host_set_cost(S, b, 20.0f);
    synth_prepare(S, N);
    check("track_cost_last_by_index: the higher voice's cost (20)", synth_host_track_cost_m(S, 2) == 20.0f);
    synth_note_off(S, 2, (uint32_t)(1 + 2));       /* (the last note's tag: its voice dies away) */
    for (i = 0; i < 4000 && synth_host_voice_engine(S, b) >= 0; i++)
        block(N, &fin);
    synth_host_set_cost(S, a, 10.0f);
    synth_host_set_cost(S, b, 20.0f);
    synth_host_track_cost(S, 2, 7.0f);
    synth_prepare(S, N);
    check("track_cost_last_by_index: that voice silent: the lower's (10)",
          synth_host_voice_engine(S, b) < 0 && synth_host_track_cost_m(S, 2) == 10.0f);
}
/* a stolen voice keeps the age voice_take gave it at the request: two steals asked in one block, A on the higher voice
 * index and B on the lower, whose fades end together, finish in render order (B first); A still the older */
static void steal_ages_by_request(void)
{
    int fin = 1, b, i, a = -1, c = -1;
    const int T = 2;
    reset();
    sound_default(par[T], EG_HYBRID);
    par[T][TP_A] = 0;
    par[T][TP_D] = 0;
    par[T][TP_S] = 127;
    synth_limit(S, 2);
    synth_note_on(S, T, 60, 100, 0, 10);
    synth_note_on(S, T, 62, 100, 0, 11);
    for (b = 0; b < 40; b++)
        block(N, &fin);
    synth_note_on(S, T, 64, 100, 0, 12);          /* (steals the oldest, the lower voice: the higher is now the older) */
    for (b = 0; b < 40; b++)
        block(N, &fin);
    for (i = 0; i < 2; i++)
        if (synth_host_voice_tag(S, i) == 11)
            a = i;
        else if (synth_host_voice_tag(S, i) == 12)
            c = i;
    check("steal_ages_by_request: the older voice is the higher one", a == 1 && c == 0);
    synth_note_on(S, T, 65, 100, 0, 13);          /* A: steals the older (voice 1) */
    synth_note_on(S, T, 67, 100, 0, 14);          /* B: the other (voice 0); both fade together, voice 0 steps first */
    for (b = 0; b < 40; b++)
        block(N, &fin);
    check("steal_ages_by_request: both steals landed (tags 13 on voice 1, 14 on voice 0)",
          synth_host_voice_tag(S, 1) == 13 && synth_host_voice_tag(S, 0) == 14);
    check("steal_ages_by_request: age(A) < age(B)", synth_host_voice_age(S, 1) < synth_host_voice_age(S, 0));
    synth_limit(S, NVOICE);
}
/* last_pitch at the request: a fast retrig at 60 (the full pool's fallback: its own voice falls, the note pending),
 * then a key at 64 within the fall (~5 ms) replaces it; the note that starts glides from 60, the request's pitch, not
 * from the note before it (45) -- the render reads the glide's start from the voice (pend_from), no track state */
static void fast_retrig_glide_from_request(void)
{
    int fin = 1, b, vi;
    float lp, pc;
    char what[200];
    rg_begin();
    rg_track(0, VM_RETRIG);
    rg_track(1, VM_POLY);
    par[0][TP_PORTA] = 60;                        /* (long enough that the glide runs: ms > 0.5) */
    reset_keep_par();
    synth_limit(S, 3);
    synth_note_on(S, 0, RG_A2, 100, 0, 1);
    synth_note_on(S, 1, 60, 100, 0, 11);
    synth_note_on(S, 1, 62, 100, 0, 12);
    for (b = 0; b < 51; b++)
        block(N, &fin);
    vi = synth_host_mono_voice(S, 0);
    synth_note_on(S, 0, 60, 100, 0, 2);           /* the fast retrig: its own voice falls, 60 pending */
    block(16, &fin);
    synth_note_on(S, 0, 64, 100, 0, 3);           /* within the fall: replaces the pending note */
    lp = synth_host_last_pitch(S, 0);
    for (b = 0; b < 40 && !(synth_host_voice_phase(S, vi) == 0 && synth_host_voice_note(S, vi) == 64); b++)
        block(16, &fin);
    pc = synth_host_voice_pitch_cur(S, vi);
    snprintf(what, sizeof what, "fast_retrig_glide_from_request: last pitch %.1f at the key (64), the note glides from "
             "60 (pitch %.2f in 60..64)", (double)lp, (double)pc);
    check(what, fin && synth_host_voice_fast(S, vi) == 0 && synth_host_voice_note(S, vi) == 64 && lp == 64.0f &&
                    pc >= 60.0f && pc < 63.9f);
    rg_end();
}
static void h1_clock_owner_test(void)
{
    const int KP[4] = {44, 25, 64, 0};
    const h1_inst_t *in = &h1_pip;
    h1_blk_t b = h1_test_block(KP, 2, 120.0f);
    h1_test_par_t want = {0};
    float clk[H1_NCLK] = {0};
    int ok = 1, finite = 1;

    reset();
    h1_track(0, H1_PIP, 2, KP, VM_POLY);
    synth_note_on(S, 0, 48, 100, 0, 1);
    for (int i = 0; i < 40; i++)
        block(128, &finite);
    h1_track(0, H1_LAVA, 7, LAVA_K, VM_POLY);
    synth_note_on(S, 0, 55, 100, 0, 2);
    for (int i = 0; i < 40; i++)
        block(128, &finite);
    h1_track(0, H1_PIP, 2, KP, VM_POLY);
    synth_host_h1_on_note = h1_capture_note;
    for (int i = 0; i <= 10; i++) {
        if (i == 0 || i == 10)
            synth_note_on(S, 0, 60 + i, 100, 0, (uint32_t)(3 + i));
        block(128, &finite);
        if (i == 0 || i == 10) {
            in->seed(want.bytes, clk, 0.0f);
            in->block(want.bytes, &b);
            ok &= h1_note_size == in->par_size && !memcmp(want.bytes, h1_note_par.bytes, in->par_size);
        }
        for (int k = 0; k < 4; k++)
            in->clock(clk, b.k, b.step, b.bpm);
    }
    synth_host_h1_on_note = 0;
    check("h1_clock_owner: PIP -> LAVA -> PIP resets before the switch note", ok && finite);
}

static void h1_lava_tests(void)
{
    static const char *const cases[] = {"lava_a1_n48", "lava_a3_n48", "lava_a6_n48", "lava_a7_n48", "lava_a8_n48"};
    static float out[2][H1_SEQ];
    const float tempos[] = {90.0f, 140.0f};
    const float phases[] = {0.5f, 1.0f / 3.0f};
    char why[200], what[240];
    int ok = 1;

    for (int i = 0; i < (int)(sizeof cases / sizeof cases[0]); i++) {
        int same = h1_case_on_path(cases[i], 0, 64, why, sizeof why);
        snprintf(what, sizeof what, "h1_lava_voicepath: %s", why);
        check(what, same);
    }
    for (int i = 0; i < 2; i++) {
        float phase[2];
        reset();
        h1_untap();
        synth_tempo(S, tempos[i]);
        h1_track(0, H1_LAVA, 7, LAVA_K, VM_POLY);
        synth_note_on(S, 0, 48, 100, 0, 1);
        int vi = h1_voice(0);
        synth_host_h1_tap(vi, out[i], H1_SEQ);
        wt_drive(44100, 64);
        lava_host_phases(synth_host_h1_par(vi), phase);
        ok &= h1_phase_distance(phase[0], phases[i]) < 0.002f && synth_host_h1_tapped(vi) == H1_SEQ;
    }
    check("h1_lava_tempo: QUAKE follows 90 and 140 BPM", ok && memcmp(out[0], out[1], sizeof out[0]));
    h1_lava_tempo_change();
    h1_clock_owner_test();
    track_cost_last_by_index();
    steal_ages_by_request();
    fast_retrig_glide_from_request();

    reset();
    h1_untap();
    h1_track(0, H1_LAVA, 8, LAVA_K, VM_POLY);
    synth_note_on(S, 0, 48, 100, 0, 1);
    int vi = h1_voice(0), vj = -1;
    wt_drive(8 * N, 64);
    synth_note_on(S, 0, 55, 100, 0, 2);
    wt_drive(8 * N, 64);
    for (int i = 0; i < NVOICE; i++)
        if (i != vi && synth_host_voice_engine(S, i) == EG_H1 && synth_host_voice_trk(S, i) == 0)
            vj = i;
    if (vj >= 0) {
        float a[2], b[2];
        lava_host_phases(synth_host_h1_par(vi), a);
        lava_host_phases(synth_host_h1_par(vj), b);
        ok = h1_phase_distance(a[0], b[0]) < 0.002f && h1_phase_distance(a[1], b[1]) < 0.002f;
    }
    check("h1_lava_in_phase: staggered HOOVER notes share the track phase", vj >= 0 && ok);

    for (int pass = 0; pass < 2; pass++) {
        reset();
        h1_untap();
        if (pass) {
            h1_track(0, H1_LAVA, 8, LAVA_K, VM_POLY);
            synth_note_on(S, 0, 48, 100, 0, 1);
        }
        wt_drive(8 * N, 64);
        h1_track(1, H1_LAVA, 8, LAVA_K, VM_POLY);
        synth_note_on(S, 1, 55, 100, 0, 2);
        vi = h1_voice(1);
        synth_host_h1_next(vi, 0.25f, 0.75f);
        synth_host_h1_tap(vi, out[pass], H1_SEQ);
        wt_drive(H1_SEQ, 64);
    }
    check("h1_lava_two_tracks: later HOOVER track sounds as it does alone", !memcmp(out[0], out[1], sizeof out[0]));

    for (int pass = 0; pass < 2; pass++) {
        reset();
        h1_untap();
        synth_limit(S, 1);
        if (pass) {
            h1_track(0, H1_PIP, 6, LAVA_K, VM_MONO);
            synth_note_on(S, 0, 45, 100, 0, 1);
            wt_drive(1024, 64);
            h1_track(0, H1_TIDE, 0, LAVA_K, VM_MONO);
            synth_note_on(S, 0, 46, 100, 0, 2);
            wt_drive(1024, 64);
        }
        h1_track(0, H1_LAVA, 3, LAVA_K, VM_MONO);
        synth_host_h1_next(0, 0.25f, 0.75f);
        synth_note_on(S, 0, 48, 100, 0, 3);
        synth_host_h1_tap(0, out[pass], H1_SEQ);
        wt_drive(H1_SEQ, 64);
    }
    check("h1_lava_fresh: GROWL reuses a PIP and TIDE voice as a fresh note", !memcmp(out[0], out[1], sizeof out[0]));
}

/* ---- h1's TURBO: voice path, ARCADE in tempo, the tape's shared wobble, and track clock ownership ---- */
void turbo_host_phases(const void *par, f32 phase[3]);

static const int TURBO_K[4] = {57, 25, 70, 32};

/* ARCADE across a tempo change, checked exactly: the held voice's parameters against a replay of block() at the tempo
 * of the call that rendered each block, the track's clocks and a joiner's seed against a replay of clock() from 0 at
 * the tempo rule (the previous call's frames at the previous call's tempo) */
static void h1_turbo_arcade_tempo(void)
{
    enum { CALL = 100, CHANGE = 20 * CALL, END = 40 * CALL };
    const h1_inst_t *in = &h1_turbo;
    h1_test_par_t held = {0}, join = {0};
    float clk[H1_NCLK] = {0};
    h1_blk_t b = h1_test_block(TURBO_K, 6, 90.0f);
    int vi[2], seed_ok = 1, clock_ok = 1, finite = 1, clock_at = 0;
    static float out[2][H1_SEQ];
    const float tempos[] = {90.0f, 150.0f};

    reset();
    synth_tempo(S, 90.0f);
    h1_track(0, H1_TURBO, 6, TURBO_K, VM_POLY);
    synth_note_on(S, 0, 60, 100, 0, 1);
    vi[0] = h1_voice(0);
    synth_host_h1_on_note = h1_capture_note;
    for (int at = 0; at < END; at += CALL) {
        if (at == CHANGE)
            synth_tempo(S, 150.0f);
        if (at == CHANGE + CALL)
            synth_note_on(S, 0, 67, 100, 0, 2);
        block(CALL, &finite);
        if (at != CHANGE + CALL)
            continue;
        for (; clock_at + H1_CTRL <= at; clock_at += H1_CTRL)
            in->clock(clk, b.k, b.step, clock_at + H1_CTRL <= CHANGE ? 90.0f : 150.0f);
        for (int i = 0; i < H1_NCLK; i++)
            clock_ok &= clk[i] == synth_host_h1clk(S, 0, i);
        b.bpm = 150.0f;
        in->seed(join.bytes, clk, 0.0f);
        in->block(join.bytes, &b);
        seed_ok &= h1_note_size == in->par_size && !memcmp(join.bytes, h1_note_par.bytes, in->par_size);
        {   /* (and not by the kernel's own seed: the joiner's three phases are the track's clocks moved one block on,
             * h1's turbo_block expressions written out) */
            float ph[3], x[3] = {clk[0] + 0.55f * b.step, clk[1] + 6.3f * b.step, clk[2] + b.bpm * (1.0f / 15.0f) * b.step};
            turbo_host_phases(h1_note_par.bytes, ph);
            for (int i = 0; i < 3; i++)
                seed_ok &= ph[i] == x[i] - (float)(int)x[i] && clk[i] != 0.0f;
        }
        vi[1] = h1_note_vi;
    }
    synth_host_h1_on_note = 0;
    for (int at = 0; at < END; at += H1_CTRL) {
        b.bpm = at < CHANGE ? 90.0f : 150.0f;
        in->block(held.bytes, &b);
    }
    check("h1_turbo_arcade_tempo: the held voice's step clock matched the tempo replay", finite &&
          !memcmp(held.bytes, synth_host_h1_par(vi[0]), in->par_size));
    check("h1_turbo_arcade_tempo: the track's clocks and the joiner's seed matched the completed clock steps",
          clock_ok && seed_ok && vi[0] != vi[1]);

    for (int i = 0; i < 2; i++) {
        reset();
        h1_untap();
        synth_tempo(S, tempos[i]);
        h1_track(0, H1_TURBO, 6, TURBO_K, VM_POLY);
        synth_note_on(S, 0, 60, 100, 0, 1);
        int v = h1_voice(0);
        synth_host_h1_tap(v, out[i], H1_SEQ);
        wt_drive(H1_SEQ, 64);
        finite &= synth_host_h1_tapped(v) == H1_SEQ;
    }
    check("h1_turbo_arcade_tempo: ARCADE at 90 and at 150 BPM differ", finite && memcmp(out[0], out[1], sizeof out[0]));
}

/* LAVA -> TURBO -> LAVA on one track: each instrument's clocks from 0 at the switch, never the other's */
static void h1_turbo_clock_owner(void)
{
    const h1_inst_t *tu = &h1_turbo, *la = &h1_lava;
    h1_blk_t bt = h1_test_block(TURBO_K, 6, 120.0f), bl = h1_test_block(LAVA_K, 7, 120.0f);
    h1_test_par_t want = {0};
    float zero[H1_NCLK] = {0};
    int ok_t = 1, ok_l = 1, finite = 1;

    reset();
    h1_track(0, H1_LAVA, 7, LAVA_K, VM_POLY);
    synth_note_on(S, 0, 48, 100, 0, 1);
    for (int i = 0; i < 40; i++)
        block(128, &finite);
    synth_host_h1_on_note = h1_capture_note;
    h1_track(0, H1_TURBO, 6, TURBO_K, VM_POLY);
    synth_note_on(S, 0, 60, 100, 0, 2);
    block(128, &finite);
    tu->seed(want.bytes, zero, 0.0f);
    tu->block(want.bytes, &bt);
    ok_t = h1_note_size == tu->par_size && !memcmp(want.bytes, h1_note_par.bytes, tu->par_size);
    for (int i = 0; i < 40; i++)
        block(128, &finite);
    memset(&want, 0, sizeof want);
    h1_track(0, H1_LAVA, 7, LAVA_K, VM_POLY);
    synth_note_on(S, 0, 55, 100, 0, 3);
    block(128, &finite);
    la->seed(want.bytes, zero, 0.0f);
    la->block(want.bytes, &bl);
    ok_l = h1_note_size == la->par_size && !memcmp(want.bytes, h1_note_par.bytes, la->par_size);
    synth_host_h1_on_note = 0;
    check("h1_turbo_clock_owner: LAVA -> TURBO seeds ARCADE's clocks from 0", ok_t && finite);
    check("h1_turbo_clock_owner: TURBO -> LAVA seeds QUAKE's wobble from 0, not TURBO's wow", ok_l && finite);
}

/* A knob's part made only when a knob moved (h1_blk_t.moved, synth.c CQ_KNOB): each thing that moves a voice's knobs,
 * alone under a sounding note, against the same phrase with every block told its knobs moved (h1's own way). And against
 * the phrase where no block but a note's is told: it must differ wherever the knob is one the algorithm's kept numbers
 * are made of, so each row is shown to need the trigger. how: a knob's byte, a lock (and its clearing), the LFO, a mod
 * envelope; then a re-strike on another algorithm, another key and velocity, and a slot another track's voice held */
#define KM_AT 5632                       /* (past the start of INK's vibrato, 0.12 s; a chunk's start, where a re-strike
                                          * plays the algorithm set before it) */
#define KM_SEQ (KM_AT + 3096)
enum { KM_BYTE, KM_LOCK, KM_LFO, KM_MENV, KM_ALGO, KM_NOTE, KM_TRACK, KM_N };
static void km_play(int inst, int algo, int how, int knob, int call, int told, float *out)
{
    static const int KH[4] = {20, 100, 40, 90};
    const int p = TP_E1 + knob, to = KH[knob] > 64 ? 0 : 120;   /* (0: KNOT's WARP off) */
    reset();
    h1_untap();
    synth_limit(S, how == KM_TRACK ? 1 : NVOICE);
    h1_track(0, inst, algo, KH, VM_MONO);
    if (how == KM_LFO) {
        par[0][TP_LTYPE] = LT_WAVE;
        par[0][TP_LDEST] = LD_SYNTH;
        par[0][TP_LX] = (uint8_t)knob;
        par[0][TP_LX2] = 1;                       /* (a sine) */
        par[0][TP_LAMT] = 100;
        par[0][TP_LSPEED] = 90;
    }
    if (how == KM_MENV)
        me_set(0, p, 60, 60, 40, 64, to > 64 ? 127 : 1, 0);
    synth_host_h1_moved = told;
    synth_host_h1_next(0, 0.25f, 0.75f);
    synth_note_on(S, 0, 57, 100, 0, 1);
    synth_host_h1_tap(0, out, KM_SEQ);
    wt_drive(KM_AT, call);
    if (how == KM_BYTE)
        par[0][p] = (uint8_t)to;
    if (how == KM_LOCK)
        synth_lock(S, 0, p, to);
    synth_host_h1_next(0, 0.5f, 0.125f);
    if (how == KM_ALGO) {
        par[0][TP_X2] = (uint8_t)((algo + 1) % H1_INST[inst]->nalgo);
        synth_note_on(S, 0, 57, 100, 0, 2);
    }
    if (how == KM_NOTE)
        synth_note_on(S, 0, 64, 30, 0, 2);
    if (how == KM_TRACK) {
        static const int KT[4] = {110, 10, 90, 15};
        h1_track(1, inst, (algo + 3) % H1_INST[inst]->nalgo, KT, VM_MONO);
        synth_note_on(S, 1, 50, 90, 0, 2);
    }
    wt_drive(1500, call);
    if (how == KM_LOCK)
        synth_lock(S, 0, p, LOCK_NONE);
    wt_drive(KM_SEQ - KM_AT - 1500, call);
    synth_host_h1_moved = 0;
    synth_limit(S, NVOICE);
}

/* the instruments that read `moved`, and for each algorithm the knobs (a bit each) its kept numbers are made of */
static const struct { int inst; uint8_t kept[H1_NALGO]; } KM[] = {
    /* (TAPE is the clocks' part, every block; KEYS and SLAP have no detuned saw for CHORUS) */
    {H1_TURBO, {0xD, 0xC, 0xC, 0xD, 0xD, 0xD, 0xD, 0xD}},
    {H1_KNOT, {0xF, 0xF, 0xF, 0xF, 0xF, 0xF, 0xF, 0xF}},
    {H1_KOI, {0xF, 0xF, 0xF, 0xF, 0xF, 0xF, 0xF, 0xF}},
    {H1_URCHIN, {0xF, 0xF, 0xF, 0xF, 0xF, 0xF, 0xF, 0xF}},
    {H1_TIDE, {0xC, 0xC, 0xC, 0xC, 0xC, 0xC, 0xC}},
    /* (GLITCH plays whole semitones: SLIDE and SHAKE may move none) */
    {H1_INK, {0xF, 0xF, 0xF, 0xF, 0xF, 0xF, 0xF, 0xC}},
    {H1_LAVA, {0xF, 0xF, 0xF, 0xF, 0xF, 0xF, 0xF, 0xF, 0xF}},
    /* (SHIVER is read every block) */
    {H1_HAUNT, {0xB, 0xB, 0xB, 0xB, 0xB, 0xB, 0xB, 0xB}},
    /* (SPIN's rate and SWEEP's cutoff are kept; SHIMMER, GRAVITY, SWEEP as a level and SPIN as the riser's rate are read
     * every block, NEBULA, QUASAR and RADIO have no cutoff, and only DRIFT, PULSAR and QUASAR turn within the run) */
    {H1_ORBIT, {0x0, 0x3, 0x3, 0x1, 0x2, 0x0, 0x1, 0x1}},
};

static void h1_knobs_moved_tests(void)
{
    static const char *const HOW[KM_N] = {"a knob", "a lock", "the LFO", "a mod envelope", "an algorithm", "a key", "a steal"};
    static float all[KM_SEQ], got[KM_SEQ], none[KM_SEQ];
    static const int calls[2] = {0, 64};
    char what[200];
    for (int i = 0; i < (int)(sizeof KM / sizeof KM[0]); i++)
        for (int how = 0; how < KM_N; how++) {
            const int inst = KM[i].inst;
            int same = 1, needed = 1, rows = 0, bad = -1;
            for (int algo = 0; algo < H1_INST[inst]->nalgo; algo++)
                for (int knob = 0; knob < (how <= KM_MENV ? 4 : 1); knob++) {
                    const int kept = how <= KM_MENV && KM[i].kept[algo] >> knob & 1;
                    for (int c = 0; c < 2; c++) {
                        km_play(inst, algo, how, knob, calls[c], 1, all);
                        km_play(inst, algo, how, knob, calls[c], 0, got);
                        km_play(inst, algo, how, knob, calls[c], -1, none);
                        if (memcmp(all, got, sizeof all)) {
                            same = 0;
                            bad = algo * 10 + knob;
                        }
                        if (kept && !memcmp(all, none, sizeof all)) {
                            needed = 0;
                            bad = algo * 10 + knob;
                        }
                        rows++;
                    }
                }
            snprintf(what, sizeof what, "h1_knobs_moved: %s: %s under a note, %d rows as when every block makes its knobs' "
                     "part (algorithm and knob that differ: %d)", H1_INST[inst]->name, HOW[how], rows, same ? -1 : bad);
            check(what, same);
            if (how <= KM_MENV) {
                snprintf(what, sizeof what, "h1_knobs_moved: %s: %s needs the trigger (algorithm and knob that do not: %d)",
                         H1_INST[inst]->name, HOW[how], needed ? -1 : bad);
                check(what, needed);
            }
        }
}

static void h1_turbo_tests(void)
{
    static const char *const cases[] = {"turbo_a1_n60", "turbo_a2_n36", "turbo_a3_n60", "turbo_a6_n60", "turbo_a7_n60",
                                        "turbo_a6_long"};   /* (0.37 s: ARCADE's octave flips, at the voice's bpm) */
    static const int KT[4] = {57, 127, 70, 32};   /* (TAPE at 127: the wobble large) */
    static float out[2][H1_SEQ];
    char why[200], what[240];
    int ok = 1;

    for (int i = 0; i < (int)(sizeof cases / sizeof cases[0]); i++) {
        int same = h1_case_on_path(cases[i], 0, 64, why, sizeof why);
        snprintf(what, sizeof what, "h1_turbo_voicepath: %s", why);
        check(what, same);
    }
    h1_turbo_arcade_tempo();
    h1_turbo_clock_owner();

    reset();
    h1_untap();
    h1_track(0, H1_TURBO, 0, KT, VM_POLY);
    synth_note_on(S, 0, 60, 100, 0, 1);
    int vi = h1_voice(0), vj = -1;
    wt_drive(8 * N, 64);
    synth_note_on(S, 0, 67, 100, 0, 2);
    wt_drive(8 * N, 64);
    for (int i = 0; i < NVOICE; i++)
        if (i != vi && synth_host_voice_engine(S, i) == EG_H1 && synth_host_voice_trk(S, i) == 0)
            vj = i;
    if (vj >= 0) {
        float a[3], b[3];
        turbo_host_phases(synth_host_h1_par(vi), a);
        turbo_host_phases(synth_host_h1_par(vj), b);
        /* (around the wrap: the phases are fractf'd; within one control step, the wow's 0.0004 turns, the
         * flutter's 0.0046) */
        ok = h1_phase_distance(a[0], b[0]) < 0.0005f && h1_phase_distance(a[1], b[1]) < 0.005f;
    }
    check("h1_turbo_in_phase: two CRUISE notes on one track share the tape's wow and flutter", vj >= 0 && ok);

    for (int pass = 0; pass < 2; pass++) {
        reset();
        h1_untap();
        if (pass) {
            h1_track(0, H1_TURBO, 0, KT, VM_POLY);
            synth_note_on(S, 0, 60, 100, 0, 1);
        }
        wt_drive(8 * N, 64);
        h1_track(1, H1_TURBO, 0, KT, VM_POLY);
        synth_note_on(S, 1, 67, 100, 0, 2);
        vi = h1_voice(1);
        synth_host_h1_next(vi, 0.25f, 0.75f);
        synth_host_h1_tap(vi, out[pass], H1_SEQ);
        wt_drive(H1_SEQ, 64);
    }
    check("h1_turbo_two_tracks: a later CRUISE track sounds as it does alone", !memcmp(out[0], out[1], sizeof out[0]));

    for (int pass = 0; pass < 2; pass++) {
        reset();
        h1_untap();
        synth_limit(S, 1);
        if (pass) {
            h1_track(0, H1_LAVA, 3, TURBO_K, VM_MONO);   /* (the same knob bytes: the voice's glided knobs are
                                                          * the track's, and would glide from LAVA's otherwise) */
            synth_note_on(S, 0, 48, 100, 0, 1);
            wt_drive(1024, 64);
        }
        h1_track(0, H1_TURBO, 1, TURBO_K, VM_MONO);
        synth_host_h1_next(0, 0.25f, 0.75f);
        synth_note_on(S, 0, 60, 100, 0, 2);
        synth_host_h1_tap(0, out[pass], H1_SEQ);
        wt_drive(H1_SEQ, 64);
        synth_limit(S, NVOICE);
    }
    check("h1_turbo_fresh: KEYS reuses a LAVA GROWL voice as a fresh note", !memcmp(out[0], out[1], sizeof out[0]));
}

/* ---- h1's KOI (X1 5): the voice's gate is its key, KOI on the voice path, its water per voice ---- */

static const h1_vstate_t *h1_vs(int vi) { return (const h1_vstate_t *)synth_host_vx(vi); }

/* RAIN while held, and not after: the strike s[4] rises at each drop while the key is down (the first within
 * 0.1-0.4 s: s[6] at the note), the gate 0 within a block of the note-off and no drop through 2 s of release */
static void h1_koi_rain_gate(void)
{
    enum { CALL = 32, HOLD = 22050, TAIL = 88200 };
    int fin = 1, vi, f, rises = 0, first = -1, gate_held = 1, gate_off = -1, late = 0, alive;
    float prev, peak = 0.0f;
    reset();
    h1_track(0, H1_KOI, KOI_RAIN, KOI_K, VM_POLY);
    par[0][TP_R] = 127;                           /* (the voice outlives the key) */
    synth_note_on(S, 0, 60, 100, 0, 1);
    vi = h1_voice(0);
    if (vi < 0) {
        check("h1_koi_rain_gate: the RAIN note took one voice", 0);
        return;
    }
    prev = 1.0f;
    for (f = 0; f < HOLD; f += CALL) {
        float s4;
        block(CALL, &fin);
        s4 = h1_vs(vi)->hv.s[4];
        gate_held &= h1_vs(vi)->hv.gate == 1;
        if (f > 0 && s4 > prev) {
            rises++;
            if (first < 0)
                first = f;
        }
        if (s4 > peak)
            peak = s4;
        prev = s4;
    }
    synth_note_off(S, 0, 1);
    for (f = 0; f < TAIL; f += CALL) {
        float s4;
        block(CALL, &fin);
        s4 = h1_vs(vi)->hv.s[4];
        if (gate_off < 0 && h1_vs(vi)->hv.gate == 0)
            gate_off = f;
        late += s4 > prev;
        prev = s4;
    }
    alive = synth_host_voice_engine(S, vi) == EG_H1 && synth_sounding(S, 0, NVOICE);
    {
        char what[320];
        snprintf(what, sizeof what, "h1_koi_rain_gate: held, the gate 1 and %d drops (the first at %.3f s, the strike's "
                 "peak %.3f, under 1); released, the gate 0 after %d frames and %d drops through 2 s, the voice %s", rises,
                 first >= 0 ? (double)first / 44100.0 : -1.0, (double)peak, gate_off, late,
                 alive ? "still sounding" : "gone");
        check(what, fin && gate_held && rises >= 1 && first >= 4410 && first <= 17640 && peak < 1.0f && gate_off == 0 &&
                    late == 0 && alive);
    }
}

/* a KOI PAN note on voice 0 at SINK sink, held then let go until it is silent and freed, then a second note on voice 0
 * at the default SINK: the second's tap. r1/r2 forced alike on both notes */
static void h1_koi_after(int sink, float *out)
{
    int k[4] = {KOI_K[0], KOI_K[1], KOI_K[2], sink};
    reset();
    h1_untap();
    synth_limit(S, 1);
    h1_track(0, H1_KOI, KOI_PAN, k, VM_POLY);
    synth_host_h1_next(0, 0.25f, 0.75f);
    synth_note_on(S, 0, 60, 100, 0, 1);
    wt_drive(2048, 64);
    synth_note_off(S, 0, 1);
    wt_until_silent();
    par[0][TP_E1 + 3] = (uint8_t)KOI_K[3];
    synth_host_h1_next(0, 0.5f, 0.125f);
    synth_note_on(S, 0, 67, 100, 0, 2);
    synth_host_h1_tap(0, out, H1_SEQ);
    wt_drive(H1_SEQ, 64);
    synth_limit(S, NVOICE);
}

/* KOI keeps what each knob made until that knob's bit of h1_blk_t.moved: SINK's part apart from the other three's. A
 * knob alone under a sounding note, by its byte or by a lock, then the next knob on while the first still glides, against
 * the same phrase with every block told every knob moved; and against none told: it must differ, so each bit is shown to
 * be needed */
static void h1_koi_knob_play(int algo, int knob, int lock, int call, int told, float *out)
{
    static const int K0[4] = {20, 100, 40, 90}, K1[4] = {120, 5, 120, 5};
    const int next = (knob + 1) % 4;
    reset();
    h1_untap();
    synth_limit(S, 1);
    h1_track(0, H1_KOI, algo, K0, VM_MONO);
    synth_host_h1_moved = told;
    synth_host_h1_next(0, 0.25f, 0.75f);
    synth_note_on(S, 0, 57, 100, 0, 1);
    synth_host_h1_tap(0, out, H1_SEQ);
    wt_drive(1000, call);
    if (lock)
        synth_lock(S, 0, TP_E1 + knob, K1[knob]);
    else
        par[0][TP_E1 + knob] = (uint8_t)K1[knob];
    wt_drive(500, call);
    par[0][TP_E1 + next] = (uint8_t)K1[next];
    wt_drive(H1_SEQ - 1500, call);
    synth_host_h1_moved = 0;
    synth_limit(S, NVOICE);
}

static void h1_koi_knobs(void)
{
    static const char *const KNOB[4] = {"MALLET", "RIPPLE", "LINGER", "SINK"};
    static const int calls[2] = {0, 64};
    static float all[H1_SEQ], got[H1_SEQ], none[H1_SEQ];
    char what[160];
    for (int knob = 0; knob < 4; knob++) {
        int same = 1, needed = 1, rows = 0;
        for (int algo = 0; algo < 8; algo++)
            for (int c = 0; c < 4; c++, rows++) {
                h1_koi_knob_play(algo, knob, c & 1, calls[c >> 1], 1, all);
                h1_koi_knob_play(algo, knob, c & 1, calls[c >> 1], 0, got);
                h1_koi_knob_play(algo, knob, c & 1, calls[c >> 1], -1, none);
                same &= !memcmp(all, got, sizeof all);
                needed &= memcmp(all, none, 1500 * sizeof all[0]) != 0;   /* (before the second knob) */
            }
        snprintf(what, sizeof what, "h1_koi_knobs: %s, then the next knob, under a KOI note: %d rows as when every block "
                 "makes everything", KNOB[knob], rows);
        check(what, same);
        snprintf(what, sizeof what, "h1_koi_knobs: %s needs its bit", KNOB[knob]);
        check(what, needed);
    }
}

static void h1_koi_tests(void)
{
    static const char *const cases[] = {"koi_a0_n60", "koi_a3_n60", "koi_a4_n60", "koi_a6_n60", "koi_a7_n60",
                                        "koi_a7_retrig", "koi_a7_off"};
    static float out[2][H1_SEQ];
    char why[200], what[240];
    int at = -1, n[2];

    h1_koi_rain_gate();
    h1_koi_knobs();
    for (int i = 0; i < (int)(sizeof cases / sizeof cases[0]); i++) {
        int same = h1_case_on_path(cases[i], 0, 64, why, sizeof why);
        snprintf(what, sizeof what, "h1_koi_voicepath: %s", why);
        check(what, same);
    }

    /* a cold note's water from zero: the first note's SINK 0 in one, 127 in the other (each cascade left differently),
     * the second note's taps the same */
    h1_koi_after(0, out[0]);
    n[0] = synth_host_h1_tapped(0);
    h1_koi_after(127, out[1]);
    n[1] = synth_host_h1_tapped(0);
    {
        int same = n[0] == H1_SEQ && n[1] == H1_SEQ && h1_same(out[0], out[1], H1_SEQ, &at);
        snprintf(what, sizeof what, "h1_koi_cold_water: a cold PAN note after one at SINK 0 and one at SINK 127: %d and "
                 "%d samples, first difference at %d", n[0], n[1], at);
        check(what, same);
    }

    /* a voice that played TURBO's KEYS takes a KOI PAN note: fresh (the seed from idx, the phases and the cascade from 0).
     * The mono retrigger changes X1, so the adapter's h1_zero (h1_sync) does the zeroing here, not koi_note's cold
     * branch; that branch is h1_koi_cold_water's */
    for (int pass = 0; pass < 2; pass++) {
        reset();
        h1_untap();
        synth_limit(S, 1);
        if (pass) {
            h1_track(0, H1_TURBO, 1, KOI_K, VM_MONO);   /* (KOI's knob bytes: the voice's glided knobs are the
                                                         * track's, and would glide from TURBO's otherwise) */
            synth_note_on(S, 0, 48, 100, 0, 1);
            wt_drive(1024, 64);
        }
        h1_track(0, H1_KOI, KOI_PAN, KOI_K, VM_MONO);
        synth_host_h1_next(0, 0.25f, 0.75f);
        synth_note_on(S, 0, 60, 100, 0, 2);
        synth_host_h1_tap(0, out[pass], H1_SEQ);
        wt_drive(H1_SEQ, 64);
        n[pass] = synth_host_h1_tapped(0);
        synth_limit(S, NVOICE);
    }
    {
        int same = n[0] == H1_SEQ && n[1] == H1_SEQ && h1_same(out[0], out[1], H1_SEQ, &at);
        snprintf(what, sizeof what, "h1_koi_fresh: a TURBO KEYS voice takes a KOI PAN note as a fresh synth's (first "
                 "difference at %d)", at);
        check(what, same);
    }
}

/* ---- h1's URCHIN (X1 6): its kernel on the voice path, a warm switch into a sustaining algorithm, its draws ---- */

static void h1_urchin_tests(void)
{
    /* the ten FULL rows through the voice path, byte for byte: all five of render's loops (KEYS's, BELL's and BRASS's,
     * ORGAN's, METAL's ring and CHAOS's feedback), the retrigger, and the three warm switches (KEYS->BELL, KEYS->BRASS
     * and BELL->ORGAN, the last the only one that enters ORGAN's ramp loop) */
    static const char *const cases[] = {"u_a0_n60", "u_a1_n60", "u_a3_n60", "u_a4_n60", "u_a6_n60", "u_a7_n60",
                                        "u_a7_retrig", "u_a0_algo1", "u_a0_algo3", "u_a1_algo4"};
    static float out[2][H1_SEQ];
    char why[200], what[260];
    int at = -1, n[2];

    for (int i = 0; i < (int)(sizeof cases / sizeof cases[0]); i++) {
        int same = h1_case_on_path(cases[i], 0, 64, why, sizeof why);
        snprintf(what, sizeof what, "h1_urchin_voicepath: %s", why);
        check(what, same);
    }

    /* the wobble is the voice's draw: CHAOS's pitch moves by r1 and r2, which a note draws afresh (h1's voice_on), so
     * two notes whose forced draws differ sound differently -- and each is reproduced exactly when the same pair is
     * forced again, the draws being the voice's and not the block's */
    {
        static float draw[4][H1_SEQ];
        static const float D[2][2] = {{0.2f, 0.8f}, {0.7f, 0.3f}};
        int pass, nz = 0;
        for (pass = 0; pass < 4; pass++) {
            reset();
            h1_untap();
            h1_track(0, H1_URCHIN, URCHIN_CHAOS, URCHIN_K, VM_POLY);
            synth_host_h1_next(0, D[pass & 1][0], D[pass & 1][1]);
            synth_note_on(S, 0, 60, 100, 0, 1);
            synth_host_h1_tap(0, draw[pass], H1_SEQ);
            wt_drive(H1_SEQ, 64);
            nz += synth_host_h1_tapped(0);
        }
        {
            int away = -1;
            int same = nz == 4 * H1_SEQ && h1_same(draw[0], draw[2], H1_SEQ, &at) &&
                       h1_same(draw[1], draw[3], H1_SEQ, &at) && !h1_same(draw[0], draw[1], H1_SEQ, &away);
            snprintf(what, sizeof what, "h1_urchin_chaos_draws: one CHAOS note at r1/r2 0.2/0.8 and at 0.7/0.3: %d samples, "
                     "each pair again byte for byte, the two apart (first difference at %d)", nz / 4, away);
            check(what, same);
        }
    }

    /* a cold URCHIN note is a cold one whatever the voice played: KEYS after BELL on the same voice (released and
     * freed between) is a fresh synth's KEYS note byte for byte -- urchin_note's env < 0.001 branch zeroes the four
     * phases and s[0..3] and puts the amplitude at 1. The instrument did not change, so h1_sync does not zero it */
    for (int pass = 0; pass < 2; pass++) {
        reset();
        h1_untap();
        synth_limit(S, 1);
        if (pass) {
            h1_track(0, H1_URCHIN, URCHIN_BELL, URCHIN_K, VM_POLY);
            synth_host_h1_next(0, 0.25f, 0.75f);
            synth_note_on(S, 0, 48, 100, 0, 1);
            wt_drive(2048, 64);
            synth_note_off(S, 0, 1);
            wt_until_silent();
        }
        h1_track(0, H1_URCHIN, URCHIN_KEYS, URCHIN_K, VM_POLY);
        synth_host_h1_next(0, 0.5f, 0.125f);
        synth_note_on(S, 0, 60, 100, 0, 2);
        synth_host_h1_tap(0, out[pass], H1_SEQ);
        wt_drive(H1_SEQ, 64);
        n[pass] = synth_host_h1_tapped(0);
        synth_limit(S, NVOICE);
    }
    {
        int same = n[0] == H1_SEQ && n[1] == H1_SEQ && h1_same(out[0], out[1], H1_SEQ, &at);
        snprintf(what, sizeof what, "h1_urchin_cold: a URCHIN KEYS note after a BELL note on the same voice (released "
                 "and freed between): as a fresh synth's (first difference at %d)", at);
        check(what, same);
    }

    /* a voice that played KOI's PAN takes a URCHIN METAL note: fresh (the phases, I and the amplitude from a zeroed
     * voice), as a fresh synth's. The mono retrigger changes X1, so the adapter's h1_zero (h1_sync) zeroes the block
     * here; the instrument's own cold branch is h1_urchin_cold's. URCHIN's knob bytes on KOI's track, as KOI's own
     * fresh test does: the voice's glided knobs are the track's, and no glide is left to arrive */
    for (int pass = 0; pass < 2; pass++) {
        reset();
        h1_untap();
        synth_limit(S, 1);
        if (pass) {
            h1_track(0, H1_KOI, KOI_PAN, URCHIN_K, VM_MONO);
            synth_note_on(S, 0, 48, 100, 0, 1);
            wt_drive(1024, 64);
        }
        h1_track(0, H1_URCHIN, URCHIN_METAL, URCHIN_K, VM_MONO);
        synth_host_h1_next(0, 0.25f, 0.75f);
        synth_note_on(S, 0, 60, 100, 0, 2);
        synth_host_h1_tap(0, out[pass], H1_SEQ);
        wt_drive(H1_SEQ, 64);
        n[pass] = synth_host_h1_tapped(0);
        synth_limit(S, NVOICE);
    }
    {
        int same = n[0] == H1_SEQ && n[1] == H1_SEQ && h1_same(out[0], out[1], H1_SEQ, &at);
        snprintf(what, sizeof what, "h1_urchin_fresh: a KOI PAN voice takes a URCHIN METAL note as a fresh synth's "
                 "(first difference at %d)", at);
        check(what, same);
    }

    /* X2 turned under a sounding note is the next note's, not this one's: the voice keeps the algorithm it was made
     * with (h1_vstate_t's algo, read by every later block), so the tap is the same run's without the change, byte for
     * byte; then a note is METAL's -- the golden's own bytes for it (u_a6_n60: cold, the same knobs, the same draws at
     * voice 0), which is h1's reference rather than a second render of ours */
    {
        static float keep[H1_SEQ];
        int pass;
        for (pass = 0; pass < 2; pass++) {
            reset();
            h1_untap();
            h1_track(0, H1_URCHIN, URCHIN_KEYS, URCHIN_K, VM_POLY);
            synth_host_h1_next(0, 0.375f, 0.625f);
            synth_note_on(S, 0, 55, 100, 0, 1);
            synth_host_h1_tap(0, pass ? out[0] : keep, H1_SEQ);
            wt_drive(2048, 64);
            if (pass)
                par[0][TP_X2] = URCHIN_METAL;      /* (no note: the sounding voice goes on as it was) */
            wt_drive(H1_SEQ - 2048, 64);
        }
        {
            int same = synth_host_h1_tapped(0) == H1_SEQ && h1_same(keep, out[0], H1_SEQ, &at);
            snprintf(what, sizeof what, "h1_urchin_x2_late: X2 KEYS->METAL under a sounding KEYS note: the note's own %d "
                     "samples unchanged (first difference at %d)", H1_SEQ, at);
            check(what, same);
        }
        /* (the same voice, let go and taken again: the new algorithm's note, cold, is the gate's METAL row) */
        synth_note_off(S, 0, 1);
        wt_until_silent();
        par[0][TP_X2] = URCHIN_METAL;
        synth_host_h1_next(0, 0.35248028f, 0.83962464f);
        synth_note_on(S, 0, 60, 100, 0, 2);
        synth_host_h1_tap(0, out[1], H1_SEQ);
        wt_drive(H1_SEQ, 64);
        {
            int vi = h1_voice(0);
            int same = h1_gold_read("u_a6_n60", h1_gold, H1_SEQ) && synth_host_h1_tapped(0) == H1_SEQ &&
                       h1_same(out[1], h1_gold, H1_SEQ, &at);
            snprintf(what, sizeof what, "h1_urchin_x2_late: the next note takes it (METAL, the golden u_a6_n60's, voice "
                     "%d, first difference at %d)", vi, at);
            check(what, same);
        }
    }

    /* two tracks on one URCHIN, different knobs, together: each as it is alone, byte for byte (KEYS at the defaults,
     * ORGAN at 0 127 0 127 -- its ramp loop, and the two modulators' slots and index at their widest) */
    {
        static float mix[2][H1_SEQ], alone[2][H1_SEQ];
        int pass, vi, vj;
        for (pass = 0; pass < 3; pass++) {
            int ka[4] = {URCHIN_K[0], URCHIN_K[1], URCHIN_K[2], URCHIN_K[3]}, kb[4] = {0, 127, 0, 127};
            reset();
            h1_untap();
            h1_track(0, H1_URCHIN, URCHIN_KEYS, ka, VM_POLY);
            h1_track(1, H1_URCHIN, URCHIN_ORGAN, kb, VM_POLY);
            if (pass != 2)
                synth_note_on(S, 0, 60, 100, 0, 1);
            if (pass != 1)
                synth_note_on(S, 1, 67, 100, 0, 2);
            vi = h1_voice(0);
            vj = h1_voice(1);
            if (vi >= 0)
                synth_host_h1_tap(vi, pass ? alone[0] : mix[0], H1_SEQ);
            if (vj >= 0)
                synth_host_h1_tap(vj, pass ? alone[1] : mix[1], H1_SEQ);
            wt_drive(H1_SEQ, 64);
        }
        {
            int same = h1_same(mix[0], alone[0], H1_SEQ, &at) && h1_same(mix[1], alone[1], H1_SEQ, &at) &&
                       memcmp(mix[0], mix[1], sizeof mix[0]) != 0;
            snprintf(what, sizeof what, "h1_urchin_two_tracks: KEYS and ORGAN, together: each as alone (first difference "
                     "at %d)", at);
            check(what, same);
        }
    }
}

/* ---- h1's INK (X1 7): the kernel on the voice path, the track's stroke (h1's ink_last), PRESS on our cutoff ---- */

/* the s[0] a note leaves after its first block: 8 samples served is one block rendered, whatever the call's size */
static float ink_first_block(int vi)
{
    wt_drive(8, 8);
    return vi >= 0 ? h1_vs(vi)->hv.s[0] : -1.0f;
}

/* the stroke's step K, read off a fresh voice's note at 72: ink_render moves s[0] by (pitch - s[0]) * K once a
 * block, and a fresh track's word is h1's 60, so that note's first block leaves 60 + 12 K. The 64 samples before the
 * note are a prepare, so the word this reads off is one h1_clocks stamped for INK, not one synth_init's clamp of the
 * default sound's HYBRID byte happened to leave there */
static float ink_step(void)
{
    reset();
    h1_untap();
    h1_track(0, H1_INK, INK_BRUSH, INK_K, VM_POLY);
    wt_drive(64, 64);
    synth_note_on(S, 0, 72, 100, 0, 1);
    return (ink_first_block(0) - 60.0f) / 12.0f;
}

/* the slide's start s0 stands for: s0 = start + (pitch - start) * K */
static float ink_start(float s0, float pitch, float K) { return (s0 - pitch * K) / (1.0f - K); }

/* INK BRUSH on track 0, two notes: 60 takes voice 0 and `pre2` voice 1 (the pool at two), each let go and freed, then
 * the target note takes voice 0 again -- its state the 60 note's leftovers, the track's word the second note's target.
 * `porta`: the prehistory's glide, released while it runs (the target note's own glide is off). *s0: the target's s[0]
 * after its first block. 1 when the notes landed as that needs, 0 otherwise */
static int ink_two_notes(int pre2, int porta, int note, float *s0)
{
    int vi;
    reset();
    h1_untap();
    h1_track(0, H1_INK, INK_BRUSH, INK_K, VM_POLY);
    par[0][TP_PORTA] = (uint8_t)porta;
    synth_limit(S, 2);
    synth_note_on(S, 0, 60, 100, 0, 1);
    synth_note_on(S, 0, pre2, 100, 0, 2);
    wt_drive(512, 64);
    synth_note_off(S, 0, 1);
    synth_note_off(S, 0, 2);
    wt_until_silent();
    par[0][TP_PORTA] = 0;
    synth_note_on(S, 0, note, 100, 0, 3);
    vi = h1_voice(0);
    *s0 = ink_first_block(vi);
    synth_limit(S, NVOICE);
    return vi == 0;
}

/* the track's stroke: h1's ink_last is the track's word, captured at each note's request and advanced to that note, so
 * a cold note's slide starts where the track's last request was (60 on a fresh track after a prepare has stamped it,
 * which is h1's file-scope start) */
static void h1_ink_track_state(void)
{
    static float tap[H1_SEQ], want[H1_SEQ];
    char what[400], why[200];
    float K = ink_step(), s0, start;
    int ok, at = -1;

    check("h1_ink_track_state: the stroke's step is a one-pole's (0 < K < 0.2)", K > 0.0f && K < 0.2f);

    /* a fresh track's word is h1's 60 and the seed carries it into the note: a fresh synth's INK BRUSH note at 72
     * through the voice path is h1's own single note at 72 -- the oracle's, whose ink_last starts at 60 -- byte for
     * byte (a word of 0 would slide the stroke up from pitch 0). No prepare stands between h1_track and the note here,
     * so the word is synth_init's (the default sound's HYBRID byte clamps to INK, whose last_init is 60); the oracle
     * carries h1's 60 too, so a fresh word that is not 60 fails this comparison rather than passing silently */
    {
        h1o_note_t nt = {0, H1_INK, INK_BRUSH, 72, 0, 0.25f, 0.75f, 0};
        reset();
        h1_untap();
        h1_track(0, H1_INK, INK_BRUSH, INK_K, VM_POLY);
        synth_host_h1_next(0, nt.r1, nt.r2);
        synth_note_on(S, 0, 72, 100, 0, 1);
        synth_host_h1_tap(0, tap, H1_SEQ);
        wt_drive(H1_SEQ, 64);
        h1_oracle(&nt, 1, INK_K, want, H1_SEQ);
        ok = synth_host_h1_tapped(0) == H1_SEQ && h1_same(tap, want, H1_SEQ, &at);
        snprintf(what, sizeof what, "h1_ink_track_state: a fresh track's word is h1's 60: a BRUSH note at 72 is the "
                 "oracle's single note at 72, %d samples, first difference %d", synth_host_h1_tapped(0), at);
        check(what, ok);
    }

    /* each request takes the track's word and leaves its own note: a note at 60 takes voice 0 and a note at 48 voice 1;
     * both let go and freed, the next note at 72 takes voice 0 (the lower), so its stroke starts at 48 -- the second
     * request's -- and not at the fresh track's 60 */
    ok = ink_two_notes(48, 0, 72, &s0);
    start = ink_start(s0, 72.0f, K);
    snprintf(what, sizeof what, "h1_ink_track_state: the track's word each note leaves (60, then 48): the next note's "
             "stroke starts at %.6f (48)", (double)start);
    check(what, ok && fabs_f(start - 48.0f) < 1e-3f);
    ok = ink_two_notes(60, 0, 72, &s0);
    start = ink_start(s0, 72.0f, K);
    snprintf(what, sizeof what, "h1_ink_track_state: the same with the second note at 60: the stroke starts at %.6f "
             "(60)", (double)start);
    check(what, ok && fabs_f(start - 60.0f) < 1e-3f);

    /* a gliding note leaves its *target*, not where its glide had got to: the second note (48, gliding down from 60 for
     * 512 samples: its pitch ~59.93 by then) is let go mid-glide, and the next note's stroke starts at 48 */
    ok = ink_two_notes(48, 127, 72, &s0);
    start = ink_start(s0, 72.0f, K);
    snprintf(what, sizeof what, "h1_ink_track_state: a note let go mid-glide leaves its target: the next note's stroke "
             "starts at %.6f (48)", (double)start);
    check(what, ok && fabs_f(start - 48.0f) < 1e-3f);

    /* two note-ons inside one render window on a mono track (both dispatched before the next render), the one window
     * where a capture is overwritten: the second replaces the first before it is heard, and the requests still capture
     * and advance in turn -- the first takes the track's word, the second takes the first's note. So the surviving note
     * (72) starts its stroke from the *discarded* note's pitch (48), not from the track's word before the window
     * (60) */
    reset();
    h1_untap();
    h1_track(0, H1_INK, INK_BRUSH, INK_K, VM_MONO);
    synth_note_on(S, 0, 48, 100, 0, 1);
    synth_note_on(S, 0, 72, 100, 0, 2);
    s0 = ink_first_block(h1_voice(0));
    start = ink_start(s0, 72.0f, K);
    snprintf(what, sizeof what, "h1_ink_track_state: two keys in one window on a mono track: the survivor (%d) starts "
             "from the discarded note (48), %.6f", synth_host_voice_note(S, h1_voice(0)), (double)start);
    check(what, h1_voice(0) == 0 && synth_host_voice_note(S, 0) == 72 && fabs_f(start - 48.0f) < 1e-3f);

    /* a warm note starts from its own state, not from the track's word: a mono retrigger on a sounding note keeps the
     * stroke (h1's env >= 0.001), so two BRUSH notes, the second at 64, are h1's own two notes, byte for byte */
    ok = h1_pair_on_path(H1_INK, INK_BRUSH, H1_INK, INK_BRUSH, 0, why, sizeof why);
    snprintf(what, sizeof what, "h1_ink_track_state: a warm retrigger keeps the voice's stroke (BRUSH at 60, then at "
             "64): %s", why);
    check(what, ok);
}

/* the stroke's instrument stamp: a note dispatched between an X1 change and the next synth_prepare takes the new
 * instrument's start, not the word the previous one left. A track on TIDE rendered once has its word stamped TIDE
 * (0: only INK has a start), and the instrument-change reset in h1_clocks runs at the next prepare -- after a note that
 * arrives before it. Without the stamp check in h1_note_stroke that note's stroke slides up from pitch 0; with it, from
 * INK's 60, and the note is a fresh synth's INK BRUSH note at the same pitch, byte for byte (the fresh track's word is
 * 60 through synth_init). Mutation check: with the stamp check removed the two runs differ (the note starts from 0). */
static void h1_ink_x1_change(void)
{
    static float tap[H1_SEQ], want[H1_SEQ];
    char what[400];
    int k[4] = {25, 32, 44, 38};                  /* (the prehistory's: TIDE's knobs, whatever they are) */
    float K = ink_step(), s0, start;
    int at = -1, ok;

    /* the comparison: a fresh synth's track 0 on INK BRUSH, one note at 72 */
    reset();
    h1_untap();
    h1_track(0, H1_INK, INK_BRUSH, INK_K, VM_POLY);
    synth_host_h1_next(0, 0.25f, 0.75f);
    synth_note_on(S, 0, 72, 100, 0, 1);
    synth_host_h1_tap(0, want, H1_SEQ);
    wt_drive(H1_SEQ, 64);

    /* the track on TIDE: a note at 60, played out through a render (the prepare that stamps the word TIDE) and freed,
     * then X1 = INK and a note before any render call, so no prepare stands between the change and the note */
    reset();
    h1_untap();
    h1_track(0, H1_TIDE, 0, k, VM_POLY);
    synth_note_on(S, 0, 60, 100, 0, 2);
    wt_drive(512, 64);
    synth_note_off(S, 0, 2);
    wt_until_silent();
    h1_track(0, H1_INK, INK_BRUSH, INK_K, VM_POLY);
    synth_host_h1_next(0, 0.25f, 0.75f);
    synth_note_on(S, 0, 72, 100, 0, 3);
    synth_host_h1_tap(0, tap, H1_SEQ);
    wt_drive(H1_SEQ, 64);

    ok = h1_voice(0) == 0 && synth_host_h1_tapped(0) == H1_SEQ && h1_same(tap, want, H1_SEQ, &at);
    snprintf(what, sizeof what, "h1_ink_x1_change: a note dispatched after X1 = INK but before the prepare slides from "
             "INK's 60: a fresh BRUSH note's %d samples, first difference %d", synth_host_h1_tapped(0), at);
    check(what, ok);

    /* the stamp's other half, which the first note cannot see: the prepare that follows the note must leave the word
     * the note advanced. A reset folded back into the clocks' instrument-change branch would run in the wt_drive
     * above (h1clk_inst is still TIDE there) and put INK's 60 under the next note; the stroke's own stamp says the
     * word is already INK's, so a second note after that prepare starts from the first note's target (72) */
    synth_note_off(S, 0, 3);
    wt_until_silent();
    h1_untap();
    synth_note_on(S, 0, 48, 100, 0, 4);
    s0 = ink_first_block(h1_voice(0));
    start = ink_start(s0, 48.0f, K);
    snprintf(what, sizeof what, "h1_ink_x1_change: the prepare after it leaves the word the note advanced: a second "
             "note (48) starts its stroke at %.6f (the first note's target, 72; 60 if the prepare reset it)",
             (double)start);
    check(what, h1_voice(0) == 0 && fabs_f(start - 72.0f) < 1e-3f);
}

/* PRESS is the track's cutoff, at INK's 4.6 octaves from its default: at the default the Filter page's own cutoff is
 * what it is on an instrument with no filtered knob, and TIDE's GLOW keeps its 7.3 */
static void h1_ink_press(void)
{
    static float cut[3];
    char what[360];
    int pass;

    for (pass = 0; pass < 3; pass++) {           /* (INK at PRESS 64, INK at 0, then an instrument with no filtered
                                                  * knob) */
        int k[4] = {INK_K[0], INK_K[1], pass == 1 ? 0 : INK_K[2], INK_K[3]};
        reset();
        h1_untap();
        h1_track(0, pass == 2 ? H1_KOI : H1_INK, pass == 2 ? KOI_PAN : INK_BRUSH, k, VM_POLY);
        synth_note_on(S, 0, 60, 100, 0, 1);
        wt_drive(1024, 64);
        cut[pass] = synth_host_voice_cut(S, 0);
    }
    snprintf(what, sizeof what, "h1_ink_press: INK at PRESS's default (64) is the cutoff an instrument with no "
             "filtered knob gets (%.4f and %.4f)", (double)cut[0], (double)cut[2]);
    check(what, cut[0] >= 0.0f && cut[0] == cut[2]);
    snprintf(what, sizeof what, "h1_ink_press: PRESS 0 stands %.4f knobs below the default (INK's 4.6 x 64/127 octaves "
             "is %.4f)", (double)(cut[0] - cut[1]), (double)(4.6f * 64.0f / 8.64385619f));
    check(what, fabs_f((cut[0] - cut[1]) - 4.6f * 64.0f / 8.64385619f) < 1e-3f);
    for (pass = 0; pass < 2; pass++) {           /* (TIDE's GLOW: two voices identical but for E1, the same two notes;
                                                  * TP_CUT low, so GLOW's 3.7 octaves are not cut off at 127) */
        int k[4] = {pass ? 102 : 25, 32, 44, 38};
        reset();
        h1_untap();
        h1_track(0, H1_TIDE, 0, k, VM_POLY);
        par[0][TP_CUT] = 40;
        synth_note_on(S, 0, 60, 100, 0, 1);
        wt_drive(1024, 64);
        cut[pass] = synth_host_voice_cut(S, 0);
    }
    snprintf(what, sizeof what, "h1_ink_press: TIDE's GLOW 25..102 moves the cutoff %.4f knobs (its 7.3 x 77/127 "
             "octaves is %.4f)", (double)(cut[1] - cut[0]), (double)(7.3f * 77.0f / 8.64385619f));
    check(what, fabs_f((cut[1] - cut[0]) - 7.3f * 77.0f / 8.64385619f) < 1e-3f);
}

/* ---- h1's INK on the voice path: the ten FULL rows, the cold and warm notes, X2, two tracks, two cores ---- */
static void h1_ink_tests(void)
{
    static const char *const cases[] = {"i_a0_n60", "i_a1_n60", "i_a2_n60", "i_a3_n60", "i_a4_n60", "i_a5_n60",
                                        "i_a6_n60", "i_a7_n60", "i_a3_retrig", "i_a0_algo3"};
    static float out[2][H1_SEQ], keep[H1_SEQ];
    char why[200], what[360];
    float K = ink_step(), s0, start;
    int at = -1, ok, i, pass, vi, vj, n[2];

    h1_ink_track_state();
    h1_ink_press();
    h1_ink_x1_change();

    /* the ten FULL rows through the voice path, byte for byte: BRUSH, REED, FLUTE, ERHU (its snakeskin), WHISTLE,
     * THEREMIN, FUZZ and GLITCH, ERHU's warm retrigger (its second filter's state kept) and GLITCH's algorithm
     * change */
    for (i = 0; i < (int)(sizeof cases / sizeof cases[0]); i++) {
        ok = h1_case_on_path(cases[i], 0, 64, why, sizeof why);
        snprintf(what, sizeof what, "h1_ink_voicepath: %s", why);
        check(what, ok);
    }

    /* h1's cold note on a reused voice: after an ERHU note at 48 (its second filter's two states s[6] and s[7] left
     * sounding), let go and freed, a WHISTLE note at 60 starts its stroke at the track's word (48), zeroes s[1], s[2],
     * s[6], s[7] and ph[1] and s[5] -- and, as h1's cold branch leaves them, the oscillator's phase, the high-pass
     * (s[8]), the last sample (s[9]) and the noise's word (u[0]) carry. (So a cold note on a reused voice is not a
     * fresh voice's bytes: h1 leaves those four, whatever the algorithm) */
    {
        float s6 = 0.0f, s7 = 0.0f, ph1 = 0.0f;
        unsigned u0 = 0u;
        reset();
        h1_untap();
        h1_track(0, H1_INK, INK_ERHU, INK_K, VM_POLY);
        synth_note_on(S, 0, 48, 100, 0, 1);
        wt_drive(2048, 64);
        vi = h1_voice(0);
        if (vi == 0) {
            s6 = h1_vs(0)->hv.s[6];
            s7 = h1_vs(0)->hv.s[7];
            u0 = h1_vs(0)->hv.u[0];
        }
        synth_note_off(S, 0, 1);
        wt_until_silent();
        par[0][TP_X2] = INK_WHISTLE;
        synth_note_on(S, 0, 60, 100, 0, 2);
        vi = h1_voice(0);
        s0 = ink_first_block(vi);
        start = ink_start(s0, 60.0f, K);
        ph1 = vi >= 0 ? h1_vs(vi)->hv.ph[1] : -1.0f;
        ok = vi == 0 && fabs_f(start - 48.0f) < 1e-3f && ph1 < 0.005f && ph1 >= 0.0f;
        for (i = 0; i < 2 && ok; i++)
            ok = h1_vs(vi)->hv.s[i + 1] == 0.0f;             /* (s[1], s[2]) */
        ok = ok && h1_vs(vi)->hv.s[5] == 0.0f && h1_vs(vi)->hv.s[6] == 0.0f && h1_vs(vi)->hv.s[7] == 0.0f;
        ok = ok && u0 != 0u && h1_vs(vi)->hv.u[0] != 0u && h1_vs(vi)->hv.u[0] != u0;   /* (the noise's word carries) */
        snprintf(what, sizeof what, "h1_ink_cold: a WHISTLE note after an ERHU one at 48 (freed between): the stroke "
                 "starts at %.6f, s[1], s[2], s[6] (%.6f was ERHU's), s[7] (%.6f), ph[1] (%.6f) and s[5] are 0",
                 (double)start, (double)s6, (double)s7, (double)ph1);
        check(what, ok);
        synth_note_off(S, 0, 2);
        wt_until_silent();

        /* the warm half: h1's env >= 0.001 keeps the stroke, so a WHISTLE note retriggered over the sounding ERHU one
         * keeps s[6] and s[7] and goes on from ph[1] rather than from 0 */
        reset();
        h1_untap();
        h1_track(0, H1_INK, INK_ERHU, INK_K, VM_MONO);
        synth_note_on(S, 0, 48, 100, 0, 1);
        wt_drive(2048, 64);
        vi = h1_voice(0);
        if (vi == 0) {
            s6 = h1_vs(0)->hv.s[6];
            s7 = h1_vs(0)->hv.s[7];
            ph1 = h1_vs(0)->hv.ph[1];
            par[0][TP_X2] = INK_WHISTLE;
            synth_note_on(S, 0, 60, 100, 0, 2);
            wt_drive(8, 8);
        }
        ok = vi == 0 && h1_voice(0) == vi && h1_vs(vi)->hv.s[6] == s6 && h1_vs(vi)->hv.s[7] == s7 &&
             h1_vs(vi)->hv.ph[1] > ph1 && h1_vs(vi)->hv.ph[1] < ph1 + 0.01f;
        snprintf(what, sizeof what, "h1_ink_cold: a warm retrigger (ERHU, then WHISTLE at 60) keeps s[6] (%.6f) and "
                 "s[7] (%.6f) and goes on from ph[1] (%.6f to %.6f)", (double)s6, (double)s7, (double)ph1,
                 vi >= 0 ? (double)h1_vs(vi)->hv.ph[1] : 0.0);
        check(what, ok);
    }

    /* WHISTLE's +12 is the note's, not the voice's: it is the render's, for the algorithm the note was made with, so it
     * leaves the voice's pitch and the track's word at the note itself (60) -- the next note's stroke starts at 60, not
     * at 72 */
    reset();
    h1_untap();
    h1_track(0, H1_INK, INK_WHISTLE, INK_K, VM_POLY);
    synth_note_on(S, 0, 60, 100, 0, 1);
    wt_drive(2048, 64);
    synth_note_off(S, 0, 1);
    wt_until_silent();
    par[0][TP_X2] = INK_BRUSH;
    synth_note_on(S, 0, 72, 100, 0, 2);
    s0 = ink_first_block(h1_voice(0));
    start = ink_start(s0, 72.0f, K);
    snprintf(what, sizeof what, "h1_ink_cold: WHISTLE's +12 is the note's, not the voice's: a BRUSH note after a "
             "WHISTLE one starts its stroke at %.6f (the whistle's note, 60; 72 would be its octave left behind)",
             (double)start);
    check(what, h1_voice(0) == 0 && fabs_f(start - 60.0f) < 1e-3f);

    /* a voice that played TURBO's lead takes an INK FUZZ note: the instrument change zeroes the voice's block (h1's
     * own rule), so it is a fresh synth's FUZZ note, byte for byte. The track's word is 60 by then: the X1 change is
     * seen by a prepare before the note, which is what seeds it */
    for (pass = 0; pass < 2; pass++) {
        reset();
        h1_untap();
        synth_limit(S, 1);
        if (pass) {
            h1_track(0, H1_TURBO, 5, INK_K, VM_POLY);    /* (TURBO's lead; INK's bytes, so the glided knobs are the
                                                          * same bytes the FUZZ note will read) */
            synth_note_on(S, 0, 48, 100, 0, 1);
            wt_drive(1024, 64);
            synth_note_off(S, 0, 1);
            wt_until_silent();
        }
        h1_track(0, H1_INK, INK_FUZZ, INK_K, VM_POLY);
        if (pass)
            wt_drive(64, 64);                          /* (the prepare that sees the instrument change: its word 60) */
        synth_host_h1_next(0, 0.25f, 0.75f);
        synth_note_on(S, 0, 60, 100, 0, 2);
        synth_host_h1_tap(0, out[pass], H1_SEQ);
        wt_drive(H1_SEQ, 64);
        n[pass] = synth_host_h1_tapped(0);
        synth_limit(S, NVOICE);
    }
    ok = n[0] == H1_SEQ && n[1] == H1_SEQ && h1_same(out[0], out[1], H1_SEQ, &at);
    snprintf(what, sizeof what, "h1_ink_fresh: a TURBO lead voice takes an INK FUZZ note as a fresh synth's (first "
             "difference at %d)", at);
    check(what, ok);

    /* X2 turned under a sounding note is the next note's, not this one's: the voice keeps the algorithm it was made
     * with (h1_vstate_t's algo, read by every later block), so the tap is the run's without the change, byte for
     * byte; a mono retrigger then takes it, and that is h1's own two notes (the oracle's) */
    for (pass = 0; pass < 2; pass++) {
        reset();
        h1_untap();
        h1_track(0, H1_INK, INK_BRUSH, INK_K, VM_POLY);
        synth_host_h1_next(0, 0.375f, 0.625f);
        synth_note_on(S, 0, 55, 100, 0, 1);
        synth_host_h1_tap(0, pass ? out[0] : keep, H1_SEQ);
        wt_drive(2048, 64);
        if (pass)
            par[0][TP_X2] = INK_GLITCH;            /* (no note: the sounding voice goes on as it was) */
        wt_drive(H1_SEQ - 2048, 64);
    }
    ok = synth_host_h1_tapped(0) == H1_SEQ && h1_same(keep, out[0], H1_SEQ, &at);
    snprintf(what, sizeof what, "h1_ink_x2_late: X2 BRUSH->GLITCH under a sounding BRUSH note: the note's own %d "
             "samples unchanged (first difference at %d)", H1_SEQ, at);
    check(what, ok);
    ok = h1_pair_on_path(H1_INK, INK_BRUSH, H1_INK, INK_GLITCH, 0, why, sizeof why);
    snprintf(what, sizeof what, "h1_ink_x2_late: the next note takes the new algorithm (BRUSH, then GLITCH on the same "
             "voice): %s", why);
    check(what, ok);

    /* two tracks on one INK, different knobs, together: each is h1's own voice for its knobs, byte for byte (BRUSH at
     * the defaults on voice 0, GLITCH at 0 127 0 127 on voice 1 -- the oracle's, each with its own idx and draws), and
     * the two differ; then each track's stroke chain is its own: track 0's second note starts from its own 60, not from
     * track 1's 67. The draws the oracle is given are the voice's own r1/r2, read back from the block, so this
     * comparison cannot see a defect in the adapter's draws: the gate's rows, whose r1/r2 the harness forces
     * (synth_host_h1_next), are what cover those. */
    {
        static float mix[2][H1_SEQ], want[H1_SEQ];
        static const int KB[4] = {0, 127, 0, 127};
        h1o_note_t a = {0, H1_INK, INK_BRUSH, 60, 0, 0.0f, 0.0f, 0}, b = {0, H1_INK, INK_GLITCH, 67, 1, 0.0f, 0.0f, 0};
        const float *z;
        reset();
        h1_untap();
        h1_track(0, H1_INK, INK_BRUSH, INK_K, VM_POLY);
        h1_track(1, H1_INK, INK_GLITCH, KB, VM_POLY);
        synth_note_on(S, 0, 60, 100, 0, 1);
        synth_note_on(S, 1, 67, 100, 0, 2);
        vi = h1_voice(0);
        vj = h1_voice(1);
        if (vi >= 0)
            synth_host_h1_tap(vi, mix[0], H1_SEQ);
        if (vj >= 0)
            synth_host_h1_tap(vj, mix[1], H1_SEQ);
        wt_drive(H1_SEQ, 64);
        ok = vi == 0 && vj == 1 && synth_host_h1_tapped(vi) == H1_SEQ && synth_host_h1_tapped(vj) == H1_SEQ;
        z = ok ? synth_host_h1_r(vi) : 0;        /* (their r1, r2: the adapter's own draws, read back from the
                                                  * block) */
        if (z) {
            a.r1 = z[0];
            a.r2 = z[1];
            a.idx = vi;
        }
        z = ok ? synth_host_h1_r(vj) : 0;
        if (z) {
            b.r1 = z[0];
            b.r2 = z[1];
            b.idx = vj;
        }
        h1_oracle(&a, 1, INK_K, want, H1_SEQ);
        ok &= h1_same(mix[0], want, H1_SEQ, &at);
        h1_oracle(&b, 1, KB, want, H1_SEQ);
        ok &= h1_same(mix[1], want, H1_SEQ, &at);
        ok &= memcmp(mix[0], mix[1], sizeof mix[0]) != 0;
        snprintf(what, sizeof what, "h1_ink_two_tracks: BRUSH on one track and GLITCH on another, together: each "
                 "is h1's own voice for its knobs (voices %d and %d, first difference at %d), and the two differ",
                 vi, vj, at);
        check(what, ok);
    }
    /* each track's own chain, read off the stroke's first block (no byte comparison here): the 64 samples after
     * h1_track are a prepare, so each track's word is one h1_clocks stamped for INK rather than synth_init's clamp of
     * the default sound's X1 */
    reset();
    h1_untap();
    h1_track(0, H1_INK, INK_BRUSH, INK_K, VM_POLY);
    h1_track(1, H1_INK, INK_BRUSH, INK_K, VM_POLY);
    wt_drive(64, 64);
    synth_note_on(S, 0, 60, 100, 0, 1);
    synth_note_on(S, 1, 67, 100, 0, 2);
    wt_drive(2048, 64);
    synth_note_off(S, 0, 1);
    synth_note_off(S, 1, 2);
    wt_until_silent();
    synth_note_on(S, 1, 71, 100, 0, 3);
    synth_note_on(S, 0, 64, 100, 0, 4);
    vi = h1_voice(0);
    s0 = ink_first_block(vi);
    start = ink_start(s0, 64.0f, K);
    snprintf(what, sizeof what, "h1_ink_two_tracks: each track's stroke chain is its own: track 0's note at 64 starts "
             "at %.6f (its own 60, not track 1's second note, 71)", (double)start);
    check(what, vi >= 0 && fabs_f(start - 60.0f) < 1e-3f);
}

/* ---- h1's HAUNT on the voice path: the ten FULL rows, STATIC's hum one for the track's voices, two tracks ---- */
static const int HAUNT_K[4] = {44, 38, 25, 38};      /* (h1's knob0 35 30 20 30) */
enum { HAUNT_SEANCE = 0, HAUNT_STATIC = 3, HAUNT_CHOIR = 4 };
static float haunt_hum(int vi) { return *(const float *)synth_host_h1_par(vi); }   /* (haunt_par_t's first: hum_ph) */

static void h1_haunt_tests(void)
{
    static const char *const cases[] = {"h_a0_n60", "h_a1_n60", "h_a2_n60", "h_a3_n60", "h_a4_n60", "h_a5_n60",
                                        "h_a6_n60", "h_a7_n60", "h_a4_algo5", "h_a3_retrig"};
    char why[200], what[320];
    int vi, vj = -1, i;

    for (i = 0; i < (int)(sizeof cases / sizeof cases[0]); i++) {
        const int same = h1_case_on_path(cases[i], 0, 64, why, sizeof why);
        snprintf(what, sizeof what, "h1_haunt_voicepath: %s", why);
        check(what, same);
    }

    /* the hum is the track's: a second STATIC note takes it where the first one's is, not from its start (a control
     * block moves it 0.036 turns; three blocks of 256 after the first note it is not near 0) */
    reset();
    h1_untap();
    h1_track(0, H1_HAUNT, HAUNT_STATIC, HAUNT_K, VM_POLY);
    synth_note_on(S, 0, 60, 100, 0, 1);
    vi = h1_voice(0);
    wt_drive(3 * N, 64);
    synth_note_on(S, 0, 67, 100, 0, 2);
    wt_drive(N, 64);
    for (i = 0; i < NVOICE; i++)
        if (i != vi && synth_host_voice_engine(S, i) == EG_H1 && synth_host_voice_trk(S, i) == 0)
            vj = i;
    snprintf(what, sizeof what, "h1_haunt_hum: two STATIC notes on one track hum together (%.4f and %.4f of a turn)",
             vi >= 0 ? (double)haunt_hum(vi) : -1.0, vj >= 0 ? (double)haunt_hum(vj) : -1.0);
    check(what, vi >= 0 && vj >= 0 && h1_phase_distance(haunt_hum(vi), haunt_hum(vj)) < 0.037f &&
                    h1_phase_distance(haunt_hum(vi), 0.0f) > 0.05f);

    /* two tracks on one HAUNT, different knobs, together: each is h1's own voice for its knobs, byte for byte (the
     * draws the oracle is given are read back from the voices) */
    {
        static float mix[2][H1_SEQ], want[H1_SEQ];
        static const int KB[4] = {120, 100, 90, 10};
        h1o_note_t nt[2] = {{0, H1_HAUNT, HAUNT_SEANCE, 60, 0, 0.0f, 0.0f, 0}, {0, H1_HAUNT, HAUNT_CHOIR, 67, 1, 0.0f, 0.0f, 0}};
        int ok, at = -1;
        reset();
        h1_untap();
        h1_track(0, H1_HAUNT, HAUNT_SEANCE, HAUNT_K, VM_POLY);
        h1_track(1, H1_HAUNT, HAUNT_CHOIR, KB, VM_POLY);
        synth_note_on(S, 0, 60, 100, 0, 1);
        synth_note_on(S, 1, 67, 100, 0, 2);
        ok = h1_voice(0) == 0 && h1_voice(1) == 1;
        for (i = 0; i < 2; i++)
            synth_host_h1_tap(i, mix[i], H1_SEQ);
        wt_drive(H1_SEQ, 64);
        for (i = 0; i < 2 && ok; i++) {
            const float *r = synth_host_h1_r(i);
            nt[i].r1 = r[0];
            nt[i].r2 = r[1];
            h1_oracle(&nt[i], 1, i ? KB : HAUNT_K, want, H1_SEQ);
            ok = synth_host_h1_tapped(i) == H1_SEQ && h1_same(mix[i], want, H1_SEQ, &at);
        }
        snprintf(what, sizeof what, "h1_haunt_two_tracks: SEANCE on one track and CHOIR on another, together: each is "
                 "h1's own voice for its knobs (first difference at %d)", at);
        check(what, ok);
    }
}

/* ---- h1's ORBIT on the voice path: the ten FULL rows, both its clocks one for the track's voices, two tracks ---- */
static const int ORBIT_K[4] = {70, 38, 44, 19};      /* (h1's knob0 55 30 35 15) */
enum { ORBIT_DRIFT = 1, ORBIT_RADIO = 5, ORBIT_WARP = 6 };
static float orbit_ph(int vi, int k) { return ((const float *)synth_host_h1_par(vi))[k]; }   /* (orbit_par_t's first two:
                                                                                             * spin_ph, rise_ph) */

static void h1_orbit_tests(void)
{
    static const char *const cases[] = {"o_a0_n60", "o_a1_n60", "o_a2_n60", "o_a3_n60", "o_a4_n60", "o_a5_n60",
                                        "o_a6_n60", "o_a7_n60", "o_a0_algo2", "o_a2_retrig"};
    char why[200], what[320];
    int vi, vj = -1, i, k;
    static const int K2[4] = {70, 70, 44, 19};       /* (SPIN up: 0.75 Hz and 0.17 Hz) */

    for (i = 0; i < (int)(sizeof cases / sizeof cases[0]); i++) {
        const int same = h1_case_on_path(cases[i], 0, 64, why, sizeof why);
        snprintf(what, sizeof what, "h1_orbit_voicepath: %s", why);
        check(what, same);
    }

    /* the clocks are the track's: a second WARP note takes both where the first one's are, not from their start (a
     * control block moves them 0.0011 and 0.0001 turns at most; the first note has played 24 blocks of 256) */
    reset();
    h1_untap();
    h1_track(0, H1_ORBIT, ORBIT_WARP, K2, VM_POLY);
    synth_note_on(S, 0, 60, 100, 0, 1);
    vi = h1_voice(0);
    wt_drive(24 * N, 64);
    synth_note_on(S, 0, 67, 100, 0, 2);
    wt_drive(N, 64);
    for (i = 0; i < NVOICE; i++)
        if (i != vi && synth_host_voice_engine(S, i) == EG_H1 && synth_host_voice_trk(S, i) == 0)
            vj = i;
    for (k = 0; k < 2; k++) {
        const float a = vi >= 0 ? orbit_ph(vi, k) : -1.0f, c = vj >= 0 ? orbit_ph(vj, k) : -1.0f;
        snprintf(what, sizeof what, "h1_orbit_clocks: two WARP notes on one track share %s (%.4f and %.4f of a turn)",
                 k ? "the riser" : "SPIN's turn", (double)a, (double)c);
        check(what, vi >= 0 && vj >= 0 && h1_phase_distance(a, c) < (k ? 0.0003f : 0.0015f) &&
                        h1_phase_distance(a, 0.0f) > 0.01f);
    }

    /* two tracks on one ORBIT, different knobs, together: each is h1's own voice for its knobs, byte for byte (the
     * draws the oracle is given are read back from the voices) */
    {
        static float mix[2][H1_SEQ], want[H1_SEQ];
        static const int KB[4] = {120, 100, 90, 10};
        h1o_note_t nt[2] = {{0, H1_ORBIT, ORBIT_DRIFT, 60, 0, 0.0f, 0.0f, 0}, {0, H1_ORBIT, ORBIT_RADIO, 67, 1, 0.0f, 0.0f, 0}};
        int ok, at = -1;
        reset();
        h1_untap();
        h1_track(0, H1_ORBIT, ORBIT_DRIFT, ORBIT_K, VM_POLY);
        h1_track(1, H1_ORBIT, ORBIT_RADIO, KB, VM_POLY);
        synth_note_on(S, 0, 60, 100, 0, 1);
        synth_note_on(S, 1, 67, 100, 0, 2);
        ok = h1_voice(0) == 0 && h1_voice(1) == 1;
        for (i = 0; i < 2; i++)
            synth_host_h1_tap(i, mix[i], H1_SEQ);
        wt_drive(H1_SEQ, 64);
        for (i = 0; i < 2 && ok; i++) {
            const float *r = synth_host_h1_r(i);
            nt[i].r1 = r[0];
            nt[i].r2 = r[1];
            h1_oracle(&nt[i], 1, i ? KB : ORBIT_K, want, H1_SEQ);
            ok = synth_host_h1_tapped(i) == H1_SEQ && h1_same(mix[i], want, H1_SEQ, &at);
        }
        snprintf(what, sizeof what, "h1_orbit_two_tracks: DRIFT on one track and RADIO on another, together: each is "
                 "h1's own voice for its knobs (first difference at %d)", at);
        check(what, ok);
    }
}

/* ---- frames (engine 7): MOD VIEW's tuple, and the picture's own read ---- */
/* The picture (pages/draw_engine.c pic_wave) is drawn from one tuple the engine publishes (synth.h synth_mod fr_*), and both the
 * hash and the drawing take it from one copy of that struct: the table, the scan (the frame position over the table's
 * travel, 0..1) and wt_prep's warp point, ripple depth and relative rate. What it must be is the *voice's*, not the
 * knob's, or the picture is a second knob position that disagrees with the sound the moment an envelope or an LFO's
 * offset moves the scan. So the note is played
 * through the public path, and the tuple is read after a prepare of its own: synth_prepare publishes before either core
 * renders (engine.c), so the block a note starts in cannot carry that note.
 *
 * The drawing's read is wt_value (synth.c, where the tables are), and it is checked against the table's own bytes: the
 * framebuffer cannot see a scale error (the faint stack is the same whichever frame the bright one is drawn at) and
 * dsp_hash cannot see the picture at all. The table is read here from the data header (build/gen/wavetables_data.h):
 * its WT is static, so this test's copy and synth.c's are the same bytes and no second definition is linked; the engine's
 * own numbers are still restated above; tests/host/frames_tables_test.c pins its shape. */
#define WT_SAMPLES 256
#define WT_STEP (1.0f / 128.0f)                /* the tables' storage: int8 sample -> -1..1 */

/* a frame's sample at ph turns (0..1), blended between the two samples it falls between: the table's bytes, read
 * without the engine's code (the kernel's own read is what wt_value is) */
static float wt_frame_at(const int8_t *f, float ph)
{
    float s = ph * (float)WT_SAMPLES;
    int k = (int)s;
    float fa = s - (float)k;
    k &= WT_SAMPLES - 1;
    return ((float)f[k] + ((float)f[(k + 1) & (WT_SAMPLES - 1)] - (float)f[k]) * fa) * WT_STEP;
}

/* the same, at a frame position 0..WT_FRAMES-1 between two frames: the frame blend, off the table's bytes */
static float wt_blend(int t, float pos, float ph)
{
    int fr = (int)pos > WT_FRAMES - 2 ? WT_FRAMES - 2 : (int)pos;
    float a = wt_frame_at(WT[t][fr], ph), b = wt_frame_at(WT[t][fr + 1], ph);
    return a + (b - a) * (pos - (float)fr);
}

static void frames_value_tests(void)
{
    /* three phases, all between two samples (so the sample blend is in every one of them): sample 0.5, 100.25, and
     * 255.5 — the last one's next sample is the table's first, the wrap at the cycle's seam */
    static const float PH[3] = {0.5f / 256.0f, 100.25f / 256.0f, 255.5f / 256.0f};
    const int t = 3, last = WT_FRAMES - 1;
    char what[256];
    int i, ok = 1;
    float d = 0.0f;

    /* a fractional scan, three phases: the blend of frames 4 and 5 and of the two samples it falls between */
    for (i = 0; i < 3; i++) {
        float got = wt_value(t, 0.3f, PH[i]), want = wt_blend(t, 0.3f * (float)last, PH[i]), e = fabs_f(got - want);
        if (!(e <= 1e-5f))
            ok = 0;
        if (e > d)
            d = e;
    }
    snprintf(what, sizeof what, "frames_value_blend: table %d, scan 0.30 (frames %.2f .. %.2f) at samples 0.5, "
             "100.25 and 255.5: the table's blend to %.2e", t, (double)(0.3f * (float)last),
             (double)(0.3f * (float)last + 1.0f), (double)d);
    check(what, ok);

    /* the two ends exactly: scan 0 is frame 0 and scan 1 is the last frame, not 1/15 of the way from the first (a
     * missing x (WT_FRAMES - 1) is invisible in a picture: the bright line lands a frame pair up and the stack below it
     * is drawn the same) */
    ok = wt_value(t, 0.0f, PH[1]) == wt_frame_at(WT[t][0], PH[1]);
    for (i = 0; i < 3; i++) {
        float got = wt_value(t, 1.0f, PH[i]), want = wt_frame_at(WT[t][last], PH[i]);
        if (!(got == want))
            ok = 0;
    }
    snprintf(what, sizeof what, "frames_value_ends: scan 0 is frame 0 (%.6f, the table's %.6f) and scan 1 is frame %d "
             "(%.6f, the table's %.6f), exactly", (double)wt_value(t, 0.0f, PH[1]), (double)wt_frame_at(WT[t][0], PH[1]),
             last, (double)wt_value(t, 1.0f, PH[2]), (double)wt_frame_at(WT[t][last], PH[2]));
    check(what, ok);

    /* the blend really is between the two frames: half way between frames 4 and 5 is their mean, at every phase */
    ok = 1;
    for (i = 0; i < 3; i++) {
        float lo = wt_value(t, 4.0f / (float)last, PH[i]), hi = wt_value(t, 5.0f / (float)last, PH[i]);
        float mid = wt_value(t, 4.5f / (float)last, PH[i]);
        if (!(fabs_f(mid - (lo + hi) * 0.5f) <= 1e-6f))
            ok = 0;
    }
    snprintf(what, sizeof what, "frames_value_half: half way between frames 4 and 5 is their mean (%.6f, %.6f -> "
             "%.6f)", (double)wt_value(t, 4.0f / (float)last, PH[2]), (double)wt_value(t, 5.0f / (float)last, PH[2]),
             (double)wt_value(t, 4.5f / (float)last, PH[2]));
    check(what, ok);

    /* a table out of range is the first and the last, as wt_prep clamps the knob's byte — and the clamped index is what
     * the picture's hash takes, so one picture has one key: bytes 8 and 9 are table 8 (wt_table_of, which the drawing
     * and the hash both go through) */
    ok = wt_value(-1, 0.4f, 0.2f) == wt_value(0, 0.4f, 0.2f) &&
         wt_value(WT_TABLES, 0.4f, 0.2f) == wt_value(WT_TABLES - 1, 0.4f, 0.2f) &&
         wt_value(127, 0.4f, 0.2f) == wt_value(WT_TABLES - 1, 0.4f, 0.2f) &&
         wt_value(0, 0.4f, 0.2f) != wt_value(WT_TABLES - 1, 0.4f, 0.2f) &&
         wt_table_of(8) == 8 && wt_table_of(9) == 8 && wt_table_of(127) == 8 && wt_table_of(-1) == 0 &&
         wt_table_of(3) == 3;
    snprintf(what, sizeof what, "frames_value_table: -1 is table 0 (%.6f), %d and 127 are table %d (%.6f), the two ends "
             "differ, and wt_table_of names 8, 9 and 127 as table %d", (double)wt_value(-1, 0.4f, 0.2f), WT_TABLES,
             WT_TABLES - 1, (double)wt_value(WT_TABLES - 1, 0.4f, 0.2f), wt_table_of(9));
    check(what, ok);

    /* the phase wraps: three turns on is the same sample, and -0.25 is 0.75 */
    ok = wt_value(t, 0.3f, PH[2]) == wt_value(t, 0.3f, 3.0f + PH[2]) &&
         wt_value(t, 0.3f, -0.25f) == wt_value(t, 0.3f, 0.75f) &&
         wt_value(t, 0.3f, PH[2]) != wt_value(t, 0.3f, PH[2] - 0.25f);
    snprintf(what, sizeof what, "frames_value_phase: ph + 3 turns is the same (%.6f), -0.25 is 0.75 (%.6f), and a "
             "quarter turn apart differs (%.6f)", (double)wt_value(t, 0.3f, PH[2]), (double)wt_value(t, 0.3f, -0.25f),
             (double)wt_value(t, 0.3f, PH[2] - 0.25f));
    check(what, ok);
}

/* the two prepares and the render between them that a published note needs: the block the note starts in (whose own
 * prepare cannot carry it) and the one after, which can (the caller reads what the first one published before this
 * runs) */
static void wt_mod_note(void)
{
    synth_prepare(S, SY_CHUNK);
    render_only(SY_CHUNK);
    synth_prepare(S, SY_CHUNK);
}

/* until nothing of the track sounds (a released note's own envelope, not a guess at its length) */
static void wt_silence(int trk)
{
    int guard = 0;
    synth_all_off(S, trk);
    while (synth_sounding(S, 0, NVOICE) && guard++ < 2000) {
        synth_prepare(S, SY_CHUNK);
        render_only(SY_CHUNK);
    }
}

/* the publisher's effect a test can make without a synth_t: the sequence's odd -> write -> even around the tuple */
static void wt_mod_publish(int table, float warp)
{
    synth_mod.fr_seq++;
    synth_mod.fr_table = (float)table;
    synth_mod.fr_warp = warp;
    synth_mod.fr_ok = 1;
    synth_mod.fr_seq++;
}

/* (synth.c's PLAT_HOST seam) a publication inside a snapshot, between an attempt's copy and its second read. Which
 * attempt it fires on: -1 never, 0 the first, 1 the second, 2 both */
static int wt_mod_when = -1;
static void wt_mod_during(int attempt)
{
    if (wt_mod_when == attempt || wt_mod_when == 2)
        wt_mod_publish(5 + attempt, 0.25f + 0.125f * (float)attempt);
}

static void frames_mod_tests(void)
{
    const float knob = 40.0f / 127.0f * (float)(WT_FRAMES - 1), bend = 20.0f * (1.0f / 127.0f);
    const float warp = 0.5f + bend * 0.45f, dr = 40.0f * (1.0f / 127.0f);
    uint32_t s0, s1;
    synth_mod_t had;
    int fin = 1, ok, guard, gok;
    float live;
    char what[256];

    synth_all_off(S, -1);
    synth_mod.trk = 0xFFu;                     /* (nobody is watching: the sequence stands between the cases) */
    reset();
    sound_default(par[0], EG_FRAMES);
    par[0][TP_A] = 0;                          /* (the note must sound: a silent track publishes no voice) */
    par[0][TP_S] = 127;
    par[0][TP_E1] = 3;                         /* the table */
    par[0][TP_E2] = 40;                        /* the scan: 4.72 frames */
    par[0][TP_E3] = 20;                        /* the bend */
    par[0][TP_E4] = 0;                         /* the ripple */
    s0 = synth_mod.fr_seq;
    synth_mod.trk = 0;                         /* (as pages.c asks: MOD VIEW reading track 1) */
    synth_note_on(S, 0, 60, 127, 0, 1);
    /* the block the note starts in: its own prepare runs before the voice has a block of its own, so the tuple it could
     * publish would be the slot's previous occupant's — it publishes nothing, and says so */
    synth_prepare(S, SY_CHUNK);
    gok = synth_mod.fr_ok;
    s1 = synth_mod.fr_seq;
    guard = gok == 0 && s1 == s0 + 2u;
    render_only(SY_CHUNK);
    /* the next prepare: the voice has rendered a chunk of its own, and this is what the picture would draw */
    synth_prepare(S, SY_CHUNK);
    ok = synth_mod.fr_ok == 1 && synth_mod.fr_table == 3.0f &&
         fabs_f(synth_mod.fr_scan01 * (float)(WT_FRAMES - 1) - knob) < 0.05f && fabs_f(synth_mod.fr_warp - warp) < 1e-7f &&
         synth_mod.fr_depth == 0.0f && synth_mod.fr_rate == 0.0f;
    snprintf(what, sizeof what, "frames_mod_knob: MOD VIEW's tuple, scan 40 / bend 20 / ripple 0: fr_ok %d, table %.0f, "
             "the scan %.4f of the knob's %.4f frames, warp %.7f of wt_prep's %.7f, depth %.1f, rate %.1f",
             (int)synth_mod.fr_ok, (double)synth_mod.fr_table,
             (double)(synth_mod.fr_scan01 * (float)(WT_FRAMES - 1)), (double)knob, (double)synth_mod.fr_warp, (double)warp,
             (double)synth_mod.fr_depth, (double)synth_mod.fr_rate);
    check(what, fin && ok);
    snprintf(what, sizeof what, "frames_mod_guard: the block a note starts in publishes no tuple (fr_ok %d, the "
             "sequence %u -> %u, even)", gok, (unsigned)s0, (unsigned)s1);
    check(what, guard);
    synth_all_off(S, -1);

    /* the scan envelope (X1 127, an attack at once, a 0.68 s decay) with no knob touched: the same read is somewhere
     * else than the knob's, which is the whole point of drawing the voice (the first chunk snaps the scan to the top of
     * the table, so the decay has not brought it back when the tuple is read) */
    reset();
    sound_default(par[0], EG_FRAMES);
    par[0][TP_A] = 0;
    par[0][TP_S] = 127;
    par[0][TP_E1] = 3;
    par[0][TP_E2] = 40;
    par[0][TP_E3] = 20;
    par[0][TP_E4] = 40;                        /* (the ripple, so depth and rate are not both 0) */
    par[0][TP_X1] = 127;                       /* the envelope's depth */
    par[0][TP_X2] = 0;                         /* (at once) */
    par[0][TP_X3] = 90;                        /* the brief's decay; 0.68 s, and the first chunk is still 1.0 */
    synth_mod.trk = 0;
    synth_note_on(S, 0, 60, 127, 0, 1);
    wt_mod_note();
    live = synth_mod.fr_scan01 * (float)(WT_FRAMES - 1);
    ok = synth_mod.fr_ok == 1 && live > knob + 5.0f && live <= (float)(WT_FRAMES - 1) &&
         fabs_f(synth_mod.fr_warp - warp) < 1e-7f && fabs_f(synth_mod.fr_depth - dr * dr * 0.6f) < 1e-7f &&
         fabs_f(synth_mod.fr_rate - exp2f(-7.0f + 8.0f * dr)) < 1e-6f;
    snprintf(what, sizeof what, "frames_mod_env: the scan envelope's 127 with the knob still at 40: the tuple's scan "
             "%.4f frames past the knob's %.4f, the ripple's depth %.7f (wt_prep's %.7f) and its rate %.7f (wt_prep's "
             "%.7f)", (double)live, (double)knob, (double)synth_mod.fr_depth, (double)(dr * dr * 0.6f),
             (double)synth_mod.fr_rate, (double)exp2f(-7.0f + 8.0f * dr));
    check(what, fin && ok);
    synth_all_off(S, -1);

    /* the values are the voice's, not the panel's bytes: the bend's own glide (E_GLIDE's bit, 13 % a chunk) is in them,
     * so a knob turned under a sounding note reaches the picture as the number the voice plays and not as the byte the
     * page would draw from */
    par[0][TP_ENGINE] = EG_FRAMES;
    par[0][TP_X1] = par[0][TP_X2] = par[0][TP_X3] = 0;
    par[0][TP_E3] = 20;
    synth_mod.trk = 0;
    synth_note_on(S, 0, 60, 127, 0, 1);
    wt_mod_note();
    gok = fabs_f(synth_mod.fr_warp - warp) < 1e-7f;
    par[0][TP_E3] = 100;                       /* (the panel's byte would be 0.5 + 100/127 * 0.45 = 0.854) */
    synth_prepare(S, SY_CHUNK);
    render_only(SY_CHUNK);                     /* (one chunk: the glide's first step, 13 % of the way) */
    synth_prepare(S, SY_CHUNK);
    ok = synth_mod.fr_ok == 1 && synth_mod.fr_warp < 0.65f && synth_mod.fr_warp > warp;
    snprintf(what, sizeof what, "frames_mod_glide: the bend turned under a sounding note: the tuple's warp %.7f is the "
             "voice's first step (past %.7f, short of the byte's %.7f)", (double)synth_mod.fr_warp, (double)warp,
             (double)(0.5f + 100.0f * (1.0f / 127.0f) * 0.45f));
    check(what, fin && gok && ok);
    synth_all_off(S, -1);

    /* the same track, its engine now the hybrid: MOD VIEW's voice is that one, so the tuple is not a frames voice's —
     * unless it kept the last one's, which is what fr_ok says */
    par[0][TP_ENGINE] = EG_HYBRID;
    synth_note_on(S, 0, 60, 127, 0, 1);
    wt_mod_note();
    ok = synth_mod.fr_ok == 0;
    snprintf(what, sizeof what, "frames_mod_other: the track's newest voice is the hybrid's now: fr_ok %d",
             (int)synth_mod.fr_ok);
    check(what, fin && ok);
    synth_all_off(S, -1);

    /* an idle slot taken by another track, the same engine: meng_was says frames, so the engine condition alone lets
     * the previous *track's* numbers through until this note's own configuration lands in the render — the review's
     * repro (track 1's table 3 and scan 2.36 published as track 2's). fresh's second bit is what says the block is not
     * this note's yet */
    reset();
    for (int k = 0; k < 2; k++) {
        sound_default(par[k], EG_FRAMES);
        par[k][TP_A] = 0;
        par[k][TP_S] = 127;
    }
    par[0][TP_E1] = 3;                         /* track 1: table 3, scan 20 -> 2.3622 frames */
    par[0][TP_E2] = 20;
    par[1][TP_E1] = 7;                         /* track 2: table 7, scan 80 -> 9.4488 frames */
    par[1][TP_E2] = 80;
    synth_mod.trk = 0;
    synth_note_on(S, 0, 60, 127, 0, 1);
    wt_mod_note();
    gok = synth_mod.fr_ok == 1 && synth_mod.fr_table == 3.0f;    /* (track 1's, as it should be) */
    wt_silence(0);
    synth_mod.trk = 1;
    synth_note_on(S, 1, 60, 127, 0, 1);
    synth_prepare(S, SY_CHUNK);                /* the first prepare of the new note: no block of its own yet */
    guard = synth_mod.fr_ok;
    live = synth_mod.of;
    render_only(SY_CHUNK);
    synth_prepare(S, SY_CHUNK);
    ok = fabs_f(synth_mod.fr_scan01 * (float)(WT_FRAMES - 1) - 80.0f / 127.0f * (float)(WT_FRAMES - 1)) < 0.05f;
    snprintf(what, sizeof what, "frames_mod_cross: an idle slot taken by track 2 (frames too) publishes nothing of "
             "track 1's (its first prepare: fr_ok %d, of %.0f) and then track 2's own table %.0f, scan %.4f frames",
             (int)guard, (double)live, (double)synth_mod.fr_table,
             (double)(synth_mod.fr_scan01 * (float)(WT_FRAMES - 1)));
    check(what, fin && gok && guard == 0 && live == 1.0f && synth_mod.fr_ok == 1 && synth_mod.fr_table == 7.0f && ok);
    synth_all_off(S, -1);
    synth_mod.trk = 0xFFu;

    /* the snapshot's sequence (synth.h synth_mod_snapshot): a publication between an attempt's copy and its second read
     * is caught and the retry commits the newer moment whole; a publication inside both attempts leaves the screen with
     * the copy it had, a frame old and whole, and never one moment's table with another's warp point */
    synth_mod.fr_seq = 100u;                   /* (even: settled) */
    synth_mod.fr_table = 1.0f;
    synth_mod.fr_warp = 0.75f;
    synth_mod.fr_ok = 1;
    memset(&had, 0, sizeof had);
    had.fr_table = -1.0f;
    synth_host_mod_during = 0;
    synth_mod_snapshot(&had);
    wt_mod_when = 0;                           /* (attempt 0: one publication, caught) */
    synth_host_mod_during = wt_mod_during;
    synth_mod_snapshot(&had);
    synth_host_mod_during = 0;
    ok = had.fr_table == 5.0f && had.fr_warp == 0.25f && had.fr_ok == 1 && !(synth_mod.fr_seq & 1u);
    snprintf(what, sizeof what, "frames_mod_retry: a publication inside the first attempt is caught and the retry "
             "commits the newer moment whole (table %.0f, warp %.3f, the sequence %u even)", (double)had.fr_table,
             (double)had.fr_warp, (unsigned)synth_mod.fr_seq);
    check(what, ok);

    synth_mod.fr_seq = 200u;
    synth_mod.fr_table = 1.0f;
    synth_mod.fr_warp = 0.75f;
    synth_mod.fr_ok = 1;
    synth_host_mod_during = 0;
    synth_mod_snapshot(&had);                  /* (the copy it has: table 1) */
    s0 = had.fr_seq;                           /* (the copy it has) */
    synth_mod.fr_table = 2.0f;                 /* (the moment both attempts copy from: table 2) */
    synth_mod.fr_warp = 0.2f;
    wt_mod_when = 2;                           /* (a publication in the middle of each attempt's copy) */
    synth_host_mod_during = wt_mod_during;
    synth_mod_snapshot(&had);
    synth_host_mod_during = 0;
    ok = had.fr_table == 1.0f && had.fr_warp == 0.75f && had.fr_ok == 1 && had.fr_seq == s0;
    snprintf(what, sizeof what, "frames_mod_exhausted: a publication inside both attempts commits nothing (the screen "
             "keeps table %.0f, warp %.3f, the sequence %u; the engine has table %.0f, warp %.3f)", (double)had.fr_table,
             (double)had.fr_warp, (unsigned)had.fr_seq, (double)synth_mod.fr_table, (double)synth_mod.fr_warp);
    check(what, ok);
    wt_mod_when = -1;
    synth_mod_snapshot(&had);                  /* (and the next quiet one is the engine's) */
    ok = had.fr_table == 6.0f && had.fr_warp == 0.375f;
    snprintf(what, sizeof what, "frames_mod_exhausted_recover: the next snapshot takes it whole (table %.0f, warp "
             "%.3f)", (double)had.fr_table, (double)had.fr_warp);
    check(what, ok);
    synth_mod.fr_ok = 0;
}

/* the published warp / depth / rate are the voice's own coefficients, to the bit (cfg_t.ex, read back through
 * synth_host_ex at the moment the prepare published them), chunk after chunk while the ripple's knob moves: the glided
 * knob re-derives them as 0.5 + e[3]*0.45, e[3]*e[3]*0.6 and exp2(-7 + 8*e[3]), which agree with the voice's in most
 * chunks and differ in the last bits of many (60 of 128 in the review's check) — so one exact comparison per chunk,
 * over a run where the knob never settles, is what a second derivation cannot pass */
static void frames_mod_exact(void)
{
    int vi, k, bad = 0, bad_at = -1, good = 0;
    char what[256];

    reset();
    sound_default(par[0], EG_FRAMES);
    par[0][TP_A] = 0;                          /* (the note holds while the knob moves) */
    par[0][TP_S] = 127;
    par[0][TP_E1] = 3;
    par[0][TP_E2] = 40;
    par[0][TP_E3] = 20;
    par[0][TP_E4] = 0;
    synth_mod.trk = 0;
    synth_note_on(S, 0, 60, 127, 0, 1);
    wt_mod_note();
    vi = wt_voice();
    for (k = 0; k < 128 && vi >= 0; k++) {
        const float *ex;
        par[0][TP_E4] = (uint8_t)k;            /* (a byte further every chunk: the glide never arrives) */
        synth_prepare(S, SY_CHUNK);            /* (publishes what the last chunk's ex[] holds) */
        ex = synth_host_ex(S, vi);
        if (!ex || synth_mod.fr_ok != 1 || synth_mod.fr_warp != ex[4] || synth_mod.fr_depth != ex[6] ||
            synth_mod.fr_rate != (ex[0] > 0.0f ? ex[5] / ex[0] : 0.0f)) {
            if (!bad++)
                bad_at = k;
        } else
            good++;
        render_only(SY_CHUNK);                 /* (one chunk: the glide's next step, and ex[] made again) */
    }
    if (bad)
        snprintf(what, sizeof what, "frames_mod_exact: 128 chunks of a moving ripple knob: the tuple's warp, depth and "
                 "rate as the voice's own ex[4], ex[6] and ex[5]/ex[0] (%d of 128 agree; %d missed, the first at chunk "
                 "%d)", good, bad, bad_at);
    else
        snprintf(what, sizeof what, "frames_mod_exact: 128 chunks of a moving ripple knob: the tuple's warp, depth and "
                 "rate are the voice's own ex[4], ex[6] and ex[5]/ex[0], to the bit (%d of 128)", good);
    check(what, vi >= 0 && bad == 0 && good == 128);
    synth_all_off(S, -1);
    synth_mod.trk = 0xFFu;
}

static void spike_tests(void)
{
    static float a[4096], c[4096];
    int fin = 1, b, i, n_sp, n_hy;
    double hz;
    char what[160];

    /* the sine plays the note it is told */
    reset();
    synth_spike = &SPIKE_SINE;
    memset(&sps, 0, sizeof sps);
    synth_note_on(S, 0, 69, 100, 0, 1);
    fill(c, 2048, &fin);                         /* (settle: the first chunk makes the spike's increment) */
    fill(a, 4096, &fin);
    hz = cross_hz(a, 4096);
    snprintf(what, sizeof what, "spike_plays: a hybrid track's A4 through the hook is a %.2f Hz sine (440 wanted; notes %d, zero %d)", hz, sps.notes, sps.saw_zero);
    check(what, fin && fabs(hz - 440.0) <= 0.128 && sps.notes == 1 && sps.saw_zero == 1);
    synth_note_off(S, 0, 1);

    /* the amp envelope alone ends the voice: the spike adds no tail and no early end */
    synth_spike = &SPIKE_SINE;
    n_sp = release_len();
    synth_spike = 0;
    n_hy = release_len();
    snprintf(what, sizeof what, "spike_plays: after its release the voice ends %d samples in, the hybrid's %d (a chunk 64)",
             n_sp, n_hy);
    check(what, n_sp > 0 && n_hy > 0 && n_sp <= n_hy + SY_CHUNK && n_sp + SY_CHUNK >= n_hy);

    /* a voice the hybrid last wrote: the spike starts from zero, not from its bytes */
    reset();
    synth_limit(S, 1);
    synth_spike = 0;
    par[0][TP_R] = 0;
    synth_note_on(S, 0, 61, 100, 0, 1);
    for (b = 0; b < 8; b++)
        block(N, &fin);
    synth_spike = &SPIKE_SINE;
    memset(&sps, 0, sizeof sps);
    synth_note_on(S, 0, 67, 100, 0, 2);          /* (the one voice takes it: a steal) */
    fill(c, 2048, &fin);
    fill(c, 4096, &fin);
    hz = cross_hz(c, 4096);
    /* the block the spike was handed was zeroed first (a chunk, or the note, saw it all zero), and the sound is the new
     * note's: a hybrid tail in the block would sound as a burst at the old pitch, not a 392 Hz sine at the bound */
    snprintf(what, sizeof what, "spike_from_hybrid_block: the block was zeroed for the spike and it plays %.2f Hz (392)",
             hz);
    check(what, fin && sps.zero_chunk >= 1 && fabs(hz - 391.995) <= 0.2);
    for (i = 0; i < 4096; i++)
        if (!finite_f(c[i]) || fabs_f(c[i]) > 1.0f) {
            check("spike_from_hybrid_block: finite and at most 1.0", 0);
            break;
        }
    if (i == 4096)
        check("spike_from_hybrid_block: finite and at most 1.0", 1);
    synth_all_off(S, -1);
    synth_limit(S, NVOICE);

    /* the hook unset again: the block is the hybrid's once more */
    synth_spike = 0;
    reset();
    synth_note_on(S, 0, 60, 100, 0, 1);
    fill(a, 4096, &fin);
    synth_note_off(S, 0, 1);
    synth_spike = &SPIKE_SINE;
    reset_keep_par();
    synth_note_on(S, 0, 60, 100, 0, 1);
    fill(c, 2048, &fin);
    synth_note_off(S, 0, 1);
    synth_spike = 0;
    reset_keep_par();
    synth_note_on(S, 0, 60, 100, 0, 1);
    fill(c, 4096, &fin);
    {
        float worst = 0.0f;
        for (i = 0; i < 4096; i++) {
            float d = fabs_f(a[i] - c[i]);
            if (d > worst)
                worst = d;
        }
        snprintf(what, sizeof what, "spike_unset_is_hybrid: the hybrid's first 4096 samples are its own again (worst %.3g)",
                 (double)worst);
        check(what, fin && worst < 1e-6f);
    }
    synth_all_off(S, -1);
    synth_spike = 0;
}

/* ---- a synth track keeps its bus while Insert 2 rings (landing 4, spec §2): after its last voice, a hold of 0.1 s
 * with Insert 2 set to an effect, then while Insert 2 rings (efx_slot_rings) -- a free silent voice borrowed as the
 * group's lead. Every case runs with the pool handed in at the firmware's count (66) and, every block, the
 * firmware's order: the slots' claims (engine.c's, at the block's start), the clear to its end (the main loop's,
 * between blocks), then the prepare and the render ---- */
static int16_t tail_pool[EFX_MAX * EFX_INS_N];
static int tail_awake;                           /* Insert 2 of track 0 worked at some block (efx_slot_awake) */
static uint64_t tail_h;                          /* FNV-1a of the blocks' L, R, S1, S2 */
static void tail_claims(void)
{
    efx_slot_t *by[EP_TRK0 + 2 * NTRK] = {0};
    int t, w;
    for (t = 0; t < NTRK; t++)
        for (w = 0; w < 2; w++)
            by[EP_TRACK(t, w)] = synth_slot(S, t, w);
    efx_place(by, EP_TRK0 + 2 * NTRK);
    while (efx_clear_step() > 0)
        ;
}
static void tail_hash(const float *x, int n)
{
    int i, k;
    for (i = 0; i < n; i++) {
        uint32_t u;
        memcpy(&u, &x[i], 4);
        for (k = 0; k < 4; k++) {
            tail_h ^= (u >> (8 * k)) & 0xFFu;
            tail_h *= 1099511628211ull;
        }
    }
}
static float tail_stretch(int n)                 /* n frames (<= N); their energy (L and R: the only track sounding
                                                  * is 0) */
{
    int i;
    float e = 0.0f;
    tail_claims();
    memset(L, 0, sizeof L);
    memset(R, 0, sizeof R);
    memset(S1, 0, sizeof S1);
    memset(S2, 0, sizeof S2);
    synth_prepare(S, (uint32_t)n);
    synth_render(S, 0, NVOICE, L, R, S1, S2, (uint32_t)n);
    tail_awake |= efx_slot_awake(synth_slot(S, 0, 1));
    tail_hash(L, n); tail_hash(R, n); tail_hash(S1, n); tail_hash(S2, n);
    for (i = 0; i < n; i++)
        e += L[i] * L[i] + R[i] * R[i];
    return e;
}
static float tail_block(void) { return tail_stretch(N); }   /* one block */
static int tail_lead(int trk)                    /* the voice that leads track trk's bus this block, or -1 */
{
    int vi;
    for (vi = 0; vi < NVOICE; vi++)
        if (synth_host_voice_grp(S, vi) == trk + 1)
            return vi;
    return -1;
}
static int tail_fold;                            /* 0, or Insert 1 a fold at this tone (amount 70, mix 127) on the
                                                  * tracks tail_pm sets */
static int tail_i1;                              /* 0, or Insert 1 this catalog effect (landing 3 of 90), as Insert 2's
                                                  * ef below: the delay at 1/8, repeats 78, another at its defaults */
static void tail_pm(int t, int ef)               /* track t a pm sound, its release the shortest; Insert 2 ef (the
                                                  * delay at 1/8, repeats 78 -- feedback 0.75, the 100 these runs
                                                  * were written at before LOOM eb136ead's map; another at its
                                                  * defaults), mix 100 */
{
    int k;
    sound_default(par[t], EG_PM);
    par[t][TP_R] = 0;
    if (tail_fold) {
        par[t][TP_CTYPE] = CT_FOLD;
        par[t][TP_CAMT] = 70;
        par[t][TP_CTONE] = (uint8_t)tail_fold;
        par[t][TP_CMIX] = 127;
    }
    if (tail_i1) {
        par[t][TP_CTYPE] = (uint8_t)tail_i1;
        par[t][TP_S1MODE] = 0;
        par[t][TP_CAMT] = tail_i1 == EF_DELAY ? 83 : EFX[tail_i1].def[0];
        par[t][TP_CTONE] = tail_i1 == EF_DELAY ? 78 : EFX[tail_i1].def[1];
        par[t][TP_S1K3] = EFX[tail_i1].def[2];
        for (k = 0; k < 4; k++)
            par[t][TP_S1X1 + k] = EFX[tail_i1].xdef[k];
        par[t][TP_CMIX] = 100;
    }
    par[t][TP_I2EF] = (uint8_t)ef;
    par[t][TP_I2MODE] = 0;
    if (ef != EF_OFF) {
        for (k = 0; k < 3; k++)
            par[t][TP_I2K1 + k] = EFX[ef].def[k];
        for (k = 0; k < 4; k++)
            par[t][TP_I2X1 + k] = EFX[ef].xdef[k];
        if (ef == EF_DELAY) {
            par[t][TP_I2K1] = 83;
            par[t][TP_I2K2] = 78;
        }
        par[t][TP_I2MIX] = 100;
    }
}
typedef struct {
    float win;                                   /* the energy 200..800 ms after the block the last voice ended in */
    float win2;                                  /* ... and 250..600 ms after it (rumble's: its lines return nothing
                                                  * for 213 ms, so a level test alone would read 0) */
    float after;                                 /* ... and over the 140 blocks after it */
    int ended;                                   /* the voice ended inside 400 blocks of its note-off */
    int borrowed;                                /* blocks after it that track 0's bus rendered (a lead borrowed) */
    int pos[NVOICE];                             /* the voices' chunk clocks at the end */
    uint64_t h;
    int awake;
} tail_res_t;
static void tail_run(int ef, tail_res_t *o)      /* one note of ~50 ms (9 blocks), then 140 blocks past its end */
{
    int b, d, vi;
    memset(o, 0, sizeof *o);
    reset();
    tail_pm(0, ef);
    efx_pool_set(tail_pool, 66);
    tail_h = 1469598103934665603ull;
    tail_awake = 0;
    synth_note_on(S, 0, 60, 100, 0, 1);
    for (b = 0; b < 9; b++)
        tail_block();
    synth_note_off(S, 0, 1);
    for (b = 0; b < 400 && synth_voices_used(S); b++)
        tail_block();
    o->ended = b < 400;
    for (d = 1; d <= 140; d++) {
        const uint32_t f0 = (uint32_t)(d - 1) * N;
        const float e = tail_block();
        if (f0 >= 8820u && f0 + N <= 35280u)
            o->win += e;
        if (f0 >= 11025u && f0 + N <= 26460u)
            o->win2 += e;
        o->after += e;
        o->borrowed += tail_lead(0) >= 0;
    }
    for (vi = 0; vi < NVOICE; vi++)
        o->pos[vi] = synth_host_voice_pos(S, vi);
    o->h = tail_h;
    o->awake = tail_awake;
}
/* the cores' join (the voice queue, data-centric render spec 1.5): X's voice borrowed for T's tail, the tail's lead taken
 * by the second core, which holds T in its pair (not posted: the first core took the rest of the queue's T -- none), and
 * the first core joins it after the wait (synth_join_begin, synth_join_post): T's output, with Insert 2 a delay ringing,
 * into o2l .. o2s2. The same block with the lead taken and posted on the first core alone into o1l .. o1s2 (the state,
 * the pool's lines with it, the same before each). *bt the second core's held track (after its voice), *lead the
 * borrowed voice (-1 none), *own the track it last played, *posted the join's post */
static uint8_t join_snap[SYNTH_BYTES];
static int16_t join_pool[EFX_MAX * EFX_INS_N];
static void join_run(int ef, float *o1, float *o2, int *bt, int *lead, int *own, int *posted)
{
    const int X = 1, T = 0;
    int b, d;
    reset();
    tail_pm(X, EF_OFF);
    tail_pm(T, ef);
    efx_pool_set(tail_pool, 66);
    synth_note_on(S, X, 60, 100, 0, 1);          /* (X's first: the first free voice, 0) */
    synth_note_on(S, T, 67, 100, 0, 2);
    for (b = 0; b < 9; b++)
        tail_block();
    synth_note_off(S, X, 1);
    synth_note_off(S, T, 2);
    for (b = 0; b < 400 && synth_voices_used(S); b++)
        tail_block();
    for (d = 0; d < 140 && tail_block() <= 0.0f; d++)   /* (to the first echo: the next block rings too) */
        ;
    tail_claims();
    synth_prepare(S, N);
    *lead = tail_lead(T);
    *own = *lead >= 0 ? synth_host_voice_last_trk(S, *lead) : -1;
    *bt = -1;
    *posted = 0;
    memset(o1, 0, 4 * N * sizeof *o1);
    memset(o2, 0, 4 * N * sizeof *o2);
    if (*lead < 0)
        return;
    memcpy(join_snap, mem, SYNTH_BYTES);
    memcpy(join_pool, tail_pool, sizeof join_pool);
    synth_take_voice(S, 0, *lead, &(fq_sink_t){o1, o1 + N, o1 + 2 * N, o1 + 3 * N, 0, 0}, N, 1);   /* one core */
    memcpy(mem, join_snap, SYNTH_BYTES);
    memcpy(tail_pool, join_pool, sizeof join_pool);
    synth_host_stretch(S);                       /* (the state back at the stretch's start: its post with it) */
    synth_take_voice(S, 1, *lead, &(fq_sink_t){o2, o2 + N, o2 + 2 * N, o2 + 3 * N, 0, 0}, N, 0);   /* the second's */
    *bt = synth_host_bus_trk(S, 1);
    synth_join_begin(S, &(fq_sink_t){o2, o2 + N, o2 + 2 * N, o2 + 3 * N, 0, 0}, N);
    *posted = synth_join_post(S, &(fq_sink_t){o2, o2 + N, o2 + 2 * N, o2 + 3 * N, 0, 0}, N);
}
/* Insert 1's ring-out (landing 3 of 90, spec §3 option C): Insert 1 holding an effect past the character's seven rings
 * out by Insert 2's rule -- a delay's echoes past the last voice, then the bus given back; a chorus the 0.1 s hold, then
 * nothing -- and a character in Insert 1 alone still has no tail (nothing borrowed, nothing after the voice) */
static void ins1_tail_tests(void)
{
    static tail_res_t dl, ch, fo;
    char what[128];
    int b, more = -1;
    tail_i1 = EF_DELAY;
    tail_run(EF_OFF, &dl);
    for (b = 0; b < 1720 && more < 0; b++) {
        tail_block();
        if (tail_lead(0) < 0)
            more = b;
    }
    tail_i1 = EF_CHORUS;
    tail_run(EF_OFF, &ch);
    tail_i1 = 0;
    tail_fold = 100;
    tail_run(EF_OFF, &fo);
    tail_fold = 0;
    snprintf(what, sizeof what, "Insert 1 tail: a delay rings on 200..800 ms past the last voice (energy %.3g)",
             (double)dl.win);
    check(what, dl.ended && dl.win > 0.0f);
    snprintf(what, sizeof what, "Insert 1 tail: and the bus is given back by itself (%.2f s past the voice)",
             more < 0 ? -1.0 : (double)((140 + more) * N) / 44100.0);
    check(what, more >= 0);
    snprintf(what, sizeof what, "Insert 1 tail: a chorus holds the bus 0.1 s (%d blocks of %d), then stops",
             ch.borrowed, (4410 + N - 1) / N);
    check(what, ch.borrowed == (4410 + N - 1) / N);
    check("Insert 1 tail: a fold in Insert 1 alone has no tail (nothing after the voice, no voice borrowed)",
          fo.ended && fo.after == 0.0f && !fo.borrowed);
}
static void ins2_tail_tests(void)
{
    /* the Insert-2-off run's hash before landing 4 (the render at its base): an Insert 2 that is off changes nothing.
     * Re-recorded at the data-centric render's step 3 (the track bus a Q8.24 integer sink: the voices' sum rounded) and
     * at step 4 (synth_render's group sinks Q12.20: the track's post rounded, half a step at most -- was
     * 05e98b9c7b558d07) */
    const uint64_t BASE_OFF = 0x5634799f4832e65bull;   /* (re-pinned 2026-12-17: the cheap-maths sweep; 2026-12-23: the
                                                         * release ends at -60 dB, synth.c AMP_TAIL_END) */
    static tail_res_t dl, off, ch;
    char what[128];
    int i, same;
    tail_run(EF_DELAY, &dl);
    tail_run(EF_OFF, &off);
    tail_run(EF_CHORUS, &ch);
    printf("    the Insert-2-off run's hash %016llx\n", (unsigned long long)off.h);
    check("Insert 2 tail: the runs' voices end inside 400 blocks of their note-off", dl.ended && off.ended && ch.ended);
    check("Insert 2 tail: the delay and the chorus ran (awake at some block, the hash not the off run's)",
          dl.awake && dl.h != off.h && ch.awake && ch.h != off.h);
    snprintf(what, sizeof what, "Insert 2 tail: a delay rings on 200..800 ms past the last voice (energy %.3g)",
             (double)dl.win);
    check(what, dl.win > 0.0f);
    check("Insert 2 tail: Insert 2 off -- nothing after the voice, no voice borrowed", off.after == 0.0f && !off.borrowed);
    check("Insert 2 tail: Insert 2 off renders as it did before landing 4, bit for bit", off.h == BASE_OFF);
    snprintf(what, sizeof what, "Insert 2 tail: the chorus holds the bus 0.1 s (%d blocks of %d), then stops",
             ch.borrowed, (4410 + N - 1) / N);
    check(what, ch.borrowed == (4410 + N - 1) / N);
    same = 1;
    for (i = 0; i < NVOICE; i++)
        same &= dl.pos[i] == off.pos[i];
    check("Insert 2 tail: the voices' chunk clocks after a tail are a run's without it", same);
    {   /* the join: T's tail (Insert 2 ringing on a voice X last played) through the second core's pair and the first
         * core's join is the one core's, bit for bit; the second core holds the group's track (T), not X */
        static float o1[4 * N], o2[4 * N];
        int bt, lead, own, posted;
        float e = 0.0f;
        join_run(EF_DELAY, o1, o2, &bt, &lead, &own, &posted);
        check("Insert 2 tail, the join: T's tail is led by a voice X last played", lead >= 0 && own == 1);
        for (i = 0; i < 2 * N; i++)
            e += o1[i] * o1[i];
        snprintf(what, sizeof what, "Insert 2 tail, the join: the second core's part joined after the wait is the one "
                 "core's, bit for bit (energy %.3g)", (double)e);
        check(what, e > 0.0f && posted == 1 && memcmp(o1, o2, sizeof o1) == 0);
        check("Insert 2 tail, the join: the second core holds the group's track (T), not the voice's (X)", bt == 0);
    }
    {   /* rumble (landing 4, Task 9): one note of ~50 ms on a pm track, rumble on Insert 2 at its defaults (decay 55):
         * its tail sounds 250..600 ms after the voice -- past the 0.1 s hold, its own ringing (efx_slot_rings: its quiet
         * counts) keeps the bus -- and it stops on its own: the bus given back within 10 s (spec §4: ~2.2 .. 2.9 s after
         * a short sound at decay 55, simulated) */
        static tail_res_t rb;
        int b, more = -1;
        tail_run(EF_RUMBLE, &rb);
        for (b = 0; b < 1720 && more < 0; b++) {
            tail_block();
            if (tail_lead(0) < 0)
                more = b;
        }
        snprintf(what, sizeof what, "Insert 2 tail: rumble sounds 250..600 ms past the last voice (energy %.3g)",
                 (double)rb.win2);
        check(what, rb.ended && rb.awake && rb.win2 > 0.0f);
        snprintf(what, sizeof what, "Insert 2 tail: and gives the bus back by itself (%.2f s past the voice)",
                 more < 0 ? -1.0 : (double)((140 + more) * N) / 44100.0);
        check(what, more >= 0 && rb.borrowed == 140);
    }
    {   /* Insert 1 a fold with a bias (tone 100) before a delay, and before a reverb: the tail renders Insert 2 alone
         * (spec §2: Insert 1 is not part of it). Run on the tail's zeros, the fold's DC blocker would stall a few hundred
         * ulps short of the bias's constant (~1.4e-9 for ever), the delay or reverb would never read its input quiet
         * and the track would borrow a voice every block for ever. The echoes still sound, and the bus is given back
         * within 10 s of the voice (the delay at 1/8, repeats 100: ~6.5 s; the reverb ~4.2 s) */
        static const int efs[2] = {EF_DELAY, EF_REVERB};
        static tail_res_t fd;
        int e;
        for (e = 0; e < 2; e++) {
            int b, more = -1;
            tail_fold = 100;
            tail_run(efs[e], &fd);
            tail_fold = 0;
            for (b = 0; b < 1720 && more < 0; b++) {
                tail_block();
                if (tail_lead(0) < 0)
                    more = b;
            }
            snprintf(what, sizeof what, "Insert 2 tail: a fold at tone 100 before the %s -- the tail sounds 200..800 ms "
                     "past the voice (energy %.3g)", e ? "reverb" : "delay", (double)fd.win);
            check(what, fd.ended && fd.awake && fd.win > 0.0f);
            snprintf(what, sizeof what, "Insert 2 tail: a fold at tone 100 before the %s -- the bus given back within "
                     "10 s (%.2f s past the voice)", e ? "reverb" : "delay",
                     more < 0 ? -1.0 : (double)((140 + more) * N) / 44100.0);
            check(what, more >= 0);
        }
    }
    {   /* rumble picked on a silent synth track (no note): its slot never rings and no voice is borrowed for the track
         * -- nothing heard, nothing to ring out (a fresh rumble's counts read quiet; efx_test runs the slot itself on
         * silence, where a fresh state that read "heard just now" would ring 0.53 s) */
        int b, rang = 0, borrowed = 0;
        reset();
        tail_pm(0, EF_RUMBLE);
        efx_pool_set(tail_pool, 66);
        for (b = 0; b < 120; b++) {
            tail_block();
            rang |= efx_slot_rings(synth_slot(S, 0, 1));
            borrowed |= tail_lead(0) >= 0;
        }
        check("Insert 2 tail: rumble on a silent track never rings and borrows no voice", !rang && !borrowed);
    }
    {   /* Insert 2 turned off while it rings: its fade renders with no voice sounding, and a note 1 s later hears no
         * echo of the first (the same note, the slot never set, bit for bit). In stretches of 64 frames, as the
         * sequencer's events cut a block on the FM-1 (engine.c render_sub): the change's fade is a block's frames, so
         * it spans four of them, and the setting the ring reads is the last stretch's -- the first stretch after the
         * change still reads the effect, the later ones only what efx_slot_rings says (a ring gated on the setting
         * would stop the fade after the first) */
        int pass, b, d, last = -1, lead1 = 0, leads = 0, lead_end = 0;
        float e0 = 0.0f;
        uint64_t h2[2];
        for (pass = 0; pass < 2; pass++) {
            reset();
            tail_pm(0, pass ? EF_OFF : EF_DELAY);
            efx_pool_set(tail_pool, 66);
            synth_note_on(S, 0, 60, 100, 0, 1);
            for (b = 0; b < 9; b++)
                tail_block();
            synth_note_off(S, 0, 1);
            for (b = 0; b < 400 && synth_voices_used(S); b++)
                tail_block();
            for (d = 0; d < 140 && !(tail_block() > 0.0f) && !pass; d++)
                ;
            par[0][TP_I2EF] = EF_OFF;            /* (turned off while it rings) */
            for (b = 0; b < 4 * 172; b++) {       /* (1 s, in stretches of 64) */
                const float e = tail_stretch(N / 4);
                const int ld = tail_lead(0) >= 0;
                if (pass)
                    continue;
                if (b == 0)
                    e0 = e;
                if (b == 1)
                    lead1 = ld;
                if (e > 0.0f)
                    last = b;
                leads += ld;
                if (b == 4 * 172 - 1)
                    lead_end = ld;
            }
            tail_h = 1469598103934665603ull;
            synth_note_on(S, 0, 60, 100, 0, 3);
            for (b = 0; b < 60; b++)
                tail_block();
            h2[pass] = tail_h;
            if (!pass)
                printf("    the fade: energy in its first stretch %.3g, its last stretch with energy %d, a lead in %d "
                       "stretches (the second %d, the last %d)\n", (double)e0, last, leads, lead1, lead_end);
        }
        check("Insert 2 tail: turned off while it rings, the fade renders past the first stretch, then falls to 0",
              e0 > 0.0f && lead1 && last >= 1 && last < 40);
        check("Insert 2 tail: and the bus stops once efx_slot_rings reads 0 (no lead borrowed after it)",
              leads > 1 && leads < 40 && !lead_end);
        check("Insert 2 tail: and a note 1 s later hears no echo of the first", h2[0] == h2[1]);
    }
}

/* Landing 7c: upstream's low cut (fm1-loom 69c6b13), the parameter TP_HPF. ref_low_cut is the
 * REFERENCE formula: upstream's `low_cut`, copied (69c6b13, app/dsp/synth.c): x less its one-pole low, twice. The voice's
 * output with the cut on must equal, bit for bit, this applied to the voice's raw engine output and fed through the same
 * filter (the host's tap and injection after the engine: synth.h synth_host_raw, synth_host_inj). */
static void ref_low_cut(float k, float *h, float *x, int n)
{
    float a = h[0], b = h[1];
    for (int j = 0; j < n; j++) {
        float u;
        a += k * (x[j] - a);
        u = x[j] - a;
        b += k * (u - b);
        x[j] = u - b;
    }
    h[0] = fm_flush(a);
    h[1] = fm_flush(b);
}
#define LC_BLOCKS 60
static float lc_raw[LC_BLOCKS * N], lc_ref[LC_BLOCKS * N], lc_out[3][4][LC_BLOCKS * N];
static uint8_t lc_k[LC_BLOCKS * N];
/* one sound three ways: [0] the cut off, the raw engine output tapped; [1] the cut off, the reference's output injected
 * after the engine; [2] the cut on at hv. True when [1] and [2] are bit for bit the same and [2] is not [0]. */
static int lc_identity(int ft, int ctype, int hv, int note)
{
    int finite = 1, same = 1, differ = 0;
    uint32_t nk = 0;
    for (int run = 0; run < 3; run++) {
        reset();
        sound_default(par[0], EG_HYBRID);
        par[0][TP_FTYPE] = (uint8_t)ft;
        par[0][TP_CUT] = 100;
        par[0][TP_RES] = 40;
        par[0][TP_A] = 0;
        par[0][TP_S] = 127;
        par[0][TP_VOLUME] = 100;
        par[0][TP_CTYPE] = (uint8_t)ctype;
        par[0][TP_CAMT] = 60;
        par[0][TP_CMIX] = ctype == CT_OFF ? 127 : 100;
        synth_init(S, par);
        synth_tempo(S, 120.0f);
        par[0][TP_HPF] = (uint8_t)(run == 2 ? hv : 0);   /* (par is read live) */
        if (run == 0) {
            synth_host_raw = lc_raw;
            synth_host_raw_k = lc_k;
            synth_host_raw_n = synth_host_raw_nk = 0;
        } else if (run == 1) {
            float h[2] = {0.0f, 0.0f};
            uint32_t at = 0;
            float k = qm_coef(FM_TWO_PI * 20.0f * qm_exp2((float)hv * (6.64f / 127.0f)) * (1.0f / SY_SR));   /* (upstream's,
                                                  * in the cheap maths as synth.c computes it: the cheap maths spec's 8.3) */
            nk = synth_host_raw_nk;
            memcpy(lc_ref, lc_raw, synth_host_raw_n * sizeof(float));
            for (uint32_t j = 0; j < nk; j++) {   /* (a call a sub-block, as the voice's: its states flushed each) */
                ref_low_cut(k, h, lc_ref + at, lc_k[j]);
                at += lc_k[j];
            }
            synth_host_raw = 0;
            synth_host_inj = lc_ref;
            synth_host_inj_n = 0;
        }
        synth_note_on(S, 0, note, 100, 0, 1);
        for (int b = 0; b < LC_BLOCKS; b++) {
            if (b == 40)
                synth_note_off(S, 0, 1);
            block(N, &finite);
            memcpy(lc_out[run][0] + b * N, L, sizeof L);
            memcpy(lc_out[run][1] + b * N, R, sizeof R);
            memcpy(lc_out[run][2] + b * N, S1, sizeof S1);
            memcpy(lc_out[run][3] + b * N, S2, sizeof S2);
        }
        if (run == 1)
            same &= synth_host_inj_n == synth_host_raw_n;
        synth_host_raw = 0;
        synth_host_inj = 0;
    }
    par[0][TP_HPF] = 0;
    for (int c = 0; c < 4; c++) {
        same &= !memcmp(lc_out[1][c], lc_out[2][c], sizeof lc_out[1][c]);
        differ |= !!memcmp(lc_out[0][c], lc_out[2][c], sizeof lc_out[0][c]);
    }
    return finite && same && differ && nk > 0;
}
/* the low cut (upstream's lowcut_tests): a C2 saw's level falls as it rises, then the
 * identity with the reference formula on every filter type, the character path and the settled path */
static void lowcut_tests(void)
{
    float lv[3];
    int finite = 1, ok = 1;
    static const uint8_t HV[3] = {0, 60, 110};
    for (int q = 0; q < 3; q++) {
        double e = 0.0;
        reset();
        par[0][TP_A] = 0;
        par[0][TP_S] = 127;
        par[0][TP_CUT] = 127;
        synth_init(S, par);
        par[0][TP_HPF] = HV[q];
        synth_note_on(S, 0, 36, 100, 0, 1);
        for (int b = 0; b < 40; b++) {
            block(N, &finite);
            if (b >= 10)
                for (int i = 0; i < N; i++)
                    e += (double)L[i] * (double)L[i];
        }
        synth_note_off(S, 0, 1);
        lv[q] = (float)(10.0 * log10(e + 1e-20));
    }
    par[0][TP_HPF] = 0;
    printf("    low cut: a C2 saw off %.1f dB, at 60 (%.0f Hz) %.1f dB, at 110 (%.0f Hz) %.1f dB\n", (double)lv[0],
           20.0 * pow(2.0, 60 * 6.64 / 127), (double)(lv[1] - lv[0]), 20.0 * pow(2.0, 110 * 6.64 / 127),
           (double)(lv[2] - lv[0]));
    check("low cut: the higher it is, the less of a low note is left", finite && lv[1] < lv[0] - 1.0f && lv[2] < lv[1] - 3.0f);
    for (int ft = 0; ft < NFT; ft++) {           /* every filter type, no character: the settled loop among them */
        int good = lc_identity(ft, CT_OFF, 60, 48);
        if (!good)
            printf("    low cut: filter type %d differs from the reference\n", ft);
        ok &= good;
    }
    check("low cut: = the reference formula + the same filter, every filter type", ok);
    ok = 1;
    for (int ft = 0; ft < NFT; ft++)             /* the character path: the filter, the stage, the outputs */
        for (int ct = CT_DRIVE; ct < NCT; ct += 3) {
            int good = lc_identity(ft, ct, 90, 60);
            if (!good)
                printf("    low cut: filter type %d, character %d differs from the reference\n", ft, ct);
            ok &= good;
        }
    check("low cut: = the reference formula + the same filter, the character path", ok);
    {   /* a held note sees the value change (the quick path's one more byte of cq_sig), both ways */
        float rs[2][3];                          /* (a control that never sets it, and the toggled: its phases' energy) */
        for (int run = 0; run < 2; run++) {
            reset();
            par[0][TP_A] = 0;
            par[0][TP_S] = 127;
            par[0][TP_CUT] = 127;
            synth_init(S, par);
            synth_note_on(S, 0, 36, 100, 0, 1);
            for (int ph = 0; ph < 3; ph++) {     /* (a C2's period is 5 blocks: each phase's energy over 20) */
                double e = 0.0;
                par[0][TP_HPF] = run && ph == 1 ? 110 : 0;
                for (int b = 0; b < 30; b++) {
                    block(N, &finite);
                    if (b >= 10)
                        for (int i = 0; i < N; i++)
                            e += (double)L[i] * (double)L[i];
                }
                rs[run][ph] = (float)e;
            }
        }
        par[0][TP_HPF] = 0;
        check("low cut: a held note follows it on (-16 dB or more) and off (the control's energy again)",
              finite && rs[1][0] == rs[0][0] && rs[1][1] < rs[0][1] * 0.1f &&
              rs[1][2] > rs[0][2] * 0.95f && rs[1][2] < rs[0][2] * 1.05f);
    }
    check("low cut: = the reference at the knob's ends", lc_identity(FT_LP24, CT_OFF, 127, 72) &&
                                                         lc_identity(FT_LP12, CT_OFF, 1, 36));
}
/* ---- carry (the fifth voice mode, 2026-12-08, docs/superpowers/specs/2026-12-07-chord-moves-design.md): a chord on a
 * carry track takes the track's held voices and glides them to its notes, with no new attack. The pad: PM, attack 0,
 * sustain full, a slow release, portamento 60 (tau 450 ms); the chord id rides in the note-on's top byte ---- */
static void cy_pad(void)
{
    reset();
    sound_default(par[0], EG_PM);
    par[0][TP_A] = 0;
    par[0][TP_S] = 127;
    par[0][TP_R] = 100;
    par[0][TP_PORTA] = 60;
    par[0][TP_LTYPE] = LT_OFF;
    par[0][TP_VMODE] = VM_CARRY;
}
static void cy_on(int note, uint32_t tag, int id)
{
    synth_note_on(S, 0, note, 100, 0, tag | (uint32_t)id << TAG_CID_SHIFT);
}
static void cy_blocks(int n)
{
    int finite = 1;
    while (n-- > 0)
        block(N, &finite);
}
static int cy_count(void)                          /* the voices sounding */
{
    int i, n = 0;
    for (i = 0; i < NVOICE; i++)
        n += rg_on(i);
    return n;
}
static int cy_attacks(void)                        /* the voices in their attack */
{
    int i, n = 0;
    for (i = 0; i < NVOICE; i++)
        n += synth_host_voice_astage(S, i) == ENV_ATTACK;
    return n;
}
static float cy_pc(int vi) { return synth_host_voice_pitch_cur(S, vi); }
static const int CY_C1[3] = {60, 64, 67};
/* the voices vi[3] sound the notes notes[3], in some order (distinct notes) */
static int cy_holds(const int vi[3], const int notes[3])
{
    int i, j, ok = 1;
    for (i = 0; i < 3; i++) {
        int f = 0;
        for (j = 0; j < 3; j++)
            f |= synth_host_voice_note(S, vi[j]) == notes[i];
        ok &= f;
    }
    return ok;
}
/* the held chord C-E-G (60 64 67) on tags 10..12 and id 1, 30 blocks: its voices into vi[] */
static void cy_chord1(int vi[3])
{
    int i;
    for (i = 0; i < 3; i++)
        cy_on(CY_C1[i], 10u + (uint32_t)i, 1);
    for (i = 0; i < 3; i++)
        vi[i] = me_voice(CY_C1[i]);
    cy_blocks(30);
}
/* the LFO case: a regular wave on the pitch (TP_LDEST LD_AMP with TP_LX 1, which LD_TP maps to LD_PITCH), then the
 * pitch offset of voice note's after n blocks */
static float cy_lfo_off(int how)                   /* 0 C-E-G held on; 1 then D-F-A carried; 2 then an attack; 3 fresh */
{
    int vi[3], i;
    cy_pad();
    par[0][TP_LTYPE] = LT_WAVE;
    par[0][TP_LDEST] = LD_AMP;
    par[0][TP_LX] = 1;
    par[0][TP_LAMT] = 100;
    par[0][TP_LSPEED] = 90;
    if (how == 3) {
        cy_on(60, 10, 1);
        cy_blocks(7);
        return synth_host_voice_cfg(S, me_voice(60), SHC_PITCH_OFF);
    }
    cy_chord1(vi);
    if (how == 1)
        for (i = 0; i < 3; i++)
            cy_on(i == 0 ? 62 : i == 1 ? 65 : 69, 20u + (uint32_t)i, 2);
    if (how == 2)
        cy_on(84, 30, 0);
    cy_blocks(7);
    return synth_host_voice_cfg(S, how == 2 ? me_voice(84) : vi[0], SHC_PITCH_OFF);
}
static void t_carry(void)
{
    static const int C2[3] = {62, 65, 69}, C3[3] = {64, 67, 71};
    int vi[3], nv[3], i, b, ok, ok2, n, vb, va, top;
    float lv[3], pc[3], lo, a, b0, b1, b2, b3;
    uint32_t age;
    char what[200];

    check("carry: the Play page's fifth mode is named carry, the range 0..NVM - 1",
          VM_CARRY == 4 && NVM == 5 && tp_info(TP_VMODE, EG_HYBRID)->hi == NVM - 1 &&
              !strcmp(tp_info(TP_VMODE, EG_HYBRID)->names[VM_CARRY], "carry") && vm_polyphonic(VM_POLY) &&
              vm_polyphonic(VM_CARRY) && !vm_polyphonic(VM_MONO) && !vm_polyphonic(VM_LEGATO) &&
              !vm_polyphonic(VM_RETRIG));

    /* the change itself: D-F-A takes C-E-G's three voices (D the tie of C and E: the lower, C) */
    cy_pad();
    cy_chord1(vi);
    for (i = 0, ok = 1; i < 3; i++)
        ok &= vi[i] >= 0 && synth_host_voice_astage(S, vi[i]) > ENV_ATTACK;
    check("carry: the held chord is past its attack", ok && cy_count() == 3);
    for (i = 0, age = 0; i < NVOICE; i++)
        if (synth_host_voice_age(S, i) > age)
            age = synth_host_voice_age(S, i);
    for (i = 0; i < 3; i++) {
        lv[i] = synth_host_voice_amp(S, vi[i]);
        pc[i] = cy_pc(vi[i]);
    }
    for (i = 0; i < 3; i++)
        cy_on(C2[i], 20u + (uint32_t)i, 2);
    for (i = 0, ok = cy_count() == 3 && cy_attacks() == 0, ok2 = 1; i < 3; i++) {
        ok &= synth_host_voice_note(S, vi[i]) == C2[i] && cy_pc(vi[i]) == pc[i];
        ok2 &= synth_host_voice_tag(S, vi[i]) == 20u + (uint32_t)i;
    }
    check("carry: D-F-A takes C-E-G's voices, three sound, pitch_cur kept", ok);
    check("carry: the voices' tags are the new ones, the id stripped", ok2);
    for (i = 0, ok = 1; i < 3; i++)
        ok &= synth_host_voice_age(S, vi[i]) > age;
    check("carry: a carried voice's age is past every age before the change", ok);
    for (b = 0, ok = 1, lo = 1.0f; b < 400; b++) {
        cy_blocks(1);
        for (i = 0; i < 3; i++) {
            a = synth_host_voice_amp(S, vi[i]) - lv[i];
            lo = a < lo ? a : lo;
            ok &= synth_host_voice_astage(S, vi[i]) != ENV_ATTACK && synth_host_voice_astage(S, vi[i]) >= 0;
        }
    }
    snprintf(what, sizeof what, "carry: no attack across the change, the level's move %.4f (>= -0.01)", (double)lo);
    check(what, ok && lo >= -0.01f && cy_count() == 3);
    for (i = 0, ok = 1; i < 3; i++)
        ok &= fabs_f(cy_pc(vi[i]) - (float)C2[i]) < 0.05f;
    snprintf(what, sizeof what, "carry: the glide reaches each new note (%.3f %.3f %.3f)", (double)cy_pc(vi[0]),
             (double)cy_pc(vi[1]), (double)cy_pc(vi[2]));
    check(what, ok);
    for (i = 0; i < 3; i++)
        synth_note_off(S, 0, 10u + (uint32_t)i);
    for (i = 0, ok = 1; i < 3; i++)
        ok &= synth_host_voice_astage(S, vi[i]) == ENV_SUSTAIN;
    check("carry: the old tags' offs change nothing", ok);
    for (i = 0; i < 3; i++)
        synth_note_off(S, 0, 20u + (uint32_t)i);
    for (i = 0, ok = 1; i < 3; i++)
        ok &= synth_host_voice_astage(S, vi[i]) == ENV_RELEASE;
    check("carry: the new tags' offs release all three", ok);

    /* mid-glide: E-G-B five blocks after D-F-A starts each voice from where it is */
    cy_pad();
    cy_chord1(vi);
    for (i = 0; i < 3; i++)
        cy_on(C2[i], 20u + (uint32_t)i, 2);
    cy_blocks(5);
    for (i = 0; i < 3; i++)
        pc[i] = cy_pc(vi[i]);
    for (i = 0; i < 3; i++)
        cy_on(C3[i], 30u + (uint32_t)i, 3);
    for (i = 0, ok = cy_count() == 3 && cy_attacks() == 0; i < 3; i++)
        ok &= cy_pc(vi[i]) == pc[i] && pc[i] != (float)C2[i] && pc[i] != (float)CY_C1[i];
    for (i = 0, n = 0; i < 3; i++)
        n += me_voice(C3[i]) >= 0;
    check("carry: a chord mid-glide takes each voice from its pitch_cur, no jump", ok && n == 3);

    /* who isn't a partner: a released voice */
    cy_pad();
    cy_chord1(vi);
    for (i = 0; i < 3; i++)
        synth_note_off(S, 0, 10u + (uint32_t)i);
    cy_blocks(1);
    for (i = 0; i < 3; i++)
        cy_on(C2[i], 20u + (uint32_t)i, 2);
    for (i = 0, ok = cy_count() == 6; i < 3; i++) {
        nv[i] = me_voice(C2[i]);
        ok &= nv[i] >= 0 && nv[i] != vi[0] && nv[i] != vi[1] && nv[i] != vi[2] &&
              synth_host_voice_astage(S, nv[i]) == ENV_ATTACK && cy_pc(nv[i]) == (float)C2[i] &&
              synth_host_voice_astage(S, vi[i]) == ENV_RELEASE;
    }
    check("carry: a released chord is no partner: the next attacks, each at its own pitch", ok);

    /* a voice with a steal pending is no partner; the id never reaches pend_tag */
    cy_pad();
    synth_limit(S, 3);
    cy_chord1(vi);
    cy_on(71, 13, 1);                            /* (id 1's three are taken: an attack, stealing the oldest, C's) */
    ok = synth_host_voice_phase(S, vi[0]) == 1;
    cy_on(59, 20, 2);                            /* (the nearest is C's voice, 60, mid-steal: E's, at 64, instead) */
    ok &= synth_host_voice_note(S, vi[1]) == 59 && synth_host_voice_phase(S, vi[0]) == 1 &&
          synth_host_voice_note(S, vi[2]) == 67;
    check("carry: a voice with a steal pending is no partner", ok);
    for (b = 0; b < 40 && synth_host_voice_phase(S, vi[0]) == 1; b++)
        cy_blocks(1);
    ok = synth_host_voice_note(S, vi[0]) == 71 && synth_host_voice_tag(S, vi[0]) == 13;
    synth_note_off(S, 0, 13);
    check("carry: the note a steal started ends with its plain tag's off",
          ok && synth_host_voice_astage(S, vi[0]) == ENV_RELEASE);

    /* a chord that grows: B attacks at its own pitch, and a later id-2 note can't take its voice */
    cy_pad();
    cy_chord1(vi);
    for (i = 0; i < 3; i++)
        cy_on(CY_C1[i], 20u + (uint32_t)i, 2);
    cy_on(71, 23, 2);
    vb = me_voice(71);
    ok = vb >= 0 && vb != vi[0] && vb != vi[1] && vb != vi[2] && synth_host_voice_astage(S, vb) == ENV_ATTACK &&
         cy_pc(vb) == 71.0f && cy_count() == 4 && cy_attacks() == 1;
    check("carry: a chord that grows attacks its extra note at its own pitch", ok);
    cy_on(70, 24, 2);
    check("carry: a later note of the same id can't take it", synth_host_voice_note(S, vb) == 71 && cy_count() == 5);

    /* a chord that shrinks: D pairs with C (the tie at 2 goes to the lower), F with E; G keeps its tag. C-E-G played
     * top down, so C's voice comes after E's in the pool and the tie is the rule's, not the pool's order */
    cy_pad();
    for (i = 2; i >= 0; i--)
        cy_on(CY_C1[i], 10u + (uint32_t)i, 1);
    for (i = 0; i < 3; i++)
        vi[i] = me_voice(CY_C1[i]);
    cy_blocks(30);
    cy_on(62, 20, 2);
    cy_on(65, 21, 2);
    ok = synth_host_voice_note(S, vi[0]) == 62 && synth_host_voice_note(S, vi[1]) == 65 &&
         synth_host_voice_note(S, vi[2]) == 67 && synth_host_voice_tag(S, vi[2]) == 12 && cy_attacks() == 0;
    check("carry: a chord that shrinks pairs by distance, the tie to the lower", ok);
    synth_note_off(S, 0, 12);
    check("carry: the voice left over ends by its own tag's off",
          synth_host_voice_astage(S, vi[2]) == ENV_RELEASE && synth_host_voice_astage(S, vi[0]) == ENV_SUSTAIN &&
              synth_host_voice_astage(S, vi[1]) == ENV_SUSTAIN);

    /* id 0: attacks, takes no partner, and leaves the marks */
    cy_pad();
    for (i = 0; i < 3; i++)
        cy_on(CY_C1[i], 10u + (uint32_t)i, 0);
    cy_blocks(30);
    cy_on(61, 13, 0);
    va = me_voice(61);
    ok = va >= 0 && synth_host_voice_astage(S, va) == ENV_ATTACK && cy_count() == 4 && me_voice(60) >= 0;
    check("carry: an id-0 note attacks beside held voices no chord took", ok);
    cy_pad();
    cy_chord1(vi);
    cy_on(84, 13, 0);
    va = me_voice(84);
    ok = va >= 0 && synth_host_voice_astage(S, va) == ENV_ATTACK && cy_pc(va) == 84.0f && cy_count() == 4;
    cy_on(65, 20, 1);                            /* (id 1 again: C-E-G are still taken, so it takes 84's voice) */
    ok &= synth_host_voice_note(S, va) == 65 && synth_host_voice_note(S, vi[1]) == 64 && cy_count() == 4;
    check("carry: an id-0 note leaves the marks as they were", ok);

    /* portamento 0: the carried pitch exact on the next block, no attack */
    cy_pad();
    par[0][TP_PORTA] = 0;
    cy_chord1(vi);
    for (i = 0; i < 3; i++)
        cy_on(C2[i], 20u + (uint32_t)i, 2);
    cy_blocks(1);
    for (i = 0, ok = cy_attacks() == 0; i < 3; i++)
        ok &= cy_pc(vi[i]) == (float)C2[i] && synth_host_voice_astage(S, vi[i]) == ENV_SUSTAIN;
    check("carry: at portamento 0 the pitch moves at once, with no attack", ok);

    /* the track's LFO: its phase runs on through a carried change, and restarts at an attack */
    b0 = cy_lfo_off(0);
    b1 = cy_lfo_off(1);
    b2 = cy_lfo_off(2);
    b3 = cy_lfo_off(3);
    snprintf(what, sizeof what, "carry: the LFO runs on (%.2f = %.2f), an attack restarts it (%.2f = %.2f)", (double)b1,
             (double)b0, (double)b2, (double)b3);
    check(what, b1 == b0 && b2 == b3 && b0 != b3);

    /* other modes: the id never reaches a stored tag (v->tag, mono_tag[]): the plain tag's off ends the note */
    for (top = VM_MONO, ok = 1; top <= VM_RETRIG; top++) {
        int mv;
        cy_pad();
        par[0][TP_VMODE] = (uint8_t)top;
        cy_on(60, 5, 7);
        cy_blocks(30);
        cy_on(64, 6, 7);
        cy_blocks(30);
        synth_note_off(S, 0, 6);                 /* (back to 60, its tag from the stack) */
        cy_blocks(2);
        mv = synth_host_mono_voice(S, 0);
        ok &= mv >= 0 && synth_host_voice_tag(S, mv) == 5 && synth_host_voice_note(S, mv) == 60;
        synth_note_off(S, 0, 5);
        ok &= synth_host_voice_astage(S, mv) == ENV_RELEASE;
    }
    check("carry: on mono, legato and retrig an id never reaches a stored tag", ok);
}
/* a carried voice keeps the velocity it was struck with: C-E-G at 40, then D-F-A at 120 carries them, so the voices'
 * velocity and amp level stay where they were (the new chord's 120 is dropped), and the same the other way round */
static void t_carry_vel(void)
{
    int vi[3], i, k, ok, v0[2] = {40, 120}, v1[2] = {120, 40};
    float vv[3], lv[3], dv, dl;
    char what[200];
    for (k = 0; k < 2; k++) {
        cy_pad();
        for (i = 0; i < 3; i++)
            synth_note_on(S, 0, CY_C1[i], v0[k], 0, (10u + (uint32_t)i) | 1u << TAG_CID_SHIFT);
        for (i = 0; i < 3; i++)
            vi[i] = me_voice(CY_C1[i]);
        cy_blocks(30);
        for (i = 0; i < 3; i++) {
            vv[i] = synth_host_voice_vel(S, vi[i]);
            lv[i] = synth_host_voice_amp(S, vi[i]);
        }
        for (i = 0; i < 3; i++)
            synth_note_on(S, 0, i == 0 ? 62 : i == 1 ? 65 : 69, v1[k], 0, (20u + (uint32_t)i) | 2u << TAG_CID_SHIFT);
        ok = cy_count() == 3 && cy_attacks() == 0;
        dv = dl = 0.0f;
        for (i = 0; i < 3; i++) {
            ok &= synth_host_voice_note(S, vi[i]) == (i == 0 ? 62 : i == 1 ? 65 : 69);
            ok &= fabs_f(vv[i] - (float)v0[k] / 127.0f) < 0.001f;
            dv = fabs_f(synth_host_voice_vel(S, vi[i]) - vv[i]) > dv ? fabs_f(synth_host_voice_vel(S, vi[i]) - vv[i]) : dv;
        }
        cy_blocks(40);
        for (i = 0; i < 3; i++) {
            dv = fabs_f(synth_host_voice_vel(S, vi[i]) - vv[i]) > dv ? fabs_f(synth_host_voice_vel(S, vi[i]) - vv[i]) : dv;
            dl = fabs_f(synth_host_voice_amp(S, vi[i]) - lv[i]) > dl ? fabs_f(synth_host_voice_amp(S, vi[i]) - lv[i]) : dl;
        }
        snprintf(what, sizeof what, "carry: struck at %d, carried by a chord at %d, the voices keep vel and amp (move %.4f, %.4f)",
                 v0[k], v1[k], (double)dv, (double)dl);
        check(what, ok && dv < 0.001f && dl < 0.01f);
    }
}
/* Review Focus 1: a note both chords share stays where it is, no glide, no attack */
static void t_carry_common(void)
{
    int vi[3], i, ok;
    cy_pad();
    cy_chord1(vi);
    cy_on(60, 20, 2);
    cy_on(65, 21, 2);
    cy_on(69, 22, 2);
    ok = synth_host_voice_note(S, vi[0]) == 60 && synth_host_voice_note(S, vi[1]) == 65 &&
         synth_host_voice_note(S, vi[2]) == 69 && cy_count() == 3 && cy_attacks() == 0;
    for (i = 0; i < 20; i++) {
        cy_blocks(1);
        ok &= cy_pc(vi[0]) == 60.0f && synth_host_voice_astage(S, vi[0]) == ENV_SUSTAIN;
    }
    check("carry: C-E-G to C-F-A: C stays C (no glide, no attack), E and G go to F and A", ok);
}
/* Review Focus 2: a note twice in one chord takes two voices */
static void t_carry_unison(void)
{
    int vi[3], ok;
    cy_pad();
    cy_chord1(vi);
    cy_on(64, 20, 2);
    cy_on(64, 21, 2);
    cy_on(69, 22, 2);
    ok = synth_host_voice_note(S, vi[1]) == 64 && synth_host_voice_tag(S, vi[1]) == 20 &&
         synth_host_voice_note(S, vi[2]) == 64 && synth_host_voice_tag(S, vi[2]) == 21 &&
         synth_host_voice_note(S, vi[0]) == 69 && cy_count() == 3 && cy_attacks() == 0;
    check("carry: C-E-G to E-E-A: the two Es take E's voice and G's, A takes C's", ok);
}
/* Review Focus 3: the voice limit reached: a seventh note of a chord that carried all six steals the first it carried */
static void t_carry_share(void)
{
    static const int A[6] = {48, 52, 55, 60, 64, 67}, B[6] = {50, 53, 57, 62, 65, 69};
    int vi[6], i, b, ok, first;
    cy_pad();
    synth_limit(S, 6);
    for (i = 0; i < 6; i++)
        cy_on(A[i], 10u + (uint32_t)i, 1);
    for (i = 0; i < 6; i++)
        vi[i] = me_voice(A[i]);
    cy_blocks(30);
    for (i = 0; i < 6; i++)
        cy_on(B[i], 20u + (uint32_t)i, 2);
    for (i = 0, ok = cy_count() == 6 && cy_attacks() == 0; i < 6; i++)
        ok &= vi[i] >= 0 && synth_host_voice_note(S, vi[i]) == B[i];
    check("carry: six held voices at the limit, a chord of six carries all six", ok);
    first = vi[0];                               /* (50's partner: 48 and 52 tie at 2, the lower: the first carried) */
    for (i = 1, ok = 1; i < 6; i++)
        ok &= synth_host_voice_age(S, first) < synth_host_voice_age(S, vi[i]);
    cy_on(72, 26, 2);
    ok &= synth_host_voice_phase(S, first) == 1;
    for (i = 1; i < 6; i++)
        ok &= synth_host_voice_phase(S, vi[i]) == 0 && synth_host_voice_note(S, vi[i]) == B[i];
    for (b = 0; b < 40 && synth_host_voice_phase(S, first) == 1; b++)
        cy_blocks(1);
    ok &= synth_host_voice_note(S, first) == 72 && cy_count() == 6;
    check("carry: a seventh note of the chord steals the oldest, the first voice it carried", ok);
}
/* Review Focus 4: locks between poly and carry (poly's chain glide leaves its voices between notes: which voice takes
 * which note is the nearest rule's, so these read the set) */
static void t_carry_locks(void)
{
    static const int C2[3] = {62, 65, 69}, C3[3] = {64, 67, 71};
    int vi[3], nv[3], i, ok;
    cy_pad();
    par[0][TP_VMODE] = VM_POLY;
    cy_chord1(vi);
    synth_lock(S, 0, TP_VMODE, VM_CARRY);
    for (i = 0; i < 3; i++)
        cy_on(C2[i], 20u + (uint32_t)i, 2);
    check("carry: a lock poly -> carry carries the voices poly started",
          cy_count() == 3 && cy_attacks() == 0 && cy_holds(vi, C2));

    cy_pad();
    cy_chord1(vi);
    synth_lock(S, 0, TP_VMODE, VM_POLY);
    for (i = 0; i < 3; i++)
        cy_on(C2[i], 20u + (uint32_t)i, 2);
    for (i = 0; i < 3; i++)
        nv[i] = me_voice(C2[i]);
    ok = cy_count() == 6 && cy_attacks() == 3 && cy_holds(vi, CY_C1) && cy_holds(nv, C2) && !cy_holds(vi, C2);
    for (i = 0; i < 3; i++)
        synth_note_off(S, 0, 10u + (uint32_t)i);
    cy_blocks(30);
    synth_lock(S, 0, TP_VMODE, VM_CARRY);
    for (i = 0; i < 3; i++)
        cy_on(C3[i], 30u + (uint32_t)i, 3);
    ok &= cy_attacks() == 0 && cy_holds(nv, C3);
    for (i = 0; i < 3; i++)
        ok &= synth_host_voice_astage(S, vi[i]) == ENV_RELEASE;
    check("carry: a lock carry -> poly -> carry plays poly between and carries after", ok);

    /* a voice a note takes afresh starts unmarked: chord 5 marks every voice, all end; a poly note (a lock) takes
     * one of them, and chord 5's next note, back in carry, carries from it rather than attacking */
    cy_pad();
    par[0][TP_R] = 0;
    for (i = 0; i < NVOICE; i++)
        cy_on(40 + i, 40u + (uint32_t)i, 5);
    for (i = 0; i < NVOICE; i++)
        synth_note_off(S, 0, 40u + (uint32_t)i);
    cy_blocks(60);
    ok = cy_count() == 0;
    synth_lock(S, 0, TP_VMODE, VM_POLY);
    cy_on(72, 70u, 5);
    nv[0] = me_voice(72);
    cy_blocks(30);
    synth_lock(S, 0, TP_VMODE, VM_CARRY);
    cy_on(74, 71u, 5);
    ok &= nv[0] >= 0 && cy_count() == 1 && cy_attacks() == 0 && synth_host_voice_note(S, nv[0]) == 74;
    check("carry: a voice taken afresh drops an earlier chord's mark (a lock's poly note carries on)", ok);
}
/* order_emitted_turned (data-centric render spec 4.7 item 1, §5.2): the device's queue comes out of the order as a
 * valley -- the heaviest tracks' blocks at the two ends (lane 0 at the top, the first core's end; lane 1 at the bottom,
 * the second core's end), the lightest meeting in the middle. Three tracks of 1, 3 and 2 sounding voices, interleaved
 * by index (each sounding voice 4 on the host: 4, 12, 8), the cheapest on the lowest lead so the cost order is not the
 * index order: ranked track 0 (12), track 2 (8), track 1 (4); LPT puts track 0 in lane 0, then track 2 and track 1 in
 * lane 1 (its total 12). Bottom to top: lane 1's blocks dearest first, then lane 0's, each track's voices descending by
 * index: {4, 2 | 0 | 5, 3, 1}. A tie (equal cost, one engine: today's lower lead first) ranks track 1 then track 0, one
 * track each lane, so its queue stays {3, 1, 2, 0}. The host's synth_order: the tracks by descending lead index, each
 * one's voices descending (LOOM_VREV=1: ascending) */
static int q_same(const int8_t *q, int n, const int8_t *want, int nw, const char *what)
{
    int k, ok = n == nw;
    for (k = 0; k < nw && ok; k++)
        ok &= q[k] == want[k];
    if (!ok) {
        printf("    %s:", what);
        for (k = 0; k < n; k++)
            printf(" %d", q[k]);
        printf("\n");
    }
    return ok;
}
static int grp_is(const int8_t *want)
{
    int k, ok = 1;
    for (k = 0; k < NVOICE; k++)
        ok &= synth_voice_grp(S, k) == want[k];
    if (!ok)
        for (k = 0; k < NVOICE; k++)
            printf("    voice %d: track %d\n", k, synth_voice_grp(S, k));
    return ok;
}
static void order_emitted_turned(void)
{
    static const int8_t grp3[NVOICE] = {1, 0, 2, 0, 2, 0, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    static const int8_t dev3[6] = {4, 2, 0, 5, 3, 1};      /* (the valley: lane 1's 8 and 4, then lane 0's 12) */
    static const int8_t host3[6] = {4, 2, 5, 3, 1, 0};     /* (the leads: track 2's 2, track 0's 1, track 1's 0) */
    static const int8_t host3r[6] = {2, 4, 1, 3, 5, 0};    /* (LOOM_VREV=1) */
    static const int8_t grp2[NVOICE] = {1, 0, 1, 0, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    static const int8_t dev2[4] = {3, 1, 2, 0};            /* (8 each, one engine: track 1 ranked first, lane 0; track 0
                                                           * lane 1: lane 1's at the bottom, lane 0's at the top) */
    const char *e = getenv("LOOM_VREV");
    const int rev = e && *e == '1';
    int8_t q[NVOICE];
    uint8_t r0[NVOICE], r1[NVOICE];
    int n, ok;
    reset();
    synth_note_on(S, 1, 70, 100, 0, 1);          /* voice 0: track 1; 1, 3, 5: track 0; 2, 4: track 2 */
    synth_note_on(S, 0, 60, 100, 0, 2);
    synth_note_on(S, 2, 50, 100, 0, 3);
    synth_note_on(S, 0, 62, 100, 0, 4);
    synth_note_on(S, 2, 52, 100, 0, 5);
    synth_note_on(S, 0, 64, 100, 0, 6);
    tail_block();
    check("order_emitted_turned: the set-up (tracks of 1, 3 and 2 voices, interleaved)", grp_is(grp3));
    n = synth_host_order_dev(S, q, r0, r1, 0);
    ok = q_same(q, n, dev3, 6, "device");
    check("order_emitted_turned: the device's queue, the valley: the heaviest at both ends, the lightest at the "
          "middle, each track's voices descending", ok);
    {
        static const int8_t dev3_out0[6] = {5, 3, 1, 0, 4, 2};   /* (track 0 out: queued in lane 1 with no total, so
                                                                 * track 2's 8 takes lane 0 and track 1's 4 lane 1) */
        n = synth_host_order_dev(S, q, r0, r1, 1u << 0);
        check("order_emitted_turned: a track the engine takes out after (the drums group) counts in neither lane: "
              "the tracks that stay split one each lane", q_same(q, n, dev3_out0, 6, "device, track 0 out"));
    }
    n = synth_order(S, q, r0, r1, 0);
    ok = q_same(q, n, rev ? host3r : host3, 6, "host");
    check("order_emitted_turned: the host's queue, the tracks by descending lead, each one's voices descending "
          "(LOOM_VREV=1: ascending)", ok);
    reset();
    synth_note_on(S, 1, 70, 100, 0, 1);          /* voices 0, 2: track 1; 1, 3: track 0 */
    synth_note_on(S, 0, 60, 100, 0, 2);
    synth_note_on(S, 1, 72, 100, 0, 3);
    synth_note_on(S, 0, 62, 100, 0, 4);
    tail_block();
    check("order_emitted_turned: the tie's set-up (two tracks of 2 voices, one engine, interleaved)", grp_is(grp2));
    n = synth_host_order_dev(S, q, r0, r1, 0);
    check("order_emitted_turned: a tie (equal cost, one engine): the lower lead ranked first, one track each lane",
          q_same(q, n, dev2, 4, "device tie"));
    reset();
}
/* order_runs (data-centric render spec 4.7 item 3): the order writes each item's runs where it lays a track's voices
 * together -- r0[i] the track's items from its lowest queue index up to i (1 at its lowest: the first core's
 * innermost), r1[i] from i up to its highest (1 at its highest: the second core's) -- what the engine's ws_runs
 * computed from the queue and each item's track, written out here. order_emitted_turned's tracks of 1, 3 and 2 voices:
 * the device's valley queue {4 2 | 0 | 5 3 1}, the host's {4 2 | 5 3 1 | 0}. The host's runs are the same under
 * LOOM_VREV=1: the voices reverse inside a track's block, the blocks do not move */
static int runs_same(const uint8_t *r, int n, const uint8_t *want, const char *what)
{
    int k, ok = 1;
    for (k = 0; k < n; k++)
        ok &= r[k] == want[k];
    if (!ok) {
        printf("    %s:", what);
        for (k = 0; k < n; k++)
            printf(" %d", r[k]);
        printf("\n");
    }
    return ok;
}
static void order_runs(void)
{
    static const int8_t dev3[6] = {4, 2, 0, 5, 3, 1};
    static const uint8_t dev_r0[6] = {1, 2, 1, 1, 2, 3}, dev_r1[6] = {2, 1, 1, 3, 2, 1};
    static const uint8_t host_r0[6] = {1, 2, 1, 2, 3, 1}, host_r1[6] = {2, 1, 3, 2, 1, 1};
    int8_t q[NVOICE];
    uint8_t r0[NVOICE], r1[NVOICE];
    int n, ok;
    reset();
    synth_note_on(S, 1, 70, 100, 0, 1);          /* voice 0: track 1; 1, 3, 5: track 0; 2, 4: track 2 */
    synth_note_on(S, 0, 60, 100, 0, 2);
    synth_note_on(S, 2, 50, 100, 0, 3);
    synth_note_on(S, 0, 62, 100, 0, 4);
    synth_note_on(S, 2, 52, 100, 0, 5);
    synth_note_on(S, 0, 64, 100, 0, 6);
    tail_block();
    n = synth_host_order_dev(S, q, r0, r1, 0);
    ok = q_same(q, n, dev3, 6, "device") && runs_same(r0, n, dev_r0, "device r0") &&
         runs_same(r1, n, dev_r1, "device r1");
    check("order_runs: the device's order writes each item's runs (r0 from its track's bottom, r1 to its top)", ok);
    n = synth_order(S, q, r0, r1, 0);
    ok = n == 6 && runs_same(r0, n, host_r0, "host r0") && runs_same(r1, n, host_r1, "host r1");
    check("order_runs: the host's order writes each item's runs (the same under LOOM_VREV=1)", ok);
    reset();
}
/* order_lists_voices (data-centric render spec 1.5, plan Task 20): the cores' queue lists voices, not tracks' leads.
 * Tracks of 3, 2 and 1 voices, the first two interleaved by index (track 0 on voices 0, 2, 4; track 1 on 1, 3; track 2
 * on 5), and track 3's ringing tail (its Insert 2 a delay, its note over: a borrowed silent lead, voice 6): seven items,
 * each track's voices together, descending by index within it (ascending under LOOM_VREV, the host's), the tail's
 * lead among them and no free voice -- on the host's order (tracks by their lead's index, the highest first) and the
 * device's (tracks ranked by cost, the valley: the tail's 1, then 4, 8 and 12; LPT puts 0 and the tail's track 3 in
 * lane 0, the 8 and 4 in lane 1, so the queue is lane 1 {3, 1 | 5} then lane 0 {6 | 4, 2, 0}), the queue emitted turned
 * (order_emitted_turned) */
static int order_ok(const int8_t *q, int n, int dev)
{
    const char *e = getenv("LOOM_VREV");
    const int rev = !dev && e && *e == '1';
    uint32_t seen = 0, done = 0;
    int k, ok = n == 7, last = -1;
    for (k = 0; k < n && ok; k++) {
        const int vi = q[k], t = synth_voice_grp(S, vi);
        ok &= vi >= 0 && vi < NVOICE && t >= 0 && !(seen >> vi & 1u);
        if (!ok)
            break;
        seen |= 1u << vi;
        if (k && t != synth_voice_grp(S, q[k - 1])) {   /* (a new track: the last one closed, this one never seen) */
            done |= 1u << synth_voice_grp(S, q[k - 1]);
            ok &= !(done >> t & 1u);
        } else if (k)
            ok &= rev ? vi > last : vi < last;
        last = vi;
    }
    for (k = 0; k < NVOICE; k++)                  /* (every grouped voice listed) */
        ok &= (synth_voice_grp(S, k) >= 0) == (int)(seen >> k & 1u);
    ok &= tail_lead(3) >= 0 && (seen >> tail_lead(3) & 1u);
    return ok;
}
static void order_lists_voices(void)
{
    static const int8_t want_dev[7] = {3, 1, 5, 6, 4, 2, 0};
    static const int8_t grp_want[NVOICE] = {0, 1, 0, 1, 0, 2, 3, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    int8_t q[NVOICE];
    uint8_t r0[NVOICE], r1[NVOICE];
    int b, k, n, ok = 1;
    reset();
    tail_pm(3, EF_DELAY);
    efx_pool_set(tail_pool, 66);
    synth_note_on(S, 3, 48, 100, 0, 9);
    for (b = 0; b < 4; b++)
        tail_block();
    synth_note_off(S, 3, 9);
    for (b = 0; b < 400 && synth_voices_used(S); b++)
        tail_block();
    synth_note_on(S, 0, 60, 100, 0, 1);
    synth_note_on(S, 1, 64, 100, 0, 2);
    synth_note_on(S, 0, 62, 100, 0, 3);
    synth_note_on(S, 1, 67, 100, 0, 4);
    synth_note_on(S, 0, 65, 100, 0, 5);
    synth_note_on(S, 2, 50, 100, 0, 6);
    tail_block();
    for (k = 0; k < NVOICE; k++)
        ok &= synth_voice_grp(S, k) == grp_want[k];
    if (!ok)
        for (k = 0; k < NVOICE; k++)
            printf("    voice %d: track %d\n", k, synth_voice_grp(S, k));
    check("order_lists_voices: the set-up (tracks 0 and 1 interleaved, 2 on one voice, 3's tail on a borrowed lead)", ok);
    n = synth_order(S, q, r0, r1, 0);
    ok = order_ok(q, n, 0);
    if (!ok) {
        printf("    host:");
        for (k = 0; k < n; k++)
            printf(" %d", q[k]);
        printf("\n");
    }
    check("order_lists_voices: the host's queue, every grouped voice, each track together, descending by index", ok);
    n = synth_host_order_dev(S, q, r0, r1, 0);
    ok = order_ok(q, n, 1);
    for (k = 0; k < 7 && ok; k++)
        ok &= q[k] == want_dev[k];
    if (!ok) {
        printf("    device:");
        for (k = 0; k < n; k++)
            printf(" %d", q[k]);
        printf("\n");
    }
    check("order_lists_voices: the device's valley queue: the tail's lead and the cheapest in lane 1, the "
          "dearest in lane 0 (a tail's lead at 1), each together, descending by index", ok);
    efx_pool_set(0, 0);
}
/* order_post_cost (spec §5.1, §5.2): the track's measured post cost joins its voice units in the order's ranking, so
 * a post-heavy track keeps off the meeting point. Track 0 (one voice, 4) and track 1 (two voices, 8): without post_m
 * track 1 ranks first and its block goes to lane 0's top; at post_m 40 (7 units) track 0's total is 11 and it takes
 * the top instead. Reads the plan value the host setter writes (s->pl.t[trk].post_m), not the sink's */
static void order_post_cost(void)
{
    static const int8_t want_voice[3] = {0, 2, 1};
    static const int8_t want_post[3] = {2, 1, 0};
    int8_t q[NVOICE];
    uint8_t r0[NVOICE], r1[NVOICE];
    int n;
    reset();
    synth_note_on(S, 0, 60, 100, 0, 1);          /* voice 0: track 0; 1, 2: track 1 */
    synth_note_on(S, 1, 64, 100, 0, 2);
    synth_note_on(S, 1, 67, 100, 0, 3);
    tail_block();
    synth_host_set_post_m(S, 0, 0.0f);
    n = synth_host_order_dev(S, q, r0, r1, 0);
    check("order_post_cost: with no post cost the voice total ranks (track 1 at the top, track 0 at the bottom)",
          q_same(q, n, want_voice, 3, "voice-only"));
    synth_host_set_post_m(S, 0, 40.0f);          /* (about 7 units: 4 + 7 > 8) */
    n = synth_host_order_dev(S, q, r0, r1, 0);
    check("order_post_cost: a post cost moves the lighter track to the top end",
          q_same(q, n, want_post, 3, "post"));
    synth_prepare(S, N);                         /* (the host's setter survives a prepare: the host times no post) */
    n = synth_host_order_dev(S, q, r0, r1, 0);
    check("order_post_cost: the plan's post cost stands across a prepare on the host",
          q_same(q, n, want_post, 3, "post after prepare"));
    synth_host_set_post_m(S, 0, 0.0f);
    reset();
}
/* render_trk_matches_range (data-centric render spec 4.7 item 4, plan Task 14): a track's synth_render_trk -- the
 * drums group's render on the device, a whole group from its lead -- gives the sinks a range render over that lead gave
 * from the same state, bit for bit in the sinks and in the state after (the struct, the engines' vx[] arena, and the
 * effects' pool, where Insert 2's delay keeps its lines): a frames track, an h1 track and a hybrid one sounding at
 * once, and a track ringing out on Insert 2 whose lead is a borrowed silent voice (order_lists_voices' tail_pm /
 * tail_block fixture). A track with no lead renders nothing at all.
 * What it reaches: since step 7 synth_render_on's range form calls synth_render_trk, so the GREEN half is the function
 * against itself through the wrapper -- the wrapper's range and lead selection and its guards, and the two entries'
 * state in step, not the moved body's equivalence to the code it replaced (that rests on the diff and on the gates).
 * The drums group's synth render on the device is gate-covered besides: tests/scenarios/dg_order.xy puts PM tracks in
 * the drums group (Play 2's GROUP), and tools/mix_dumps.sh (every scenario) and the shuffle test render and compare
 * it */
static uint8_t trk_arena[2][NVOICE][VOICE_EXTRA];        /* the engines' state (synth.c vx[]: not in mem) */
static void arena_save(uint8_t (*to)[VOICE_EXTRA])
{
    int vi;
    for (vi = 0; vi < NVOICE; vi++)
        memcpy(to[vi], synth_host_vx(vi), VOICE_EXTRA);
}
static int arena_is(const uint8_t (*want)[VOICE_EXTRA])
{
    int vi;
    for (vi = 0; vi < NVOICE; vi++)
        if (memcmp(synth_host_vx(vi), want[vi], VOICE_EXTRA))
            return 0;
    return 1;
}
static void arena_put(const uint8_t (*from)[VOICE_EXTRA])
{
    int vi;
    for (vi = 0; vi < NVOICE; vi++)
        memcpy((void *)synth_host_vx(vi), from[vi], VOICE_EXTRA);   /* (the test writes the blocks it read: not const) */
}
static void render_trk_matches_range(void)
{
    static const int KH[4] = {64, 38, 64, 10};
    static uint8_t start[SYNTH_BYTES], after_trk[SYNTH_BYTES];
    static int16_t pool0[EFX_MAX * EFX_INS_N], pool_trk[EFX_MAX * EFX_INS_N];
    static float ta[4][N], ra[4][N];
    int t, b, ok, lead3;
    char what[160];

    reset();
    wt_track(VM_POLY);                           /* track 0: frames */
    h1_track(1, H1_TIDE, 0, KH, VM_POLY);        /* track 1: h1 */
    felt_track(2, 1, VM_POLY);                   /* track 2: the hybrid */
    tail_pm(3, EF_DELAY);                        /* track 3: a delay in Insert 2, its note over, ringing out */
    efx_pool_set(tail_pool, 66);
    synth_note_on(S, 3, 48, 100, 0, 9);
    for (b = 0; b < 4; b++)
        tail_block();
    synth_note_off(S, 3, 9);
    for (b = 0; b < 400 && synth_voices_used(S); b++)
        tail_block();                            /* (its voice gone: what leads its bus is borrowed, and the delay
                                                  * rings on) */
    synth_note_on(S, 0, 60, 100, 0, 1);
    synth_note_on(S, 1, 64, 100, 0, 2);
    synth_note_on(S, 2, 67, 100, 0, 3);
    for (b = 0; b < 4; b++)
        tail_block();
    lead3 = tail_lead(3);
    ok = tail_lead(0) >= 0 && tail_lead(1) >= 0 && tail_lead(2) >= 0 && lead3 >= 0 &&
         !synth_sounding(S, lead3, lead3 + 1);    /* (the tail's lead borrowed: silent) */
    check("render_trk_matches_range: the set-up (frames, h1 and hybrid sounding, a tail's borrowed lead)", ok);
    if (!ok) {
        efx_pool_set(0, 0);
        return;
    }
    tail_claims();
    synth_prepare(S, N);                         /* (the stretch's prepare, before its voices, as render_sub's) */
    memcpy(start, mem, SYNTH_BYTES);
    memcpy(pool0, tail_pool, sizeof pool0);
    arena_save(trk_arena[0]);
    for (t = 0; t < NTRK; t++) {
        const int lead = tail_lead(t);
        memcpy(mem, start, SYNTH_BYTES);
        memcpy(tail_pool, pool0, sizeof pool0);
        arena_put(trk_arena[0]);
        memset(ta, 0, sizeof ta);
        memset(ra, 0, sizeof ra);
        synth_host_stretch(S);                   /* (each render is a stretch's whole posting: the host's check) */
        synth_render_trk(S, 0, t, &(fq_sink_t){ta[0], ta[1], ta[2], ta[3], 0, 0}, N);
        memcpy(after_trk, mem, SYNTH_BYTES);
        arena_save(trk_arena[1]);
        memcpy(pool_trk, tail_pool, sizeof pool_trk);
        if (lead < 0) {                          /* (nothing leads it: no voice moved, no sink touched, no line of the
                                                  * pool) */
            ok = !memcmp(mem, start, SYNTH_BYTES) && !memcmp(tail_pool, pool0, sizeof pool0) &&
                 arena_is(trk_arena[0]) && !memcmp(ta, ra, sizeof ta);
            snprintf(what, sizeof what, "render_trk_matches_range: track %d leads nothing and renders nothing", t);
            check(what, ok);
            continue;
        }
        memcpy(mem, start, SYNTH_BYTES);
        memcpy(tail_pool, pool0, sizeof pool0);
        arena_put(trk_arena[0]);
        synth_host_stretch(S);
        synth_render_on(S, 0, lead, lead + 1, &(fq_sink_t){ra[0], ra[1], ra[2], ra[3], 0, 0}, N);
        ok = !memcmp(ta, ra, sizeof ta) && !memcmp(mem, after_trk, SYNTH_BYTES) && arena_is(trk_arena[1]) &&
             !memcmp(tail_pool, pool_trk, sizeof pool_trk);
        snprintf(what, sizeof what, "render_trk_matches_range: track %d's synth_render_trk is the range over lead %d%s",
                 t, lead, lead == lead3 ? " (borrowed, Insert 2 ringing)" : "");
        check(what, ok);
    }
    efx_pool_set(0, 0);
}
/* own_state_carries: the voice's own state (synth.c voice_own_t, ownership spec 4) -- frames' note case, set where the
 * note is made, and felt's end, set where it renders -- read through the host's accessors, stands across a second
 * synth_init, as the per-voice arrays it replaced did: synth_init sets the voice's own pointer, its row and meng_was,
 * and nothing else of it (no memset: dsp_hash runs many cases in one process) */
static void own_state_tests(void)
{
    int fin = 1, vi, vf = -1, vh = -1, b;
    char what[200];
    reset();
    wt_track(VM_POLY);                           /* track 0 frames, track 1 felt */
    felt_track(1, 0, VM_POLY);
    synth_note_on(S, 1, 60, 100, 0, 1);
    for (b = 0; b < 4; b++)                      /* (felt renders: its end -1, it sounds on) */
        block(N, &fin);
    synth_note_on(S, 0, 64, 100, 0, 2);          /* (frames' note made, not rendered: its case pending, cold) */
    for (vi = 0; vi < NVOICE; vi++) {
        if (synth_host_voice_engine(S, vi) == EG_FRAMES)
            vf = vi;
        else if (synth_host_voice_engine(S, vi) == EG_HYBRID && synth_sounding(S, vi, vi + 1))
            vh = vi;
    }
    if (vf < 0 || vh < 0) {
        check("own_state_carries: a frames note and a sounding felt voice", 0);
        return;
    }
    {
        const int c0 = synth_host_note_case(vf), h0 = synth_host_hy_end(vh);
        synth_init(S, par);
        snprintf(what, sizeof what, "own_state_carries: frames' case %d -> %d, felt's end %d -> %d across synth_init",
                 c0, synth_host_note_case(vf), h0, synth_host_hy_end(vh));
        check(what, fin && c0 == 1 /* WT_NOTE_COLD */ && h0 == -1 && synth_host_note_case(vf) == c0 && synth_host_hy_end(vh) == h0);
    }
    reset();
}

int main(void)
{
    synth_host_tails = 0;                      /* (the sixteen voices' own rules and releases; the pool's are tail_test.c's) */
    res_base();                                /* the frames tables, as app_init sets them (tests/host/res_base.h) */
    int e, k, t, finite = 1, b;
    float pk;
    char num[16], unit[8];
    static float fp1[N], fp2[N];

    {
        int synth_sizeof(void);
        printf("synth_t: %d of %d bytes\n", synth_sizeof(), SYNTH_BYTES);
    }
    hyb_first_prepare_test();                  /* (before any other prepare: the first fills the table) */
    order_emitted_turned();
    order_runs();
    order_lists_voices();
    order_post_cost();
    render_trk_matches_range();
    /* the parameter tables */
    check("every parameter has info and text", 1);
    for (k = 0; k < NTP; k++) {
        const tp_info_t *i = tp_info(k, EG_HYBRID);
        int v;
        if (!i->name || i->lo > i->hi || i->def < i->lo || i->def > i->hi) {
            printf("    parameter %d\n", k);
            check("parameter info ranges", 0);
            break;
        }
        for (v = i->lo; v <= i->hi; v++)
            tp_text(k, v, EG_HYBRID, num, unit);
    }
    for (e = 0; e < NENGINE; e++)
        for (k = 0; k < 4; k++) {
            const tp_info_t *i = tp_info(TP_E1 + k, e);
            int v;
            if (!i->name[0] && e != EG_DRUMLINE) {
                check("engine knob names", 0);
                break;
            }
            if (i->def < i->lo || i->def > i->hi)
                check("engine knob defaults in range", 0);
            for (v = i->lo; v <= i->hi; v++)
                tp_text(TP_E1 + k, v, e, num, unit);
        }
    tp_text(TP_LSPEED, 3, EG_HYBRID, num, unit);
    check("LFO speed 3 shows 1/4", !strcmp(num, "1/4"));
    tp_text(TP_LSPEED, 0, EG_HYBRID, num, unit);
    check("LFO speed 0 shows 2/1", !strcmp(num, "2/1"));
    tp_text(TP_LSPEED, 8, EG_HYBRID, num, unit);
    check("LFO speed 8 shows 0.1 Hz", !strcmp(num, "0.1") && !strcmp(unit, "Hz"));
    tp_text(TP_LSPEED, 127, EG_HYBRID, num, unit);
    check("LFO speed 127 shows 30.0 Hz", !strcmp(num, "30.0") && !strcmp(unit, "Hz"));
    tp_text(TP_A, 0, EG_HYBRID, num, unit);
    check("attack 0 shows 1 ms", !strcmp(num, "1") && !strcmp(unit, "ms"));
    tp_text(TP_LDEST, LD_FILTER, EG_HYBRID, num, unit);
    check("LFO destination shows the module", !strcmp(num, "filter"));
    tp_text(TP_LDEST, LD_FILTER + LD_FREE, EG_HYBRID, num, unit);
    check("LFO destination's free version", !strcmp(num, "filter free"));
    tp_text(TP_DRUM(2, DP_MODEL), 2, EG_DRUMLINE, num, unit);
    check("drum model text", !strcmp(num, "hat"));
    {
        uint8_t p[NTP];
        sound_default(p, EG_DRUMLINE);
        check("a drum key's knobs take the model's names", !strcmp(tp_info_par(TP_DRUM(4, DP_K3), p)->name, "spread"));
        check("a drum key's default kit", p[TP_DRUM(0, DP_MODEL)] == DM_KICK && p[TP_DRUM(0, DP_VOLUME)] == 76);
        tp_text_par(TP_DRUM(0, DP_VOLUME), 76, p, num, unit);
        check("drum volume 76 is 0 dB", !strcmp(num, "0") && !strcmp(unit, "dB"));
        check("a drum track's filter is dynamic", p[TP_FTYPE] == FT_DYNAMIC && !strcmp(tp_info(TP_CUT, EG_DRUMLINE)->name, "low cut"));
        check("a drum track's envelope is delay / attack / random / length", !strcmp(tp_info(TP_A, EG_DRUMLINE)->name, "delay"));
    }
    {
        uint8_t p[NTP];
        sound_default(p, EG_HYBRID);
        p[TP_PLAYER] = PL_STRUM;
        check("player knob names follow the player", !strcmp(tp_info_par(TP_P1, p)->name, "roll"));
        p[TP_PLAYER] = PL_ARP;
        check("the arp's second page", !strcmp(tp_info_par(TP_AP2, p)->name, "style"));
        tp_text_par(TP_AP2, 1, p, num, unit);
        check("arp style 1 is pedal", !strcmp(num, "pedal"));
        tp_text_par(TP_AP2, 5, p, num, unit);
        check("arp style 5 is swap", !strcmp(num, "swap"));
        tp_text_par(TP_P2, 2, p, num, unit);
        check("arp pattern 2 is bounce", !strcmp(num, "bounce"));
        tp_text_par(TP_P2, 3, p, num, unit);
        check("arp pattern 3 is bounce+", !strcmp(num, "bounce+"));
        {   /* the speed's twelve names, in upstream's order: 1/4D first, each the "1/" note mark of its division */
            static const char *const NM[12] = {"1/4D", "1/4", "1/8D", "1/4T", "1/8", "1/16D", "1/8T", "1/16", "1/16T",
                                               "1/32", "1/32T", "1/64"};
            const tp_info_t *sp = tp_info_par(TP_P1, p);
            int ok = sp->kind == PK_NAMES && sp->hi == NARPSPD - 1 && NARPSPD == 12 && sp->def == ARP_1_16 &&
                     ARP_1_16 == 7 && !strcmp(sp->name, "rate");
            for (int j = 0; j < NARPSPD; j++) {
                char want[8];
                const int d = ARP_DIV[j];
                snprintf(want, sizeof want, "1/%d%c", DIV_NOTE[d], DIV_MARK[d]);
                ok &= !strcmp(sp->names[j], NM[j]) && !strcmp(sp->names[j], want);
            }
            check("the arp's rate is a names knob, twelve of them, 1/4D .. 1/64, each its division's name", ok);
        }
        p[TP_PLAYER] = PL_RAND;
        check("the random knobs follow the player",
              !strcmp(tp_info_par(TP_P1, p)->name, "density") && !strcmp(tp_info_par(TP_AP2, p)->name, "length") &&
                  !strcmp(tp_info_par(TP_P4, p)->name, "oct down") && !strcmp(tp_info_par(TP_RUP, p)->name, "oct up"));
        check("the random octaves: down and up 0..3, 0 by default",
              tp_info_par(TP_P4, p)->lo == 0 && tp_info_par(TP_P4, p)->hi == 3 && tp_info_par(TP_P4, p)->def == 0 &&
                  tp_info_par(TP_RUP, p)->lo == 0 && tp_info_par(TP_RUP, p)->hi == 3 && tp_info_par(TP_RUP, p)->def == 0 &&
                  rand_oct_lo(5) == 3 && rand_oct_hi(-1) == 0);
        p[TP_PLAYER] = PL_ARP;
        check("oct up is the random player's alone", tp_info_par(TP_RUP, p)->hi == 0);
        p[TP_PLAYER] = PL_RAND;
        tp_text_par(TP_P2, 127, p, num, unit);
        check("random 127 is 100 %", !strcmp(num, "100") && !strcmp(unit, "%"));
        tp_text_par(TP_LTYPE, LT_WAVE, p, num, unit);
        check("LFO types: wave", !strcmp(num, "wave"));
        tp_text_par(TP_LTYPE, LT_WOBBLE, p, num, unit);
        check("LFO types: wobble", !strcmp(num, "wobble"));
        tp_text_par(TP_LTYPE, LT_DRIFT, p, num, unit);
        check("LFO types: drift", !strcmp(num, "drift"));
        tp_text_par(TP_LTYPE, LT_PUMP, p, num, unit);
        check("LFO types: pump", !strcmp(num, "pump"));
        p[TP_LTYPE] = LT_WAVE;
        p[TP_LDEST] = LD_FILTER;
        tp_text_par(TP_LX, 0, p, num, unit);
        check("wave LFO: the filter module's knob 0 is cutoff", !strcmp(num, "cutoff"));
        p[TP_LDEST] = LD_SYNTH + LD_FREE;
        tp_text_par(TP_LX, 1, p, num, unit);
        check("wave LFO: the synth module's knobs are the engine's", !strcmp(num, "tone"));
        p[TP_LDEST] = LD_AMP;
        tp_text_par(TP_LX, 1, p, num, unit);
        check("wave LFO: the voice module's knob 1 is pitch", !strcmp(num, "pitch"));
        tp_text_par(TP_LX2, 2, p, num, unit);
        check("wave LFO: shape 2 is ramp", !strcmp(num, "ramp") && !strcmp(tp_info_par(TP_LX2, p)->name, "shape"));
        tp_text_par(TP_LX2, 4, p, num, unit);
        check("wave LFO: shape 4 is random, the shape's top", !strcmp(num, "random") && tp_info_par(TP_LX2, p)->hi == 4);
        /* controls past a module's four (upstream 78bd10d, #52): the synth's, the engine's second page where a mod
         * envelope may move it (menv_target_ok); the filter's, the low cut */
        {
            uint8_t q[NTP];
            int k, hold = -1, keyscale = -1;
            memcpy(q, p, NTP);
            sound_default(q, EG_PM);
            q[TP_LTYPE] = LT_WAVE;
            q[TP_LDEST] = LD_SYNTH;
            check("wave LFO on pm: the synth module's controls go on past four", tp_info_par(TP_LX, q)->hi == 5);
            for (k = 4; k <= tp_info_par(TP_LX, q)->hi; k++) {
                tp_text_par(TP_LX, k, q, num, unit);
                hold = !strcmp(num, "fm hold") ? k : hold;
                keyscale = !strcmp(num, "keyscale") ? k : keyscale;
            }
            check("... pm's fm hold and keyscale (X1, X2), in that order", hold == 4 && keyscale == 5);
            sound_default(q, EG_HYBRID);         /* (a keyed set: its X2 and X4 are read at the note's start, S3) */
            q[TP_LTYPE] = LT_WAVE;
            q[TP_LDEST] = LD_SYNTH;
            tp_text_par(TP_LX, 4, q, num, unit);
            check("wave LFO on a keyed hybrid: stretch and width, not what a note latches", tp_info_par(TP_LX, q)->hi == 5 &&
                                                                                            !strcmp(num, "stretch"));
            q[TP_LDEST] = LD_FILTER;
            tp_text_par(TP_LX, 4, q, num, unit);
            check("wave LFO: the filter module's fifth control is the low cut", tp_info_par(TP_LX, q)->hi == 4 &&
                                                                                !strcmp(num, "low cut"));
            q[TP_LDEST] = LD_ENV;
            check("wave LFO: the envelope module keeps four", tp_info_par(TP_LX, q)->hi == 3);
        }
        p[TP_LTYPE] = LT_PUMP;
        check("pump: source / amount / hold / release", !strcmp(tp_info_par(TP_LSPEED, p)->name, "source")
                                                             && !strcmp(tp_info_par(TP_LDEST, p)->name, "hold")
                                                             && !strcmp(tp_info_par(TP_LX, p)->name, "release"));
        tp_text_par(TP_LSPEED, DUCK_METRO, p, num, unit);
        check("pump source 10 is the metronome (no tape before it)", DUCK_METRO == 10 && !strcmp(num, "metro") &&
                                                                     tp_info_par(TP_LSPEED, p)->hi == DUCK_KICK);
        tp_text_par(TP_LSPEED, DUCK_KICK, p, num, unit);
        check("pump source 11 is every kit's kick, the last", !strcmp(num, "kicks"));
        tp_text_par(TP_LSPEED, 8, p, num, unit);
        check("pump source 8 is the conductor (cond)", !strcmp(num, "cond"));
        p[TP_LTYPE] = LT_WOBBLE;
        check("wobble: vibrato / volume / envelope / shape", !strcmp(tp_info_par(TP_LAMT, p)->name, "vibrato")
                                                               && !strcmp(tp_info_par(TP_LDEST, p)->name, "volume")
                                                               && !strcmp(tp_info_par(TP_LX, p)->name, "envelope")
                                                               && !strcmp(tp_info_par(TP_LX2, p)->name, "shape"));
        tp_text_par(TP_LX2, 2, p, num, unit);
        check("wobble shape 2 is exponential", !strcmp(num, "expo"));
        tp_text_par(TP_LX, 32, p, num, unit);
        check("envelope 32 shows in 50 %", !strcmp(num, "in 50") && !strcmp(unit, "%"));
        tp_text_par(TP_LX, 64, p, num, unit);
        check("envelope 64 shows off", !strcmp(num, "off"));
        p[TP_LTYPE] = LT_DRIFT;
        check("drift: amount is unipolar, envelope on x2", tp_info_par(TP_LAMT, p)->kind == PK_PCT
                                                               && !strcmp(tp_info_par(TP_LX2, p)->name, "envelope"));
    }
    /* a number this firmware does not have (NENGINE and past it): what reads a track's engine number falls back to the
     * hybrid, never to a neighbour (dsp/synth.h EG_OFFERED, tp_info, sound_default) */
    {
        uint8_t p[NTP];
        check("eg_valid(NENGINE) is false: no engine there", !eg_valid(NENGINE) && !eg_synth(NENGINE));
        sound_default(p, NENGINE);
        check("sound_default(NENGINE) is the hybrid's sound", p[TP_ENGINE] == EG_HYBRID);
        check("tp_info(NENGINE's first knob) is the hybrid's", tp_info(TP_E1, NENGINE) == tp_info(TP_E1, EG_HYBRID));
    }
    /* the offered engines' plain defaults (INIT), names and displays: the hybrid (the kit's row is its keys', MIDI's its
     * CCs; the holes hold no engine) */
    {
        static const uint8_t HDEF[4] = {0, 64, 64, 64};          /* the hybrid: the set, as measured */
        static const char *const HKNOB[4] = {"set", "tone", "decay", "damper"};
        uint8_t p[NTP];
        int ok = 1, names = 1;
        sound_default(p, EG_HYBRID);
        names &= !strcmp(EG_NAME[EG_HYBRID], "hybrid");
        for (k = 0; k < 4; k++) {
            if (p[TP_E1 + k] != HDEF[k]) {
                printf("    %s knob %d defaults to %d, not %d\n", EG_NAME[EG_HYBRID], k + 1, p[TP_E1 + k], HDEF[k]);
                ok = 0;
            }
            names &= !strcmp(EG_KNOB[EG_HYBRID][k], HKNOB[k]);
        }
        check("the engines' defaults are their plain sounds", ok);
        check("the engines and their knobs have their names", names && !strcmp(EG_NAME[EG_DRUMLINE], "kit"));
        tp_text(TP_E2, 51, EG_HYBRID, num, unit);
        check("engine knobs show two digits 00..99", !strcmp(num, "40") && !unit[0]);
        tp_text(TP_E2, 0, EG_HYBRID, num, unit);
        check("engine knob 0 shows 00", !strcmp(num, "00"));
    }
    /* the filter and play page texts */
    tp_text(TP_CUT, 0, EG_HYBRID, num, unit);
    check("cutoff 0 shows 50 Hz", !strcmp(num, "50") && !strcmp(unit, "Hz"));
    tp_text(TP_CUT, 127, EG_HYBRID, num, unit);
    check("cutoff 127 shows 20.0 kHz", !strcmp(num, "20.0") && !strcmp(unit, "kHz"));
    tp_text(TP_CUT, 59, EG_HYBRID, num, unit);
    check("cutoff 59 shows about 800Hz", !strcmp(unit, "Hz") && atoi(num) > 780 && atoi(num) < 840);
    {
        static const char *const FN[7] = {"lp24", "ladder", "lp12", "hp12", "bp12", "off", "lp+bp"};
        int ok = NFT == 7;
        for (k = 0; k < NFT && k < 7; k++) {
            tp_text(TP_FTYPE, k, EG_HYBRID, num, unit);
            ok &= !strcmp(num, FN[k]);
        }
        check("filter types: lp24 ladder lp12 hp12 bp12 off lp+bp", ok);
    }
    tp_text(TP_BEND, 0, EG_HYBRID, num, unit);
    check("bend 0 is off", !strcmp(num, "off"));
    tp_text(TP_BEND, 8, EG_HYBRID, num, unit);
    check("bend 8 is an octave", !strcmp(num, "octave") && tp_bend_semi(8) == 12 && tp_bend_semi(5) == 5);
    tp_text(TP_PORTA, 0, EG_HYBRID, num, unit);
    check("portamento 0 is off", !strcmp(num, "off"));
    tp_text(TP_PORTA, 50, EG_HYBRID, num, unit);
    check("portamento shows 0..127", !strcmp(num, "50") && !unit[0]);

    check("some presets, at most 255 (a byte picks one)", NPRESETS > 0 && NPRESETS <= 255);
    {   /* the factory list (tools/gen_presets.py): the engines in order, each from its new-project sound; what each holds and
         * in which order is factory_test's */
        static const struct { const char *name; int engine, n; } first[] = {
            {"grand", EG_HYBRID, 10}, {"e-piano", EG_PM, 12}, {"reed", EG_PULSE, 17}, {"pulse ld", EG_LOFI, 11},
            {"aah pad", EG_VOX, 22}, {"frames", EG_FRAMES, 29}, {"moon", EG_H1, 86}};
        int ok = NPRESETS == 187, at = 0;
        for (int e2 = 0; e2 < (int)(sizeof first / sizeof first[0]); e2++) {
            ok &= at < NPRESETS && !strcmp(PRESETS[at].name, first[e2].name) && preset_first(first[e2].engine) == at;
            at += first[e2].n;
        }
        check("187 factory presets, each engine's from its new-project sound: \"grand\", \"e-piano\", \"reed\", \"pulse ld\", "
              "\"frames\", \"moon\", \"aah pad\"", ok && at == NPRESETS);
    }
    {   /* h1's first twenty-one (tools/presets/h1.py), TIDE's seven, KNOT's eight and PIP's six: each preset's X1 its
         * instrument and its E1..E4 the instrument's knob0 as bytes (FOG stays off X2: the owner's ear; PIP's LEAP and DUO on
         * X2 only: twins) */
        static const char *const H1N[] = {"moon", "sun", "storm", "comet", "abyss", "eclipse", "aurora", "pure", "knot bell",
                                          "glass", "knot organ", "gong", "box", "chime", "void", "pip pulse", "pip stairs",
                                          "pip pwm", "pip triad", "pip wave", "pip noise"};
        int ok = 1, pip = 1, j, k;
        for (j = 0; j < 21; j++) {
            const int x1 = j >= 15 ? H1_PIP : j >= 7 ? H1_KNOT : H1_TIDE;
            const h1_inst_t *in = H1_INST[x1];
            const uint8_t *q = preset_par(H1N[j]);
            ok &= q[TP_ENGINE] == EG_H1 && q[TP_X1] == x1 && q[TP_X2] < in->nalgo && in->algo[q[TP_X2]][0] != '-';
            for (k = 0; k < 4; k++)
                ok &= q[TP_E1 + k] == (in->knob0[k] * 127 + 50) / 100;
            if (x1 == H1_PIP)                     /* (CRUNCH is the Character amount: every PIP preset on crush at 0) */
                pip &= q[TP_CTYPE] == CT_CRUSH && q[TP_CAMT] == 0 && q[TP_CMIX] == 127;
        }
        check("h1's twenty-one: TIDE's seven (moon..aurora), KNOT's eight (pure..void), PIP's six, X1 the instrument, "
              "E1..E4 its knob0", ok);
        check("PIP's presets carry the crush Character at amount 0, so CRUNCH works from each", pip);
        {
            const uint8_t *ec = preset_par("eclipse"), *au = preset_par("aurora");
            check("eclipse is on lp+bp, aurora on lp12 with a wave LFO's sine on the cutoff, free-running",
                  ec[TP_FTYPE] == FT_LPBP && ec[TP_X2] == 2 && au[TP_FTYPE] == FT_LP12 && au[TP_X2] == 3 &&
                      au[TP_LTYPE] == LT_WAVE && au[TP_LSPEED] == 32 && au[TP_LAMT] == 68 &&
                      au[TP_LDEST] == LD_FILTER + LD_FREE && au[TP_LX] == 0 && au[TP_LX2] == 1);
        }
    }
    {   /* (one chip family, one engine: the pulse's "chip" retired for lofi's, 2026-11-21; the ear round's four after
         * the landing's, the same day, and the 1-bit round's one after those; the frames' twenty-nine after lofi's
         * ten, 2026-11-23; lofi's "soft keys" after "sq 50", 2026-12-07) */
        int ok = 1, np = 0, nl = 0, nf = 0, nv = 0, j;
        for (j = 0; j < NPRESETS; j++) {
            np += PRESETS[j].par[TP_ENGINE] == EG_PULSE;
            nl += PRESETS[j].par[TP_ENGINE] == EG_LOFI;
            nf += PRESETS[j].par[TP_ENGINE] == EG_FRAMES;
            nv += PRESETS[j].par[TP_ENGINE] == EG_VOX;
            ok &= strcmp(PRESETS[j].name, "chip") != 0;
        }
        check("the pulse's presets are seventeen (ten, less \"chip\", the bass spike's two, two strings and four chords), lofi's eleven, the frames' "
              "twenty-nine, VOX's twenty-two, and no preset named \"chip\"", ok && np == 17 && nl == 11 && nf == 29 &&
              nv == 22);
    }
    {   /* names: lower case words (a hyphen inside one: e-piano; a digit: arp 8bit), at most 11 characters, each
         * its own */
        int ok = 1, j;
        for (k = 0; k < NPRESETS && ok; k++) {
            const char *n = PRESETS[k].name;
            int len = (int)strlen(n);
            if (len < 1 || len > 11 || n[0] == ' ' || n[len - 1] == ' ' || n[0] == '-' || n[len - 1] == '-')
                ok = 0;
            for (j = 0; j < len; j++)
                if (!((n[j] >= 'a' && n[j] <= 'z') || (n[j] >= '0' && n[j] <= '9') || n[j] == ' ' || n[j] == '-'))
                    ok = 0;
            for (j = 0; j < k; j++)
                if (!strcmp(PRESETS[j].name, n))
                    ok = 0;
            if (!ok)
                printf("    preset %d \"%s\"\n", k, n);
        }
        check("preset names: lower case (a hyphen or a digit inside), <= 11 characters, unique", ok);
    }
    for (e = 0; e < NENGINE; e++) {
        if (!eg_synth(e))
            continue;
        int n = 0;
        for (k = 0; k < NPRESETS; k++)
            n += PRESETS[k].par[TP_ENGINE] == e;
        if (n < 1) {                              /* (the presets by role and genre: as many as each engine earns,
                                                   * and every engine earns one - a voice with no way in is a fault) */
            printf("    engine %s has no presets\n", EG_NAME[e]);
            check("every engine has presets", 0);
        }
        if (n < 1 ? preset_first(e) != -1
                  : (preset_first(e) < 0 || PRESETS[preset_first(e)].par[TP_ENGINE] != e))
            check("preset_first", 0);
        for (k = preset_first(e); k >= 0 && k < preset_first(e) + n; k++)   /* together: PRESETS steps through them */
            if (k >= NPRESETS || PRESETS[k].par[TP_ENGINE] != e) {
                printf("    engine %s's presets are not together\n", EG_NAME[e]);
                check("an engine's presets together", 0);
                break;
            }
    }
    {
        int ok = 1;
        for (k = 0; k < NPRESETS; k++)
            if (preset_role(&PRESETS[k]) >= NRL || preset_role2(&PRESETS[k]) >= NRL ||
                preset_role2(&PRESETS[k]) == preset_role(&PRESETS[k])) {
                printf("    preset %s: role %d, second %d\n", PRESETS[k].name, preset_role(&PRESETS[k]),
                       preset_role2(&PRESETS[k]));
                ok = 0;
            }
        check("every preset has a role, and a second one of its own or none", ok);
    }
    {
        int ok = 1;
        for (k = 0; k < NPRESETS; k++) {
            uint8_t p[NTP];
            int q;
            memcpy(p, PRESETS[k].par, NTP_SOUND);
            memset(p + NTP_SOUND, 0, NTP - NTP_SOUND);
            for (q = 0; q < NTP_SOUND; q++) {
                const tp_info_t *i = tp_info_par(q, p);
                if ((i->hi > i->lo || i->kind == PK_NAMES) && (p[q] < i->lo || p[q] > i->hi)) {
                    printf("    preset %s: parameter %d = %d outside %d..%d\n", PRESETS[k].name, q, p[q], i->lo, i->hi);
                    ok = 0;
                }
            }
        }
        check("every preset value is inside its knob's range", ok);
    }

    /* every engine, default sound */
    reset();
    for (e = 0; e < NENGINE; e++) {
        if (!eg_synth(e))
            continue;
        char what[64];
        sound_default(par[0], e);
        sprintf(what, "engine %s renders a note (default sound)", EG_NAME[e]);
        check(what, note_test(what, 0, &pk, 1));
        printf("    %-10s peak %6.1f dBFS\n", EG_NAME[e], (double)db(pk));
    }
    for (e = 0; e < NENGINE; e++) {
        if (!eg_synth(e))
            continue;          /* and with every filter type, resonance up, knobs at the ends */
        int ft, ok = 1;
        for (ft = 0; ft < NFT; ft++) {
            sound_default(par[0], e);
            par[0][TP_FTYPE] = (uint8_t)ft;
            par[0][TP_RES] = 127;
            par[0][TP_CUT] = (uint8_t)(ft == FT_HP12 ? 30 : 110);   /* a high-pass at 8 kHz would leave nothing */
            par[0][TP_E1] = par[0][TP_E2] = par[0][TP_E3] = par[0][TP_E4] = (uint8_t)(ft & 1 ? 127 : 0);
            ok &= note_test(EG_NAME[e], 0, &pk, 0);   /* some corners are quiet by design */
        }
        check(ok ? "engine with every filter type, knobs at the ends" : EG_NAME[e], ok);
    }
    {   /* the filter types behave as their names say, on a bright sound (the hybrid, its damper off) at a low cutoff */
        float lv[NFT];
        int ft;
        for (ft = 0; ft < NFT; ft++) {
            reset();
            sound_default(par[0], EG_HYBRID);
            par[0][TP_E4] = 0;
            par[0][TP_FTYPE] = (uint8_t)ft;
            par[0][TP_CUT] = 20;
            par[0][TP_RES] = 0;
            synth_note_on(S, 0, 60, 100, 0, 1);
            for (b = 0; b < 30; b++)
                block(N, &finite);
            lv[ft] = block(N, &finite);
        }
        printf("    the sound at cutoff 20: lp24 %.1f ladder %.1f lp12 %.1f hp12 %.1f bp12 %.1f off %.1f dBFS\n",
               (double)db(lv[FT_LP24]), (double)db(lv[FT_LADDER]), (double)db(lv[FT_LP12]), (double)db(lv[FT_HP12]),
               (double)db(lv[FT_BP12]), (double)db(lv[FT_DYNAMIC]));
        check("lp24 is darker than lp12", lv[FT_LP24] < lv[FT_LP12] * 0.8f);
        check("ladder is darker than lp12", lv[FT_LADDER] < lv[FT_LP12] * 0.9f);
        check("off on a synth track is a bypass (louder than any low-pass)", lv[FT_DYNAMIC] > lv[FT_LP12] * 1.5f);
        check("hp12 at a low cutoff keeps most of the sound", lv[FT_HP12] > lv[FT_LP12] * 1.5f);
        check("bp12 passes less than the bypass", lv[FT_BP12] > 0.0f && lv[FT_BP12] < lv[FT_DYNAMIC] * 0.7f);
        check("every filter type stays finite", finite);
        {   /* bp12 is a band: at a high cutoff it drops the sound's low partials (much less than lp12 there) */
            float lp, bp;
            reset();
            sound_default(par[0], EG_HYBRID);
            par[0][TP_E4] = 0;
            par[0][TP_CUT] = 90;
            par[0][TP_RES] = 0;
            par[0][TP_FTYPE] = FT_LP12;
            synth_note_on(S, 0, 48, 100, 0, 1);
            for (b = 0; b < 30; b++)
                block(N, &finite);
            block(N, &finite);
            lp = last_rms;
            par[0][TP_FTYPE] = FT_BP12;
            for (b = 0; b < 30; b++)
                block(N, &finite);
            block(N, &finite);
            bp = last_rms;
            printf("    a bright sound at cutoff 90 (3.5 kHz): lp12 rms %.1f, bp12 rms %.1f dBFS\n", (double)db(lp),
                   (double)db(bp));
            check("bp12 at a high cutoff passes much less than lp12", bp < lp * 0.5f && bp > 0.0f && finite);
        }
        reset();                                 /* the ladder with its feedback at full self-limits */
        sound_default(par[0], EG_HYBRID);
        par[0][TP_FTYPE] = FT_LADDER;
        par[0][TP_RES] = 127;
        par[0][TP_CUT] = 80;
        synth_note_on(S, 0, 48, 127, 0, 1);
        pk = 0.0f;
        for (b = 0; b < 100; b++) {
            float p = block(N, &finite);
            if (p > pk)
                pk = p;
        }
        check("the ladder at full resonance stays finite and inside full scale", finite && pk <= 1.0f);
    }

    /* every preset, each as the firmware plays it: the hybrid's sets found in the region (hyb_bank_hook_set, as app.c and
     * dsp_hash.c set it). Unbound, every hybrid preset but the piano's played the 8 ms exciter, which passed the level
     * floor only on its burst: the violin's slower attack (2026-11-25) faded that burst under it. Unbound again after,
     * the rest of this file as it was */
    {
        int ok = 1, klo = 0, khi = 0;
        float lo = 1.0f, hi = 0.0f;
        hyb_bank_hook_set(instr_find);
        hyb_resolve_all();                         /* (as app_init: the render parses no set) */
        guitar_pick_test();
        guitar_pick_reload_test();
        for (k = 0; k < NPRESETS; k++) {
            load_preset(0, k);
            if (!note_test(PRESETS[k].name, 0, &pk, 1))
                ok = 0;
            if (pk < lo)
                lo = pk, klo = k;
            if (pk > hi)
                hi = pk, khi = k;
        }
        hyb_bank_hook_set(0);
        hyb_instr_forget();
        check("every preset renders a 1 s note: finite, -30..0 dBFS, release ends", ok);
        /* (2026-11-09) a gross-outlier guard, not a levelling check. The presets are levelled by role on integrated
         * loudness (tools/level_presets.py: a room's pads and its stabs sit ~13 LU apart by design), and this measures
         * one 1 s note's peak: the sample stab "dark hit" (-24.7 dBFS) and the lead "lead iii" (-4.7) are 20 dB
         * apart with both at their intended level, where the old 18 dB bound was written for the set before the
         * levelling. 24 dB still catches one that renders as a whisper or a clip. */
        check("no preset's peak runs away from the rest: a stab to a lead, 24 dB", db(hi) - db(lo) < 24.0f);
        printf("    preset peaks %.1f (%s) .. %.1f (%s) dBFS\n", (double)db(lo), PRESETS[klo].name, (double)db(hi),
               PRESETS[khi].name);
    }

    /* a six-note chord of a loud sound (the hybrid at full velocity and volume, its width up: the voices spread across
     * the field) stays finite. What the chord reaches here is the voices' raw sum, which a loud chord is meant to push
     * past full scale: the master's limiter is what meets it, downstream of this */
    reset();
    sound_default(par[0], EG_HYBRID);
    par[0][TP_E4] = 127;                         /* the damper: the strings left to ring */
    par[0][TP_X3] = 127;
    par[0][TP_VOLUME] = 127;
    synth_all_off(S, -1);
    for (k = 0; k < 6; k++)
        synth_note_on(S, 0, 48 + k * 4, 127, 0, (uint32_t)k);
    pk = 0.0f;
    for (b = 0; b < 100; b++) {
        float p = block(N, &finite);
        if (p > pk)
            pk = p;
    }
    printf("    six hybrid notes at full velocity and volume: %.1f dBFS\n", (double)db(pk));
    check("a six-note chord at full volume stays finite", finite);

    /* mono / legato */
    reset();
    sound_default(par[0], EG_HYBRID);
    par[0][TP_VMODE] = VM_MONO;
    par[0][TP_A] = 100;                          /* a slow attack: a retrigger shows as a dip */
    synth_note_on(S, 0, 60, 100, 0, 1);
    for (b = 0; b < 40; b++)
        block(N, &finite);
    check("mono: one voice", synth_voices_used(S) == 1);
    synth_note_on(S, 0, 64, 100, 0, 2);
    check("mono: a second note takes no new voice", synth_voices_used(S) == 1);
    {
        float a = block(N, &finite), c;
        for (b = 0; b < 40; b++)
            c = block(N, &finite);
        check("mono: the new note retriggers (level climbs again)", c > a);
        synth_note_off(S, 0, 2);
        for (b = 0; b < 4; b++)
            block(N, &finite);
        check("mono: releasing the top note returns to the held one", synth_sounding(S, 0, NVOICE));
        synth_note_off(S, 0, 1);
        for (b = 0; b < 400 && synth_sounding(S, 0, NVOICE); b++)
            block(N, &finite);
        check("mono: releasing the last note ends the voice", !synth_sounding(S, 0, NVOICE));
    }
    reset();
    sound_default(par[0], EG_HYBRID);
    par[0][TP_VMODE] = VM_LEGATO;
    par[0][TP_A] = 100;
    synth_note_on(S, 0, 60, 100, 0, 1);
    for (b = 0; b < 100; b++)
        block(N, &finite);
    {
        float before = block(N, &finite), after, mn = 1.0f;
        synth_note_on(S, 0, 67, 100, 0, 2);
        for (b = 0; b < 10; b++) {
            after = block(N, &finite);
            if (after < mn)
                mn = after;
        }
        check("legato: a note on a held note does not retrigger", mn > before * 0.7f && synth_voices_used(S) == 1);
    }

    /* the pool: 16 voices, stealing (the hybrid: its capacity is felt_capacity_test's, and the steal's frame-by-frame
     * rendering is tests/host/synth_pcm.c's) */
    reset();
    for (t = 0; t < NTRK; t++) {
        sound_default(par[t], EG_HYBRID);
        par[t][TP_S] = 127;                      /* (sustained: a held voice sounds throughout) */
    }
    for (k = 0; k < 16; k++)
        synth_note_on(S, k % NTRK, 40 + k, 100, 0, (uint32_t)k);
    check("16 notes: 16 voices", synth_voices_used(S) == 16);
    synth_note_on(S, 0, 90, 100, 0, 100);
    check("a 17th note steals: still 16 voices", synth_voices_used(S) == 16);
    for (b = 0; b < 10; b++)
        block(N, &finite);
    {
        synth_note_off(S, 0, 100);                 /* the stolen voice plays the new note after its fade */
        for (b = 0; b < 2; b++)
            block(N, &finite);
        check("the stolen voice took the new note and stays finite", finite);
    }
    reset();
    for (k = 0; k < 8; k++)
        synth_note_on(S, 0, 40 + k, 100, 0, (uint32_t)k);
    check("a free pool lets one track take eight voices (the share is contention's: contention_test)",
          synth_voices_used(S) == 8);
    synth_limit(S, 4);
    synth_all_off(S, -1);
    for (b = 0; b < 400 && synth_sounding(S, 0, NVOICE); b++)
        block(N, &finite);
    for (k = 0; k < 8; k++)
        synth_note_on(S, k, 40 + k, 100, 0, (uint32_t)k);
    check("synth_limit(4): four voices", synth_voices_used(S) == 4);
    synth_limit(S, NVOICE);

    /* locks override the knob and release */
    reset();
    sound_default(par[0], EG_HYBRID);
    par[0][TP_CUT] = 127;
    par[0][TP_A] = 0;
    par[0][TP_FTYPE] = FT_LP24;
    {
        float open, locked, back;
        synth_note_on(S, 0, 48, 100, 0, 1);
        for (b = 0; b < 20; b++)
            block(N, &finite);
        open = block(N, &finite);
        synth_lock(S, 0, TP_CUT, 10);
        for (b = 0; b < 20; b++)
            block(N, &finite);
        locked = block(N, &finite);
        synth_lock(S, 0, TP_CUT, LOCK_NONE);
        for (b = 0; b < 20; b++)
            block(N, &finite);
        back = block(N, &finite);
        check("a cutoff lock closes the filter (quieter)", locked < open * 0.5f);
        check("LOCK_NONE returns to the knob", back > locked * 1.5f);
    }

    /* the low cut's lock (TP_HPF: the last id, past Insert 2's ten in lock2[]): it is held and read back, and a reset
     * clears it on every track -- the reset runs to NTP_LOCK2, so the eleventh byte is LOCK_NONE and not the 0 the
     * synth's clearing leaves (a lock at 0 is a lock) */
    {
        int t, none = 1;
        reset();
        synth_lock(S, 0, TP_HPF, 50);
        synth_lock(S, 0, TP_I2MIX, 9);
        check("a lock on the low cut is held", synth_lock_value(S, 0, TP_HPF) == 50);
        check("and Insert 2's last lock beside it is its own", synth_lock_value(S, 0, TP_I2MIX) == 9);
        reset();
        for (t = 0; t < NTRK; t++)
            none &= synth_lock_value(S, t, TP_HPF) == -1 && synth_lock_value(S, t, TP_I2X4) == -1;
        check("a reset clears the low cut's lock (and Insert 2's) on every track", none);
    }

    /* the wave LFO moves a parameter */
    reset();
    sound_default(par[0], EG_HYBRID);
    par[0][TP_CUT] = 40;
    par[0][TP_LTYPE] = LT_WAVE;
    par[0][TP_LSPEED] = 60;                      /* a few Hz */
    par[0][TP_LAMT] = 127;
    par[0][TP_LDEST] = LD_FILTER;
    par[0][TP_LX] = 0;
    par[0][TP_LX2] = 1;
    synth_note_on(S, 0, 48, 100, 0, 1);
    {
        float lo, hi;
        swing_lo_hi(40, 172, &finite, &lo, &hi);  /* (no ratio: a block the LFO drove to silence is the deepest
                                                   * swing there is, and a window that never sounded must not pass) */
        check("a wave LFO on the filter's cutoff moves the level", finite && hi > 0.0f && hi > 1.3f * lo);
    }
    /* (a wave LFO on a discrete engine knob - the sampler's mode, one of 0..3 - went with the engine: the one voice
     * engine left is the hybrid, and the LFO reaches its knobs not at all (voice_chunk hands the hybrid's own four
     * raw), so there is no such knob to sweep) */
    {   /* on the pitch: the amp module's knob 1 */
        reset();
        sound_default(par[0], EG_HYBRID);
        par[0][TP_LTYPE] = LT_WAVE;
        par[0][TP_LSPEED] = 40;
        par[0][TP_LAMT] = 127;
        par[0][TP_LDEST] = LD_AMP;
        par[0][TP_LX] = 1;
        par[0][TP_LX2] = 1;
        synth_note_on(S, 0, 48, 100, 0, 1);
        for (b = 0; b < 10; b++)
            block(N, &finite);
        fingerprint(0, fp1);
        par[0][TP_LAMT] = 64;
        fingerprint(0, fp2);
        check("a wave LFO on the pitch changes the sound", differ(fp1, fp2) && finite);
    }
    {   /* regular vs free: a square on the volume, +100 %, from a half-level knob */
        float reg = 0.0f, fre = 0.0f;
        int pass;
        for (pass = 0; pass < 2; pass++) {
            float a, c;
            reset();
            sound_default(par[0], EG_HYBRID);
            par[0][TP_VOLUME] = 64;
            par[0][TP_A] = 0;
            par[0][TP_LTYPE] = LT_WAVE;
            par[0][TP_LSPEED] = 12;              /* slow: 0.13 Hz, a half cycle is about 4 s */
            par[0][TP_LAMT] = 127;
            par[0][TP_LDEST] = (uint8_t)(LD_AMP + (pass ? LD_FREE : 0));
            par[0][TP_LX] = 0;
            par[0][TP_LX2] = 0;                  /* square: +1 for the first half cycle */
            synth_note_on(S, 0, 48, 100, 0, 1);
            for (b = 0; b < 20; b++)
                block(N, &finite);
            a = block(N, &finite);
            synth_note_off(S, 0, 1);
            for (b = 0; b < 172 * 5; b++)        /* 5 s on: the LFO is in its low half now */
                block(N, &finite);
            synth_note_on(S, 0, 48, 100, 0, 2);
            for (b = 0; b < 20; b++)
                block(N, &finite);
            c = block(N, &finite);
            if (pass == 0)
                reg = c / a;
            else
                fre = c / a;
        }
        printf("    second note's level over the first's: regular %.2f, free %.2f\n", (double)reg, (double)fre);
        check("regular: the LFO restarts on a note (the same level)", reg > 0.9f && reg < 1.1f);
        check("free: the LFO runs on (a different level)", fre < 0.6f);
    }
    /* wobble: volume, vibrato, envelope, shapes. A level swing is compared with the same window of a run of this same
     * source and note, the LFO off: the piano's own decay is in both, and a check then shows the modulation, not the
     * decay. Each measurement and its control are separate statements, the measurement first (src_lo_hi renders its own
     * note), and the two are compared cross multiplied (deeper): no ratio divides by a block the modulation drove to
     * silence, and a window that never sounded cannot pass */
    steady_sound(0);
    par[0][TP_LTYPE] = LT_WOBBLE;
    par[0][TP_LSPEED] = 70;
    par[0][TP_LAMT] = 64;
    par[0][TP_LDEST] = 127;
    par[0][TP_LX] = 64;
    synth_note_on(S, 0, 48, 100, 0, 1);
    {
        float lo, hi, clo, chi;
        swing_lo_hi(40, 172, &finite, &lo, &hi);
        src_lo_hi(48, 40, 172, &finite, &clo, &chi);
        printf("    a wobble's volume: blocks %.4f .. %.4f over the source's own %.4f .. %.4f\n", (double)lo, (double)hi,
               (double)clo, (double)chi);
        check("a wobble's volume amount moves the level", finite && deeper(lo, hi, clo, chi, 1.5f));
    }
    {
        int sh, ok = 1;
        for (sh = 0; sh < 5; sh++) {
            float lo, hi, clo, chi;
            steady_sound(0);
            par[0][TP_LTYPE] = LT_WOBBLE;
            par[0][TP_LSPEED] = 70;
            par[0][TP_LAMT] = 64;
            par[0][TP_LDEST] = 127;
            par[0][TP_LX] = 64;
            par[0][TP_LX2] = (uint8_t)sh;
            synth_note_on(S, 0, 48, 100, 0, 1);
            finite = 1;
            swing_lo_hi(40, 172, &finite, &lo, &hi);
            src_lo_hi(48, 40, 172, &finite, &clo, &chi);
            if (!finite || !deeper(lo, hi, clo, chi, 1.3f))
                ok = 0;
        }
        check("every wobble shape moves the level", ok);
    }
    {
        steady_sound(0);
        par[0][TP_LTYPE] = LT_WOBBLE;
        par[0][TP_LSPEED] = 90;
        par[0][TP_LAMT] = 127;                   /* vibrato only */
        par[0][TP_LDEST] = 64;
        synth_note_on(S, 0, 48, 100, 0, 1);
        for (b = 0; b < 10; b++)
            block(N, &finite);
        fingerprint(0, fp1);
        par[0][TP_LAMT] = 64;
        fingerprint(0, fp2);
        check("a wobble's vibrato amount changes the sound", differ(fp1, fp2));
    }
    {
        /* the windows are the *note's* elapsed blocks: swing_lo_hi walks the same render forward, so a control that
         * means "the same stretch of this note" skips what the earlier windows already covered (8 + 20 and 8 + 40
         * before the 172 * 3 of the late one) */
        float e_lo, e_hi, l_lo, l_hi, ce_lo, ce_hi, cl_lo, cl_hi;
        steady_sound(0);
        par[0][TP_LTYPE] = LT_WOBBLE;
        par[0][TP_LSPEED] = 90;
        par[0][TP_LAMT] = 64;
        par[0][TP_LDEST] = 127;
        par[0][TP_LX] = 0;                       /* fade in over 3 s */
        synth_note_on(S, 0, 72, 100, 0, 1);
        finite = 1;
        swing_lo_hi(8, 20, &finite, &e_lo, &e_hi);            /* 0.05 .. 0.16 s */
        swing_lo_hi(172 * 3, 40, &finite, &l_lo, &l_hi);      /* after 3 s: from block 544 of the note */
        src_lo_hi(72, 8, 20, &finite, &ce_lo, &ce_hi);        /* (the source's own, each window's) */
        src_lo_hi(72, 8 + 20 + 172 * 3, 40, &finite, &cl_lo, &cl_hi);
        printf("    wobble fade in: blocks %.4f .. %.4f early (the source's own %.4f .. %.4f), %.4f .. %.4f late (its own"
               " %.4f .. %.4f)\n", (double)e_lo, (double)e_hi, (double)ce_lo, (double)ce_hi, (double)l_lo, (double)l_hi,
               (double)cl_lo, (double)cl_hi);
        check("wobble envelope: fade in (little early, full late)",
              finite && e_hi > 0.0f && !deeper(e_lo, e_hi, ce_lo, ce_hi, 1.1f) && deeper(l_lo, l_hi, cl_lo, cl_hi, 1.5f));
        steady_sound(0);
        par[0][TP_LTYPE] = LT_WOBBLE;
        par[0][TP_LSPEED] = 90;
        par[0][TP_LAMT] = 64;
        par[0][TP_LDEST] = 127;
        par[0][TP_LX] = 80;                      /* fade out over about 2.2 s */
        synth_note_on(S, 0, 72, 100, 0, 1);
        finite = 1;
        swing_lo_hi(8, 40, &finite, &e_lo, &e_hi);
        swing_lo_hi(172 * 3, 40, &finite, &l_lo, &l_hi);      /* from block 564 of the note */
        src_lo_hi(72, 8, 40, &finite, &ce_lo, &ce_hi);
        src_lo_hi(72, 8 + 40 + 172 * 3, 40, &finite, &cl_lo, &cl_hi);
        printf("    wobble fade out: blocks %.4f .. %.4f early (the source's own %.4f .. %.4f), %.4f .. %.4f late (its own"
               " %.4f .. %.4f)\n", (double)e_lo, (double)e_hi, (double)ce_lo, (double)ce_hi, (double)l_lo, (double)l_hi,
               (double)cl_lo, (double)cl_hi);
        check("wobble envelope: fade out (full early, none late)",
              finite && deeper(e_lo, e_hi, ce_lo, ce_hi, 1.5f) && l_hi > 0.0f && !deeper(l_lo, l_hi, cl_lo, cl_hi, 1.1f));
    }
    /* drift: unipolar */
    {
        float quiet, loud;
        steady_sound(0);
        par[0][TP_VOLUME] = 0;
        synth_note_on(S, 0, 48, 100, 0, 1);
        for (b = 0; b < 20; b++)
            block(N, &finite);
        quiet = block(N, &finite);
        par[0][TP_LTYPE] = LT_DRIFT;
        par[0][TP_LSPEED] = 90;
        par[0][TP_LAMT] = 127;
        par[0][TP_LDEST] = LD_AMP + LD_FREE;
        par[0][TP_LX] = 0;
        par[0][TP_LX2] = 64;
        loud = 0.0f;
        for (b = 0; b < 100; b++) {
            float p = block(N, &finite);
            if (p > loud)
                loud = p;
        }
        check("drift: a 100 % amount on a volume of 0 only adds (audible)", quiet < 1e-4f && loud > 0.01f && finite);
        par[0][TP_LAMT] = 0;
        for (b = 0; b < 40; b++)
            block(N, &finite);
        check("drift: amount 0 adds nothing", block(N, &finite) < 1e-4f);
    }
    /* pump: source, hold, release. The source is the hybrid, which decays, so each block is compared with the same
     * block of a run of the same note, the same LFO and the same knob turns but with no duck trigger at all (pump_run) */
    {
        float on[9], off[9];
        pump_run(1, on);
        pump_run(0, off);
        printf("    pump, block for block (pumped / the source's own): %.3f/%.3f %.3f/%.3f %.3f/%.3f %.3f/%.3f %.3f/%.3f %.3f/%.3f\n",
               (double)on[1], (double)off[1], (double)on[2], (double)off[2], (double)on[3], (double)off[3],
               (double)on[4], (double)off[4], (double)on[5], (double)off[5], (double)on[6], (double)off[6]);
        check("a pump trigger from another source does nothing", on[1] > off[1] * 0.9f);
        check("a pump trigger from its source drops the level", on[2] < off[2] * 0.3f);
        check("the pump recovers after its release", on[3] > off[3] * 0.9f);
        check("a long hold keeps the pump down a second later", on[4] < off[4] * 0.3f);
        check("a short release lets go within 50 ms", on[5] > off[5] * 0.9f);
        check("the metronome (source 10) pumps too", on[6] < off[6] * 0.3f);
        check("a pump on kicks leaves a track's hits alone", on[7] > off[7] * 0.8f);
        check("a pump on kicks (source 11) ducks on a kit's kick", on[8] < off[8] * 0.3f);
    }
    /* the LFO on a control past its module's four (upstream 78bd10d, #52): the filter's low cut, and a control of
     * each engine past four; each moves the voice against the same note with the LFO's amount at 0 % (the difference of
     * the two renders against the reference's own energy; upstream's knit noise: ours are hybrid, pm, pulse, lofi,
     * frames: a control that moves the default sound, so not pm's fm hold, which waits for its fm decay, nor pulse's
     * ring, which waits for a stack; the note above C3, where pm's keyscale acts) */
    {
        static const struct { int e, mod, lx; const char *name; } C[] = {
            {EG_HYBRID, LD_FILTER, 4, "low cut"}, {EG_HYBRID, LD_SYNTH, 4, "stretch"}, {EG_PM, LD_SYNTH, 5, "keyscale"},
            {EG_PULSE, LD_SYNTH, 5, "saw"}, {EG_LOFI, LD_SYNTH, 4, "crush"}, {EG_FRAMES, LD_SYNTH, 4, "scan env"}};
        static float ref[200][N];
        char num[24], unit[8];
        for (int c = 0; c < (int)(sizeof C / sizeof C[0]); c++) {
            double d = 0.0, e = 0.0;
            for (int w = 0; w < 2; w++) {
                reset();
                sound_default(par[0], C[c].e);
                par[0][TP_LSPEED] = 40;
                par[0][TP_LAMT] = (uint8_t)(w ? 127 : 64);   /* (the same route, no depth, 64: the reference) */
                par[0][TP_LX2] = 0;              /* square */
                par[0][TP_LTYPE] = LT_WAVE;
                par[0][TP_LDEST] = (uint8_t)(C[c].mod + LD_FREE);
                par[0][TP_LX] = (uint8_t)C[c].lx;
                tp_text_par(TP_LX, C[c].lx, par[0], num, unit);
                synth_note_on(S, 0, 60, 100, 0, 1);
                for (b = 0; b < 200; b++) {
                    block(N, &finite);
                    for (int f = 0; f < N; f++) {
                        if (!w)
                            ref[b][f] = L[f];
                        else {
                            const double x = (double)L[f] - (double)ref[b][f], r = (double)ref[b][f];
                            d += x * x;
                            e += r * r;
                        }
                    }
                }
            }
            printf("    LFO on engine %d's %s: the difference %.1f dB of the note\n", C[c].e, num,
                   10.0 * log10(d / (e > 0.0 ? e : 1e-30) + 1e-30));
            {
                char what[96];
                snprintf(what, sizeof what, "an LFO on engine %d's %s (past four) moves the voice", C[c].e, C[c].name);
                check(what, finite && !strcmp(num, C[c].name) && d > e * 1e-4);
            }
        }
    }
    /* perf: mute, pitch */
    reset();
    sound_default(par[0], EG_HYBRID);
    synth_note_on(S, 0, 48, 100, 0, 1);
    for (b = 0; b < 20; b++)
        block(N, &finite);
    synth_perf(S, 0)->mute = 1;
    for (b = 0; b < 20; b++)
        block(N, &finite);
    check("perf mute silences the track (voices keep running)", block(N, &finite) < 1e-4f && synth_sounding(S, 0, NVOICE));
    synth_perf(S, 0)->mute = 0;

    /* a panned sound differs between the sides, a centred one does not (the hybrid's width places a note; no retained
     * engine makes a stereo voice of its own) */
    reset();
    sound_default(par[0], EG_HYBRID);
    par[0][TP_X3] = 127;                             /* (the width: the note's place across the field) */
    par[0][TP_PAN] = 64;
    synth_note_on(S, 0, 48, 100, 0, 1);
    for (b = 0; b < 20; b++)
        block(N, &finite);
    {
        int i, d = 0;
        block(N, &finite);
        for (i = 0; i < N; i++)
            d |= L[i] != R[i];
        check("the hybrid with width up: the sides differ", d);
        /* and centred: a note begun with the width at 0 is placed at the centre exactly (a pan moved while the voice
         * sounds settles to within a float's rounding, not to the same bits) */
        synth_all_off(S, -1);
        for (b = 0; b < 400 && synth_sounding(S, 0, NVOICE); b++)
            block(N, &finite);
        par[0][TP_X3] = 0;
        synth_note_on(S, 0, 48, 100, 0, 2);
        for (b = 0; b < 20; b++)
            block(N, &finite);
        d = 0;
        block(N, &finite);
        for (i = 0; i < N; i++)
            d |= L[i] != R[i];
        check("the hybrid with width at 0, centred: the sides are the same", !d);
    }

    /* a drumline track takes no synth voice */
    reset();
    sound_default(par[0], EG_DRUMLINE);
    synth_note_on(S, 0, 60, 100, 0, 1);
    check("a drumline track takes no synth voice", synth_voices_used(S) == 0);

    /* splitting by voices and by frames changes nothing. The set-up runs again for each form, and it is deterministic
     * (the notes, the knobs, the LFOs' own generators from `reset`): the state a form starts from is the same word for
     * word, which a copy of SYNTH_BYTES cannot give - the hybrid's per-voice state lives in the extras arena, outside
     * that block, so copying it would compare a fresh voice with one already played */
    {
        static float L2[N], R2[N], S12[N], S22[N];
        static float Lr[N], Rr[N];
        int same = 1, i;
        /* the set-up, in every form: sixteen notes (a tail of LFOs and a steal in flight) */
        reset();
        for (t = 0; t < NTRK; t++) {
            sound_default(par[t], EG_HYBRID);
            par[t][TP_LTYPE] = (uint8_t)(t & 1 ? LT_WOBBLE : LT_WAVE);
            par[t][TP_LDEST] = (uint8_t)(t & 1 ? 100 : LD_FILTER);
            par[t][TP_LAMT] = 100;
            par[t][TP_LSPEED] = 50;
            par[t][TP_LX] = (uint8_t)(t & 1 ? 20 : 0);
            par[t][TP_FTYPE] = (uint8_t)(t % NFT);
            par[t][TP_X3] = (uint8_t)(t * 16);   /* the voices' places in the field */
        }
        for (k = 0; k < 16; k++)
            synth_note_on(S, k % NTRK, 40 + k * 2, 90 + k, 0, (uint32_t)k);
        for (b = 0; b < 10; b++)
            block(N, &finite);
        synth_note_on(S, 0, 100, 100, 0, 77);   /* a steal in flight */
        memset(L, 0, sizeof L);
        memset(R, 0, sizeof R);
        memset(S1, 0, sizeof S1);
        memset(S2, 0, sizeof S2);
        synth_prepare(S, N);
        synth_render(S, 0, NVOICE, L, R, S1, S2, N);      /* A: one range, one block */
        memcpy(Lr, L, sizeof L);
        memcpy(Rr, R, sizeof R);

        reset();
        for (t = 0; t < NTRK; t++) {
            sound_default(par[t], EG_HYBRID);
            par[t][TP_LTYPE] = (uint8_t)(t & 1 ? LT_WOBBLE : LT_WAVE);
            par[t][TP_LDEST] = (uint8_t)(t & 1 ? 100 : LD_FILTER);
            par[t][TP_LAMT] = 100;
            par[t][TP_LSPEED] = 50;
            par[t][TP_LX] = (uint8_t)(t & 1 ? 20 : 0);
            par[t][TP_FTYPE] = (uint8_t)(t % NFT);
            par[t][TP_X3] = (uint8_t)(t * 16);
        }
        for (k = 0; k < 16; k++)
            synth_note_on(S, k % NTRK, 40 + k * 2, 90 + k, 0, (uint32_t)k);
        for (b = 0; b < 10; b++)
            block(N, &finite);
        synth_note_on(S, 0, 100, 100, 0, 77);
        memset(L2, 0, sizeof L2);
        memset(R2, 0, sizeof R2);
        memset(S12, 0, sizeof S12);
        memset(S22, 0, sizeof S22);
        synth_prepare(S, N);
        synth_render(S, 0, 8, L2, R2, S12, S22, N);       /* B: two voice ranges */
        synth_render(S, 8, NVOICE, L2, R2, S12, S22, N);
        for (i = 0; i < N; i++)
            if (L2[i] != Lr[i] || R2[i] != Rr[i])
                same = 0;
        check("voices 0..8 + 8..16 sum bit-identically to 0..16", same);
        /* the other core's half into its own buffers, added after: the same within float rounding */
        reset();
        for (t = 0; t < NTRK; t++) {
            sound_default(par[t], EG_HYBRID);
            par[t][TP_LTYPE] = (uint8_t)(t & 1 ? LT_WOBBLE : LT_WAVE);
            par[t][TP_LDEST] = (uint8_t)(t & 1 ? 100 : LD_FILTER);
            par[t][TP_LAMT] = 100;
            par[t][TP_LSPEED] = 50;
            par[t][TP_LX] = (uint8_t)(t & 1 ? 20 : 0);
            par[t][TP_FTYPE] = (uint8_t)(t % NFT);
            par[t][TP_X3] = (uint8_t)(t * 16);
        }
        for (k = 0; k < 16; k++)
            synth_note_on(S, k % NTRK, 40 + k * 2, 90 + k, 0, (uint32_t)k);
        for (b = 0; b < 10; b++)
            block(N, &finite);
        synth_note_on(S, 0, 100, 100, 0, 77);
        memset(L2, 0, sizeof L2);
        memset(R2, 0, sizeof R2);
        memset(L, 0, sizeof L);
        memset(R, 0, sizeof R);
        synth_prepare(S, N);
        synth_render(S, 8, NVOICE, L2, R2, S12, S22, N);
        synth_render(S, 0, 8, L, R, S12, S22, N);
        same = 1;
        for (i = 0; i < N; i++)
            if (fabs_f(L2[i] + L[i] - Lr[i]) > 1e-6f || fabs_f(R2[i] + R[i] - Rr[i]) > 1e-6f)
                same = 0;
        check("the halves in separate buffers, summed, match within 1e-6", same);
        /* C: 100 + 156 frames */
        reset();
        for (t = 0; t < NTRK; t++) {
            sound_default(par[t], EG_HYBRID);
            par[t][TP_LTYPE] = (uint8_t)(t & 1 ? LT_WOBBLE : LT_WAVE);
            par[t][TP_LDEST] = (uint8_t)(t & 1 ? 100 : LD_FILTER);
            par[t][TP_LAMT] = 100;
            par[t][TP_LSPEED] = 50;
            par[t][TP_LX] = (uint8_t)(t & 1 ? 20 : 0);
            par[t][TP_FTYPE] = (uint8_t)(t % NFT);
            par[t][TP_X3] = (uint8_t)(t * 16);
        }
        for (k = 0; k < 16; k++)
            synth_note_on(S, k % NTRK, 40 + k * 2, 90 + k, 0, (uint32_t)k);
        for (b = 0; b < 10; b++)
            block(N, &finite);
        synth_note_on(S, 0, 100, 100, 0, 77);
        memset(L2, 0, sizeof L2);
        memset(R2, 0, sizeof R2);
        memset(S12, 0, sizeof S12);
        memset(S22, 0, sizeof S22);
        synth_prepare(S, 100);
        synth_render(S, 0, NVOICE, L2, R2, S12, S22, 100);
        synth_prepare(S, 156);
        synth_render(S, 0, NVOICE, L2 + 100, R2 + 100, S12 + 100, S22 + 100, 156);
        same = 1;
        for (i = 0; i < N; i++)
            if (L2[i] != Lr[i] || R2[i] != Rr[i])
                same = 0;
        check("100 + 156 frames render bit-identically to 256", same);
        /* and the two together, with one prepare for both renders */
        reset();
        for (t = 0; t < NTRK; t++) {
            sound_default(par[t], EG_HYBRID);
            par[t][TP_LTYPE] = (uint8_t)(t & 1 ? LT_WOBBLE : LT_WAVE);
            par[t][TP_LDEST] = (uint8_t)(t & 1 ? 100 : LD_FILTER);
            par[t][TP_LAMT] = 100;
            par[t][TP_LSPEED] = 50;
            par[t][TP_LX] = (uint8_t)(t & 1 ? 20 : 0);
            par[t][TP_FTYPE] = (uint8_t)(t % NFT);
            par[t][TP_X3] = (uint8_t)(t * 16);
        }
        for (k = 0; k < 16; k++)
            synth_note_on(S, k % NTRK, 40 + k * 2, 90 + k, 0, (uint32_t)k);
        for (b = 0; b < 10; b++)
            block(N, &finite);
        synth_note_on(S, 0, 100, 100, 0, 77);
        memset(L2, 0, sizeof L2);
        memset(R2, 0, sizeof R2);
        memset(S12, 0, sizeof S12);
        memset(S22, 0, sizeof S22);
        synth_prepare(S, N);
        synth_render(S, 0, 8, L2, R2, S12, S22, 100);
        synth_render(S, 8, NVOICE, L2, R2, S12, S22, 100);
        synth_render(S, 0, 8, L2 + 100, R2 + 100, S12 + 100, S22 + 100, 156);
        synth_render(S, 8, NVOICE, L2 + 100, R2 + 100, S12 + 100, S22 + 100, 156);
        same = 1;
        for (i = 0; i < N; i++)
            if (L2[i] != Lr[i] || R2[i] != Rr[i])
                same = 0;
        check("ranges and frame splits combined, one prepare", same);
    }

    {   /* the shared LFO (GLO's LFO page, the conductor's row): a 4 Hz square on T1's volume swings its level;
         * T2, not routed, moves no more than the fixture itself does (its third pass, the shared LFO off) */
        float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {0.0f, 0.0f, 0.0f};
        char what[128];
        int finite = 1;
        for (int pass = 0; pass < 3; pass++) {
            int t = pass < 2 ? pass : 1;
            steady_sound(t);
            par[NTRK][TP_LTYPE] = pass < 2 ? 1 + GS_SQUARE : LT_OFF;
            par[NTRK][TP_LSPEED] = 96;               /* (free: ~3.4 Hz) */
            par[NTRK][TP_LAMT] = 127;
            par[NTRK][TP_LDEST] = GD_VOL;
            par[NTRK][TP_LX] = 1;                    /* T1 only */
            par[t][TP_A] = 0;                        /* (held flat: only the LFO moves it) */
            par[t][TP_S] = 127;
            par[t][TP_LTYPE] = LT_OFF;
            synth_note_on(S, t, 60, 100, 0, 1);
            for (int b = 0, acc = 0; b < 600; b++) {
                static float e2;                         /* (eight blocks' energy: longer than C4's cycle) */
                block(32, &finite);
                e2 += last_rms * last_rms;
                if (++acc == 8) {
                    float r = sqrtf(e2 / 8.0f);
                    if (b > 100) {
                        lo[pass] = r < lo[pass] ? r : lo[pass];
                        hi[pass] = r > hi[pass] ? r : hi[pass];
                    }
                    e2 = 0.0f;
                    acc = 0;
                }
            }
            synth_note_off(S, t, 1);
        }
        memset(par[NTRK], 0, NTP);
        sprintf(what, "the shared LFO: T1 routed swings %.3f .. %.3f, T2 not %.3f .. %.3f (the source's own %.3f .. %.3f)",
                (double)lo[0], (double)hi[0], (double)lo[1], (double)hi[1], (double)lo[2], (double)hi[2]);
        check(what, finite && lo[0] < hi[0] * 0.3f && lo[1] * hi[2] > hi[1] * lo[2] * 0.85f);   /* (T2: the fixture's own) */
    }
    {   /* held keys are in the mask until release, a ringing tail is not (LOOM 2b0f32c3) */
        uint32_t held[4];
        reset();
        synth_note_on(S, 0, 60, 100, 0, 1);
        synth_note_on(S, 0, 64, 100, 0, 2);
        synth_trk_held(S, 0, held);
        check("held C4 and E4 are in the gated mask", (held[1] & (1u << 28)) && (held[2] & 1u));
        synth_note_off(S, 0, 1);
        synth_trk_held(S, 0, held);
        check("C4 leaves the gated mask at note-off, E4 stays", !(held[1] & (1u << 28)) && (held[2] & 1u));
    }
    char_tests();
    kit_char_tests();
    scope_tests();
    pcost_at_prepare_tests();
    vworst_per_core_tests();
    core_own_static_tests();
    hyb_e1_past_tests();
    mod_tests();
    glfo_rate_tests();
    glfo_release_tests();
    held_set_tests();
    own_pan_tests();
    switch_engine_tests();
    insert2_entry_tests();
    menv_table_tests();
    menv_tests();
    me_early_tests();
    felt_tests();
    seams_test();
    free_capacity_test();
    contention_test();
    seventeenth_note_test();
    mass_steal_test();
    lowered_limit_test();
    engine_reuse_test();
    share_vs_load_test();
    load_line_test();
    fresh_m_test();
    trim_tail_test();
    release_end_test();
    age0_victim_test();
    spike_tests();
    pm_tests();
    retrig_floor_tests();
    retrig_tests();
    quiet_steal_tests();
    t_carry();
    t_carry_common();
    t_carry_vel();
    t_carry_unison();
    t_carry_share();
    t_carry_locks();
    pm_restrike_tests();
    pulse_tests();
    pulse_pad_tests();
    pulse_spread_tests();
    pulse_x_tests();
    pulse_saw_tests();
    pulse_cap_tests();
    lofi_tests();
    lofi_step_tests();
    frames_life_tests();
    frames_scan_tests();
    lfo_random_tests();
    frames_pages_tests();
    lpbp_is_the_mix();
    vox_seam_tests();
    vox_body_tests();
    vox_kind_tests();
    vox_gesture_tests();
    char_split_tests();
    vox_render_tests();
    h1_roster_tests();
    h1_names_tests();
    h1_adapter_tests();
    h1_pip_tests();
    h1_lava_tests();
    h1_turbo_tests();
    h1_koi_tests();
    h1_urchin_tests();
    h1_ink_tests();
    h1_haunt_tests();
    h1_orbit_tests();
    h1_knobs_moved_tests();
    frames_mod_tests();
    frames_mod_exact();
    frames_value_tests();
    {   /* an LFO on an envelope time keeps 127's depth: the range past 127 is the long times by hand (review of 6546b476) */
        int fin = 1, k;
        static const int knob[4] = {0, 1, 3};      /* attack, decay, release (module 1's knobs) */
        int ok = 1;
        for (k = 0; k < 3; k++) {
            reset();
            par[0][TP_LTYPE] = LT_WAVE;
            par[0][TP_LDEST] = LD_ENV;
            par[0][TP_LX] = (uint8_t)knob[k];
            par[0][TP_LAMT] = 127;
            par[0][TP_LSPEED] = 100;
            reset_keep_par();
            synth_note_on(S, 0, 60, 100, 0, 1);
            block(N, &fin);
            ok = ok && fabs_f(synth_host_lscale(S, 0) - 1.0f) < 1e-6f;
        }
        check("an LFO on an envelope time keeps 127's depth (lscale 1.0, not ENV_HI / 127)", ok);
    }
    bench();
    bench_char();

    {   /* a kit's two slots on its pair (landing 8): told from the kit's bytes, run as stages, kept rendering */
        static float kl[N], kr[N], ol[N], orr[N], pl[N], pr[N], k1[N], k2[N];
        uint8_t kp[NTP];
        efx_slot_t *s0, *s1;
        int i, same, ch;
        reset();
        sound_default(kp, EG_DRUMLINE);
        memset(kp + TP_CTYPE, 0, 4);
        kp[TP_CTYPE] = CT_DRIVE;
        kp[TP_CAMT] = 80;
        kp[TP_CTONE] = 64;
        kp[TP_CMIX] = 90;
        kp[TP_I2MIX] = 0;
        synth_kit_set(S, 0, kp, kp);
        s0 = synth_slot(S, 0, 0);
        s1 = synth_slot(S, 0, 1);
        check("kit slots: a drive of mix 90 sets slot 0 to drive and slot 1 to none",
              efx_slot_ef(s0) == EF_DRIVE && efx_slot_ef(s1) == EF_OFF);
        kp[TP_CTYPE] = EF_PHASER;                 /* (landing 3 of 90: Insert 1 holds any effect, a kit's too) */
        synth_kit_set(S, 0, kp, kp);
        check("kit slots: a catalog effect past the character's seven is Insert 1's (a phaser)", efx_slot_ef(s0) == EF_PHASER);
        kp[TP_CTYPE] = NEF;
        synth_kit_set(S, 0, kp, kp);
        check("kit slots: an effect past the catalog reads none", efx_slot_ef(s0) == EF_OFF);
        kp[TP_CTYPE] = CT_DRIVE;
        kp[TP_I2EF] = EF_RING;
        kp[TP_I2K1] = 64;
        kp[TP_I2MIX] = 100;
        synth_kit_set(S, 0, kp, kp);
        check("kit slots: ring is offered on Insert 2 (a stage on the pair), and is no voice entry",
              efx_slot_ef(s1) == EF_RING && !efx_slot_voice(s1));
        kp[TP_I2MIX] = 0;
        synth_kit_set(S, 0, kp, kp);
        check("kit slots: an Insert 2 mix of 0 reads none", efx_slot_ef(s1) == EF_OFF);
        {   /* a still kit's slots are not told again (synth_kit_set's key, kit_in): every byte of the track, in the
             * engine's copy and in the project's, moved alone, for each effect in both inserts -- the slots as told whole.
             * Every id is tried, not the key's own list, so a byte the telling reads and the key leaves out fails here */
            static uint8_t a[2][EFX_SLOT_BYTES], ow[NTP], kq[NTP];
            static const uint8_t none[4] = {0, 0, 0, 0}, some[4] = {9, 8, 7, 6};
            int ef, p, side, bad = -1, w;
            for (ef = 0; ef < NEF && bad < 0; ef++)
                for (p = 0; p < NTP && bad < 0; p++)
                    for (side = 0; side < 2; side++) {
                        memcpy(kq, kp, sizeof kq);
                        kq[TP_CTYPE] = kq[TP_I2EF] = (uint8_t)ef;
                        kq[TP_CMIX] = kq[TP_I2MIX] = 100;
                        memcpy(ow, kq, sizeof ow);
                        synth_kit_set(S, 0, kq, ow);
                        (side ? ow : kq)[p] ^= 1u;
                        synth_kit_set(S, 0, kq, ow);          /* (told by its key) */
                        memcpy(a[0], s0, EFX_SLOT_BYTES);
                        memcpy(a[1], s1, EFX_SLOT_BYTES);
                        *efx_slot_told(s0) = 0;
                        synth_kit_set(S, 0, kq, ow);          /* (told whole) */
                        if (memcmp(a[0], s0, EFX_SLOT_BYTES) || memcmp(a[1], s1, EFX_SLOT_BYTES))
                            bad = p + side * NTP;
                    }
            if (bad >= 0)
                printf("  byte %d of the %s\n", bad % NTP, bad >= NTP ? "project's own" : "engine's copy");
            check("kit slots: a byte moved alone reaches them, whichever it is (synth_kit_set's key is whole)", bad < 0);
            for (w = 0, same = 1; w < 8; w++) {               /* (and another's write is told over) */
                efx_slot_t *x = w & 1 ? s1 : s0;
                synth_kit_set(S, 0, kq, ow);
                memcpy(a[0], s0, EFX_SLOT_BYTES);
                memcpy(a[1], s1, EFX_SLOT_BYTES);
                if (w >> 1 == 0) efx_slot_set(x, efx_slot_ef(x), 0, some);
                else if (w >> 1 == 1) efx_slot_extras(x, some);
                else if (w >> 1 == 2) efx_slot_want(x, EF_OFF, 0);
                else efx_slot_pair(x, 0);
                synth_kit_set(S, 0, kq, ow);
                same &= efx_slot_ef(s0) == efx_slot_ef((efx_slot_t *)(void *)a[0]) && !memcmp(a[0], s0, 16) &&
                        !memcmp(a[1], s1, 16) && efx_slot_is_pair(s0) && efx_slot_is_pair(s1);
            }
            check("kit slots: a slot another caller wrote is told again, its bytes the same", same);
            efx_slot_set(s0, EF_OFF, 0, none);
            efx_slot_set(s1, EF_OFF, 0, none);
        }
        /* the run: slot 0 ring on a steady pair changes it */
        kp[TP_CTYPE] = CT_RING;
        kp[TP_CTONE] = 64;
        kp[TP_CMIX] = 127;
        synth_kit_set(S, 0, kp, kp);
        for (i = 0; i < N; i++)
            kl[i] = kr[i] = 0.4f * (float)sin((double)i * 0.05);
        memcpy(ol, kl, sizeof ol);
        memcpy(orr, kr, sizeof orr);
        for (i = 0; i < 8; i++) {
            memcpy(kl, ol, sizeof kl);
            memcpy(kr, orr, sizeof kr);
            synth_kit_slots(S, 0, kl, kr, 0, N);
        }
        same = 1;
        for (i = 0; i < N; i++)
            same &= kl[i] == ol[i];
        check("kit slots: synth_kit_slots with ring on Insert 1 changes the pair (ring is a stage on a kit)", !same);
        /* the same Insert 1 on a synth track: the bus leaves it to the voices (the existing rule) */
        for (ch = 0; ch < 2; ch++) {
            int b;
            sound_default(par[0], EG_HYBRID);
            par[0][TP_CTYPE] = CT_RING;
            par[0][TP_CAMT] = 64;
            par[0][TP_CTONE] = 64;
            par[0][TP_CMIX] = ch ? 0 : 127;      /* (ch 1: no ring at all, the reference) */
            synth_init(S, par);
            synth_tempo(S, 120.0f);
            if (ch == 0)
                synth_kit_set(S, 0, kp, kp);          /* (a kit's mark on the same slots: the track then becomes a synth) */
            for (b = 0; b < 4; b++) {
                memset(pl, 0, sizeof pl);
                memset(pr, 0, sizeof pr);
                memset(k1, 0, sizeof k1);
                memset(k2, 0, sizeof k2);
                synth_prepare(S, N);
                memcpy(synth_host_bus(S, 0, 0), ol, sizeof ol);
                memcpy(synth_host_bus(S, 0, 1), orr, sizeof orr);
                synth_bus_out(S, 0, 0, &(fq_sink_t){pl, pr, k1, k2, 0, 0}, N);
            }
            if (ch == 0) {
                memcpy(kl, pl, sizeof kl);
                check("kit slots: the mark is cleared on a synth track (Insert 1's ring is a voice entry again)",
                      efx_slot_voice(synth_slot(S, 0, 0)) == 1);
            }
        }
        same = 1;
        for (i = 0; i < N; i++)
            same &= kl[i] == pl[i];
        check("kit slots: synth_bus_out leaves a synth track's ring to its voices (no doubled ring)", same);
        check("kit slots: synth_kit_scratch is the first core's bus pair's left side",
              synth_kit_scratch(S) == synth_host_bus(S, 0, 0));
        reset();
        check("kit slots: synth_kit_ring is 1 while it sounds and 0 with its slots off",
              synth_kit_ring(S, 0, 1, N) == 1 && synth_kit_ring(S, 0, 0, N) == 0);
        {   /* the hold: a slot that is not off keeps the kit rendering 4,410 frames after the last sound, then it stops */
            static int16_t hold_pool[EFX_MAX * EFX_INS_N];
            efx_slot_t *by[EP_TRK0 + 2 * NTRK] = {0};
            const int need = (4410 + N - 1) / N;
            int b, ones = 0;
            reset();
            memset(kp, 0, sizeof kp);
            kp[TP_CTYPE] = CT_DRIVE;
            kp[TP_CAMT] = 80;
            kp[TP_CTONE] = 64;
            kp[TP_CMIX] = 127;
            synth_kit_set(S, 0, kp, kp);
            check("kit hold: sounding 1 answers 1 and arms the hold", synth_kit_ring(S, 0, 1, N) == 1);
            for (b = 0; b < 40 && synth_kit_ring(S, 0, 0, N); b++)
                ones++;
            check("kit hold: with sounding 0 it stays 1 for ceil(4410 / N) blocks, then drops to 0", ones == need);
            check("kit hold: and stays 0 once the hold is spent", synth_kit_ring(S, 0, 0, N) == 0);
            /* a delay turned off while ringing keeps it 1 until its fade is done: an off slot keeps no hold */
            reset();
            efx_pool_set(hold_pool, 66);
            memset(kp, 0, sizeof kp);
            kp[TP_I2EF] = EF_DELAY;
            for (b = 0; b < 3; b++)
                kp[TP_I2K1 + b] = EFX[EF_DELAY].def[b];
            for (b = 0; b < 4; b++)
                kp[TP_I2X1 + b] = EFX[EF_DELAY].xdef[b];
            kp[TP_I2MIX] = 100;
            synth_kit_set(S, 0, kp, kp);
            by[EP_TRACK(0, 1)] = synth_slot(S, 0, 1);
            efx_place(by, EP_TRK0 + 2 * NTRK);
            while (efx_clear_step() > 0)
                ;
            for (b = 0; b < 8; b++) {
                for (i = 0; i < N; i++)
                    kl[i] = kr[i] = 0.3f * (float)sin((double)i * 0.07);
                synth_kit_slots(S, 0, kl, kr, 0, N);
                synth_kit_ring(S, 0, 1, N);
            }
            kp[TP_I2MIX] = 0;                    /* (turned off while it rings) */
            synth_kit_set(S, 0, kp, kp);
            /* the engine's order: the post runs the slots, then asks whether the kit renders the next stretch. The
             * delay's fade is a block's worth of frames, so the kit renders on until the stretch that carries it out
             * (a frozen, awake line is not what keeps it: the fade is), then it stops -- inside the hold, which an off
             * slot does not keep (synth_kit_ring) */
            check("kit hold: a delay turned off while it rings keeps the kit rendering (its fade is still to run)",
                  synth_kit_ring(S, 0, 0, N) == 1);
            for (b = 0; b < 400 && synth_kit_ring(S, 0, 0, N); b++) {
                memset(kl, 0, sizeof kl);
                memset(kr, 0, sizeof kr);
                synth_kit_slots(S, 0, kl, kr, 0, N);
            }
            check("kit hold: and it stops once the fade is done, the hold not run out (an off slot keeps none)",
                  b < 400 && b <= 2);
            /* Insert 1 a fold with a bias (tone 100) before a delay at its defaults, on a kit: a block the kit renders
             * only for its tail (not sounding) runs Insert 2 alone, so the delay reads its input quiet and the kit
             * stops (the fold's DC blocker on the zeros would hold ~1e-9 for ever, the delay awake, the kit
             * rendering every block). In the engine's order: synth_kit_ring for the block, then its slots */
            {
                char what[128];
                float echo = 0.0f;
                reset();
                efx_pool_set(hold_pool, 66);
                memset(kp, 0, sizeof kp);
                kp[TP_CTYPE] = CT_FOLD;
                kp[TP_CAMT] = 70;
                kp[TP_CTONE] = 100;
                kp[TP_CMIX] = 127;
                kp[TP_I2EF] = EF_DELAY;
                for (b = 0; b < 3; b++)
                    kp[TP_I2K1 + b] = EFX[EF_DELAY].def[b];
                for (b = 0; b < 4; b++)
                    kp[TP_I2X1 + b] = EFX[EF_DELAY].xdef[b];
                kp[TP_I2MIX] = 100;
                synth_kit_set(S, 0, kp, kp);
                by[EP_TRACK(0, 0)] = synth_slot(S, 0, 0);
                by[EP_TRACK(0, 1)] = synth_slot(S, 0, 1);
                efx_place(by, EP_TRK0 + 2 * NTRK);
                while (efx_clear_step() > 0)
                    ;
                for (b = 0; b < 8; b++) {
                    synth_kit_ring(S, 0, 1, N);
                    for (i = 0; i < N; i++)
                        kl[i] = kr[i] = 0.3f * (float)sin((double)i * 0.07);
                    synth_kit_slots(S, 0, kl, kr, 0, N);
                }
                for (b = 0; b < 1720 && synth_kit_ring(S, 0, 0, N); b++) {
                    memset(kl, 0, sizeof kl);
                    memset(kr, 0, sizeof kr);
                    synth_kit_slots(S, 0, kl, kr, 0, N);
                    for (i = 0; i < N; i++)
                        echo += kl[i] * kl[i] + kr[i] * kr[i];
                }
                snprintf(what, sizeof what, "kit hold: a fold at tone 100 before a delay -- its echoes sound after the "
                         "last hit (energy %.3g)", (double)echo);
                check(what, echo > 0.0f);
                snprintf(what, sizeof what, "kit hold: and the kit stops rendering within 10 s (%.2f s)",
                         b < 1720 ? (double)(b * N) / 44100.0 : -1.0);
                check(what, b < 1720);
            }
            /* Insert 1 a delay on a kit (landing 3 of 90, option C), Insert 2 off: the tail's blocks run it, so its
             * echoes sound after the last hit, and the kit stops once it is quiet */
            {
                char what[128];
                float echo = 0.0f;
                reset();
                efx_pool_set(hold_pool, 66);
                memset(kp, 0, sizeof kp);
                kp[TP_CTYPE] = EF_DELAY;
                kp[TP_CAMT] = EFX[EF_DELAY].def[0];
                kp[TP_CTONE] = EFX[EF_DELAY].def[1];
                kp[TP_S1K3] = EFX[EF_DELAY].def[2];
                for (b = 0; b < 4; b++)
                    kp[TP_S1X1 + b] = EFX[EF_DELAY].xdef[b];
                kp[TP_CMIX] = 100;
                synth_kit_set(S, 0, kp, kp);
                by[EP_TRACK(0, 0)] = synth_slot(S, 0, 0);
                by[EP_TRACK(0, 1)] = synth_slot(S, 0, 1);
                efx_place(by, EP_TRK0 + 2 * NTRK);
                while (efx_clear_step() > 0)
                    ;
                for (b = 0; b < 8; b++) {
                    synth_kit_ring(S, 0, 1, N);
                    for (i = 0; i < N; i++)
                        kl[i] = kr[i] = 0.3f * (float)sin((double)i * 0.07);
                    synth_kit_slots(S, 0, kl, kr, 0, N);
                }
                for (b = 0; b < 1720 && synth_kit_ring(S, 0, 0, N); b++) {
                    memset(kl, 0, sizeof kl);
                    memset(kr, 0, sizeof kr);
                    synth_kit_slots(S, 0, kl, kr, 0, N);
                    for (i = 0; i < N; i++)
                        echo += kl[i] * kl[i] + kr[i] * kr[i];
                }
                snprintf(what, sizeof what, "kit hold: Insert 1 a delay -- its echoes sound after the last hit "
                         "(energy %.3g)", (double)echo);
                check(what, echo > 0.0f);
                snprintf(what, sizeof what, "kit hold: and the kit stops rendering within 10 s (%.2f s)",
                         b < 1720 ? (double)(b * N) / 44100.0 : -1.0);
                check(what, b < 1720);
            }
        }
    }
    ins2_tail_tests();
    ins1_tail_tests();
    lowcut_tests();
    own_state_tests();
    printf("%s\n", bad ? "SYNTH TESTS FAILED" : "all synth tests passed");
    return bad != 0;
}
