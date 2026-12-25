/* SPDX-License-Identifier: MPL-2.0 */
/* The effects' knobs turned while they play: no clicks (dsp/efx.c's slot runner, dsp/fx.c's kernels). Ported from
 * upstream's tests/host/slew_test.c (fm1-loom origin/main) with this tree's constants, in the two places the sends' five
 * kernels run: a slot's pair, as a track's Insert 2 or the master's slot runs it (efx_slot_run), and a send, through the
 * catalog's runner at a send's place as the engine runs it (efx_slot_run_lag: the wet alone, the block's lag taken back
 * by the kernels' lines). Every effect of the catalog (the reverb in each of its eleven modes) through it: a steady pair
 * (two sines a little apart and some low-passed noise, at about a track's level) and, mid-stream, one of its knobs, its
 * mix, an extra or the effect itself stepped from one value to another (small, half the range, the whole range up and
 * down; the effect from off, to off, from drive). The click: the high-passed energy (above 8 kHz, 24 dB an octave) in
 * 2 ms windows from the step to 40 ms after it, over the largest of the same windows' energy within 150 ms either side
 * in renders that never moved (at the value before, at the value after and, a knob's sweep, at three between; another
 * effect, dry: it passes there; no less than 60 dB under their whole signal): a turn may make what the values it passes
 * make, not more. In dB; the table prints each effect's worst in both places, and the test fails on any above SLEW_DB
 * (6 dB; an SPU reverb's size SPU_DB 25, and a send's plate size SEND_PLATE_DB 10, the cases documented below). Before
 * the glides (upstream, 2026-11-25) a step of the tilt's tilt across its range made +9 dB on a kit, a chorus's depth
 * +22, a send's lofi's bits +59, a slot turned off on a synth track +32; a moving LFO, a warp of a delay's time makes a
 * few dB.
 *
 * Why both places: the five kernels are one code (fx.c: a chorus, a delay, a lofi, a phaser, a reverb) and the slot and
 * the send hand them their numbers by different ways -- the engine's send is a block behind, its lag threaded, and it
 * returns its wet alone -- so a glide proved on a slot alone is not proved where the sends run it (Task 3b's rule, out of
 * the DL_WARP ruling). Both columns are gated: every knob and extra of the five, and the reverb's size in every mode. The
 * send's column is the knobs' and the extras' steps alone; the mix and the effect rows are the slot's (a send's mix is
 * full: it never passes its dry, and an effect changed on a send is the engine's own fade, not a kernel's step).
 *
 * A click of 0.0 dB is also what a control that never reached the effect makes, so every row is checked twice: its
 * click against the limit, and that its steps changed the sound at all (the mean-square difference from the before
 * render: a dead control renders it exactly).
 *   tests/host/slew_test.sh [-v]     (-v: every step's number) */
/* hybrid-region: none -- the slot's pair, no voice and no instrument (tools/lint_hybrid_region.py) */
/* region-base: none -- the slot's pair, no voice rendered: the tables and the piano are not read (tools/lint_hybrid_region.py) */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "efx.h"
#include "synth.h"                 /* the character's params: the slot's bus entries run char_bus */
#include "fastmath.h"
#include "res_fixture.h"           /* plat_res over the region's payload: what synth.c's link asks for */

#define N 256                                  /* the engine's block */
#define NB 360                                 /* blocks a render: 2.09 s -- a step at TB has 1.45 s to come back through
                                                * an effect's own line: a delay's repeats, an echo reverb's first echo at
                                                * x3.4 (~1.25 s), whose decay and damp live on that path */
#define TB 110                                 /* the step's block (0.64 s: the reverbs well filled) */
#define LEN (NB * N)
#define T0 (TB * N)
#define W 88                                   /* the window: 2 ms */
#define HOP 22
#define AFTER (int)(0.040f * 44100.0f)         /* the turn's reach */
#define AROUND (int)(0.150f * 44100.0f)        /* the references' */
#define FLOOR 1e-6                             /* the references' least: -60 dB under the signal (a quiet high end
                                                * makes no step audible below that) */
#ifndef SLEW_DB
#define SLEW_DB 6.0f
#endif

static int16_t pool[EFX_MAX * EFX_INS_N];
static uint8_t slb[EFX_SLOT_BYTES] __attribute__((aligned(8)));
static float sig[2][LEN];                      /* the steady pair */
#define NR 6                                   /* the step's render, then the references: before's, after's and (a
                                                * knob's sweep) three values between */
static float outv[NR][2][LEN];

enum { C_K1, C_K2, C_K3, C_MIX, C_X1, C_X2, C_X3, C_X4, C_EF, NC };
static const char *const C_NAME[NC] = {"k1", "k2", "k3", "mix", "x1", "x2", "x3", "x4", "effect"};

typedef struct { int ef, mode; uint8_t v[NC]; } setting_t;   /* (v[C_EF] unused: ef) */

static void make_signal(void)
{
    uint32_t r = 4242;
    float lp = 0.0f, lq = 0.0f;
    int i;
    for (i = 0; i < LEN; i++) {
        float u = (float)i * (1.0f / 44100.0f), nl, nr;
        r = r * 1664525u + 1013904223u;
        nl = (float)(int32_t)r * (1.0f / 2147483648.0f);
        r = r * 1664525u + 1013904223u;
        nr = (float)(int32_t)r * (1.0f / 2147483648.0f);
        lp += 0.13f * (nl - lp);               /* (~1 kHz) */
        lq += 0.13f * (nr - lq);
        sig[0][i] = 0.3f * fm_sin_turns(u * 220.0f) + 0.15f * fm_sin_turns(u * 331.0f + 0.1f) + 0.06f * lp;
        sig[1][i] = 0.3f * fm_sin_turns(u * 220.0f + 0.05f) + 0.15f * fm_sin_turns(u * 277.0f) + 0.06f * lq;
    }
}
/* the slot's setting into the slot (as the page's: the effect, its mode, its three knobs and the mix, its extras) */
static void slot_put(efx_slot_t *s, const setting_t *p)
{
    uint8_t k[4], x[4];
    int j;
    for (j = 0; j < 3; j++)
        k[j] = p->v[C_K1 + j];
    k[3] = p->v[C_MIX];
    for (j = 0; j < 4; j++)
        x[j] = p->v[C_X1 + j];
    efx_slot_set(s, p->ef, p->mode, k);
    efx_slot_extras(s, x);
}
/* one render of a slot: setting a, then b from block TB (a == b: never moved), into o */
static void render_slot(const setting_t *a, const setting_t *b, float (*o)[LEN]);
/* one render of a send: the same steps through fx.c's own entry, as the engine runs it (fx_set, fx_width, a block of
 * fx_process_lag: mono in, wet out, the lag taken back) */
static void render_send(const setting_t *a, const setting_t *b, float (*o)[LEN]);
/* one render of a kit's pair: the same steps through synth_kit_set (the engine tells a kit's two slots from its bytes once
 * a stretch) and synth_kit_slots, the setting's effect the kit's Insert 1 (the character's ids are the catalog's first
 * eight, in order), its knobs the character's amount, tone and mix */
static void render_kit(const setting_t *a, const setting_t *b, float (*o)[LEN]);
enum { PLACE_SLOT, PLACE_SEND, PLACE_KIT, NPLACE };
static const char *const PL_NAME[NPLACE] = {"slot", "send", "kit"};
static void render(int pl, const setting_t *a, const setting_t *b, float (*o)[LEN])
{
    if (pl == PLACE_SEND)
        render_send(a, b, o);
    else if (pl == PLACE_KIT)
        render_kit(a, b, o);
    else
        render_slot(a, b, o);
}
/* the song's place as the engine feeds it (engine.c song_place, render_sub: efx_song_set before each stretch), from
 * the render's first frame at 120 BPM: the gate's steps (landing 6) move with it, as on the device. Every render starts
 * at place 0, so a step's before and after renders hear the same steps */
#define SONG_INC (120.0f / (15.0f * 44100.0f))
static void song_feed(int at)
{
    float six = (float)at * SONG_INC;
    while (six >= (float)EFX_SONG)
        six -= (float)EFX_SONG;
    efx_song_set(six, SONG_INC);
}
/* one render of a slot: setting a, then b from block TB (a == b: never moved), into o */
static void render_slot(const setting_t *a, const setting_t *b, float (*o)[LEN])
{
    static float L[N], R[N];
    efx_slot_t *s = (efx_slot_t *)(void *)slb;
    int bk, i;
    efx_pool_set(pool, EFX_MAX);               /* (a project load: every run given back, the pool to clear) */
    memset(slb, 0, sizeof slb);
    slot_put(s, a);
    for (bk = 0; bk < NB; bk++) {
        const int at = bk * N;
        if (bk == TB && b != a)
            slot_put(s, b);
        efx_slot_alloc(s, 0);                  /* (the main loop's, each block: the run the effect asks for) */
        while (efx_clear_step() > 0)           /* (and the clear, a slice a call: here, all of it as it comes) */
            ;
        for (i = 0; i < N; i++)
            L[i] = sig[0][at + i], R[i] = sig[1][at + i];
        song_feed(at);
        efx_slot_run(s, L, R, N);
        memcpy(o[0] + at, L, sizeof L);
        memcpy(o[1] + at, R, sizeof R);
    }
}

static uint8_t kit_par[NTRK + 1][NTP];
static _Alignas(16) uint8_t kit_mem[SYNTH_BYTES];
static void kit_put(synth_t *sy, const setting_t *p)
{
    uint8_t kp[NTP] = {0};
    kp[TP_CTYPE] = (uint8_t)p->ef;
    kp[TP_CAMT] = p->v[C_K1];
    kp[TP_CTONE] = p->v[C_K2];
    kp[TP_CMIX] = p->v[C_MIX];
    synth_kit_set(sy, 0, kp, kp);
}
static void render_kit(const setting_t *a, const setting_t *b, float (*o)[LEN])
{
    static float L[N], R[N];
    synth_t *sy = (synth_t *)(void *)kit_mem;
    int bk, i;
    efx_pool_set(pool, EFX_MAX);
    memset(kit_mem, 0, sizeof kit_mem);
    synth_init(sy, kit_par);
    for (bk = 0; bk < NB; bk++) {
        const int at = bk * N;
        kit_put(sy, bk >= TB ? b : a);         /* (once a stretch, from the kit's bytes) */
        for (i = 0; i < N; i++)
            L[i] = sig[0][at + i], R[i] = sig[1][at + i];
        synth_kit_slots(sy, 0, L, R, 0, N);
        memcpy(o[0] + at, L, sizeof L);
        memcpy(o[1] + at, R, sizeof R);
    }
}

/* ---- a send: the catalog's slot at a send's place, as the engine runs it (the engine's C_FX and its fx_job): the
 * place's mix full (a send returns its wet alone), the sends gathered as one signal into both sides (the runner takes a
 * pair: the kernels see its middle), the block's lag taken back by the kernels' lines ---- */
static uint8_t ssb[EFX_SLOT_BYTES] __attribute__((aligned(8)));
/* the setting into the send: the catalog's own (as the page's; a send's mix is full) */
static void send_put(efx_slot_t *s, const setting_t *p)
{
    setting_t q = *p;
    q.v[C_MIX] = 127;
    slot_put(s, &q);
}
static void render_send(const setting_t *a, const setting_t *b, float (*o)[LEN])
{
    static float L[2][N], mono[N];
    efx_slot_t *s = (efx_slot_t *)(void *)ssb;
    int bk, i;
    efx_pool_set(pool, EFX_MAX);               /* (a project load: every run given back, the pool to clear) */
    memset(ssb, 0, sizeof ssb);
    send_put(s, a);
    for (bk = 0; bk < NB; bk++) {
        const int at = bk * N;
        if (bk == TB && b != a)
            send_put(s, b);
        efx_slot_alloc(s, 1);                  /* (the main loop's, each block: a send's run carries its lag) */
        while (efx_clear_step() > 0)
            ;
        for (i = 0; i < N; i++)
            mono[i] = 0.5f * (sig[0][at + i] + sig[1][at + i]);
        song_feed(at);
        efx_send_run_lag(s, mono, L[0], L[1], N);
        memcpy(o[0] + at, L[0], sizeof L[0]);
        memcpy(o[1] + at, L[1], sizeof L[1]);
    }
}

/* the outputs high-passed: a fourth-order Butterworth at 8 kHz (two RBJ sections), both sides -- around the step only
 * (click_db reads [T0 - AROUND, T0 + AROUND + W), the SLEW_WAV dump less), from HP_WARM samples before it: the sections'
 * poles are at 0.70 and 0.30, so what the samples before the warm-up would have left in their state is under a double's
 * last bit long before the span (tests/host/slew_test.sh's SLEW_HP_CHECK=1 compares it with the whole render's) */
#define HP_WARM 2048
#define HP_FROM (T0 - AROUND - HP_WARM)
#define HP_TO (T0 + AROUND + W)
static float hp[NR][2][LEN];
static void high_pass_from(int nref, int from)
{
    static const double Q[2] = {0.54119610, 1.30656296};
    const double w = 2.0 * 3.14159265358979 * 8000.0 / 44100.0, cw = cos(w), sw = sin(w);
    int k, c, q, i;
    for (k = 0; k < nref; k++)
        for (c = 0; c < 2; c++) {
            const float *x = outv[k][c];
            float *y = hp[k][c];
            for (i = from; i < HP_TO; i++)
                y[i] = x[i];
            for (q = 0; q < 2; q++) {
                const double al = sw / (2.0 * Q[q]), a0 = 1.0 + al;
                const double b0 = (1.0 + cw) / 2.0 / a0, b1 = -(1.0 + cw) / a0, a1 = -2.0 * cw / a0, a2 = (1.0 - al) / a0;
                double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
                for (i = from; i < HP_TO; i++) {
                    const double v = (double)y[i], o = b0 * v + b1 * x1 + b0 * x2 - a1 * y1 - a2 * y2;
                    x2 = x1, x1 = v, y2 = y1, y1 = o;
                    y[i] = (float)o;
                }
            }
        }
}
static int hp_check;                           /* SLEW_HP_CHECK=1: every step's span filtered from the render's start too,
                                                * the samples that differ counted (a failure) */
static long hp_diff;
static void high_pass(int nref)
{
    if (hp_check) {
        static float span[NR][2][LEN];
        int k, c, i;
        high_pass_from(nref, 0);
        for (k = 0; k < nref; k++)
            for (c = 0; c < 2; c++)
                memcpy(span[k][c], hp[k][c], sizeof span[k][c]);
        high_pass_from(nref, HP_FROM);
        for (k = 0; k < nref; k++)
            for (c = 0; c < 2; c++)
                for (i = T0 - AROUND; i < HP_TO; i++)   /* (by value: a silent stretch's zero may come out -0) */
                    hp_diff += span[k][c][i] != hp[k][c][i];
        return;
    }
    high_pass_from(nref, HP_FROM);
}
static double win_e(int k, int at)             /* a window's high-passed energy, both sides */
{
    double e = 0.0;
    int c, i;
    for (c = 0; c < 2; c++)
        for (i = at; i < at + W; i++)
            e += (double)hp[k][c][i] * (double)hp[k][c][i];
    return e;
}
/* the step's worst window over the references' largest, dB (and whether anything came out at all) */
static float click_db(int nref)
{
    double worst = 0.0, ref = 1e-12;
    int at, k, c, i;
    high_pass(nref);
    for (at = T0 - AROUND; at <= T0 + AROUND; at += HOP)
        for (k = 1; k < nref; k++) {
            double e = win_e(k, at), r = 0.0;
            for (c = 0; c < 2; c++)              /* (the floor: 60 dB under the signal itself) */
                for (i = at; i < at + W; i++)
                    r += (double)outv[k][c][i] * (double)outv[k][c][i];
            e = e > r * FLOOR ? e : r * FLOOR;
            ref = e > ref ? e : ref;
        }
    for (at = T0 - W / 2; at <= T0 + AFTER; at += HOP) {
        double e = win_e(0, at);
        worst = e > worst ? e : worst;
    }
    return (float)(10.0 * log10(worst / ref + 1e-12));
}

static int verbose;
static const char *mode_name(int ef, int mode)   /* the reverb's type, the phaser's jet and deep ("": none) */
{
    static const char *const PH[3] = {"", "jet", "deep"};
    return ef == EF_REVERB ? RV_NAME[mode] : ef == EF_PHASER && mode > 0 && mode < 3 ? PH[mode] : "";
}
static const char *efn(const setting_t *a, const setting_t *b)   /* a step's effect's name (its mode too) */
{
    static char nm[32];
    const int ef = b->ef ? b->ef : a->ef;
    snprintf(nm, sizeof nm, "%s%s%s", EFX[ef].name, *mode_name(ef, a->mode) ? " " : "", mode_name(ef, a->mode));
    return nm;
}
/* the steps must have changed the sound: a control that never reaches the effect renders the before render exactly,
 * and the click metric cannot tell (0.0 dB is its name for one that never moved). A row's best step's mean-square
 * difference from the before render, over the before render's own energy, must be at least MOVE_FLOOR: -80 dB, under
 * any audible step, above the float rounding of a mix that only glides. The rows whose knob the send also runs carry
 * both places' steps, so the row loop keeps the slot's best (slot_move) apart from the send's, which is measured and
 * not gated there: a slot knob that never reaches the kernel is DEAD whether or not the send's copy of it moves */
#define MOVE_FLOOR 1e-8
static double row_move;                       /* the best step since the last reset, as a share of the before render's
                                               * energy */
static void moved_check(void)
{
    double d = 0.0, e = 1e-12 * (double)LEN;
    int ch, i;
    for (ch = 0; ch < 2; ch++)
        for (i = T0; i < LEN; i++) {
            const double x = (double)outv[0][ch][i] - (double)outv[1][ch][i];
            d += x * x;
            e += (double)outv[1][ch][i] * (double)outv[1][ch][i];
        }
    if (d / e > row_move)
        row_move = d / e;
}
static float step_db(int pl, const setting_t *a, const setting_t *b, const char *what, int c)
{
    int nref = 3, k, ch, i;
    float d;
    render(pl, a, b, outv[0]);
    render(pl, a, a, outv[1]);
    render(pl, b, b, outv[2]);
    if (c == C_EF && a->ef && b->ef) {         /* (another effect: through dry, the old one fading out) */
        setting_t m = *b;
        m.ef = EF_OFF;
        render(pl, &m, &m, outv[nref++]);
    } else if (c >= 0 && c < C_EF)             /* (a knob's sweep passes every value between) */
        for (k = 1; k <= 3; k++) {
            setting_t m = *a;
            m.v[c] = (uint8_t)(a->v[c] + (b->v[c] - a->v[c]) * k / 4);
            render(pl, &m, &m, outv[nref++]);
        }
    for (ch = 0; ch < 2; ch++)                 /* (nothing to hear: no click) */
        for (i = 0; i < LEN; i++)
            if (!(outv[0][ch][i] == outv[0][ch][i]))
                return 99.0f;
    moved_check();
    d = click_db(nref);
    {   /* (SLEW_WAV="slot delay to off": that step's renders around the step, and the step's high-passed, as text) */
        const char *w = getenv("SLEW_WAV");
        char me[80];
        snprintf(me, sizeof me, "%s %s %s", PL_NAME[pl], efn(a, b), what);
        if (w && !strcmp(w, me)) {
            FILE *f = fopen("build/host/slew_dump.txt", "w");
            int kk;
            fprintf(f, "%d\n", nref);
            for (i = T0 - 2000; f && i < T0 + 4000; i++) {
                fprintf(f, "%d", i - T0);
                for (kk = 0; kk < nref; kk++)
                    fprintf(f, " %.7f %.7f", (double)outv[kk][0][i], (double)hp[kk][0][i]);
                fprintf(f, "\n");
            }
            if (f)
                fclose(f);
        }
    }
    if (verbose)
        printf("      %-5s %-18s %-24s %+6.1f dB\n", PL_NAME[pl], efn(a, b), what, (double)d);
    return d;
}

static void defaults(setting_t *s, int ef, int mode)
{
    memset(s, 0, sizeof *s);
    s->ef = ef;
    s->mode = mode;
    for (int j = 0; j < 3; j++)
        s->v[C_K1 + j] = EFX[ef].def[j];
    s->v[C_MIX] = 100;
    for (int j = 0; j < 4; j++)
        s->v[C_X1 + j] = EFX[ef].xdef[j];
    if (ef == EF_REVERB)
        s->v[C_X1] = (uint8_t)mode;
    if (ef == EF_PHASER)                       /* (its STYLE is its mode, landing 6: the allpass, jet, deep) */
        s->v[C_X2] = (uint8_t)mode;
    if (ef == EF_TILT)                         /* (the catalog's tilt is flat at 64: its pivot, its mix and its on/off would
                                                * make no sound; the test's tilt rows use a tilt that does) */
        s->v[C_K2] = 96;
    if (ef == EF_AUTOWAH)                      /* (at the catalog's sense this pair holds the envelope over the sweep's top,
                                                * e * sense >= 1: the filter stays open and its decay never shows; the
                                                * test's autowah rows use the least sense, where the envelope moves the
                                                * cutoff and the decay its release) */
        s->v[C_K1] = 0;
}
static int has(int ef, int c)
{
    if (c <= C_K3)
        return EFX[ef].word[c] != 0;
    if (c == C_MIX)
        return 1;
    if (c <= C_X4)
        return EFX[ef].word[3 + c - C_X1] != 0 && !(ef == EF_REVERB && c == C_X1) &&
               !(ef == EF_PHASER && c == C_X2);   /* (the mode -- the reverb's type, the phaser's style: its own rows) */
    return 1;
}

/* the most a step may make, by place.
 * Both columns are SLEW_DB 6 for every knob and extra: the player's common case. The send's rows read at most 5.7 dB
 * (the lofi's width; the slot's own for it 5.6), and the delay's time and fine 1.4 and 1.4 -- a send's wet-only signal
 * costs them nothing now that fx.c bounds the delay's read (DL_WARP: a step of the time is a slew of the read, not a
 * 26-sample-a-sample drag).
 * A reverb's size is SPU_DB 25 in both columns for the SPU modes: their addresses glide a tick at a time, written at
 * the nearest sample, so a full turn of an echo mode warps its repeats for seconds with a faint jitter, and the
 * console's one echo is a single reflection whose whole turn measured 8.5 dB. Since the SPU gives a tick's two samples
 * in time's order (LOOM 1b7661f0, 2026-12-18) the renders that never moved are cleaner, so the same jitter counts
 * against less: the margin over the still render is larger (an SPU mode's size turn up to +22 dB, was +10; upstream's
 * 30 also had the half-band's cleaner delay and lush).
 * A send's plate size is SEND_PLATE_DB 10: a send returns its wet alone (efx.h), so the click's reference has no dry
 * under it and the metric's floor (60 dB under the signal, click_db) sits under the wet. The same step reads 7.1 at a
 * send, 4.7 at a slot's mix and 7.8 at that slot at full wet, so this is the measurement's floor, not the send's entry.
 * The slot's own plate row stays at 6 -- when Insert 1's and Insert 2's pages arrive (the plan's Tasks 8-9) a slot at
 * full wet returns that case, and the answer there is a slower plate size glide with its own test, not a wider limit
 * (Task 3b's ground) */
#define SPU_DB 25.0f
#define SEND_PLATE_DB 10.0f
/* A send's rat distort is SEND_RAT_DB 8: upstream's make-up (the input's power over the output's, each smoothed 30 ms,
 * RAT_SMOOTH in dsp/efx_ins.c) follows a full turn of the distort up (its gain 1 -> 2001 within the knob's ~10 ms glide)
 * 30 ms late, so the clip's first ~30 ms come at the clean signal's make-up. Unlike the plate's case above, this is not
 * the measurement's floor: it is a real swell, +7.4 dB on a send's wet alone (3.2 at a slot's mix, the dry under it),
 * and audible. It is kept because it is upstream's sound (efx_ins_match holds the kernel to it bit for bit); with the
 * smoothing at 32 frames (a scratch build, landing 4 Task 8) it reads 1.0, a change to upstream's sound this landing
 * does not make. Its other rows stay at 6, and so do the slot's */
#define SEND_RAT_DB 8.0f
static float limit(int pl, int ef, int mode, int c)
{
    if (ef == EF_RAT && c == C_K1 && pl == PLACE_SEND)
        return SEND_RAT_DB;
    if (ef == EF_REVERB && c == C_K1) {
        if (mode == RV_PLATE)
            return pl == PLACE_SEND ? SEND_PLATE_DB : SLEW_DB;
        if (mode != RV_LUSH)
            return SPU_DB;
    }
    return SLEW_DB;
}
/* the rows whose control cannot change the sound at these steps: the console's PSX one echo is a single reflection (its
 * vWALL register is 0), so the reverb's DECAY has nothing to decay; the gate's pattern (landing 6), a list of 24,
 * where every byte the steps take (0, 32, 64, 72, 96, 127) is pattern 0 or past the list, which plays pattern 0 ("all":
 * efx_gate_levels); and the allpass phaser's SYNC (landing 6), which jet and deep alone read (the phaser's STYLE is its
 * mode: its own rows, as the reverb's type). Kept,
 * printed and counted; a row that is not one of these and whose steps all render the before render fails */
static int inert_row(int ef, int mode, int c)
{
    return (ef == EF_REVERB && mode == RV_ECHO_ONE && c == C_K2) || (ef == EF_GATE && c == C_K1) ||
           (ef == EF_PHASER && mode == 0 && c == C_X3);
}
/* the send's column: the sends' five (lofi, phaser, chorus, delay, the reverb in its modes), their knobs and extras.
 * A send's mix is full and an effect changed on a send is the engine's fade, so those two rows are the slot's (the
 * engine never steps them on a send). Every row of the send's column is gated: the entry's glides are efx.c's slot
 * runner's, the same ones the slot's column has */
static int send_row(int ef, int c)
{
    return ef >= EF_LOFI && c != C_MIX && c != C_EF;
}
static int fails;
static int rows;
static int dead_rows;                          /* rows whose steps all changed nothing: a control that never arrived */
static int inert_rows;                     /* rows kept as inert: a control the mode cannot use at all */
static float worst_all;                        /* (worst in either column) */
static float worst_send;                       /* the send's column, and the row that set it */
static float worst_send_lim;
static float worst_send_other;                 /* its rows the slot gates at SLEW_DB (not a reverb's size) */
static int send_rows;
static const char *col(char *b, int n, float v)   /* a row's number, or the place's dash when it does not run there */
{
    if (v <= -90.0f)
        return "        -";
    snprintf(b, (size_t)n, "%9.1f", (double)v);
    return b;
}
/* CLIP (fx.h MS_CLIP; the master, upstream's clip_render): the pair on the melodic group, x 3 so the drive reaches the
 * knee; a from block TB (a == b: never moved). The master's last loop, not a slot's: its own render */
static uint8_t msb[MASTER_BYTES] __attribute__((aligned(8)));
static void clip_render(int a, int b, float (*o)[LEN])
{
    static float L[N], R[N], P1[N], P2[N], S1[N], S2[N];
    master_t *m = (master_t *)msb;
    int bk, i;
    master_init(m);
    master_set(m, MS_CLIP, a);
    for (bk = 0; bk < NB; bk++) {
        const int at = bk * N;
        if (bk == TB && b != a)
            master_set(m, MS_CLIP, b);
        for (i = 0; i < N; i++) {
            P1[i] = P2[i] = 0.0f;
            S1[i] = 3.0f * sig[0][at + i];
            S2[i] = 3.0f * sig[1][at + i];
        }
        master_process(m, P1, P2, S1, S2, L, R, N);
        memcpy(o[0] + at, L, sizeof L);
        memcpy(o[1] + at, R, sizeof R);
    }
}
/* the master filter (fx.h MS_DFILT, MS_MELF, MS_MFILT, MS_FRES: v[0..3]; upstream's mf_render): the pair, half on the drums' group
 * and half on the melodic, through their filters (as the engine runs them: master_group_filter) and the master (the mix's
 * inside it); v from block TB (a == b: never moved) */
static int mf_moved;
static void mf_render(const uint8_t *a, const uint8_t *b, float (*o)[LEN])
{
    static float L[N], R[N], P1[N], P2[N], S1[N], S2[N];
    master_t *m = (master_t *)msb;
    int j, bk, i;
    master_init(m);
    for (j = 0; j < 4; j++)
        master_set(m, MS_DFILT + j, a[j]);
    for (bk = 0; bk < NB; bk++) {
        const int at = bk * N;
        if (bk == TB && b != a)
            for (j = 0; j < 4; j++)
                master_set(m, MS_DFILT + j, b[j]);
        for (i = 0; i < N; i++) {
            P1[i] = S1[i] = 0.5f * sig[0][at + i];
            P2[i] = S2[i] = 0.5f * sig[1][at + i];
        }
        master_filters_block(m, N);
        master_group_filter(m, MF_DRUMS, P1, P2, 0, 0, N);
        master_group_filter(m, MF_MEL, S1, S2, 0, 0, N);
        master_process(m, P1, P2, S1, S2, L, R, N);
        memcpy(o[0] + at, L, sizeof L);
        memcpy(o[1] + at, R, sizeof R);
    }
}
static float mf_step(const uint8_t *a, const uint8_t *b, int c, const char *what)
{
    int nref = 3, k, ch, i;
    float d;
    uint8_t mid[4];
    mf_render(a, b, outv[0]);
    mf_render(a, a, outv[1]);
    mf_render(b, b, outv[2]);
    for (k = 1; k <= 3; k++) {                 /* (a sweep passes every value between) */
        memcpy(mid, a, 4);
        mid[c] = (uint8_t)(a[c] + (b[c] - a[c]) * k / 4);
        mf_render(mid, mid, outv[nref++]);
    }
    for (ch = 0; ch < 2; ch++)
        for (i = 0; i < LEN; i++)
            if (!(outv[0][ch][i] == outv[0][ch][i]))
                return 99.0f;
    d = click_db(nref);
    for (k = T0; k < LEN; k++)                 /* (a dead control renders the before render exactly) */
        mf_moved |= outv[0][0][k] != outv[1][0][k];
    if (verbose)
        printf("      %-8s %-18s %-24s %+6.1f dB\n", "master", "filter", what, (double)d);
    return d;
}
static int clip_moved;
static float clip_step(int a, int b, const char *what)
{
    int nref = 3, k;
    float d;
    clip_render(a, b, outv[0]);
    clip_render(a, a, outv[1]);
    clip_render(b, b, outv[2]);
    for (k = 1; k <= 3; k++)                   /* (a sweep passes every value between) */
        clip_render(a + (b - a) * k / 4, a + (b - a) * k / 4, outv[nref++]);
    d = click_db(nref);
    for (k = T0; k < LEN; k++)                 /* (a dead control renders the before render exactly) */
        clip_moved |= outv[0][0][k] != outv[1][0][k];
    if (verbose)
        printf("      %-8s %-18s %-24s %+6.1f dB\n", "master", "clip", what, (double)d);
    return d;
}
int main(int argc, char **argv)
{
    static const uint8_t ST[4][2] = {{64, 72}, {32, 96}, {0, 127}, {127, 0}};
    static const char *const STN[4] = {"small", "half", "full up", "full down"};
    int ef, mode, c;
    verbose = argc > 1 && !strcmp(argv[1], "-v");
    hp_check = getenv("SLEW_HP_CHECK") != 0;
    make_signal();
    printf("the effects' knobs stepped while they play, a slot's pair and a send's (fails above %+.0f dB: %+.0f an SPU\n"
           "reverb's size and a send's plate size, %+.0f a send's rat distort)\n"
           "      %-18s %-7s %9s %9s\n", (double)SLEW_DB, (double)SPU_DB, (double)SEND_RAT_DB, "", "",
           PL_NAME[PLACE_SLOT], PL_NAME[PLACE_SEND]);
    for (ef = 1; ef < NEF; ef++)
        for (mode = 0; mode < (ef == EF_REVERB ? NRV : ef == EF_PHASER ? 3 : 1); mode++) {
            char en[32];
            snprintf(en, sizeof en, "%s%s%s", EFX[ef].name, *mode_name(ef, mode) ? " " : "", mode_name(ef, mode));
            for (c = 0; c < NC; c++) {
                float w = -99.0f, ws = -99.0f;
                char c1[16], c2[16];
                const char *flag;
                int moved;
                double slot_move = 0.0;                /* (the slot's own steps' best: the send's never stand in for one) */
                if (!has(ef, c))
                    continue;
                row_move = 0.0;
                if (c == C_EF) {                           /* the effect: from off, to off, from another */
                    static const char *const EN[3] = {"from off", "to off", "from drive"};
                    for (int k = 0; k < 3; k++) {
                        setting_t a, b;
                        defaults(&a, ef, mode);
                        b = a;
                        if (k == 0)
                            a.ef = EF_OFF;
                        else if (k == 1)
                            b.ef = EF_OFF;
                        else
                            a.ef = ef == EF_DRIVE ? EF_FOLD : EF_DRIVE;
                        {
                            const float d = step_db(PLACE_SLOT, &a, &b, EN[k], C_EF);
                            w = d > w ? d : w;
                        }
                    }
                    slot_move = row_move;
                } else {
                    for (int k = 0; k < 4; k++) {
                        char what[40];
                        setting_t a, b;
                        defaults(&a, ef, mode);
                        b = a;
                        a.v[c] = ST[k][0];
                        b.v[c] = ST[k][1];
                        snprintf(what, sizeof what, "%s %s", C_NAME[c], STN[k]);
                        row_move = 0.0;                    /* (this step's, the slot's alone: the send's below is not it) */
                        {
                            const float d = step_db(PLACE_SLOT, &a, &b, what, c);
                            w = d > w ? d : w;
                        }
                        slot_move = row_move > slot_move ? row_move : slot_move;
                        if (send_row(ef, c)) {                 /* (the same step at a send's place) */
                            const float d = step_db(PLACE_SEND, &a, &b, what, c);
                            ws = d > ws ? d : ws;
                        }
                    }
                }
                moved = slot_move >= MOVE_FLOOR;           /* (a knob the slot never hands the kernel is DEAD even where
                                                            * the send's copy of it moves) */
                rows++;
                flag = w > limit(PLACE_SLOT, ef, mode, c) || (ws > -90.0f && ws > limit(PLACE_SEND, ef, mode, c))
                           ? "!" : "";
                if (!moved && inert_row(ef, mode, c)) {
                    inert_rows++;
                    printf("  %-18s %-7s %s %s  inert\n", en, C_NAME[c], col(c1, sizeof c1, w), col(c2, sizeof c2, ws));
                } else if (!moved) {                       /* (a control that never reached the effect) */
                    dead_rows++;
                    printf("  %-18s %-7s %s %s  DEAD\n", en, C_NAME[c], col(c1, sizeof c1, w), col(c2, sizeof c2, ws));
                } else {
                    printf("  %-18s %-7s %s %s%s\n", en, C_NAME[c], col(c1, sizeof c1, w), col(c2, sizeof c2, ws), flag);
                    fails += w > limit(PLACE_SLOT, ef, mode, c);
                    worst_all = w > worst_all ? w : worst_all;
                    if (send_row(ef, c) && ws > -90.0f) {  /* (the send's column is gated too) */
                        const float lim = limit(PLACE_SEND, ef, mode, c);
                        fails += ws > lim;
                        worst_all = ws > worst_all ? ws : worst_all;
                        send_rows++;
                        if (ws > worst_send)
                            worst_send = ws, worst_send_lim = lim;
                        if (lim == SLEW_DB && ws > worst_send_other)
                            worst_send_other = ws;
                    }
                }
                fflush(stdout);
            }
        }
    {   /* a kit's pair (landing 8): the character on its two slots, a drive's amount, a tilt's tilt and the mix of each
         * turned across their range in one step each, within SLEW_DB -- the evidence that a kit's character no longer
         * steps (it stepped once a stretch with dl_char, which had no glide) */
        static const struct { int ef, c; const char *what; } KR[4] = {{EF_DRIVE, C_K1, "drive amount"},
            {EF_TILT, C_K2, "tilt tilt"}, {EF_DRIVE, C_MIX, "drive mix"}, {EF_TILT, C_MIX, "tilt mix"}};
        int r, k;
        for (r = 0; r < 4; r++) {
            float w = -99.0f;
            int moved;
            double kit_move = 0.0;
            for (k = 0; k < 4; k++) {
                char what[40];
                setting_t a, b;
                defaults(&a, KR[r].ef, 0);
                b = a;
                a.v[KR[r].c] = ST[k][0];
                b.v[KR[r].c] = ST[k][1];
                snprintf(what, sizeof what, "%s %s", KR[r].what, STN[k]);
                row_move = 0.0;
                {
                    const float d = step_db(PLACE_KIT, &a, &b, what, KR[r].c);
                    w = d > w ? d : w;
                }
                kit_move = row_move > kit_move ? row_move : kit_move;
            }
            moved = kit_move >= MOVE_FLOOR;
            rows++;
            printf("  kit %-18s %+6.1f dB%s\n", KR[r].what, (double)w, !moved ? "  DEAD" : w > SLEW_DB ? " !" : "");
            if (!moved)
                dead_rows++;
            else {
                fails += w > SLEW_DB;
                worst_all = w > worst_all ? w : worst_all;
            }
        }
    }
    {   /* the master filter's four knobs: each filter's cutoff from off, to off, along one side, across the centre, end to end (no
         * resonance, then 90); the resonance (the three on a low-pass at 30, then a high-pass at 100) */
        static const uint8_t CUT[7][2] = {{64, 40}, {40, 64}, {30, 20}, {96, 110}, {20, 100}, {0, 127}, {127, 0}};
        static const char *const CNM[7] = {"from off", "to off", "small", "small up", "across", "full up", "full down"};
        static const uint8_t RESV[3][2] = {{0, 127}, {127, 0}, {32, 96}};
        static const char *const RNM[3] = {"res up", "res down", "res half"};
        static const char *const KNM[4] = {"drums", "melodic", "mix", "res"};
        int k, r;
        for (k = 0; k < 4; k++) {
            float w = -99.0f;
            const int cut = k < 3;
            mf_moved = 0;
            for (r = 0; r < (cut ? 14 : 6); r++) {
                uint8_t a[4] = {64, 64, 64, 0}, b[4];
                char what[40];
                float d;
                if (cut) {
                    a[k] = CUT[r % 7][0];
                    a[3] = r < 7 ? 0 : 90;
                } else {
                    a[0] = a[1] = a[2] = r < 3 ? 30 : 100;
                    a[k] = RESV[r % 3][0];
                }
                memcpy(b, a, 4);
                b[k] = cut ? CUT[r % 7][1] : RESV[r % 3][1];
                snprintf(what, sizeof what, "%s %s%s", KNM[k], cut ? CNM[r % 7] : RNM[r % 3],
                         cut ? (r < 7 ? "" : ", res 90") : (r < 3 ? ", LP" : ", HP"));
                d = mf_step(a, b, k, what);
                w = d > w ? d : w;
            }
            printf("  %-18s %-7s %9.1f%s%s\n", "master filter", KNM[k], (double)w, w > SLEW_DB ? " !" : "",
                   mf_moved ? "" : "  DEAD");
            fails += w > SLEW_DB;
            dead_rows += !mf_moved;
            worst_all = w > worst_all ? w : worst_all;
        }
    }
    {   /* CLIP (Master EQ's KNOB 4): from off, to off, half the range, a small turn */
        float w = -99.0f;
        int k;
        for (k = 0; k < 4; k++) {
            static const uint8_t CS[4][2] = {{0, 127}, {127, 0}, {32, 96}, {64, 72}};
            static const char *const CN[4] = {"from off", "to off", "half", "small"};
            const float d = clip_step(CS[k][0], CS[k][1], CN[k]);
            w = d > w ? d : w;
        }
        printf("  %-18s %-7s %9.1f%s%s\n", "master", "clip", (double)w, w > SLEW_DB ? " !" : "",
               clip_moved ? "" : "  DEAD");
        fails += w > SLEW_DB;
        dead_rows += !clip_moved;
        worst_all = w > worst_all ? w : worst_all;
    }
    printf("worst %+.1f dB (both columns gated at %+.0f; a reverb's size %+.0f, a send's plate %+.0f, a send's rat\n"
           "distort %+.0f);\n"
           "%d over their limit\n", (double)worst_all, (double)SLEW_DB, (double)SPU_DB, (double)SEND_PLATE_DB,
           (double)SEND_RAT_DB, fails);
    printf("send: %d rows gated; its worst %+.1f dB (%+.1f under its %+.0f); its rows at %+.0f, at most %+.1f dB\n",
           send_rows, (double)worst_send, (double)(worst_send_lim - worst_send), (double)worst_send_lim,
           (double)SLEW_DB, (double)worst_send_other);
    if (inert_rows)
        printf("inert: %d of %d rows (a control the mode cannot use: PSX one echo's vWALL is 0, its DECAY has nothing to\n"
               "       decay; the gate's pattern at these steps' bytes is pattern 0 every time; the allpass\n"
               "       phaser's SYNC, which jet and deep alone read)\n", inert_rows, rows);
    if (hp_check)
        printf("high-pass check: %ld samples of the steps' spans differ from the whole render's\n", hp_diff);
    if (dead_rows)
        printf("dead rows: %d (a row of steps that all render the before render: the control never reached the effect)\n",
               dead_rows);
    return fails || dead_rows || hp_diff ? 1 : 0;
}
