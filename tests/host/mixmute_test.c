/* SPDX-License-Identifier: MPL-2.0 */
/* The Mix page's audio mutes in the DSP (engine.h engine_amix; synth.h perf_t mute bits, drumline_amute), ported from
 * upstream's tests/host/mixmute_test.c (fm1-loom f7c62c3) to this tree's bus. A synth track (a held, mellow note, its
 * sends up) on its voices alone and on its bus with an Insert 1 drive (voice_render / synth_bus_out, the engine's
 * path: synth_render_on), set from on to muted (bit 0: its dry and its sends silent after the fade), to wet only
 * (bit 1: its dry silent, its sends as they were) and back on (its dry back, as it was). Each change without a click:
 * the high-passed energy (above 8 kHz, 24 dB an octave) in 2 ms windows from the change to 40 ms after it, over the
 * largest of the same windows in the render that never changed (+-150 ms), no more than SLEW_DB (6 dB), as
 * tests/host/slew_test.c measures a knob's turn.
 *   - the USB tap of a wet track carries the unfaded pair (the wet loop takes the faded part off `was`), and so does
 *     the track meter;
 *   - a kit's key muted (drumline_amute: that key's output and sends silent, the other key's as if it played alone), a
 *     key hit while muted silent from its start, and the kick tap (what rumble on a kit hears) of a muted kick key
 *     silent too -- ours on purpose, upstream's tap ignores the mute (spec 5, 55);
 *   - the tails (landing 4's and 8's): a muted synth track's Insert 2 delay rings on after the mute; so does a muted
 *     kit's, its keys silent from the fade on (the mixer's mute on a kit mutes all eleven keys
 *     before the slots, drumline_amute with every key, so the slots ring out -- app/engine.c composes that mask in
 *     the loop that tells a kit its slots, which no host program reaches; the case here is the mask with all keys
 *     and synth_kit_slots, the two things it is made of); a wet synth track's Insert 2 tail, past its last voice,
 *     reaches the sends and not the dry.
 *   tests/host/mixmute_test.sh */
/* region sets: the hybrid is not played here (PM, a kit's synthesised keys); the base is res_base() */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "synth.h"
#include "efx.h"
#include "drumline.h"
#include "fastmath.h"
#include "instruments.h"                       /* instr_find */
#include "res_fixture.h"                       /* plat_res over the region's payload */
#include "res_base.h"                          /* res_base(): the frames wavetables, from the region */

#define N 256                                  /* the engine's block (SYN_BUS) */
#define NB 200
#define TB 70                                  /* the change's block (0.41 s) */
#define LEN (NB * N)
#define T0 (TB * N)
#define W 88                                   /* 2 ms */
#define HOP 22
#define AFTER (int)(0.040f * 44100.0f)
#define AROUND (int)(0.150f * 44100.0f)
#define SETTLE (int)(0.030f * 44100.0f)        /* the fade's end, well past (~5 ms) */
#define SLEW_DB 6.0f

static int bad;
static void check(const char *what, int ok)
{
    printf("%-100s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

static uint8_t par[NTRK + 1][NTP];
static _Alignas(16) uint8_t smem[SYNTH_BYTES];
static synth_t *S = (synth_t *)smem;
static uint8_t dbuf[DRUMLINE_BYTES] __attribute__((aligned(8)));
static drumline_t *DL = (drumline_t *)dbuf;
static int16_t pool[EFX_MAX * EFX_INS_N];
enum { O_L, O_R, O_S1, O_S2, O_K, O_PL, NO };  /* K: the kick feed; PL: a kit's pair before its slots */
static float out[3][NO][LEN];                  /* the change's render, the never-changed one, the after's */

/* the engine's claims at a block's start: the slots placed in the pool */
static void claims(void)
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

static void insert2_delay(uint8_t *p)          /* Insert 2: a delay at 1/8, repeats 100, mix 100 */
{
    for (int k = 0; k < 3; k++)
        p[TP_I2K1 + k] = EFX[EF_DELAY].def[k];
    for (int k = 0; k < 4; k++)
        p[TP_I2X1 + k] = EFX[EF_DELAY].xdef[k];
    p[TP_I2EF] = EF_DELAY;
    p[TP_I2MODE] = 0;
    p[TP_I2K1] = 83;
    p[TP_I2K2] = 100;
    p[TP_I2MIX] = 100;
}

static void synth_par(int slot, int ins2)
{
    for (int t = 0; t <= NTRK; t++)
        memset(par[t], 0, NTP);
    for (int t = 0; t < NTRK; t++)
        sound_default(par[t], EG_PM);
    par[0][TP_A] = 0;
    par[0][TP_S] = 127;
    par[0][TP_CUT] = 50;                       /* (a mellow note: a click is not hidden in its edges) */
    par[0][TP_RES] = 0;
    par[0][TP_SEND1] = 100;
    par[0][TP_SEND2] = 60;
    if (slot) {                                /* (on its bus: Insert 1 a drive) */
        par[0][TP_CTYPE] = CT_DRIVE;
        par[0][TP_CAMT] = 70;
        par[0][TP_CTONE] = 60;
        par[0][TP_CMIX] = 127;
    }
    if (ins2) {
        par[0][TP_R] = 0;                      /* (the shortest release: the voice ends at its note-off) */
        insert2_delay(par[0]);
    }
}

static synth_tap_t tap_keep;
static int16_t tapbuf[N * NTRK];
static float tapout[LEN];                      /* the track's tap sample, a case's blocks end to end */
static float peak_end;                         /* the meter at the last block */

/* a synth track: mute bits before from the start, after from block TB. off: the note ends at TB (the tails);
 * tap: the USB tap on, into tapout */
static int rs_q;                               /* render_synth's group sinks: 0 float, else integer at Q(32-q).q (the
                                                * pair and the sends), settled each block as the engine's */
static int rs_flags;                           /* any fq flag the integer render set (fq_flag_take, each block) */
static void render_synth(int slot, int before, int after, int ins2, int off, int tap, float (*o)[LEN])
{
    static float L[N], R[N], S1[N], S2[N];
    synth_par(slot, ins2);
    efx_pool_set(pool, 66);
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    synth_note_on(S, 0, 57, 100, 0, 1);
    if (tap) {
        synth_tap[0] = (synth_tap_t){tapbuf, tapbuf, N, NTRK, 32767.0f};
        memset(tapout, 0, sizeof tapout);
    }
    for (int bk = 0; bk < NB; bk++) {
        if (off && bk == TB)
            synth_note_off(S, 0, 1);
        synth_perf(S, 0)->mute = (uint8_t)(bk < TB ? before : after);
        memset(L, 0, sizeof L);
        memset(R, 0, sizeof R);
        memset(S1, 0, sizeof S1);
        memset(S2, 0, sizeof S2);
        if (tap)
            memset(tapbuf, 0, sizeof tapbuf);
        claims();
        synth_prepare(S, N);
        synth_render_on(S, 0, 0, NVOICE, &(fq_sink_t){L, R, S1, S2, (uint8_t)rs_q, (uint8_t)rs_q}, N);
        if (rs_q) {
            fq_settle(L, rs_q, N);
            fq_settle(R, rs_q, N);
            fq_settle(S1, rs_q, N);
            fq_settle(S2, rs_q, N);
            rs_flags |= fq_flag_take();
        }
        memcpy(o[O_L] + bk * N, L, sizeof L);
        memcpy(o[O_R] + bk * N, R, sizeof R);
        memcpy(o[O_S1] + bk * N, S1, sizeof S1);
        memcpy(o[O_S2] + bk * N, S2, sizeof S2);
        if (tap)
            for (int i = 0; i < N; i++)
                tapout[bk * N + i] = (float)tapbuf[i * NTRK];
    }
    peak_end = (float)synth_peak[0];
    synth_tap[0] = tap_keep;
}

/* a kit: keys 1 and 2 (keys) hit just before the change, the keys muted at the mixer from block TB (after). ins2: a delay
 * on its Insert 2, the engine's order a block (synth_kit_ring, the keys, synth_kit_slots) */
static void render_kit(int keys, int after, int ins2, float (*o)[LEN])
{
    static float L[N], R[N], S1[N], S2[N], K[N];
    memset(par[0], 0, NTP);
    for (int s = 0; s < DL_NSOUND; s++)
        for (int k = 0; k < DP_N; k++)
            par[0][TP_DRUM(s, k)] = DL_DEFAULT_KIT[s][k];
    dfe_defaults(par[0]);
    par[0][TP_R] = 64;
    par[0][TP_ENGINE] = EG_DRUMLINE;
    for (int s = 0; s < 2; s++) {              /* (two long, plain models: a kick and a tom) */
        const int m = s ? DM_TOM : DM_KICK;
        par[0][TP_DRUM(s, DP_MODEL)] = (uint8_t)m;
        for (int k = 0; k < 4; k++) {
            par[0][TP_DRUM(s, DP_K1 + k)] = DM_DEFAULT[m][k];
            par[0][TP_DRUMX(s, k)] = DM_DEFAULT2[m][k];
        }
        par[0][TP_DRUM(s, DP_SEND1)] = 64;
        par[0][TP_DRUM(s, DP_SEND2)] = 32;
    }
    if (ins2)
        insert2_delay(par[0]);
    efx_pool_set(pool, 66);
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    drumline_init(DL, par[0]);
    for (int bk = 0; bk < NB; bk++) {
        int ring;
        if (bk == TB - 6)                      /* (35 ms before the change: both ringing) */
            for (int s = 0; s < 2; s++)
                if (keys >> s & 1)
                    drumline_hit(DL, s, 127, 0, 0, 0);
        drumline_amute(DL, (uint32_t)(bk < TB ? 0 : after));
        memset(L, 0, sizeof L);
        memset(R, 0, sizeof R);
        memset(S1, 0, sizeof S1);
        memset(S2, 0, sizeof S2);
        memset(K, 0, sizeof K);
        synth_kit_set(S, 0, par[0], par[0]);             /* (the engine's, once a stretch) */
        claims();
        ring = synth_kit_ring(S, 0, drumline_sounding(DL), N);
        drumline_render(DL, L, R, S1, S2, K, N);
        memcpy(o[O_PL] + bk * N, L, sizeof L);
        if (ring)
            synth_kit_slots(S, 0, L, R, 0, N);
        memcpy(o[O_L] + bk * N, L, sizeof L);
        memcpy(o[O_R] + bk * N, R, sizeof R);
        memcpy(o[O_S1] + bk * N, S1, sizeof S1);
        memcpy(o[O_S2] + bk * N, S2, sizeof S2);
        memcpy(o[O_K] + bk * N, K, sizeof K);
    }
}

static double rms(const float *x, int a, int b)
{
    double e = 0.0;
    for (int i = a; i < b; i++)
        e += (double)x[i] * (double)x[i];
    return sqrt(e / (double)(b - a));
}
static double db(double x) { return 20.0 * log10(x + 1e-30); }

/* the high-passed energy (8 kHz, fourth order) of the pair (c0, c0 + 1) in each 2 ms window */
static float hp[3][2][LEN];
static void high_pass(int k, int c0)
{
    static const double Q[2] = {0.54119610, 1.30656296};
    const double w = 2.0 * 3.14159265358979 * 8000.0 / 44100.0, cw = cos(w), sw = sin(w);
    for (int c = 0; c < 2; c++) {
        float *y = hp[k][c];
        memcpy(y, out[k][c0 + c], sizeof hp[k][c]);
        for (int q = 0; q < 2; q++) {
            const double al = sw / (2.0 * Q[q]), a0 = 1.0 + al;
            const double b0 = (1.0 + cw) / 2.0 / a0, b1 = -(1.0 + cw) / a0, a1 = -2.0 * cw / a0, a2 = (1.0 - al) / a0;
            double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
            for (int i = 0; i < LEN; i++) {
                const double v = (double)y[i], o = b0 * v + b1 * x1 + b0 * x2 - a1 * y1 - a2 * y2;
                x2 = x1, x1 = v, y2 = y1, y1 = o;
                y[i] = (float)o;
            }
        }
    }
}
static double win_e(int k, int at)
{
    double e = 0.0;
    for (int c = 0; c < 2; c++)
        for (int i = at; i < at + W; i++)
            e += (double)hp[k][c][i] * (double)hp[k][c][i];
    return e;
}
/* the change's worst window over the never-changed render's largest (and the after's), dB; c0: the dry pair (O_L)
 * or the sends (O_S1) */
static float click_db(int c0)
{
    double worst = 0.0, ref = 0.0, sig = 0.0;
    for (int k = 0; k < 3; k++)
        high_pass(k, c0);
    for (int at = T0 - AROUND; at <= T0 + AROUND; at += HOP)
        for (int k = 1; k < 3; k++) {
            double e = win_e(k, at);
            ref = e > ref ? e : ref;
        }
    for (int c = 0; c < 2; c++)                  /* (a floor: 60 dB under the never-changed signal itself) */
        for (int i = T0 - AROUND; i < T0 + AROUND; i++)
            sig += (double)out[1][c0 + c][i] * (double)out[1][c0 + c][i];
    sig *= (double)W / (double)(2 * AROUND);
    ref = ref > sig * 1e-6 ? ref : sig * 1e-6;
    for (int at = T0 - W / 2; at <= T0 + AFTER; at += HOP) {
        double e = win_e(0, at);
        worst = e > worst ? e : worst;
    }
    return (float)(10.0 * log10(worst / ref + 1e-12));
}

/* a note struck on a track that sat idle (landing 7b's final review): the mute bits early until block 8, late from it, the note
 * on at block 10, so the idle stretches between have moved the track to its target (an idle track's wet only has no bus_out_any
 * call to move it) */
static void render_idle(int slot, int early, int late, float (*o)[LEN])
{
    static float L[N], R[N], S1[N], S2[N];
    synth_par(slot, 0);
    efx_pool_set(pool, 66);
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    for (int bk = 0; bk < 40; bk++) {
        if (bk == 10)
            synth_note_on(S, 0, 57, 100, 0, 1);
        synth_perf(S, 0)->mute = (uint8_t)(bk < 8 ? early : late);
        memset(L, 0, sizeof L);
        memset(R, 0, sizeof R);
        memset(S1, 0, sizeof S1);
        memset(S2, 0, sizeof S2);
        claims();
        synth_prepare(S, N);
        synth_render_on(S, 0, 0, NVOICE, &(fq_sink_t){L, R, S1, S2, 0, 0}, N);
        memcpy(o[O_L] + bk * N, L, sizeof L);
        memcpy(o[O_R] + bk * N, R, sizeof R);
        memcpy(o[O_S1] + bk * N, S1, sizeof S1);
    }
}

static void idle_case(int slot)
{
    char t[160];
    const char *where = slot ? "on its bus" : "on its voices";
    const int a = 10 * N, b = 14 * N;            /* the note's first four blocks */
    double on, wet, back, ref_on;
    render_idle(slot, 0, 0, out[1]);
    on = rms(out[1][O_L], a, b) + rms(out[1][O_R], a, b);
    render_idle(slot, 2, 2, out[0]);
    wet = rms(out[0][O_L], a, b) + rms(out[0][O_R], a, b);
    snprintf(t, sizeof t, "synth %s: wet only set while idle, the first note's dry is silent from its first sample (%.0f dB)",
             where, db(wet / on));
    check(t, on > 1e-3 && wet < on * 1e-15 && rms(out[0][O_S1], a, b) > 1e-4);
    render_idle(slot, 2, 0, out[2]);
    back = 0.0;
    for (int i = a; i < b; i++)
        for (int c = 0; c < 2; c++) {
            double d = fabs((double)out[2][O_L + c][i] - (double)out[1][O_L + c][i]);
            back = d > back ? d : back;
        }
    ref_on = 0.0;
    for (int i = a; i < b; i++)
        ref_on = fabs((double)out[1][O_L][i]) > ref_on ? fabs((double)out[1][O_L][i]) : ref_on;
    snprintf(t, sizeof t, "synth %s: wet only turned off while idle, the first note's dry is at full level from its first sample "
             "(off by %.2g of %.2g)", where, back, ref_on);
    check(t, ref_on > 1e-3 && back < ref_on * 1e-6);
}

static void synth_case(int slot)
{
    char t[160];
    const char *where = slot ? "on its bus (Insert 1 a drive)" : "on its voices";
    const int a = T0 + SETTLE, b = LEN - N;
    double dry_on, s1_on, s2_on;
    render_synth(slot, 0, 0, 0, 0, 0, out[1]);   /* (never changed: on) */
    dry_on = rms(out[1][O_L], a, b) + rms(out[1][O_R], a, b);
    s1_on = rms(out[1][O_S1], a, b);
    s2_on = rms(out[1][O_S2], a, b);
    snprintf(t, sizeof t, "synth %s: on, its dry and its sends heard", where);
    check(t, dry_on > 1e-3 && s1_on > 1e-4 && s2_on > 1e-4);
    /* muted */
    render_synth(slot, 0, 1, 0, 0, 0, out[0]);
    render_synth(slot, 1, 1, 0, 0, 0, out[2]);
    snprintf(t, sizeof t, "synth %s: muted, the dry %.0f dB, the sends %.0f / %.0f dB", where,
             db((rms(out[0][O_L], a, b) + rms(out[0][O_R], a, b)) / dry_on), db(rms(out[0][O_S1], a, b) / s1_on),
             db(rms(out[0][O_S2], a, b) / s2_on));
    check(t, rms(out[0][O_L], a, b) + rms(out[0][O_R], a, b) < dry_on * 1e-15 &&   /* (under -300 dB) */
             rms(out[0][O_S1], a, b) < s1_on * 1e-15 && rms(out[0][O_S2], a, b) < s2_on * 1e-15);
    snprintf(t, sizeof t, "synth %s: muting, no click (dry %+.1f dB, sends %+.1f dB)", where, click_db(O_L),
             click_db(O_S1));
    check(t, click_db(O_L) <= SLEW_DB && click_db(O_S1) <= SLEW_DB);
    /* wet only */
    render_synth(slot, 0, 2, 0, 0, 0, out[0]);
    render_synth(slot, 2, 2, 0, 0, 0, out[2]);
    snprintf(t, sizeof t, "synth %s: wet only, the dry %.0f dB, the sends %+.2f / %+.2f dB", where,
             db((rms(out[0][O_L], a, b) + rms(out[0][O_R], a, b)) / dry_on), db(rms(out[0][O_S1], a, b) / s1_on),
             db(rms(out[0][O_S2], a, b) / s2_on));
    check(t, rms(out[0][O_L], a, b) + rms(out[0][O_R], a, b) < dry_on * 1e-15 &&
             fabs(db(rms(out[0][O_S1], a, b) / s1_on)) < 0.005 && fabs(db(rms(out[0][O_S2], a, b) / s2_on)) < 0.005);
    snprintf(t, sizeof t, "synth %s: to wet only, no click (dry %+.1f dB, sends %+.1f dB)", where, click_db(O_L),
             click_db(O_S1));
    check(t, click_db(O_L) <= SLEW_DB && click_db(O_S1) <= SLEW_DB);
    /* wet only, then on again */
    render_synth(slot, 2, 0, 0, 0, 0, out[0]);
    render_synth(slot, 0, 0, 0, 0, 0, out[2]);
    snprintf(t, sizeof t, "synth %s: wet only to on, the dry back %+.2f dB", where,
             db((rms(out[0][O_L], a, b) + rms(out[0][O_R], a, b)) / dry_on));
    check(t, fabs(db((rms(out[0][O_L], a, b) + rms(out[0][O_R], a, b)) / dry_on)) < 0.005);
    memcpy(out[1], out[2], sizeof out[1]);      /* (the references: wet only throughout, on throughout) */
    render_synth(slot, 2, 2, 0, 0, 0, out[2]);
    snprintf(t, sizeof t, "synth %s: wet only to on, no click (dry %+.1f dB)", where, click_db(O_L));
    check(t, click_db(O_L) <= SLEW_DB);
    /* muted, then on again */
    render_synth(slot, 1, 0, 0, 0, 0, out[0]);
    render_synth(slot, 0, 0, 0, 0, 0, out[1]);
    render_synth(slot, 1, 1, 0, 0, 0, out[2]);
    snprintf(t, sizeof t, "synth %s: muted to on, no click (dry %+.1f dB, sends %+.1f dB)", where, click_db(O_L),
             click_db(O_S1));
    check(t, click_db(O_L) <= SLEW_DB && click_db(O_S1) <= SLEW_DB);
}

/* the USB tap and the meter of a wet track are the unfaded pair (spec 5): the wet loop takes what it faded off `was` */
static void tap_case(void)
{
    char t[160];
    const int a = T0 + SETTLE, b = LEN - N;
    static float on_tap[LEN], dry_wet[LEN];
    double d = 0.0, lvl = rms(tapout, 0, 1), peak_on;
    render_synth(1, 0, 0, 0, 0, 1, out[1]);
    memcpy(on_tap, tapout, sizeof on_tap);
    peak_on = (double)peak_end;
    lvl = rms(on_tap, a, b);
    render_synth(1, 0, 2, 0, 0, 1, out[0]);
    for (int i = a; i < b; i++) {
        d = fmax(d, fabs((double)tapout[i] - (double)on_tap[i]));
        dry_wet[i] = out[0][O_L][i];
    }
    snprintf(t, sizeof t, "wet only: the USB tap is the unfaded pair (off by %.1f of a level of %.0f LSB), the dry silent", d, lvl);
    check(t, lvl > 100.0 && d < 4.0 && rms(dry_wet, a, b) < 1e-9);
    snprintf(t, sizeof t, "wet only: the track meter reads the unfaded pair (%.0f of %.0f)", (double)peak_end, peak_on);
    check(t, peak_on > 100.0 && fabs((double)peak_end - peak_on) <= 0.02 * peak_on + 2.0);
    {   /* the same on an integer group sink whose contribution limit sits between the pair's samples and their sum: the
         * wet loop's faded part (l + r, taken off the tap's snapshot apart) is no contribution, so it must not trip the
         * limit -- a trip is a heal on the device (the block zeroed, every slot cleared) while the tap or the scope
         * reads a wet track (task 16's review) */
        double pk = 0.0, sm = 0.0, lim = 1.0, dq = 0.0;
        int q = 27;
        for (int i = 0; i < LEN; i++) {
            pk = fmax(pk, fmax(fabs((double)out[1][O_L][i]), fabs((double)out[1][O_R][i])));
            sm = fmax(sm, fabs((double)out[1][O_L][i] + (double)out[1][O_R][i]));
        }
        while (lim <= pk && q > 20) {               /* (the limit 2^(27 - q) samples: the first power of two past pk) */
            lim *= 2.0;
            q--;
        }
        while (lim * 0.5 > pk && q < 30) {
            lim *= 0.5;
            q++;
        }
        rs_q = q;
        rs_flags = 0;
        fq_flag_take();
        render_synth(1, 0, 2, 0, 0, 1, out[0]);
        rs_q = 0;
        for (int i = a; i < b; i++)
            dq = fmax(dq, fabs((double)tapout[i] - (double)on_tap[i]));
        snprintf(t, sizeof t, "wet only on an integer sink (Q%d.%d, limit %.3g between the pair's %.3g and its sum's %.3g): "
                 "no trip, the tap the unfaded pair (off by %.1f)", 32 - q, q, lim, pk, sm, dq);
        check(t, lim > pk && lim < sm && !rs_flags && dq < 4.0);
    }
    render_synth(1, 0, 1, 0, 0, 1, out[0]);
    check("muted: the USB tap is silent after the fade", rms(tapout, a, b) < 1e-6);
}

/* the tails: Insert 2 a delay, the note ends at TB. The energy 40..700 ms past the note's end */
static double ring_e(int k, int ch, int a, int b)
{
    double e = 0.0;
    for (int i = a; i < b; i++)
        e += (double)out[k][ch][i] * (double)out[k][ch][i];
    return e;
}
static void synth_tail_case(void)
{
    char t[160];
    const int a = T0 + 2048, b = a + 30000;
    double on_dry, on_s1, m_dry, m_s1, w_dry, w_s1;
    render_synth(1, 0, 0, 1, 1, 0, out[0]);      /* on throughout */
    on_dry = ring_e(0, O_L, a, b) + ring_e(0, O_R, a, b);
    on_s1 = ring_e(0, O_S1, a, b);
    check("tail: a synth track on, its Insert 2 delay rings past the note", on_dry > 1e-3 && on_s1 > 1e-3);
    render_synth(1, 0, 1, 1, 1, 0, out[0]);      /* muted, and the note ends, at TB */
    m_dry = ring_e(0, O_L, a, b) + ring_e(0, O_R, a, b);
    m_s1 = ring_e(0, O_S1, a, b);
    snprintf(t, sizeof t, "tail: a muted synth track's Insert 2 delay rings on (dry %.1f dB, sends %.1f dB of on's)",
             10.0 * log10(m_dry / on_dry + 1e-30), 10.0 * log10(m_s1 / on_s1 + 1e-30));
    check(t, m_dry > 0.05 * on_dry && m_s1 > 0.05 * on_s1);
    render_synth(1, 2, 2, 1, 1, 0, out[0]);      /* wet only throughout, the note ends at TB */
    w_dry = ring_e(0, O_L, a, b) + ring_e(0, O_R, a, b);
    w_s1 = ring_e(0, O_S1, a, b);
    render_synth(1, 0, 0, 1, 1, 0, out[0]);
    on_s1 = ring_e(0, O_S1, a, b);
    snprintf(t, sizeof t, "tail: a wet synth track's Insert 2 tail reaches the sends (%.2f dB of on's), not the dry (%.0f dB)",
             10.0 * log10(w_s1 / on_s1 + 1e-30), 10.0 * log10(w_dry / on_dry + 1e-30));
    check(t, w_dry < on_dry * 1e-12 && fabs(10.0 * log10(w_s1 / on_s1 + 1e-30)) < 0.05);
}

static void kit_case(void)
{
    char t[160];
    const int a = T0 + 2 * SETTLE, b = a + 2048;   /* (the fade's end, and the gains' last rounding settled) */
    double d = 0.0, on, ek_on, ek_mu;
    render_kit(3, 1, 0, out[0]);                 /* key 1 muted at the mixer from TB */
    render_kit(3, 0, 0, out[1]);                 /* (never: both) */
    render_kit(2, 0, 0, out[2]);                 /* (key 2 alone) */
    on = rms(out[1][O_L], a, b);
    for (int c = 0; c < NO - 2; c++)
        if (c != O_K)
            for (int i = a; i < b; i++)
                d = fmax(d, fabs((double)out[0][c][i] - (double)out[2][c][i]));
    snprintf(t, sizeof t, "kit: key 1 muted at the mixer, the rest is key 2's alone (off by %.3g, its level %.2g)", d, on);
    check(t, on > 1e-3 && d < 1e-8);
    snprintf(t, sizeof t, "kit: key 1 muted, no click (dry %+.1f dB, sends %+.1f dB)", click_db(O_L), click_db(O_S1));
    check(t, click_db(O_L) <= SLEW_DB && click_db(O_S1) <= SLEW_DB);
    {                                            /* the kick tap: a muted kick key's kick-only feed silent after the fade */
        render_kit(1, 1, 0, out[0]);             /* the kick alone, muted from TB */
        render_kit(1, 0, 0, out[1]);
        ek_mu = rms(out[0][O_K], a, a + 4096);
        ek_on = rms(out[1][O_K], a, a + 4096);
        snprintf(t, sizeof t, "kit: a muted kick key's kick-only feed is silent after the fade (%.2g; unmuted %.2g)", ek_mu, ek_on);
        check(t, ek_on > 1e-4 && ek_mu == 0.0);
    }
    {                                            /* a key hit while muted: silent from its start, the feed too */
        static float L[N], R[N], S1[N], S2[N], K[N];
        double e = 0.0;
        drumline_init(DL, par[0]);
        drumline_amute(DL, 1);
        drumline_hit(DL, 0, 127, 0, 0, 0);
        for (int bk = 0; bk < 20; bk++) {
            memset(L, 0, sizeof L);
            memset(R, 0, sizeof R);
            memset(S1, 0, sizeof S1);
            memset(S2, 0, sizeof S2);
            memset(K, 0, sizeof K);
            drumline_render(DL, L, R, S1, S2, K, N);
            for (int i = 0; i < N; i++)
                e = fmax(e, (double)(fabsf(L[i]) + fabsf(R[i]) + fabsf(S1[i]) + fabsf(S2[i]) + fabsf(K[i])));
        }
        snprintf(t, sizeof t, "kit: a key hit while muted is silent from its start (peak %.1g)", e);
        check(t, e == 0.0);
    }
}

/* a kit muted at the mixer: all eleven keys muted before the slots (drumline_amute with every key, as engine.c's mask
 * for AMIX_MUTE), so its Insert 2 delay rings on, the keys silent from the fade on */
static void kit_tail_case(void)
{
    char t[160];
    const int a = T0 + 2048, b = a + 30000, f = T0 + SETTLE;
    double on_ring, mu_ring, pre_mu, pre_on;
    render_kit(1, 0, 1, out[1]);                 /* never muted */
    on_ring = ring_e(1, O_L, a, b) + ring_e(1, O_R, a, b);
    render_kit(1, (1 << DL_NSOUND) - 1, 1, out[0]);   /* every key muted from TB */
    mu_ring = ring_e(0, O_L, a, b) + ring_e(0, O_R, a, b);
    pre_mu = rms(out[0][O_PL], f, b);
    pre_on = rms(out[1][O_PL], f, f + 2048);
    snprintf(t, sizeof t, "tail: a muted kit's Insert 2 delay rings on (%.1f dB of on's), its keys silent from the fade (%.2g)",
             10.0 * log10(mu_ring / on_ring + 1e-30), pre_mu);
    check(t, on_ring > 1e-6 && mu_ring > 0.05 * on_ring && pre_on > 1e-4 && pre_mu == 0.0);
}

int main(void)
{
    res_base();                                  /* the frames tables, as app_init sets them (tests/host/res_base.h) */
    hyb_bank_hook_set(instr_find);               /* (the region's sets, as the firmware finds them) */
    hyb_resolve_all();                         /* (as app_init: the render parses no set) */
    synth_case(0);
    synth_case(1);
    idle_case(0);
    idle_case(1);
    tap_case();
    synth_tail_case();
    kit_case();
    kit_tail_case();
    printf(bad ? "mixmute: %d FAILED\n" : "mixmute: all ok\n", bad);
    return bad != 0;
}
