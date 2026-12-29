/* SPDX-License-Identifier: MPL-2.0 */
/* The effects catalog (dsp/efx.c), as data: the numbers are fixed and only ever appended (they are saved by number);
 * the character's seven types come first, then lofi, phaser, chorus, delay and the reverb as one row whose eleven
 * modes ride the pick's mode; only ring and tape run on the voices; a knob's name is "-" where the effect has none and
 * an extra the effect does not have is absent (0), while the reverb's own names follow its mode (the plate's second
 * knob its motion); and a slot's need in blocks (2 KB each) is 0 for the character's seven (their stage's state is the
 * slot's), else the effect's lines and the kernels' states (FX_STATE_BYTES) at the run's head: the phaser one block, the
 * chorus and the lofi three, the delay by its time at the tempo (a send's longer by the lag it hides), the reverb by
 * its mode. Then the pool: storage handed in, first fit over the blocks installed, two asks never sharing a run, the
 * masks' word edges, and the clear a slice a call; and the pool packed for an ask whose blocks are free but not in a row,
 * every effect that is moved playing on bit for bit (pool_pack_test). Then the slot runner: the delay's block is fx_process_lag's sample
 * for sample (the kernel reused, at a track's run and at a send's), a character entry mixes dry and wet by its knob 4,
 * a change of effect fades the old one to dry over a block and starts the new one from silence. And the overload guard's
 * step on a slot (efx_slot_shed): its own bounded ~441-frame ramp to silence -- not the mix's 10 ms time constant, which
 * still had the kernel working 90 ms on -- after which the kernel does not run at all and the run, its states and its
 * numbers are kept (efx_slot_dry), the return the same effect's mix gliding back up with no clear. A fade already
 * running finishes first: a trip on a growing delay line is bit for bit the unshed run through the grow's fade, and the
 * wider line it waited for is asked for on the return. A delay turned to a longer time than the pool has room for plays on
 * as it was, bit for bit, and grows when there is room (delay_hold_test). A send or the master is refused, so a send's return with the
 * shed asked of it is bit for bit the run without it. Then the places: the
 * pool claimed in the design's order (the sends, the master, then the tracks, Insert 1 then 2 -- so the sends' runs
 * come first and a track waits), a refused track's slot passing its signal dry and a refused send's return silent, and
 * a track's two inserts run on its bus in the page's order, a `voice` entry never a stage there.
 * docs/superpowers/specs/2026-11-29-one-effects-list-design.md
 *   tests/host/efx_test.sh */
/* hybrid-region: none -- a slot's character stage on a bus pair, no instrument set from the region; the base is res_base() (tools/lint_hybrid_region.py) */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "efx.h"
#include "efx_ins.h"                /* a row's kernel called directly (juno at mix 0) */
#include "synth.h"                 /* the character's stage (char_bus) and its params: the slot's bus entries run it */
#include "fastmath.h"
#include "fixq.h"                  /* the track bus as the voices leave it: Q9.23 (qbus) */
#include "res_fixture.h"           /* plat_res over the region's payload: what synth.c's link asks for */
#include "res_base.h"                           /* res_base(): the frames wavetables, from the region */

#define RN 256                     /* the engine's block, for the runner's cases */
#define NB 64                      /* blocks a runner case: the glides settle, a 1/8 echo sounds */
static int bad;
static const uint8_t zxt[4] = {0, 0, 0, 0};   /* (a row's extras where a case has none) */
static int16_t pool[EFX_MAX * EFX_INS_N];   /* (the pool's storage is the caller's: efx_pool_set installs it) */
static int16_t dl1[FX_DLY_LEN], dr1[FX_DLY_LEN];   /* the reference slot's lines (fx_init) */
static uint8_t slb[EFX_SLOT_BYTES] __attribute__((aligned(8)));   /* a slot's storage, and fx.c's reference's */
static uint8_t slb2[EFX_SLOT_BYTES] __attribute__((aligned(8)));  /* a second slot (the pool's own cases) */
static uint8_t refb[FXSLOT_BYTES] __attribute__((aligned(8)));
static float rin[RN * NB], rl[RN * NB], rr[RN * NB], wet[RN * NB], wetr[RN * NB];
/* the magnitude of the DFT's bin at hz over n samples, a Hann window: no FFT (the character's evidence needs two bins,
 * and the question it answers is which of two ratios is the greater) */
static double bin_at(const float *x, int n, double hz)
{
    const double tp = 6.283185307179586, w = tp * hz / 44100.0;
    double re = 0.0, im = 0.0;
    int i;
    for (i = 0; i < n; i++) {
        const double win = 0.5 - 0.5 * cos(tp * (double)i / (double)(n - 1));
        re += win * (double)x[i] * cos(w * (double)i);
        im += win * (double)x[i] * sin(w * (double)i);
    }
    return sqrt(re * re + im * im);
}
/* a note through the real synth on one track, n frames of the left channel: the character page's type and its amount,
 * tone and mix, as par[] stores them (synth_prepare hands them to Insert 1's slot; the voices run a `voice` one).
 * Two notes, A2 and E3 (engine: EG_HYBRID, or EG_H1 with knobs' bytes as a free patch -- the bus's h1 amount) */
#define NOTE_N 8192
static void note_render(float *l, int type, int engine, int camt, int e4)
{
    static uint8_t mem[SYNTH_BYTES];
    static uint8_t par[NTRK + 1][NTP];
    static float r[NOTE_N], s1[NOTE_N], s2[NOTE_N];
    synth_t *s = (synth_t *)(void *)mem;
    int t, i;
    memset(par, 0, sizeof par);
    for (t = 0; t < NTRK; t++)
        sound_default(par[t], engine);
    par[0][TP_CTYPE] = (uint8_t)type;
    par[0][TP_CAMT] = (uint8_t)camt;
    par[0][TP_CTONE] = 48;                     /* (the ring's ratio: 1.5:1) */
    par[0][TP_CMIX] = 127;
    par[0][TP_E4] = (uint8_t)e4;               /* (h1 PIP's CRUNCH: the Character's amount; 0 is the default) */
    memset(mem, 0, sizeof mem);
    synth_init(s, par);
    synth_tempo(s, 120.0f);
    synth_note_on(s, 0, 45, 100, 0, 1);        /* (A2, 110 Hz) */
    synth_note_on(s, 0, 52, 100, 0, 2);        /* (E3, 164.81 Hz) */
    for (i = 0; i < NOTE_N; i += RN) {
        memset(l + i, 0, sizeof(float) * RN);
        memset(r + i, 0, sizeof(float) * RN);
        memset(s1 + i, 0, sizeof(float) * RN);
        memset(s2 + i, 0, sizeof(float) * RN);
        synth_prepare(s, RN);
        synth_render(s, NVOICE / 2, NVOICE, l + i, r + i, s1 + i, s2 + i, RN);
        synth_render(s, 0, NVOICE / 2, l + i, r + i, s1 + i, s2 + i, RN);
    }
}
static void check(const char *what, int ok)
{
    printf("%-64s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}
/* the runner's input: two sines a little apart and some low-passed noise (a steady pair, as slew_test's) */
static void sig_fill(float *s, int n)
{
    uint32_t r = 4242;
    float lp = 0.0f;
    int i;
    for (i = 0; i < n; i++) {
        float u = (float)i * (1.0f / 44100.0f), nl;
        r = r * 1664525u + 1013904223u;
        nl = (float)(int32_t)r * (1.0f / 2147483648.0f);
        lp += 0.13f * (nl - lp);
        s[i] = 0.3f * fm_sin_turns(u * 220.0f) + 0.15f * fm_sin_turns(u * 331.0f + 0.1f) + 0.06f * lp;
    }
}
/* one block of the pair in, the slot run on it (a copy of the input both sides). The engine forgets what the last
 * block did at the start of each (efx_slot_forget, efx_slot_dry's question), so the test's block does too */
static void slot_block_lag(efx_slot_t *s, int b, int lag)
{
    memcpy(rl + b * RN, rin + b * RN, sizeof(float) * RN);
    memcpy(rr + b * RN, rin + b * RN, sizeof(float) * RN);
    efx_slot_forget(s);
    efx_slot_run_lag(s, rl + b * RN, rr + b * RN, RN, lag);
}
/* a track's block: in time (a send's line effects run on the lag path: the effects' job, engine.c fx_job) */
static void slot_block(efx_slot_t *s, int b) { slot_block_lag(s, b, 0); }
/* a slot's run, from a clear pool: free, set, alloc, clear (the main loop's order) */static void slot_ready(efx_slot_t *s, int ef, int mode, const uint8_t knob[4], const uint8_t xt[4], int send)
{
    memset(s, 0, EFX_SLOT_BYTES);
    efx_pool_reset();
    efx_slot_set(s, ef, mode, knob);
    efx_slot_extras(s, xt);
    efx_slot_alloc(s, send);
    while (efx_clear_step() > 0)
        ;
}

/* ---- the lagged-send job in pieces (Part 2, Task 5: efx_send_begin, efx_send_piece, efx_send_end) ----
 * Two slots with the same project and two runs from the pool: slot a through efx_send_run_lag, slot b through
 * begin + pieces at forced split points (0, 16, 32, 40, and a mid-block point that rounds up) + end. Every block's
 * outputs and the slots' state (their next block's single call, bit for bit) must agree. Both sides are the new code
 * (efx_send_run_lag is begin + one piece run + end), so this pins only that the split points move no bit; that the
 * pieces are the parent's slot_run sample for sample is dsp_hash's and the mix dumps' (shuffle, c2_seed, fx_slice). */
#define JOB_MAX 256
static const int job_lens[] = {0, 1, 16, 24, 32, 40, 100, 256};
static const int job_sp_a[] = {0, 16, 32, 40};
static const int job_sp_b[] = {1, 23, 32, 33, 255};
static void job_pair_ready(efx_slot_t *a, efx_slot_t *b, int ef, int mode, const uint8_t k[4], const uint8_t x[4])
{
    memset(slb, 0, sizeof slb);
    memset(slb2, 0, sizeof slb2);
    efx_pool_set(pool, EFX_MAX);
    efx_slot_set(a, ef, mode, k);
    efx_slot_extras(a, x);
    efx_slot_set(b, ef, mode, k);
    efx_slot_extras(b, x);
    efx_slot_alloc(a, EFXP_SEND);
    efx_slot_alloc(b, EFXP_SEND);
    while (efx_clear_step() > 0)
        ;
}
static int job_state_same(const efx_slot_t *a, const efx_slot_t *b)
{
    const float ma = efx_host_mix(a), mb = efx_host_mix(b);
    uint32_t u, v;
    memcpy(&u, &ma, sizeof u);
    memcpy(&v, &mb, sizeof v);
    return u == v && efx_slot_run_ef(a) == efx_slot_run_ef(b) && efx_slot_rings(a) == efx_slot_rings(b) &&
           efx_slot_awake(a) == efx_slot_awake(b) && efx_slot_lags(a) == efx_slot_lags(b) &&
           efx_slot_held(a) == efx_slot_held(b) && efx_slot_ef(a) == efx_slot_ef(b);
}
static int job_frames_same(const float *al, const float *ar, const float *bl, const float *br, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        uint32_t u, v;
        memcpy(&u, &al[i], 4); memcpy(&v, &bl[i], 4);
        if (u != v)
            return 0;
        memcpy(&u, &ar[i], 4); memcpy(&v, &br[i], 4);
        if (u != v)
            return 0;
    }
    return 1;
}
static int job_block(efx_slot_t *a, efx_slot_t *b, const float *mono, int n, float *al, float *ar,
                     float *bl, float *br, const int *sp, int nsp)
{
    efx_send_job_t jb;
    int k;
    efx_slot_alloc(a, EFXP_SEND);
    efx_slot_alloc(b, EFXP_SEND);
    while (efx_clear_step() > 0)
        ;
    efx_slot_forget(a);
    efx_send_run_lag(a, mono, al, ar, n);
    efx_slot_forget(b);
    efx_send_begin(&jb, b, mono, bl, br, n);
    for (k = 0; k < nsp; k++)
        efx_send_piece(&jb, sp[k]);
    efx_send_piece(&jb, n);
    efx_send_end(&jb);
    return job_frames_same(al, ar, bl, br, n) && job_state_same(a, b);
}
static int job_single_block(efx_slot_t *a, efx_slot_t *b, const float *mono, int n, float *al, float *ar,
                            float *bl, float *br)
{
    efx_slot_alloc(a, EFXP_SEND);
    efx_slot_alloc(b, EFXP_SEND);
    while (efx_clear_step() > 0)
        ;
    efx_slot_forget(a);
    efx_send_run_lag(a, mono, al, ar, n);
    efx_slot_forget(b);
    efx_send_run_lag(b, mono, bl, br, n);
    return job_frames_same(al, ar, bl, br, n) && job_state_same(a, b);
}
static void job_set_both(efx_slot_t *a, efx_slot_t *b, int ef, int mode, const uint8_t k[4], const uint8_t x[4])
{
    efx_slot_set(a, ef, mode, k);
    efx_slot_extras(a, x);
    efx_slot_set(b, ef, mode, k);
    efx_slot_extras(b, x);
}
static void send_job_lens(const char *tag, int ef, int mode, uint8_t mix, int blocks)
{
    efx_slot_t *a = (efx_slot_t *)(void *)slb, *b = (efx_slot_t *)(void *)slb2;
    static float al[RN], ar[RN], bl[RN], br[RN];
    uint8_t k[4], x[4];
    char nm[160];
    int j, l, b0, ok = 1;
    for (j = 0; j < 3; j++)
        k[j] = EFX[ef].def[j];
    k[3] = mix;
    for (j = 0; j < 4; j++)
        x[j] = EFX[ef].xdef[j];
    for (l = 0; l < 8 && ok; l++) {
        const int n = job_lens[l];
        job_pair_ready(a, b, ef, mode, k, x);
        for (b0 = 0; b0 < blocks; b0++) {
            const float *mono = rin + (b0 % NB) * RN;
            if (!job_block(a, b, mono, n, al, ar, bl, br, job_sp_a, 4) ||
                !job_block(a, b, mono, n, al, ar, bl, br, job_sp_b, 5)) {
                ok = 0;
                break;
            }
        }
        if (ok && !job_single_block(a, b, rin, n, al, ar, bl, br))
            ok = 0;
    }
    snprintf(nm, sizeof nm, "send job %s: lengths 0..256 in forced pieces, outputs and next block bit for bit", tag);
    check(nm, ok);
}
static void send_job_cases(void)
{
    efx_slot_t *a = (efx_slot_t *)(void *)slb, *b = (efx_slot_t *)(void *)slb2;
    static float al[RN], ar[RN], bl[RN], br[RN];
    uint8_t k[4], x[4], k2[4], x2[4];
    int j, b0, ok;
    efx_tempo(120.0f);
    efx_block(RN);
    send_job_lens("chorus", EF_CHORUS, 0, 100, 3);
    send_job_lens("delay", EF_DELAY, 0, 100, 3);
    send_job_lens("plate", EF_REVERB, RV_PLATE, 100, 3);
    send_job_lens("lush", EF_REVERB, RV_LUSH, 100, 2);
    send_job_lens("SPU hall", EF_REVERB, RV_HALL, 100, 2);
    send_job_lens("chorus at rest (hold, the mix settled)", EF_CHORUS, 0, 127, 6);
    send_job_lens("off (silence)", EF_OFF, 0, 100, 2);
    send_job_lens("tape (the character head renders whole in begin)", EF_TAPE, 0, 64, 4);
    send_job_lens("tremolo (a row renders whole in begin)", EF_TREMOLO, 0, 100, 3);
    {   /* the delay's time and fine turning across piece boundaries */
        for (j = 0; j < 3; j++)
            k[j] = EFX[EF_DELAY].def[j];
        k[3] = 100;
        for (j = 0; j < 4; j++)
            x[j] = EFX[EF_DELAY].xdef[j];
        job_pair_ready(a, b, EF_DELAY, 0, k, x);
        ok = 1;
        for (b0 = 0; b0 < 14 && ok; b0++) {
            if (b0 == 4 || b0 == 9) {
                k[0] = b0 == 4 ? 100 : 25;
                x[0] = b0 == 4 ? 105 : 20;
                job_set_both(a, b, EF_DELAY, 0, k, x);
            }
            ok = job_block(a, b, rin + (b0 % NB) * RN, RN, al, ar, bl, br, job_sp_a, 4) &&
                 job_block(a, b, rin + (b0 % NB) * RN, RN, al, ar, bl, br, job_sp_b, 5);
        }
        check("send job: the delay's time and fine turning across pieces, outputs and state bit for bit",
              ok && job_single_block(a, b, rin, RN, al, ar, bl, br));
    }
    {   /* the send's own HP/LP filter */
        for (j = 0; j < 3; j++)
            k[j] = EFX[EF_CHORUS].def[j];
        k[3] = 90;
        for (j = 0; j < 4; j++)
            x[j] = EFX[EF_CHORUS].xdef[j];
        job_pair_ready(a, b, EF_CHORUS, 0, k, x);
        ok = 1;
        for (b0 = 0; b0 < 8 && ok; b0++) {
            if (b0 == 3) {
                efx_slot_filter(a, 40, 100);
                efx_slot_filter(b, 40, 100);
            }
            ok = job_block(a, b, rin + (b0 % NB) * RN, RN, al, ar, bl, br, job_sp_a, 4) &&
                 job_block(a, b, rin + (b0 % NB) * RN, RN, al, ar, bl, br, job_sp_b, 5);
        }
        check("send job: the send's HP/LP filter, outputs and state bit for bit",
              ok && job_single_block(a, b, rin, RN, al, ar, bl, br));
    }
    {   /* one byte of it moved alone, after it was told: the same as told once at its last bytes (efx_slot_filter keeps
         * the coefficients while both stand), on the character's stage and on a kernel */
        static const uint8_t mv[2][4] = {{40, 100, 40, 60}, {90, 60, 40, 60}};   /* (the low-pass alone, the high-pass alone) */
        ok = 1;
        for (int c = 0; c < 4 && ok; c++) {
            const int ef = c & 1 ? EF_DRIVE : EF_CHORUS;
            for (j = 0; j < 3; j++)
                k[j] = EFX[ef].def[j];
            k[3] = 90;
            for (j = 0; j < 4; j++)
                x[j] = EFX[ef].xdef[j];
            job_pair_ready(a, b, ef, 0, k, x);
            efx_slot_filter(a, mv[c >> 1][0], mv[c >> 1][1]);
            efx_slot_filter(a, mv[c >> 1][2], mv[c >> 1][3]);
            efx_slot_filter(b, mv[c >> 1][2], mv[c >> 1][3]);
            for (b0 = 0; b0 < 4 && ok; b0++)
                ok = job_block(a, b, rin + (b0 % NB) * RN, RN, al, ar, bl, br, job_sp_a, 4);
        }
        check("send job: the HP or the LP moved alone after a telling, outputs and state bit for bit", ok);
    }
    {   /* the delay's fine, then its time, moved alone: the kernel gets it (render_pieces skips the turn only at rest) */
        int32_t tg[3], fresh;
        for (j = 0; j < 3; j++)
            k[j] = EFX[EF_DELAY].def[j];
        k[0] = 45;
        k[3] = 100;
        for (j = 0; j < 4; j++)
            x[j] = EFX[EF_DELAY].xdef[j];
        job_pair_ready(a, b, EF_DELAY, 0, k, x);
        for (int c = 0; c < 3; c++) {
            if (c == 1)                          /* (the fine first: its slot's time never turned, at its byte exactly) */
                x[0] = 20;
            if (c == 2)
                k[0] = 30;
            job_set_both(a, b, EF_DELAY, 0, k, x);
            for (b0 = 0; b0 < 60; b0++)
                job_block(a, b, rin + (b0 % NB) * RN, RN, al, ar, bl, br, job_sp_a, 4);
            tg[c] = efx_host_delay_target(a);
        }
        job_pair_ready(a, b, EF_DELAY, 0, k, x);
        job_block(a, b, rin, RN, al, ar, bl, br, job_sp_a, 4);
        fresh = efx_host_delay_target(a);
        check("the delay's time or its fine turned alone reaches the kernel, where a fresh slot starts",
              tg[1] != tg[0] && tg[2] != tg[1] && tg[2] == fresh);
    }
    {   /* a moving mix, through the glide and its snap */
        static const uint8_t mv[] = {127, 100, 60, 10, 0, 35, 90, 127};
        for (j = 0; j < 3; j++)
            k[j] = EFX[EF_REVERB].def[j];
        k[3] = mv[0];
        for (j = 0; j < 4; j++)
            x[j] = EFX[EF_REVERB].xdef[j];
        job_pair_ready(a, b, EF_REVERB, RV_PLATE, k, x);
        ok = 1;
        for (b0 = 0; b0 < 12 && ok; b0++) {
            k[3] = mv[b0 % 8];
            job_set_both(a, b, EF_REVERB, RV_PLATE, k, x);
            ok = job_block(a, b, rin + (b0 % NB) * RN, RN, al, ar, bl, br, job_sp_a, 4) &&
                 job_block(a, b, rin + (b0 % NB) * RN, RN, al, ar, bl, br, job_sp_b, 5);
        }
        check("send job: a moving mix through the glide and its snap, outputs and state bit for bit",
              ok && job_single_block(a, b, rin, RN, al, ar, bl, br));
    }
    {   /* a fade at the block's start from an effect change */
        for (j = 0; j < 3; j++)
            k[j] = EFX[EF_DELAY].def[j];
        k[3] = 100;
        for (j = 0; j < 4; j++)
            x[j] = EFX[EF_DELAY].xdef[j];
        for (j = 0; j < 3; j++)
            k2[j] = EFX[EF_CHORUS].def[j];
        k2[3] = 100;
        for (j = 0; j < 4; j++)
            x2[j] = EFX[EF_CHORUS].xdef[j];
        job_pair_ready(a, b, EF_DELAY, 0, k, x);
        ok = 1;
        for (b0 = 0; b0 < 12 && ok; b0++) {
            if (b0 == 4) {
                job_set_both(a, b, EF_CHORUS, 0, k2, x2);
                for (j = 0; j < 3; j++)
                    k2[j] = EFX[EF_CHORUS].def[j];
            }
            ok = job_block(a, b, rin + (b0 % NB) * RN, RN, al, ar, bl, br, job_sp_a, 4) &&
                 job_block(a, b, rin + (b0 % NB) * RN, RN, al, ar, bl, br, job_sp_b, 5);
        }
        check("send job: a fade from an effect change, outputs and state bit for bit",
              ok && job_single_block(a, b, rin, RN, al, ar, bl, br));
    }
    {   /* a pool reset mid-run: the slot revokes and re-asks, the job's begin sees it as the single call did */
        for (j = 0; j < 3; j++)
            k[j] = EFX[EF_DELAY].def[j];
        k[3] = 100;
        for (j = 0; j < 4; j++)
            x[j] = EFX[EF_DELAY].xdef[j];
        job_pair_ready(a, b, EF_DELAY, 0, k, x);
        ok = 1;
        for (b0 = 0; b0 < 8 && ok; b0++) {
            if (b0 == 3)
                efx_pool_reset();
            ok = job_block(a, b, rin + (b0 % NB) * RN, RN, al, ar, bl, br, job_sp_a, 4) &&
                 job_block(a, b, rin + (b0 % NB) * RN, RN, al, ar, bl, br, job_sp_b, 5);
        }
        check("send job: a pool reset mid-run (revoke and re-ask), outputs and state bit for bit",
              ok && job_single_block(a, b, rin, RN, al, ar, bl, br));
    }
}

/* efx.c's host seam: a mark inside a clear step, where the audio interrupt's would land -- a reset (a project load)
 * or a grant (a send's ask, efx_slot_alloc) */
static int hook_at, hook_n, hook_grant;
static efx_slot_t *hook_slot;
static void pool_mark_hook(void)
{
    if (++hook_n != hook_at)
        return;
    if (hook_grant)
        efx_slot_alloc(hook_slot, 0);
    else
        efx_pool_reset();
}

/* a float as a track's bus carries it to the inserts: the voices' Q9.23 sum (app/dsp/fixq.h, FQ_TRK), rounded to
 * nearest even, then settled (synth_bus_out) -- the references' input, the same values the bus's stages get */
static float qbus(float x) { return fq_float((uint32_t)fq_cvt(x * FQ_ONE(FQ_TRK)), FQ_TRK); }
/* the bus pair loaded as the voices leave it: a frame's sample's integer bits in each cell (fq_put's conversion) */
static void qbus_load(float *q, const float *x, int n)
{
    for (int j = 0; j < n; j++) {
        const int32_t i = fq_cvt(x[j] * FQ_ONE(FQ_TRK));
        memcpy(q + j, &i, 4);
    }
}
/* THE FROZEN REFERENCE of tape's wow: the master colour's wow as it was before it left fx.c -- color_block's tape
 * branch (the line and the delay only: the saturation and the roll-off are the character's now), at HEAD ee0a12a9,
 * taken unchanged and kept here. It is cb4bf4d's wow_run's shape: a 128-sample line a side at 2^14 to 1, a read
 * EFX_WOW_AT (64) samples back, wandering by `dep` (0.55 Hz, a 6.1 Hz flutter an eighth as deep), linear between two
 * points. With `lfo` 1 its LFOs are the cheap-maths change's (cheap-maths spec 8.3, route (a): the reference patched
 * with the same maths): two coupled-form phasors, renormalised by one Newton step where the line wraps -- what efx.c's
 * wow_run must match bit for bit. With 0, the colour's own: fm_sin_turns of a float phase, which a float's rounding of
 * each step runs off its rate (the wow 1.47 cents slow). With 2, the measure both are held against: the sines of an
 * exact phase (double). One block of n samples at a time, as the master calls it */
typedef struct { int16_t line[2][128]; float ph, fph, wc, ws, fc, fs; int32_t pos; double t; } wow_ref_t;
static void wow_ref(wow_ref_t *w, int lfo, float dep, float *l, float *r, int n)
{
    const float dw = 0.55f / 44100.0f, df = 6.1f / 44100.0f;
    const float ew = 7.8361721e-05f, ef = 8.6910270e-04f;   /* 2 sin(pi f / 44100) */
    int i;
    if (lfo == 1 && w->wc == 0.0f && w->ws == 0.0f)
        w->wc = w->fc = 1.0f;
    for (i = 0; i < n; i++) {
        float dl, fr, yl, yr, a0, a1, lw, lf;
        int32_t k, k0, k1;
        w->line[0][w->pos] = (int16_t)(fm_clampf(l[i], -1.99f, 1.99f) * 16384.0f);
        w->line[1][w->pos] = (int16_t)(fm_clampf(r[i], -1.99f, 1.99f) * 16384.0f);
        if (lfo == 1) {
            w->wc -= ew * w->ws;
            w->ws += ew * w->wc;
            w->fc -= ef * w->fs;
            w->fs += ef * w->fc;
            lw = w->ws, lf = w->fs;
        } else if (lfo == 2) {
            w->t += 1.0;
            lw = (float)sin(6.283185307179586 * 0.55 * w->t / 44100.0);
            lf = (float)sin(6.283185307179586 * 6.1 * w->t / 44100.0);
        } else {
            w->ph += dw;
            w->fph += df;
            if (w->ph >= 1.0f) w->ph -= 1.0f;
            if (w->fph >= 1.0f) w->fph -= 1.0f;
            lw = fm_sin_turns(w->ph), lf = fm_sin_turns(w->fph);
        }
        dl = 64.0f + dep * (lw + 0.125f * lf);
        k = (int32_t)dl;
        fr = dl - (float)k;
        k0 = (w->pos - k) & 127;
        k1 = (k0 - 1) & 127;
        a0 = (float)w->line[0][k0], a1 = (float)w->line[0][k1];
        yl = (a0 + fr * (a1 - a0)) * (1.0f / 16384.0f);
        a0 = (float)w->line[1][k0], a1 = (float)w->line[1][k1];
        yr = (a0 + fr * (a1 - a0)) * (1.0f / 16384.0f);
        w->pos = (w->pos + 1) & 127;
        l[i] = yl;
        r[i] = yr;
        if (lfo == 1 && w->pos == 0) {
            const float gw = 1.5f - 0.5f * (w->wc * w->wc + w->ws * w->ws - ew * w->wc * w->ws);
            const float gf = 1.5f - 0.5f * (w->fc * w->fc + w->fs * w->fs - ef * w->fc * w->fs);
            w->wc *= gw, w->ws *= gw, w->fc *= gf, w->fs *= gf;
        }
    }
}
/* the gate (landing 6, spec §2): upstream's gate_test (LOOM 1f4220d1, its arithmetic without libm as d1550a29) on our
 * slot -- each open step starts on its place in the song at any rate and swing, whatever pieces the render comes in; the
 * sound the same cut in pieces or whole; vary takes steps away and never adds one -- with the place fed as the engine
 * feeds it (efx_song_set before each call). And ours: a tempo change mid-sixteenth fed per stretch as the engine feeds
 * it (spec §1.2: the kernels take the feed's rate), the bounds of a byte past the list, and a page's name for it */
static void gate_ready(efx_slot_t *s, const uint8_t kn[4], const uint8_t xt[4])
{                                              /* (a track's place, the mix settled at its knob: efx_ins_match's) */
    memset(s, 0, EFX_SLOT_BYTES);
    efx_pool_set(pool, EFX_MAX);
    efx_pool_reset();
    efx_host_settled = 1;
    efx_slot_set(s, EF_GATE, 0, kn);
    efx_slot_extras(s, xt);
    efx_slot_alloc(s, EFXP_TRACK);
    while (efx_clear_step() > 0)
        ;
}
/* the transport as seq.c keeps it: the sixteenth to come (step_tick), the Q8 samples to it (six_to_next, 256 a frame),
 * the sixteenth in progress's length (six_cur), a tempo change taking effect at the next sixteenth */
typedef struct {
    uint32_t tick, cur, next_cur;
    int64_t to_next;
} gt_clock_t;
static float gt_six(const gt_clock_t *c)       /* (seq_song_six's arithmetic, round 384) */
{
    const float p = (float)(c->tick % (uint32_t)EFX_SONG) - (float)c->to_next / (float)c->cur;
    return p < 0.0f ? p + (float)EFX_SONG : p;
}
static double gt_place(const gt_clock_t *c)   /* (the same, exactly) */
{
    return (double)c->tick - (double)c->to_next / (double)c->cur;
}
static void gt_step(gt_clock_t *c, int k)      /* k frames on, a sixteenth fired at its frame */
{
    c->to_next -= 256 * (int64_t)k;
    if (c->to_next <= 0) {
        c->tick++;
        c->cur = c->next_cur;
        c->to_next += c->cur;
    }
}
static void gate_test(void)
{
    static uint8_t gb[2][EFX_SLOT_BYTES] __attribute__((aligned(8)));
    static float l[2][44100 * 4], r[2][44100 * 4];
    static const float SIX[3] = {1.0f, 2.0f, 4.0f / 3.0f};
    static const uint8_t RATE[3] = {45, 84, 58};   /* 1/16, 1/8, 1/8T */
    const float bpm = 137.3f, inc = bpm / (15.0f * 44100.0f);
    int late = 0, n_open = 0, want = 0, vary_ok = 1;
    float apart = 0.0f;
    efx_tempo(bpm);
    for (int c = 0; c < 6; c++) {
        const int rate = c % 3, swing = c >= 3 ? 64 : 0;
        for (int cut = 0; cut < 2; cut++) {
            efx_slot_t *s = (efx_slot_t *)(void *)gb[cut];
            const uint8_t kn[4] = {3, RATE[rate], 64, 127}, xt[4] = {0, 5, (uint8_t)swing, 0};
            int at = 0, pc = 0;
            float song = 383.5f;                 /* (over the song's round: EFX_SONG) */
            gate_ready(s, kn, xt);
            for (int i = 0; i < 44100 * 4; i++)
                l[cut][i] = r[cut][i] = 0.5f;
            while (at < 44100 * 4) {
                int m = cut ? 1 + (pc++ * 37) % 256 : 256;
                m = m > 44100 * 4 - at ? 44100 * 4 - at : m;
                efx_song_set(song, inc);
                efx_slot_run(s, l[cut] + at, r[cut] + at, m);
                song += (float)m * inc;
                song -= song >= (float)EFX_SONG ? (float)EFX_SONG : 0.0f;
                at += m;
            }
        }
        for (int i = 1; i < 44100 * 4; i++) {
            apart = fm_maxf(apart, fm_fabsf(l[0][i] - l[1][i]));
            if (l[0][i - 1] < 0.02f && l[0][i] >= 0.02f) {   /* (an opening: where in the pattern's 32 steps?) */
                double at = 383.5 + (double)i * (double)inc, six, off;
                six = (at - 384.0 * (double)(int)(at / 384.0)) / (double)SIX[rate];
                off = six - 2.0 * (double)(int)(six / 2.0);
                off = off > 1.0 ? 2.0 - off : off;
                late += off * (double)SIX[rate] / (double)inc > 60.0;
                n_open++;
            }
        }
        want += (int)(4.0f * 44100.0f * inc / (2.0f * SIX[rate]));
    }
    check("gate: every open step within 1.4 ms of its place in the song, all of them (1/16, 1/8, 1/8T; swing 0, 64)",
          !late && n_open >= want - 6 && n_open <= want + 6);
    printf("  the gate in pieces and whole: %.4f apart at most\n", (double)apart);
    check("gate: the same in pieces of 1 to 256 frames as in whole blocks (an edge a frame either way)", apart < 0.06f);
    for (int pat = 0; pat < EFX_NGATE; pat++) {
        uint8_t a[16], b[16];
        efx_gate_levels(pat, 0, a);
        for (int v = 1; v < 128; v++) {
            efx_gate_levels(pat, v, b);
            for (int i = 0; i < 16; i++)
                vary_ok &= b[i] <= a[i];
            memcpy(a, b, sizeof a);
        }
        for (int i = 0; i < 16; i++)
            vary_ok &= !b[i];
    }
    check("gate: vary only ever takes away, all of it at the top, in every pattern", vary_ok);

    {   /* ours: 120 -> 140 BPM turned mid-sixteenth, fed per stretch as engine.c feeds it -- the place and its increment
         * at each stretch's first frame, a sixteenth always a stretch's boundary (seq_until_event), the increment the new
         * tempo's from the next sixteenth (Guideline 4) -- the gate (hard, 1/16) opens within a frame of the transport's
         * place at every even sixteenth, before and after the sixteenth that takes the new tempo */
        efx_slot_t *s = (efx_slot_t *)(void *)gb[0];
        const uint8_t kn[4] = {3, 45, 64, 127}, xt[4] = {0, 5, 0, 0};
        enum { TOTAL = 44100 * 6 };
        const int total = TOTAL, turn = 44100 * 3 + 1000;   /* (the tempo turned here: mid-sixteenth) */
        static double pl[TOTAL], pinc[TOTAL];
        static float tl[TOTAL], tr[TOTAL];
        gt_clock_t ck = {380u, 1411200u, 1411200u, 700000};   /* (120 BPM: 1,411,200 Q8 samples a sixteenth) */
        int at = 0, before = 0, after = 0, far = 0, turned = 0, changed_at = -1;
        double worst = 0.0;
        gate_ready(s, kn, xt);
        for (int i = 0; i < total; i++)
            tl[i] = tr[i] = 0.5f;
        while (at < total) {
            int m = RN - at % RN;                  /* (a block's stretch, cut at the next sixteenth) */
            const int k6 = (int)((ck.to_next + 255) / 256);
            m = m > k6 ? k6 : m;
            m = m > total - at ? total - at : m;
            if (!turned && at + m > turn)
                m = turn - at > 0 ? turn - at : m;
            if (!turned && at >= turn) {
                ck.next_cur = 1209600u;            /* (140 BPM: from the next sixteenth) */
                turned = 1;
            }
            efx_song_set(gt_six(&ck), 256.0f / (float)ck.cur);
            efx_slot_run(s, tl + at, tr + at, m);
            for (int i = 0; i < m; i++) {
                pl[at + i] = gt_place(&ck) + (double)i * 256.0 / (double)ck.cur;
                pinc[at + i] = 256.0 / (double)ck.cur;
            }
            {
                const uint32_t was = ck.cur;
                gt_step(&ck, m);
                if (ck.cur != was && changed_at < 0)
                    changed_at = at + m;
            }
            at += m;
        }
        for (int i = 1; i < total; i++)
            if (tl[i - 1] < 0.02f && tl[i] >= 0.02f) {
                const double b2 = 2.0 * (double)(int64_t)(pl[i] * 0.5 + 0.5), off = (pl[i] - b2) / pinc[i];
                far += off > 1.0 || off < -1.0;
                worst = fabs(off) > worst ? fabs(off) : worst;
                if (changed_at >= 0 && i >= changed_at)
                    after++;
                else
                    before++;
            }
        printf("  the gate across 120 -> 140 mid-sixteenth: %d openings before the sixteenth, %d after, %.3f frames at "
               "most from the transport's place\n", before, after, worst);
        check("gate: a tempo change mid-sixteenth moves no opening more than a frame from the transport's place",
              changed_at > turn && before >= 10 && after >= 10 && !far);
    }
    {   /* a pattern byte and a vary of 127 (a store's, a lock's, MOD's): finite, never louder than the dry */
        efx_slot_t *s = (efx_slot_t *)(void *)gb[0];
        const uint8_t kn[4] = {127, 127, 127, 127}, xt[4] = {127, 127, 127, 0};
        int ok = 1;
        float song = 0.0f;
        gate_ready(s, kn, xt);
        for (int i = 0; i < RN * 64; i++)
            l[0][i] = r[0][i] = 0.5f;
        for (int b = 0; b < 64; b++) {
            efx_song_set(song, inc);
            efx_slot_run(s, l[0] + b * RN, r[0] + b * RN, RN);
            song = efx_song_wrap(song + (float)RN * inc);
        }
        for (int i = 0; i < RN * 64; i++)
            ok &= isfinite(l[0][i]) && isfinite(r[0][i]) && fabsf(l[0][i]) <= 0.5f && fabsf(r[0][i]) <= 0.5f;
        check("gate: a pattern byte and a vary of 127 run finite and in range", ok);
    }
    {   /* a page prints what sounds (spec §2): a byte past the list plays pattern 0, and reads "all" */
        uint8_t a[16], b[16];
        int same = 1;
        efx_gate_levels(30, 0, a);
        efx_gate_levels(0, 0, b);
        for (int i = 0; i < 16; i++)
            same &= a[i] == b[i];
        check("gate: efx_list_name(EF_GATE, 0, 30) names what efx_gate_levels(30) plays (\"all\", pattern 0's levels)",
              same && !strcmp(efx_list_name(EF_GATE, 0, 30), "all") && !strcmp(efx_list_name(EF_GATE, 0, 23), "fall") &&
              !strcmp(efx_list_name(EF_GATE, 0, 1), "trance"));
    }
    efx_host_settled = 0;
}
/* the phaser's jet and deep (landing 6, spec §3): upstream's jet_test (LOOM 4734f38f fx_test.c) on our track slot --
 * jet and deep wet and bounded, their tail dying, dry with no memory, SYNC from the song's place -- with the place fed
 * per block as the engine feeds it (efx_song_set, 170 BPM as upstream's). And ours: a style's mode and its memory class
 * (jet <-> deep keep their run, the allpass <-> jet re-ask), a fade on the old style, the setters in either order, a
 * refused phaser's NO MEMORY, and bytes past the lists */
#define JET_NB (3 * 44100 / RN)                /* 3 s of blocks: 1 s of noise, then silence */
static float jet_l[3][JET_NB * RN], jet_r[3][JET_NB * RN];
static const float JET_INC = 170.0f / (15.0f * 44100.0f);
static float jet_noise(uint32_t *r)
{
    *r = *r * 1664525u + 1013904223u;
    return (float)(int32_t)*r * (1.0f / 2147483648.0f);
}
/* a phaser slot (its knobs upstream's test's: freq 50, depth 90, rate 23, mix 127) from a clear pool of nb blocks
 * (0: none, refused), settled at its mix */
static void jet_ready(efx_slot_t *s, const uint8_t xt[4], int nb, int mix)
{
    const uint8_t kn[4] = {50, 90, 23, (uint8_t)mix};
    memset(s, 0, EFX_SLOT_BYTES);
    efx_pool_set(pool, nb);
    efx_pool_reset();
    efx_slot_set(s, EF_PHASER, 0, kn);
    efx_slot_extras(s, xt);
    efx_slot_alloc(s, EFXP_TRACK);
    while (efx_clear_step() > 0)
        ;
}
/* one block in the engine's order: the claim, the pool's clear, the place, the run */
static void jet_block(efx_slot_t *s, float song, int b, float *l, float *r)
{
    efx_slot_alloc(s, EFXP_TRACK);
    while (efx_clear_step() > 0)
        ;
    efx_song_set(efx_song_wrap(song + (float)(b * RN) * JET_INC), JET_INC);
    efx_slot_forget(s);
    efx_slot_run(s, l, r, RN);
}
/* the slot run for 3 s on 1 s of noise then silence into jet_l/jet_r[o]: upstream's jet_run. Returns the peak (with a
 * trace of the second half of the noise's energy, so two runs that differ there differ), *tail the largest sample 1 s
 * after the noise stopped, -1 if a sample was not finite */
static float jet_go(int o, const uint8_t xt[4], int nb, float song, float *tail)
{
    efx_slot_t *s = (efx_slot_t *)(void *)slb;
    uint32_t rng = 777;
    float pk = 0.0f, e = 0.0f;
    efx_host_settled = 1;
    jet_ready(s, xt, nb, 127);
    *tail = 0.0f;
    for (int b = 0; b < JET_NB; b++) {
        float *l = jet_l[o] + b * RN, *r = jet_r[o] + b * RN;
        for (int i = 0; i < RN; i++)
            l[i] = r[i] = b < 44100 / RN ? 0.3f * jet_noise(&rng) : 0.0f;
        jet_block(s, song, b, l, r);
        for (int i = 0; i < RN; i++) {
            if (!isfinite(l[i]) || !isfinite(r[i]))
                return -1.0f;
            pk = fm_maxf(pk, fm_maxf(fm_fabsf(l[i]), fm_fabsf(r[i])));
            if (b >= 44100 / RN + 44100 / RN / 2 && b < 2 * 44100 / RN)
                e += l[i] * l[i];
            if (b >= 2 * 44100 / RN)
                *tail = fm_maxf(*tail, fm_fabsf(l[i]));
        }
    }
    efx_host_settled = 0;
    return pk + 1e-9f * e;
}
static int jet_same(int a, int b)              /* the two runs' outputs bit for bit */
{
    return !memcmp(jet_l[a], jet_l[b], sizeof jet_l[a]) && !memcmp(jet_r[a], jet_r[b], sizeof jet_r[a]);
}

/* ---- the delay's WOBBLE and SMEAR (spec 2026-12-18; LOOM eb136ead) ----
 * A track's delay at 1/8 (0.25 s at 120 BPM: 11,025 frames), repeats 56, tone open, mix 127 (the wet alone), an impulse
 * at frame 0; run for xb blocks, the wet into dx_out. Its extras given before the pool's claim (xt), or turned at block
 * `at` to xt2 */
#define DX_NB 160
static float dx_out[RN * DX_NB], dx_outr[RN * DX_NB];
static int dx_run(efx_slot_t *s, const uint8_t xt[4], int at, const uint8_t xt2[4], int imp_at)
{
    static const uint8_t k[4] = {83, 56, 127, 127};
    int b, i, peak_at = -1;
    float pk = 0.0f;
    efx_tempo(120.0f);
    efx_block(256);
    efx_pool_set(pool, EFX_MAX);
    slot_ready(s, EF_DELAY, 0, k, xt, 0);
    for (b = 0; b < DX_NB; b++) {
        float *l = dx_out + b * RN, *r = dx_outr + b * RN;
        if (b == at) {
            efx_slot_extras(s, xt2);
            efx_slot_alloc(s, 0);
        }
        for (i = 0; i < RN; i++)
            l[i] = r[i] = b * RN + i == imp_at ? 1.0f : 0.0f;
        efx_slot_alloc(s, 0);                       /* (the main loop's claim and clear, each block) */
        while (efx_clear_step() > 0)
            ;
        efx_slot_forget(s);
        efx_slot_run(s, l, r, RN);
        for (i = 0; i < RN; i++)
            if (b * RN + i > imp_at && b * RN + i < imp_at + 11025 + 2000 && fabsf(l[i]) > pk)
                pk = fabsf(l[i]), peak_at = b * RN + i;
    }
    return peak_at - imp_at;                        /* (the first repeat's place after the impulse: the left's) */
}
static float dx_spread(int from, int n)               /* the right's frames above a tenth of the window's peak: its
                                                      * second repeat, the first that went round the loop */
{
    float pk = 0.0f;
    int i, c = 0;
    for (i = from; i < from + n; i++)
        pk = fabsf(dx_outr[i]) > pk ? fabsf(dx_outr[i]) : pk;
    for (i = from; i < from + n; i++)
        c += fabsf(dx_outr[i]) > 0.1f * pk;
    return (float)c;
}
/* a lush-family reverb in a slot plays at once (LOOM e1bbf4ea): its run comes cleared by the pool, so its own emptying
 * (u->clear: 16 pieces for lush, silent and deaf meanwhile) would swallow the note that woke it -- here a burst in the
 * first block alone, which the old start never heard. A run the slot kept (the same effect back before anything else
 * took it) still empties itself: that is not the pool's clear */
static void lush_at_once_test(void)
{
    static const int modes[3] = {RV_LUSH, RV_SHIMMER, RV_LUSH_S};
    efx_slot_t *s = (efx_slot_t *)(void *)slb;
    int q, b, i, ok = 1;
    efx_pool_set(pool, EFX_MAX);
    for (q = 0; q < 3; q++) {
        float e = 0.0f, l[RN], r[RN];
        slot_ready(s, EF_REVERB, modes[q], (const uint8_t[4]){64, 64, 56, 127},
                   (const uint8_t[4]){(uint8_t)modes[q], 100, 0, 0}, 0);
        for (b = 0; b < 24; b++) {
            for (i = 0; i < RN; i++)
                l[i] = r[i] = b == 0 ? 0.5f * fm_sin_turns((float)i * (440.0f / 44100.0f)) : 0.0f;
            efx_slot_forget(s);
            efx_slot_run(s, l, r, RN);
            for (i = 0; i < RN; i++)
                e += b > 0 ? l[i] * l[i] + r[i] * r[i] : 0.0f;
        }
        ok &= e > 1e-4f && isfinite(e);
        printf("  %-8s the first block's burst in its tail: %.3g\n", RV_NAME[modes[q]], (double)e);
    }
    check("lush, shimmer and lush S in a slot hear the block they start on (their run the pool's clear)", ok);
}
static void delay_extras_test(void)
{
    efx_slot_t *s = (efx_slot_t *)(void *)slb;
    static const uint8_t x0[4] = {64, 127, 0, 0}, xw[4] = {64, 127, 127, 0}, xs[4] = {64, 127, 0, 127},
                         xb[4] = {64, 127, 64, 64};
    int p0, ps, pw, n0, ns, nw;
    float sp0, sps;
    printf("-- the delay's WOBBLE and SMEAR\n");
    efx_tempo(120.0f);
    memset(slb, 0, sizeof slb);
    efx_slot_set(s, EF_DELAY, 83, (const uint8_t[4]){83, 56, 127, 127});
    efx_slot_extras(s, x0);
    n0 = efx_slot_need(s, 0);
    efx_slot_extras(s, xw);
    nw = efx_slot_need(s, 0);
    efx_slot_extras(s, xs);
    ns = efx_slot_need(s, 0);
    check("their asks: at 0 the delay's own (efx_need's), WOBBLE its 92 more a side, SMEAR its 1,566 int16 room",
          n0 == efx_need(EF_DELAY, 83, 0) && nw >= n0 && ns == (int)((2 * (2 * fx_delay_line(83, 64, 120.0f) +
          FX_SMEAR_ROOM) + FX_STATE_BYTES + EFX_BLOCK - 1) / EFX_BLOCK));
    p0 = dx_run(s, x0, -1, x0, 0);
    sp0 = dx_spread(22050 - 1500, 3000);
    check("plain: the first repeat at 0.25 s, the delay plain", p0 >= 11024 && p0 <= 11027 && !efx_host_delay_x(s));
    ps = dx_run(s, xs, -1, xs, 0);
    sps = dx_spread(22050 - 1500, 3000);
    {
        char name[160];
        snprintf(name, sizeof name, "SMEAR 127: the first repeat still on the beat (%d), its room laid out, the second smeared"
                 " (%.0f frames over a tenth against %.0f)", ps, (double)sps, (double)sp0);
        check(name, ps >= 11020 && ps <= 11032 && efx_host_dsm(s) && efx_host_delay_x(s) && sps > 4.0f * sp0);
    }
    /* SMEAR turned on over a run laid out without its room: a grow (the run asked again, cleared), then smeared */
    dx_run(s, x0, 20, xs, 60 * RN);
    check("SMEAR turned on over a run without its room: the run asked again and laid out for it, the next repeat smeared",
          efx_host_dsm(s) && dx_spread(60 * RN + 22050 - 1500, 3000) > 4.0f * sp0);
    pw = dx_run(s, xw, -1, xw, 0);
    {
        int i, same = 1;
        static float plain[RN * DX_NB];
        dx_run(s, x0, -1, x0, 0);
        memcpy(plain, dx_out, sizeof plain);
        dx_run(s, xw, -1, xw, 0);
        for (i = 0; i < RN * DX_NB; i++)
            same &= dx_out[i] == plain[i];
        check("WOBBLE 127: its repeats move (not the plain samples), finite, within 4 ms of the beat", !same &&
              pw >= 11025 - 180 && pw <= 11025 + 180 && efx_host_delay_x(s));
    }
    {   /* a project loaded over one whose delay smeared: the pool started over, so the room went with the run, and the ask
         * is the new project's own (it was 2 blocks more, and a reverb behind it no longer fitted) */
        int kept, fresh;
        slot_ready(s, EF_DELAY, 83, (const uint8_t[4]){83, 56, 127, 127}, xs, 0);
        efx_slot_extras(s, x0);
        kept = efx_slot_need(s, 0);
        efx_pool_reset();
        fresh = efx_slot_need(s, 0);
        efx_slot_alloc(s, 0);
        check("SMEAR's room is asked for while the run has it, and not after a load's reset", kept == ns && fresh == n0 &&
              ns > n0 && !efx_host_dsm(s) && efx_slot_need(s, 0) == n0);
        while (efx_clear_step() > 0)
            ;
        dx_run(s, xw, -1, xw, 0);
    }
    {   /* turned back to 0: its glides come to rest and the delay is plain again */
        int b;
        float l[RN], r[RN];
        efx_slot_extras(s, x0);
        for (b = 0; b < 400 && efx_host_delay_x(s); b++) {
            memset(l, 0, sizeof l);
            memset(r, 0, sizeof r);
            efx_slot_forget(s);
            efx_slot_run(s, l, r, RN);
        }
        check("WOBBLE back to 0: the delay plain again within ~2 s of blocks", !efx_host_delay_x(s) && b < 400);
    }
    {   /* both at once, finite and bounded on a loud input */
        int b, i, ok = 1;
        float l[RN], r[RN];
        dx_run(s, xb, -1, xb, 0);
        for (b = 0; b < 200; b++) {
            for (i = 0; i < RN; i++)
                l[i] = r[i] = 0.9f * fm_sin_turns((float)(b * RN + i) * (330.0f / 44100.0f));
            efx_slot_forget(s);
            efx_slot_run(s, l, r, RN);
            for (i = 0; i < RN; i++)
                ok &= isfinite(l[i]) && fabsf(l[i]) < 4.0f && isfinite(r[i]);
        }
        check("WOBBLE and SMEAR at 64 on a loud tone: finite, bounded", ok);
    }
}
static void jet_test(void)
{
    static uint8_t jb[2][EFX_SLOT_BYTES] __attribute__((aligned(8)));
    static float in[RN], l[2][RN], r[2][RN];
    /* (ours) the SEL list's names (upstream's synth.c PH_STYLE_N, PH_SYNC_N): a byte past a list reads as it plays --
     * STYLE above 2 the allpass phaser (phaser_mode), SYNC above 4 8 bars (the dispatch's clamp) -- and a share (the
     * FEEDBACK, another effect's extras) has no name; the turn's tops 2 and 4, a share's 127 */
    check("phaser: STYLE and SYNC named, a byte past either list as it plays, a share unnamed; tops 2, 4, 127",
          efx_extra_name(EF_PHASER, 1, 1) && !strcmp(efx_extra_name(EF_PHASER, 1, 1), "jet") &&
          efx_extra_name(EF_PHASER, 1, 2) && !strcmp(efx_extra_name(EF_PHASER, 1, 2), "deep") &&
          efx_extra_name(EF_PHASER, 1, 127) && !strcmp(efx_extra_name(EF_PHASER, 1, 127), "phaser") &&
          efx_extra_name(EF_PHASER, 2, 0) && !strcmp(efx_extra_name(EF_PHASER, 2, 0), "off") &&
          efx_extra_name(EF_PHASER, 2, 3) && !strcmp(efx_extra_name(EF_PHASER, 2, 3), "4 bars") &&
          efx_extra_name(EF_PHASER, 2, 127) && !strcmp(efx_extra_name(EF_PHASER, 2, 127), "8 bars") &&
          !efx_extra_name(EF_PHASER, 0, 0) && !efx_extra_name(EF_PHASER, 3, 0) && !efx_extra_name(EF_GATE, 1, 0) &&
          !efx_extra_name(EF_REVERB, 1, 0) && !efx_extra_name(-1, 1, 0) && !efx_extra_name(NEF, 1, 0) &&
          efx_extra_top(EF_PHASER, 1) == 2 && efx_extra_top(EF_PHASER, 2) == 4 && efx_extra_top(EF_PHASER, 0) == 127 &&
          efx_extra_top(EF_GATE, 1) == 127);
    for (int sty = 1; sty <= 2; sty++) {       /* (upstream's) */
        const uint8_t xt[4] = {80, (uint8_t)sty, 0, 0};
        float t0, t1;
        const float pk = jet_go(0, xt, EFX_MAX, 0.0f, &t0), pk0 = jet_go(1, xt, 0, 0.0f, &t1);
        char nm[120];
        snprintf(nm, sizeof nm, "%s: peak %.2f (dry %.2f), 1 s after: %.1g; no memory: as dry", sty == 1 ? "jet" : "deep",
                 (double)pk, (double)pk0, (double)t0);
        check(nm, pk > 0.0f && pk < 2.5f && pk != pk0 && t0 < 1e-3f && t1 == 0.0f);
        if (sty == 1)
            memcpy(jet_l[2], jet_l[0], sizeof jet_l[2]);   /* (jet's, for the line below) */
    }
    {   /* (ours) the styles are three sounds: jet (kept in [2]) and deep (in [0]) and the allpass phaser */
        const uint8_t xp[4] = {80, 0, 0, 0};
        float t;
        const int jd = !memcmp(jet_l[0], jet_l[2], sizeof jet_l[0]);
        jet_go(1, xp, EFX_MAX, 0.0f, &t);
        check("jet, deep and the allpass phaser: three sounds", !jd && !jet_same(0, 1) &&
              memcmp(jet_l[1], jet_l[2], sizeof jet_l[1]));
    }
    {
        const uint8_t xt[4] = {80, 1, 2, 0};
        float t, a0 = jet_go(0, xt, EFX_MAX, 0.0f, &t), a1 = jet_go(1, xt, EFX_MAX, 0.0f, &t), c;
        const int same = jet_same(0, 1);
        c = jet_go(1, xt, EFX_MAX, 24.0f, &t);
        check("jet sync 2 bars: the same song place sounds the same, another place not", a0 == a1 && same && c != a0);
    }
    {
        int ok = 1;
        for (int p = EFXP_TRACK; p <= EFXP_MASTER; p++)
            ok &= efx_need(EF_PHASER, 1, p) == 1 && efx_need(EF_PHASER, 2, p) == 1 && efx_need(EF_PHASER, 0, p) == 1;
        check("jet and deep take a block in every place (their line), the allpass phaser its one as before", ok);
        check("the phaser is the sends' five's for the allpass only: jet and deep are rows",
              efx_pick(EF_PHASER, 0) == FXT_PHASER && efx_pick(EF_PHASER, 1) < 0 && efx_pick(EF_PHASER, 2) < 0);
    }
    {   /* bytes past the lists (a store's, a lock's, the master's MS_CX3): SYNC 127 plays as 8 bars (the dispatch's
         * clamp: no shift of 32 or more), STYLE 127 as the allpass phaser (the mode's rule) */
        const uint8_t x127[4] = {80, 1, 127, 0}, x4[4] = {80, 1, 4, 0}, s127[4] = {80, 127, 0, 0}, s0[4] = {80, 0, 0, 0};
        float t;
        const float p127 = jet_go(0, x127, EFX_MAX, 100.0f, &t), p4 = jet_go(1, x4, EFX_MAX, 100.0f, &t);
        check("jet: SYNC 127 runs finite and bounded, as SYNC 4 (8 bars) bit for bit",
              p127 > 0.0f && p127 < 2.5f && p4 == p127 && jet_same(0, 1));
        const float q127 = jet_go(0, s127, EFX_MAX, 0.0f, &t), q0 = jet_go(1, s0, EFX_MAX, 0.0f, &t);
        check("phaser: STYLE 127 runs finite and bounded, the allpass phaser (mode 0) bit for bit",
              q127 > 0.0f && q127 < 2.5f && q0 == q127 && jet_same(0, 1) &&
              efx_host_mode((efx_slot_t *)(void *)slb, 0) == 0);
    }
    {   /* jet -> deep while it sounds: a block's fade on jet (the running mode, never xt[1]), then deep from rest (the
         * union zeroed: its sweep's phase restarts) on the run it held -- no re-ask, no clear, no dry block */
        efx_slot_t *s = (efx_slot_t *)(void *)jb[0], *f = (efx_slot_t *)(void *)jb[1];
        const uint8_t xj[4] = {80, 1, 0, 0}, xd[4] = {80, 2, 0, 0}, kn[4] = {50, 90, 23, 100};
        uint32_t rng = 31, clr, q_fresh;
        const int16_t *run;
        int wet = 1, b, mode_ok;
        float d;
        jet_ready(s, xj, EFX_MAX, 100);
        memset(f, 0, EFX_SLOT_BYTES);           /* (a deep slot from rest beside it, in the same pool) */
        efx_slot_set(f, EF_PHASER, 0, kn);
        efx_slot_extras(f, xd);
        efx_slot_alloc(f, EFXP_TRACK);
        while (efx_clear_step() > 0)
            ;
        for (b = 0; b < 40; b++) {
            for (int i = 0; i < RN; i++)
                l[0][i] = r[0][i] = 0.3f * jet_noise(&rng);
            jet_block(s, 0.0f, b, l[0], r[0]);
        }
        run = efx_host_run(s);
        clr = efx_host_clear_steps;
        efx_slot_extras(s, xd);
        mode_ok = efx_host_mode(s, 0) == 2 && efx_host_mode(s, 1) == 1;
        for (; b < 48; b++) {
            for (int i = 0; i < RN; i++)
                in[i] = l[0][i] = r[0][i] = 0.3f * jet_noise(&rng);
            jet_block(s, 0.0f, b, l[0], r[0]);
            d = 0.0f;
            for (int i = 0; i < RN; i++)
                d = fm_maxf(d, fm_fabsf(l[0][i] - in[i]));
            wet &= d > 1e-3f;
            if (b == 40)
                mode_ok &= efx_host_mode(s, 1) == 1;   /* (the fade's block: jet's) */
            if (b == 41) {
                for (int i = 0; i < RN; i++)
                    l[1][i] = r[1][i] = in[i];
                jet_block(f, 0.0f, b, l[1], r[1]);
                q_fresh = efx_host_quiet(f);
                mode_ok &= efx_host_mode(s, 1) == 2 && efx_host_quiet(s) == q_fresh && q_fresh != 0u;
            }
        }
        check("jet -> deep: a block's fade on jet, then deep from rest on the same run (no re-ask, no clear)",
              mode_ok && efx_host_run(s) == run && run && efx_host_clear_steps == clr);
        check("jet -> deep: never a dry block", wet);
    }
    {   /* a SYNC turn is a mode change (its phase jump was a click): a block's fade on the old SYNC,
         * then the new from rest, on the same run with no clear */
        efx_slot_t *s = (efx_slot_t *)(void *)jb[0];
        const uint8_t x0[4] = {80, 1, 0, 0}, x2[4] = {80, 1, 2, 0}, x9[4] = {80, 2, 127, 0};
        uint32_t rng = 17, clr;
        const int16_t *run;
        int b, ok;
        jet_ready(s, x0, EFX_MAX, 100);
        for (b = 0; b < 20; b++) {
            for (int i = 0; i < RN; i++)
                l[0][i] = r[0][i] = 0.3f * jet_noise(&rng);
            jet_block(s, 0.0f, b, l[0], r[0]);
        }
        run = efx_host_run(s);
        clr = efx_host_clear_steps;
        efx_slot_extras(s, x2);
        ok = efx_host_mode(s, 0) == 1 + 3 * 2 && efx_host_mode(s, 1) == 1;
        for (; b < 22; b++) {
            for (int i = 0; i < RN; i++)
                l[0][i] = r[0][i] = 0.3f * jet_noise(&rng);
            jet_block(s, 0.0f, b, l[0], r[0]);
            ok &= efx_host_mode(s, 1) == (b == 20 ? 1 : 7);
        }
        efx_slot_extras(s, x9);
        ok &= efx_host_mode(s, 0) == 2 + 3 * 4;   /* (deep, a SYNC byte past the list: 8 bars) */
        check("jet: a SYNC turn fades a block on the old SYNC, then the new from rest on the same run (no clear)",
              ok && efx_host_run(s) == run && efx_host_clear_steps == clr);
    }
    {   /* a fade runs the old style: jet turned to deep and jet turned to the allpass fade the same jet, bit for bit */
        efx_slot_t *a = (efx_slot_t *)(void *)jb[0], *c = (efx_slot_t *)(void *)jb[1];
        const uint8_t xj[4] = {80, 1, 0, 0}, xd[4] = {80, 2, 0, 0}, xp[4] = {80, 0, 0, 0}, kn[4] = {50, 90, 23, 100};
        uint32_t rng = 5;
        int b, same = 1, wet = 1;
        jet_ready(a, xj, EFX_MAX, 100);
        memset(c, 0, EFX_SLOT_BYTES);
        efx_slot_set(c, EF_PHASER, 0, kn);
        efx_slot_extras(c, xj);
        efx_slot_alloc(c, EFXP_TRACK);
        while (efx_clear_step() > 0)
            ;
        for (b = 0; b < 41; b++) {
            if (b == 40) {
                efx_slot_extras(a, xd);
                efx_slot_extras(c, xp);
            }
            for (int i = 0; i < RN; i++)
                in[i] = l[0][i] = r[0][i] = l[1][i] = r[1][i] = 0.3f * jet_noise(&rng);
            jet_block(a, 0.0f, b, l[0], r[0]);
            jet_block(c, 0.0f, b, l[1], r[1]);
            same &= !memcmp(l[0], l[1], sizeof l[0]) && !memcmp(r[0], r[1], sizeof r[0]);
        }
        for (int i = 1; i < RN; i++)
            wet &= l[0][i] != in[i] || i > RN - 8;   /* (the fade's end: near dry) */
        check("a style's fade runs the old style (the running mode, not xt[1]): jet to deep as jet to the allpass",
              same && wet && efx_host_mode(a, 1) == 1 && efx_host_mode(c, 1) == 1);
    }
    {   /* the allpass -> jet: another memory class, re-asked and cleared, so the allpass's head states are never read
         * as jet's line */
        efx_slot_t *s = (efx_slot_t *)(void *)jb[0];
        const uint8_t xp[4] = {80, 0, 0, 0}, xj[4] = {80, 1, 0, 0};
        uint32_t rng = 9, clr;
        int b, seen = 0, zero = 1;
        jet_ready(s, xp, EFX_MAX, 100);
        for (b = 0; b < 40; b++) {
            for (int i = 0; i < RN; i++)
                l[0][i] = r[0][i] = 0.3f * jet_noise(&rng);
            jet_block(s, 0.0f, b, l[0], r[0]);
        }
        clr = efx_host_clear_steps;
        efx_slot_extras(s, xj);
        for (; b < 48; b++) {
            const int16_t *m;
            efx_slot_alloc(s, EFXP_TRACK);
            while (efx_clear_step() > 0)
                ;
            if (efx_slot_run_ef(s) == EF_OFF && (m = efx_host_run(s)) != 0) {   /* (jet about to start) */
                seen = 1;
                for (int i = 0; i < EFX_INS_N; i++)
                    zero &= m[i] == 0;
            }
            for (int i = 0; i < RN; i++)
                l[0][i] = r[0][i] = 0.3f * jet_noise(&rng);
            jet_block(s, 0.0f, b, l[0], r[0]);
        }
        check("the allpass -> jet: re-asked and cleared, jet starting on a clear block",
              seen && zero && efx_host_clear_steps > clr && efx_host_mode(s, 1) == 1 &&
              efx_slot_run_ef(s) == EF_PHASER);
    }
    {   /* the setters in either order: efx_slot_set alone gives the style the slot holds (Insert 1, slot a's clear),
         * extras then set as set then extras; the caller's mode never a phaser's */
        efx_slot_t *s = (efx_slot_t *)(void *)jb[0];
        const uint8_t kn[4] = {50, 90, 23, 100}, xd[4] = {80, 2, 0, 0}, xj[4] = {80, 1, 0, 0};
        int ok;
        memset(s, 0, EFX_SLOT_BYTES);
        efx_slot_set(s, EF_PHASER, 7, kn);
        ok = efx_host_mode(s, 0) == 0;          /* (a new phaser: its default style, whatever the caller's mode) */
        efx_slot_extras(s, xd);
        ok &= efx_host_mode(s, 0) == 2;
        efx_slot_set(s, EF_PHASER, 0, kn);
        ok &= efx_host_mode(s, 0) == 2;         /* (set alone: the style it holds) */
        efx_slot_extras(s, xj);
        efx_slot_set(s, EF_PHASER, 0, kn);
        ok &= efx_host_mode(s, 0) == 1;         /* (extras, then set) */
        efx_slot_set(s, EF_PHASER, 0, kn);
        efx_slot_extras(s, xd);
        ok &= efx_host_mode(s, 0) == 2;         /* (set, then extras) */
        efx_slot_want(s, EF_PHASER, 0);
        ok &= efx_host_mode(s, 0) == 2;         /* (efx_slot_want's the same rule) */
        efx_slot_set(s, EF_DRIVE, 0, kn);
        efx_slot_set(s, EF_PHASER, 0, kn);
        ok &= efx_host_mode(s, 0) == 0;         /* (another effect in between: the phaser's defaults) */
        check("phaser: the mode is the style, whichever setter last, either order", ok);
    }
    {   /* a style turn with the phaser refused: NO MEMORY (efx_slot_fits false); a slot that holds the phaser always
         * fits its other styles (the same one block) */
        efx_slot_t *s = (efx_slot_t *)(void *)jb[0], *o = (efx_slot_t *)(void *)jb[1];
        const uint8_t kn[4] = {0, 70, 0, 64}, xp[4] = {80, 0, 0, 0};
        int refused, held;
        memset(o, 0, EFX_SLOT_BYTES);
        jet_ready(s, xp, 1, 100);                /* (one block: the phaser holds it) */
        held = efx_slot_fits(s, EF_PHASER, 1, EFXP_TRACK) && efx_slot_fits(s, EF_PHASER, 2, EFXP_TRACK);
        efx_slot_free(s);
        efx_slot_set(o, EF_JUNO, 0, kn);        /* (another place takes the block) */
        efx_slot_alloc(o, EFXP_TRACK);
        efx_slot_alloc(s, EFXP_TRACK);
        refused = !efx_host_run(s) && !efx_slot_fits(s, EF_PHASER, 1, EFXP_TRACK) &&
                  !efx_slot_fits(s, EF_PHASER, 2, EFXP_TRACK);
        check("phaser: a style turn refused says NO MEMORY (efx_slot_fits 0); held, every style fits", refused && held);
    }
    efx_pool_set(pool, EFX_MAX);
    efx_pool_reset();
}
/* ---- the pool packed (efx.c pool_pack): an ask is refused only when the free blocks are too few in all, and a run that is
 * slid down for it plays on, sample for sample ----
 * The layout: a chorus (F, three blocks) at the pool's bottom, the subject (X) above it and two free blocks at the top.
 * F goes off at block PM_AT; the asker (G, a 1/32 delay: four blocks) finds three and two free, never four in a row,
 * so X has to move there. The same run with no asker is the reference: nothing moves there. */
#define PM_AT 24
#define PM_N NB
enum { PMF, PMX, PMG, PMS };
static uint8_t pmm[PMS][EFX_SLOT_BYTES] __attribute__((aligned(8)));
static float pmo[2][2][RN * PM_N], pmg[RN * PM_N];
static efx_slot_t *pm_slot(int i) { return (efx_slot_t *)(void *)pmm[i]; }
typedef struct {
    int ef, mode, place;               /* the subject, and its place (EP_*) */
    uint8_t xt[4];                     /* its extras */
    int to_ef;                         /* the effect it is changed to two blocks before, on a fade of four (0: none) */
    int reset_at;                      /* a project load at this block (0: none) */
    int race;                          /* the claims land inside the main loop's n-th clear step (0: between blocks) */
} pm_case_t;
static efx_slot_t *pm_by[EP_TRK0 + 2 * NTRK];
static void pm_place(void) { efx_place(pm_by, EP_TRK0 + 2 * NTRK); }
static int pm_hook_at;
static void pm_hook(void)
{
    if (pm_hook_at > 0 && --pm_hook_at == 0)
        pm_place();
}
static void pm_run(efx_slot_t *s, int place, float *l, float *r, int b)
{
    memcpy(l, rin + b * RN, sizeof(float) * RN);
    memcpy(r, rin + b * RN, sizeof(float) * RN);
    efx_slot_forget(s);
    if (ep_is_send(place))
        efx_send_run_lag(s, rin + b * RN, l, r, RN);
    else
        efx_slot_run(s, l, r, RN);
}
/* one run of a case -> 1 when the subject's run was moved; with an asker (ask) or without */
static int pm_go(const pm_case_t *c, int ask, int o)
{
    static const uint8_t fk[4] = {40, 64, 40, 100}, gk[4] = {0, 60, 60, 100}, off[4] = {0, 0, 0, 0};
    efx_slot_t *f = pm_slot(PMF), *x = pm_slot(PMX), *g = pm_slot(PMG);
    const int16_t *at0 = 0;
    uint8_t k[4], gx[4];
    int i, b, moved = 0;
    memset(pmm, 0, sizeof pmm);
    memset(pm_by, 0, sizeof pm_by);
    for (i = 0; i < 3; i++)
        k[i] = EFX[c->ef].def[i];
    if (c->ef == EF_DELAY)
        k[0] = 28;                                 /* (1/16: 22 blocks, so its echoes sound at the move and go on after) */
    k[3] = 90;
    efx_slot_set(f, EF_CHORUS, 0, fk);
    efx_slot_set(x, c->ef, c->mode, k);
    efx_slot_extras(x, c->xt);
    efx_pool_set(pool, 3 + efx_slot_need(x, efx_place_ask(c->place)) + 2);
    for (i = 0; i < efx_nb * EFX_INS_N; i++)
        pool[i] = (int16_t)0x5A5A;                 /* (what the pool forgot to clear would sound) */
    pm_by[EP_FX1] = f;                             /* (the first claim: the pool's bottom, on the case's own terms) */
    if (c->place == EP_FX1) {
        pm_by[EP_FX1] = 0;
        efx_slot_alloc(f, EFXP_SEND);
        pm_by[EP_FX2] = f;
    }
    pm_by[c->place] = x;
    efx_block(c->to_ef ? 4 * RN : RN);
    for (b = 0; b < PM_N; b++) {
        if (b == PM_AT) {
            efx_slot_set(f, EF_OFF, 0, off);
            if (ask) {
                efx_slot_set(g, EF_DELAY, 0, gk);
                for (i = 0; i < 4; i++)
                    gx[i] = EFX[EF_DELAY].xdef[i];
                efx_slot_extras(g, gx);
            }
            pm_by[EP_TRACK(NTRK - 1, 1)] = g;
        }
        if (b == PM_AT - 2 && c->to_ef) {
            for (i = 0; i < 3; i++)
                k[i] = EFX[c->to_ef].def[i];
            efx_slot_set(x, c->to_ef, 0, k);
        }
        if (c->reset_at && b == c->reset_at)
            efx_pool_reset();
        if (c->race && b == PM_AT) {           /* (the hole stale again, so the main loop is zeroing it) */
            static uint8_t tm[EFX_SLOT_BYTES] __attribute__((aligned(8)));
            efx_slot_t *t = (efx_slot_t *)(void *)tm;
            memset(tm, 0, sizeof tm);
            efx_slot_free(f);
            efx_slot_set(t, EF_CHORUS, 0, fk);
            efx_slot_alloc(t, EFXP_TRACK);
            efx_slot_free(t);
            pm_hook_at = c->race;
            efx_host_clear_hook = pm_hook;
            while (pm_hook_at > 0 && efx_clear_step() > 0)
                ;
            efx_host_clear_hook = 0;
        } else
            pm_place();
        while (efx_clear_step() > 0)
            ;
        if (b == PM_AT - 1)
            at0 = efx_host_run(x);
        if (b == PM_AT)
            moved = at0 && efx_host_run(x) == pool && at0 != pool;
        pm_run(f, EP_TRK0, pmg + b * RN, wet + b * RN, b);
        pm_run(x, c->place, pmo[o][0] + b * RN, pmo[o][1] + b * RN, b);
        if (ask && b >= PM_AT)
            pm_run(g, EP_TRK0, pmg + b * RN, wet + b * RN, b);
    }
    return moved;
}
static void pm_case(const char *what, const pm_case_t *c)
{
    const int still = pm_go(c, 0, 0), moved = pm_go(c, 1, 1);
    const int same = !memcmp(pmo[0], pmo[1], sizeof pmo[0]);
    char nm[160];
    double e = 0.0;
    int i;
    for (i = PM_AT * RN; i < PM_N * RN; i++)
        e += fabs((double)(ep_is_send(c->place) ? pmo[1][0][i] : pmo[1][0][i] - rin[i]));
    snprintf(nm, sizeof nm, "pool: %s moved: asker held, bit for bit", what);
    check(nm, !still && moved && same && e > 1.0 && (c->reset_at || efx_slot_run_ef(pm_slot(PMG)) == EF_DELAY));
}
static void pool_pack_test(void)
{
    static const int modes[] = {RV_PLATE, RV_LUSH, RV_LUSH_S, RV_SHIMMER, RV_HALL};
    pm_case_t c = {EF_CHORUS, 0, EP_TRK0, {0, 0, 0, 0}, 0, 0, 0};
    unsigned i, p;
    efx_block(RN);
    efx_tempo(120.0f);
    {   /* the bug: five blocks free in two places, an ask of four */
        efx_slot_t *g = pm_slot(PMG);
        pm_go(&c, 1, 1);
        check("pool: four blocks of five free, not in a row: the ask is held", efx_slot_held(g) && efx_free_blocks() == 1);
        pm_go(&c, 0, 1);
        check("pool: the page's question says so before the ask", efx_free_blocks() == 5 &&
              efx_slot_fits(g, EF_CHORUS, 0, EFXP_TRACK) && efx_slot_fits(0, EF_CHORUS, 0, EFXP_TRACK) &&
              !efx_slot_fits(g, EF_DELAY, 0, EFXP_TRACK) && efx_slot_fits(pm_slot(PMX), EF_CHORUS, 0, EFXP_TRACK) &&
              !efx_slot_fits(pm_slot(PMX), EF_DELAY, 0, EFXP_TRACK));
    }
    {   /* twelve free in two places, asked for a plate (twelve) and a thirteen */
        static const uint8_t k[4] = {0, 60, 60, 100};
        efx_slot_t *f = pm_slot(PMF), *x = pm_slot(PMX);
        efx_pool_set(pool, 15);
        memset(pmm, 0, sizeof pmm);
        efx_slot_set(f, EF_DELAY, 0, k);
        efx_slot_alloc(f, EFXP_TRACK);
        efx_slot_set(x, EF_CHORUS, 0, k);
        efx_slot_alloc(x, EFXP_TRACK);
        efx_slot_free(f);
        check("pool: the page's question counts free blocks wherever they are", efx_free_blocks() == 12 &&
              efx_fit(&efx_send_used, 12) == 0 && efx_slot_fits(f, EF_REVERB, RV_PLATE, EFXP_TRACK) &&
              !efx_slot_fits(f, EF_REVERB, RV_LUSH_S, EFXP_TRACK));
    }
    for (p = 0; p < 3; p++) {                       /* every effect with a run, in the three kinds of place */
        static const int pl[] = {EP_TRK0, EP_FX1, EP_MSTR};
        static const char *const pn[] = {"track", "send", "master"};
        char nm[96];
        int ef;
        c = (pm_case_t){0, 0, pl[p], {0, 0, 0, 0}, 0, 0, 0};
        for (ef = 1; ef < NEF; ef++) {
            for (i = 0; i < 4; i++)
                c.xt[i] = EFX[ef].xdef[i];
            c.ef = ef;
            for (i = 0; i < (ef == EF_REVERB ? sizeof modes / sizeof modes[0] : 1); i++) {
                c.mode = ef == EF_REVERB ? modes[i] : 0;
                if (!efx_need(ef, c.mode, efx_place_ask(pl[p])))
                    continue;
                snprintf(nm, sizeof nm, "%s %s", pn[p], ef == EF_REVERB ? RV_NAME[c.mode] : EFX[ef].name);
                pm_case(nm, &c);
            }
        }
        c.ef = EF_PHASER, c.mode = 0, c.xt[0] = 100, c.xt[1] = 1, c.xt[2] = c.xt[3] = 0;
        snprintf(nm, sizeof nm, "%s jet", pn[p]);
        pm_case(nm, &c);
        c.ef = EF_DELAY, c.xt[0] = 64, c.xt[1] = 90, c.xt[2] = 70, c.xt[3] = 90;
        snprintf(nm, sizeof nm, "%s delay with wobble and smear", pn[p]);
        pm_case(nm, &c);
        c.to_ef = EF_PHASER;                       /* (on its fade to another effect, its smear still working) */
        snprintf(nm, sizeof nm, "%s delay fading to a phaser", pn[p]);
        pm_case(nm, &c);
    }
    c = (pm_case_t){EF_DELAY, 0, EP_TRK0, {64, 127, 0, 0}, 0, PM_AT + 6, 0};
    pm_case("a delay, then a project load,", &c);
    c.reset_at = PM_AT;                             /* (every run given back in the block that would have moved it) */
    pm_go(&c, 0, 0);
    pm_go(&c, 1, 1);
    check("pool: a project load in the move's own block: nothing of the old runs kept, bit for bit",
          !memcmp(pmo[0], pmo[1], sizeof pmo[0]));
    {   /* the claims inside a clear step, at each block of the hole and inside one: the step writes no zero after them */
        static const int at[] = {1, 2, 9, 16, 17, 40, 48};
        int ok = 1;
        c = (pm_case_t){EF_REVERB, RV_LUSH_S, EP_TRK0, {0, 0, 0, 0}, 0, 0, 0};
        for (i = 0; i < 4; i++)
            c.xt[i] = EFX[EF_REVERB].xdef[i];
        for (i = 0; i < sizeof at / sizeof at[0]; i++) {
            c.race = 0;
            pm_go(&c, 0, 0);
            c.race = at[i];
            ok &= pm_go(&c, 1, 1) && !memcmp(pmo[0], pmo[1], sizeof pmo[0]);
        }
        check("pool: a move inside a clear step of the hole it fills: no zero lands in it, bit for bit", ok);
    }
    {   /* a run moved before it is clear: its stale blocks are stale where they went, and the clear starts them over */
        static const uint8_t k[4] = {40, 64, 40, 100};
        efx_slot_t *f = pm_slot(PMF), *x = pm_slot(PMX), *g = pm_slot(PMG);
        int n, j, ok = 1;
        for (n = 0; n < 7 * 16; n += 5) {
            const int16_t *m;
            memset(pmm, 0, sizeof pmm);
            memset(pm_by, 0, sizeof pm_by);
            efx_pool_set(pool, 8);
            for (j = 0; j < 8 * EFX_INS_N; j++)
                pool[j] = (int16_t)0x5A5A;
            pm_by[EP_TRK0] = f, pm_by[EP_TRK0 + 1] = x, pm_by[EP_TRK0 + 2] = g;
            efx_slot_set(f, EF_CHORUS, 0, k);
            efx_slot_set(x, EF_CHORUS, 0, k);
            pm_place();
            for (j = 0; j < n; j++)
                efx_clear_step();
            efx_slot_set(f, EF_OFF, 0, k);
            efx_slot_set(g, EF_DELAY, 0, zxt);     /* (four blocks: 1/32) */
            pm_place();
            while (efx_clear_step() > 0)
                ;
            m = efx_host_run(x);
            ok &= m == pool && efx_slot_held(g);
            for (j = 0; ok && j < 7 * EFX_INS_N; j++)
                ok &= pool[j] == 0;
        }
        check("pool: a run moved part cleared is all clear before it starts", ok);
    }
    {   /* and the clear's cursor, part way into the block a playing run is moved onto: given out again before the next
         * step, that block is zeroed from its start */
        static const uint8_t k[4] = {40, 64, 40, 100};
        efx_slot_t *f = pm_slot(PMF), *x = pm_slot(PMX), *g = pm_slot(PMG);
        static float l[RN], r[RN];
        const int16_t *m;
        int j, b, was, ok;
        memset(pmm, 0, sizeof pmm);
        memset(pm_by, 0, sizeof pm_by);
        efx_pool_set(pool, 6);
        pm_by[EP_TRK0] = f, pm_by[EP_TRK0 + 1] = x, pm_by[EP_TRK0 + 2] = g;
        efx_slot_set(f, EF_CHORUS, 0, k);
        efx_slot_set(x, EF_JUNO, 0, k);
        pm_place();
        while (efx_clear_step() > 0)
            ;
        for (b = 0; b < 8; b++)
            pm_run(x, EP_TRK0, l, r, b);
        efx_slot_free(f);
        pm_place();                                /* (the chorus's three blocks stale again) */
        for (j = 0; j < 5; j++)
            efx_clear_step();
        efx_slot_set(f, EF_OFF, 0, k);
        efx_slot_set(g, EF_DELAY, 0, zxt);
        pm_place();
        was = efx_host_run(x) == pool && efx_slot_held(g) && pool[1] != 0;
        efx_slot_free(x);
        pm_place();
        while (efx_clear_step() > 0)
            ;
        m = efx_host_run(x);
        ok = was && m == pool;
        for (j = 0; ok && j < EFX_INS_N; j++)
            ok &= m[j] == 0;
        check("pool: a block the clear was part way into, moved onto and given out again, is zeroed whole", ok);
    }
    {   /* a delay whose line grows into room only a move makes: the same samples as in a pool with room to spare */
        static const uint8_t k0[4] = {28, 60, 60, 80}, k1[4] = {56, 60, 60, 80}, ck[4] = {40, 64, 40, 100};
        int o, b, same;
        for (o = 0; o < 2; o++) {
            efx_slot_t *d = pm_slot(PMX), *ch = pm_slot(PMF);
            int n0, n1;
            memset(pmm, 0, sizeof pmm);
            memset(pm_by, 0, sizeof pm_by);
            efx_slot_set(d, EF_DELAY, 0, k1);
            n1 = efx_slot_need(d, EFXP_TRACK);
            efx_slot_set(d, EF_DELAY, 0, k0);
            n0 = efx_slot_need(d, EFXP_TRACK);
            efx_slot_set(ch, EF_CHORUS, 0, ck);
            efx_pool_set(pool, o ? n1 + 3 : (int)EFX_MAX);
            pm_by[EP_TRK0] = d, pm_by[EP_TRK0 + 1] = ch;
            for (b = 0; b < PM_N; b++) {
                if (b == PM_AT)
                    efx_slot_set(d, EF_DELAY, 0, k1);
                pm_place();
                while (efx_clear_step() > 0)
                    ;
                pm_run(ch, EP_TRK0, pmo[o][1] + b * RN, wet + b * RN, b);
                pm_run(d, EP_TRK0, pmo[o][0] + b * RN, wet + b * RN, b);
            }
            if (o)
                check("pool: a delay grown into room a move made, the chorus over it moved to the bottom",
                      n1 > n0 && n1 > 7 && efx_slot_held(d) && efx_free_blocks() == 0 && efx_host_run(ch) == pool);
        }
        same = !memcmp(pmo[0], pmo[1], sizeof pmo[0]);
        check("pool: and both sound as in a pool with room to spare, no dry ramp between", same);
    }
    {   /* two lines grown in one block (a slower tempo), each needing a move: one packing a block, the second ask waits for
         * the next one with its dry still held -- never ramped back as a refusal's */
        static const uint8_t k0[4] = {28, 60, 60, 64}, k1[4] = {56, 60, 60, 64}, ck[4] = {40, 64, 40, 100};
        static uint8_t m4[4][EFX_SLOT_BYTES] __attribute__((aligned(8)));
        efx_slot_t *s[4];
        int j, b, n1 = 0, late = -1, ok = 1, hold = 1;
        memset(m4, 0, sizeof m4);
        memset(pm_by, 0, sizeof pm_by);
        for (j = 0; j < 4; j++) {
            s[j] = (efx_slot_t *)(void *)m4[j];
            pm_by[EP_TRK0 + j] = s[j];
            if (!(j & 1)) {
                efx_slot_set(s[j], EF_DELAY, 0, k1);
                n1 = efx_slot_need(s[j], EFXP_TRACK);
            }
            efx_slot_set(s[j], j & 1 ? EF_CHORUS : EF_DELAY, 0, j & 1 ? ck : k0);
        }
        efx_pool_set(pool, 2 * (n1 + 3));
        for (b = 0; b < PM_N; b++) {
            int got0, got2;
            if (b == PM_AT)
                for (j = 0; j < 4; j += 2)
                    efx_slot_set(s[j], EF_DELAY, 0, k1);
            pm_place();
            while (efx_clear_step() > 0)
                ;
            got0 = efx_host_run(s[0]) != 0, got2 = efx_host_run(s[2]) != 0;
            for (j = 0; j < 4; j++)
                pm_run(s[j], EP_TRK0, pmo[1][0] + b * RN, pmo[1][1] + b * RN, b);
            if (b > PM_AT && got0 && !got2) {      /* (s[2]'s block is run again below only to read: it rendered dry) */
                float l[RN], r[RN];
                late = b;
                memcpy(l, rin + b * RN, sizeof l);
                memcpy(r, rin + b * RN, sizeof r);
                efx_slot_run(s[2], l, r, RN);
                for (j = 0; j < RN; j++)
                    hold &= fabsf(l[j] - rin[b * RN + j] * (1.0f - 64.0f / 127.0f)) < 0.02f;
            }
        }
        for (j = 0; j < 4; j++)
            ok &= efx_slot_held(s[j]) && efx_slot_run_ef(s[j]) == (j & 1 ? EF_CHORUS : EF_DELAY);
        check("pool: two lines grown in one block are both held, the second a block later", ok && late == PM_AT + 4 &&
              efx_free_blocks() == 0);
        check("pool: and the one that waits keeps its dry at its mix's share", hold && late > 0);
    }
    efx_block(RN);
    efx_pool_set(pool, EFX_MAX);
}
/* ---- a delay asked for a longer time than the pool has room for (efx.h) ----
 * A delay at 1/16 in a pool of its run's blocks and a chorus' over it, so none is free; its page is turned at DH_AT so its
 * line would have to be longer. It plays on as if it had not been turned, bit for bit, and grows once there is room */
#define DH_AT 24
enum { DH_NONE, DH_TIME, DH_FINE, DH_WOB, DH_SMEAR, DH_TEMPO, DH_N, DH_OFF };
typedef struct {
    int kind, place;                   /* what is turned (DH_*), and whose delay it is (EP_*) */
    int spare;                         /* blocks free beside the two runs */
    int free_at;                       /* the chorus off at this block (0: never) */
    int back_at;                       /* the page turned back at this block (0: never) */
    int take_at;                       /* another place asks for a chorus at this block (0: never) */
    int shed_at, shed_to;              /* the guard's shed, from a block to another (0: never) */
    int to_ef;                         /* the effect picked at take_at in place of the delay (0: none) */
    int wob;                           /* its wobble before the turn */
    int slow;                          /* the clear's steps a block after the turn (0: all of them) */
} dh_case_t;
static struct {
    int held;                          /* the page's question, 1 in every block */
    int need0, need1;                  /* the asks before the turn and after it */
    int32_t t0, t1;                    /* the times, frames: before the turn and as turned */
    int32_t target;                    /* the kernel's at the end */
    int gone;                          /* blocks after the turn in which it did not run */
    uint32_t shed_renders;             /* the kernel's blocks while shed, but for the shed's fade */
    int fine;
    int now;                           /* what the page's time knob is told at the end (efx_slot_time) */
} dh;
static void dh_set(efx_slot_t *s, int kind, int wob)
{
    const uint8_t k[4] = {(uint8_t)fx_delay_at(kind == DH_TIME ? 6 : 3), 80, 64, 100};
    const uint8_t x[4] = {(uint8_t)(kind == DH_FINE ? 127 : dh.fine), 127, (uint8_t)(kind == DH_WOB ? 127 : wob),
                          kind == DH_SMEAR ? 127 : 0};
    efx_slot_set(s, EF_DELAY, 0, k);
    efx_slot_extras(s, x);
    efx_tempo(kind == DH_TEMPO ? 80.0f : 120.0f);
}
static void dh_go(const dh_case_t *c, int o)
{
    static const uint8_t ck[4] = {40, 64, 40, 100}, none[4] = {0, 0, 0, 0}, rk[4] = {64, 64, 56, 100};
    efx_slot_t *d = pm_slot(PMX), *ch = pm_slot(PMF), *g = pm_slot(PMG);
    const int ask = efx_place_ask(c->place);
    int b, q;
    memset(pmm, 0, sizeof pmm);
    memset(pm_by, 0, sizeof pm_by);
    memset(&dh, 0, sizeof dh);
    /* (a fine at which the run's last block has no room left for wobble's 92 a side) */
    for (dh.fine = 10; dh.fine < 64; dh.fine++) {
        dh_set(d, DH_NONE, 0);
        dh.need0 = efx_slot_need(d, ask);
        dh_set(d, DH_WOB, 0);
        if (efx_slot_need(d, ask) > dh.need0)
            break;
    }
    dh_set(d, c->kind, c->wob);
    dh.need1 = efx_slot_need(d, ask);
    dh.t1 = 2 * fx_delay_line(fx_delay_at(c->kind == DH_TIME ? 6 : 3), c->kind == DH_FINE ? 127 : dh.fine,
                              c->kind == DH_TEMPO ? 80.0f : 120.0f);
    dh_set(d, DH_NONE, c->wob);
    dh.need0 = efx_slot_need(d, ask);
    dh.t0 = 2 * fx_delay_line(fx_delay_at(3), dh.fine, 120.0f);
    efx_slot_set(ch, EF_CHORUS, 0, ck);
    efx_pool_set(pool, dh.need0 + 3 + c->spare);
    for (b = 0; b < efx_nb * EFX_INS_N; b++)
        pool[b] = (int16_t)0x5A5A;
    pm_by[c->place] = d;
    pm_by[EP_TRK0 + 3] = ch;
    pm_by[EP_FX2] = g;                             /* (it claims before a track and the master, after FX 1) */
    dh.held = 1;
    for (b = 0; b < PM_N; b++) {
        uint32_t r0;
        if (b == DH_AT)
            dh_set(d, c->kind, c->wob);
        if (b == DH_AT && c->kind == DH_OFF)
            efx_slot_set(d, EF_OFF, 0, none);
        if (c->back_at && b == c->back_at)
            dh_set(d, DH_NONE, c->wob);
        if (c->free_at && b == c->free_at)
            efx_slot_set(ch, EF_OFF, 0, none);
        if (c->take_at && b == c->take_at) {
            if (c->to_ef)
                efx_slot_set(d, c->to_ef, RV_LUSH, rk);
            else
                efx_slot_set(g, EF_CHORUS, 0, ck);
        }
        if (c->shed_to && b == c->shed_at)
            efx_slot_shed(d, 1);
        if (c->shed_to && b == c->shed_to)
            efx_slot_shed(d, 0);
        dh.held &= b == 0 || efx_slot_held(d);     /* (the page, before the block and after its claims) */
        pm_place();
        dh.held &= efx_slot_held(d);
        for (q = 0; (!c->slow || b < DH_AT || q < c->slow) && efx_clear_step() > 0; q++)
            ;
        r0 = efx_host_renders;
        pm_run(d, c->place, pmo[o][0] + b * RN, pmo[o][1] + b * RN, b);
        dh.gone += b >= DH_AT && efx_host_renders == r0;
        if (b >= c->shed_at + 3 && b < c->shed_to)
            dh.shed_renders += efx_host_renders - r0;
        dh.held &= efx_slot_held(d);
        pm_run(ch, EP_TRK0 + 3, wet + b * RN, wetr + b * RN, b);
        pm_run(g, EP_FX2, wet + b * RN, wetr + b * RN, b);
    }
    dh.target = efx_host_delay_target(d);
    dh.now = efx_slot_time(d, fx_delay_at(c->kind == DH_TIME && !c->back_at ? 6 : 3));
    efx_tempo(120.0f);
}
static int dh_near(int32_t a, int32_t b) { return a - b <= 2 && b - a <= 2; }
/* from block a to block b the two runs are the same samples */
static int dh_same(int a, int b)
{
    return !memcmp(pmo[0][0] + a * RN, pmo[1][0] + a * RN, sizeof(float) * (size_t)((b - a) * RN)) &&
           !memcmp(pmo[0][1] + a * RN, pmo[1][1] + a * RN, sizeof(float) * (size_t)((b - a) * RN));
}
static void delay_hold_test(void)
{
    static const char *const KN[DH_N] = {"nothing", "time", "fine", "wobble", "smear", "tempo"};
    static const int PL[3] = {EP_FX1, EP_MSTR, EP_TRK0};
    static const char *const PN[3] = {"a send", "the master", "a track"};
    const float dg = 1.0f - 100.0f / 127.0f;
    char name[160];
    int q, p, w, i, ok;
    printf("-- a delay asked for a longer time than the pool has room for\n");
    sig_fill(rin, RN * NB);
    efx_block(RN);
    for (p = 0; p < 3; p++)
        for (w = 0; w < 2; w++) {
            dh_go(&(dh_case_t){.kind = DH_NONE, .place = PL[p], .wob = w * 90}, 0);
            for (q = DH_TIME; q < DH_N; q++) {
                if (w && q == DH_WOB)
                    continue;
                dh_go(&(dh_case_t){.kind = q, .place = PL[p], .wob = w * 90}, 1);
                snprintf(name, sizeof name, "%s%s, %s turned past its room: plays on, bit for bit, and is held", PN[p],
                         w ? " under wobble" : "", KN[q]);
                check(name, dh.now == (q == DH_TEMPO ? 128 + (dh.t0 * 10 + 220) / 441 : 3) && dh.need1 > dh.need0 && dh_same(0, PM_N) && dh.held && !dh.gone && dh_near(dh.target, dh.t0));
            }
        }
    for (p = 0; p < 3; p++)
        for (q = DH_TIME; q < DH_N; q++) {
            dh_go(&(dh_case_t){.kind = DH_NONE, .place = PL[p]}, 0);
            dh_go(&(dh_case_t){.kind = q, .place = PL[p], .spare = 24, .free_at = 30}, 1);
            snprintf(name, sizeof name, "%s, %s turned with room for it: grows, held in every block of it", PN[p], KN[q]);
            check(name, dh.now == -1 && dh.held && dh.gone < 3 && dh_near(dh.target, dh.t1) && !dh_same(DH_AT, DH_AT + 1));
        }
    for (q = DH_TIME; q < DH_N; q++) {
        /* (the chorus' three blocks are enough for each but the time's 1/8 and the tempo's: their pool has the rest) */
        dh_go(&(dh_case_t){.kind = q, .place = EP_TRK0}, 1);
        i = dh.need1 - dh.need0 - 3 > 0 ? dh.need1 - dh.need0 - 3 : 0;
        dh_go(&(dh_case_t){.kind = DH_NONE, .place = EP_TRK0, .spare = i}, 0);
        dh_go(&(dh_case_t){.kind = q, .place = EP_TRK0, .spare = i, .free_at = 34}, 1);
        snprintf(name, sizeof name, "%s waits, then the memory comes free: it grows to the new time", KN[q]);
        check(name, dh_same(0, 34) && !dh_same(34, 38) && dh.held && dh_near(dh.target, dh.t1));
    }
    dh_go(&(dh_case_t){.kind = DH_NONE, .place = EP_TRK0}, 0);
    dh_go(&(dh_case_t){.kind = DH_TIME, .place = EP_TRK0, .back_at = 32, .free_at = 34}, 1);
    check("the time turned back while it waits: never a break, and the memory that comes free after is not taken",
          dh_same(0, PM_N) && dh.held && dh_near(dh.target, dh.t0) && efx_free_blocks() == 3);
    for (q = DH_TIME; q < DH_N; q++) {
        /* its fade has begun when another place takes the blocks it was for */
        dh_go(&(dh_case_t){.kind = q, .place = EP_TRK0}, 1);
        i = dh.need1 - dh.need0 > 3 ? dh.need1 - dh.need0 : 3;
        dh_go(&(dh_case_t){.kind = q, .place = EP_TRK0, .spare = i, .take_at = DH_AT + 2, .slow = 40}, 1);
        ok = dh.held && dh.gone > 0 && dh.gone < 6 && efx_slot_held(pm_slot(PMG)) && efx_free_blocks() == i - 3;
        for (i = (DH_AT + 4) * RN; i < (DH_AT + 4 + dh.gone) * RN; i++)
            ok &= fabsf(pmo[1][0][i] - dg * rin[i]) < 1e-5f;
        for (i = 0, w = 0; i < 8 * RN; i++)
            w |= fabsf(pmo[1][0][(PM_N - 8) * RN + i] - dg * rin[(PM_N - 8) * RN + i]) > 0.01f;
        snprintf(name, sizeof name, "%s, its memory taken during the fade: it starts again at the time it had", KN[q]);
        check(name, ok && w && dh_near(dh.target, dh.t0));
    }
    dh_go(&(dh_case_t){.kind = DH_NONE, .place = EP_TRK0, .shed_at = 34, .shed_to = 44}, 0);
    dh_go(&(dh_case_t){.kind = DH_TIME, .place = EP_TRK0, .shed_at = 34, .shed_to = 44}, 1);
    check("the guard's shed while it waits: the same samples, its kernel stopped, back at the time it had",
          dh_same(0, PM_N) && dh.held && !dh.shed_renders && dh_near(dh.target, dh.t0));
    {   /* another effect picked while its line grows, one the pool has no room for: the dry goes back to whole over a block,
         * from the share the fade held it at */
        float step = 0.0f;
        dh_go(&(dh_case_t){.kind = DH_FINE, .place = EP_TRK0, .spare = 6, .take_at = DH_AT + 2, .to_ef = EF_REVERB}, 1);
        for (i = 1; i < RN; i++)
            step = fm_maxf(step, fabsf(pmo[1][0][(DH_AT + 4) * RN + i] - pmo[1][0][(DH_AT + 4) * RN + i - 1]));
        ok = fabsf(pmo[1][0][(DH_AT + 4) * RN] - dg * rin[(DH_AT + 4) * RN]) < 1e-3f;
        for (i = (DH_AT + 5) * RN; i < PM_N * RN; i++)
            ok &= pmo[1][0][i] == rin[i];
        check("a refused effect picked while a line grows: the dry back to whole over a block, no step", ok && step < 0.1f &&
              !efx_slot_held(pm_slot(PMX)));
    }
    {   /* back at the time it had before its fade has ended, or off and on again within it: a line with nothing of before in
         * it (a send, whose return is its wet alone: silence till the first echo) */
        for (q = 0; q < 2; q++) {
            float m = 0.0f, e = 0.0f;
            dh_go(&(dh_case_t){.kind = q ? DH_OFF : DH_TIME, .place = EP_FX1, .spare = 24, .back_at = DH_AT + (q ? 1 : 2)}, 1);
            for (i = (DH_AT + 4) * RN; i < (DH_AT + 18) * RN; i++)
                m = fm_maxf(m, fabsf(pmo[1][0][i]));
            for (i = (PM_N - 12) * RN; i < PM_N * RN; i++)
                e = fm_maxf(e, fabsf(pmo[1][0][i]));
            check(q ? "off and on again within its fade: it starts on an empty line, no old echoes"
                    : "turned back within the grow's fade: it starts on an empty line, no old echoes",
                  m < 1e-6f && e > 0.05f && dh.held && dh_near(dh.target, dh.t0));
        }
    }
    {   /* an effect changed to one of more blocks: not refused while there is room, refused from the start where there is none */
        static const uint8_t ck[4] = {40, 64, 40, 100}, rk[4] = {64, 64, 56, 100};
        int b, held = 1, never = 1;
        for (q = 0; q < 2; q++) {
            efx_slot_t *s = pm_slot(PMX);
            memset(pmm, 0, sizeof pmm);
            memset(pm_by, 0, sizeof pm_by);
            pm_by[EP_TRK0] = s;
            efx_pool_set(pool, q ? 16 : 40);
            efx_slot_set(s, EF_CHORUS, 0, ck);
            for (b = 0; b < 40; b++) {
                if (b == 8)
                    efx_slot_set(s, EF_REVERB, RV_LUSH, rk);
                for (w = 0; b >= 8 && w < 3; w++) {   /* (the page: before the claims, after them, after the block) */
                    if (w == 1)
                        pm_place();
                    if (w == 2)
                        pm_run(s, EP_TRK0, wet, wetr, 0);
                    if (q)
                        never &= !efx_slot_held(s);
                    else
                        held &= efx_slot_held(s);
                }
                if (b < 8) {
                    pm_place();
                    pm_run(s, EP_TRK0, wet, wetr, 0);
                }
                for (i = 0; i < 100 && efx_clear_step() > 0; i++)
                    ;
            }
            if (!q)
                held &= efx_slot_run_ef(s) == EF_REVERB;
        }
        check("an effect changed to a bigger one with room for it: never called refused", held);
        check("and with no room: refused in every block", never);
    }
    {   /* two lines grow in one block, each needing the pool packed, so the second waits a block; a send takes its room at
         * that block's start */
        static const uint8_t k0[4] = {28, 60, 60, 64}, k1[4] = {56, 60, 60, 64}, ck[4] = {40, 64, 40, 100};
        static uint8_t m4[5][EFX_SLOT_BYTES] __attribute__((aligned(8)));
        efx_slot_t *s[5];
        int b, j, n1 = 0;
        memset(m4, 0, sizeof m4);
        memset(pm_by, 0, sizeof pm_by);
        for (j = 0; j < 5; j++)
            s[j] = (efx_slot_t *)(void *)m4[j];
        efx_slot_set(s[0], EF_DELAY, 0, k1);
        n1 = efx_slot_need(s[0], EFXP_TRACK);
        for (j = 0; j < 4; j++) {
            pm_by[EP_TRK0 + j] = s[j];
            efx_slot_set(s[j], j & 1 ? EF_CHORUS : EF_DELAY, 0, j & 1 ? ck : k0);
        }
        pm_by[EP_FX1] = s[4];
        efx_pool_set(pool, 2 * (n1 + 3));
        ok = 1;
        for (b = 0; b < PM_N; b++) {
            if (b == PM_AT)
                efx_slot_set(s[0], EF_DELAY, 0, k1), efx_slot_set(s[2], EF_DELAY, 0, k1);
            if (b == PM_AT + 5)
                efx_slot_set(s[4], EF_CHORUS, 0, ck);
            pm_place();
            ok &= efx_slot_held(s[2]);
            while (efx_clear_step() > 0)
                ;
            for (j = 0; j < 4; j++)
                pm_run(s[j], EP_TRK0, pmo[1][0] + b * RN, pmo[1][1] + b * RN, b);
            pm_run(s[4], EP_FX1, wet, wetr, 0);
        }
        check("a line that waits a block for the packing, its room taken then: it starts again at the time it had",
              ok && efx_slot_run_ef(s[0]) == EF_DELAY && efx_slot_run_ef(s[4]) == EF_CHORUS && efx_slot_run_ef(s[2]) == EF_DELAY &&
              dh_near(efx_host_delay_target(s[2]), 2 * fx_delay_line(k0[0], 64, 120.0f)));
    }
    {   /* turned a division a block, up past the room: it stays at the last that fits */
        efx_slot_t *s = (efx_slot_t *)(void *)slb;
        static const uint8_t x[4] = {64, 127, 0, 0};
        static const int DV[5] = {3, 4, 5, 7, 9};
        uint8_t k[4] = {(uint8_t)fx_delay_at(6), 56, 64, 100};
        int b;
        efx_slot_set(s, EF_DELAY, 0, k);
        efx_slot_extras(s, x);
        efx_pool_set(pool, efx_slot_need(s, EFXP_TRACK));
        slot_ready(s, EF_DELAY, 0, k, x, EFXP_TRACK);
        for (b = 0; b < NB; b++) {
            if (b >= 8 && b < 13) {
                k[0] = (uint8_t)fx_delay_at(DV[b - 8]);
                efx_slot_set(s, EF_DELAY, 0, k);
            }
            efx_slot_alloc(s, EFXP_TRACK);
            slot_block(s, b);
        }
        check("turned up a division a block, past the room: it settles at the last one that fits",
              dh_near(efx_host_delay_target(s), 2 * fx_delay_line(fx_delay_at(5), 64, 120.0f)) && efx_slot_held(s));
    }
    efx_pool_set(pool, EFX_MAX);
}
int main(void)
{
    res_base();                                /* the frames tables, as app_init sets them (tests/host/res_base.h) */
    {   /* (first, before any efx_song_set: the feed as it boots) a gate run with no place fed finishes and is finite --
         * the feed's increment boots at 120 BPM's, not 0, where the kernel's step count was inf and its loop never
         * ended (slew_test hung there, 2026-12-18) */
        efx_slot_t *s = (efx_slot_t *)(void *)slb;
        const uint8_t kn[4] = {3, 45, 64, 127}, xt[4] = {0, 5, 0, 0};
        int ok = efx_song_inc > 0.0f, opened = 0;
        gate_ready(s, kn, xt);
        for (int b = 0; ok && b < 32; b++) {   /* (only with an increment: a 0 here would hang, not fail) */
            for (int i = 0; i < RN; i++)
                rl[i] = rr[i] = 0.5f;
            efx_slot_run(s, rl, rr, RN);
            for (int i = 0; i < RN; i++) {
                ok &= isfinite(rl[i]) && isfinite(rr[i]) && fabsf(rl[i]) <= 0.5f;
                opened |= rl[i] > 0.25f;
            }
        }
        efx_host_settled = 0;
        check("gate: with no place fed (the boot feed: 120 BPM's increment) it runs, finite, its steps moving",
              ok && opened);
    }
    check("the catalog: off, the character's seven, lofi, phaser, chorus, delay, the reverb, tremolo, autowah, univibe, juno,"
          " rat, rumble, gate", NEF == 20 && EF_GATE == 19 && EFX[EF_OFF].name && !efx_need(EF_OFF, 0, 0));
    {   /* the catalog's names in two places: EFX's rows (what a page shows an effect by) and EF_NAME (the value list a
         * track's Insert 2 effect offers, synth.h TP_I2EF). A table of structs cannot take its strings from an array, so
         * the two are written apart; this is what holds them together */
        int i, same = 1;
        for (i = 0; i < NEF; i++)
            if (!EFX[i].name || strcmp(EFX[i].name, EF_NAME[i]))
                same = 0;
        check("the catalog's two name lists agree (EFX's rows and EF_NAME's value list)", same);
    }
    check("ring and tape run on the voices; nothing else does", EFX[EF_RING].voice == 1 && EFX[EF_TAPE].voice == 1 &&
          !EFX[EF_DRIVE].voice && !EFX[EF_DELAY].voice);
    {   /* and the voice path has a loop for each `voice` row, and for nothing else (synth.c char_voice: the others' were dead
         * code in the RAM) */
        int i, same = 1;
        for (i = 0; i < NEF; i++)
            same &= (EFX[i].voice != 0) == (i < NCT && synth_char_voiced(i));
        check("the voice path has a loop for every type a voice runs", same);
    }
    check("the character's third knob is empty and the reverb's extra is its mode's", !strcmp(efx_knob_name(EF_DRIVE, 2), "-") &&
          !efx_knob_name(EF_DRIVE, 3) && efx_knob_name(EF_REVERB, 0) && efx_knob_name(EF_REVERB, 3) &&
          strcmp(efx_knob_word(EF_REVERB, RV_PLATE, 1), efx_knob_word(EF_REVERB, RV_ROOM, 1)));
    /* the exact needs: a delay of a named division as a track and as a send, and the same divisions at half the tempo,
     * where its time doubles -- so the time, the tempo and the send's extra frames each fail this when wrong. A
     * division's byte is its middle (time * 10 >> 7: 1/32 0..12, 1/16 39..50, 1/8 77..89, 1/4 116..127). A run is its
     * lines' bytes and the kernels' states (1,664 B at the head), rounded up */
    efx_tempo(120.0f);
    check("the delay's need at 120 BPM: 1/32 4 a track and 4 a send, 1/8 12 and 12, 1/4 23 and 23",
          efx_need(EF_DELAY, 6, 0) == 4 && efx_need(EF_DELAY, 6, 1) == 4 && efx_need(EF_DELAY, 83, 0) == 12 &&
          efx_need(EF_DELAY, 83, 1) == 12 && efx_need(EF_DELAY, 121, 0) == 23 && efx_need(EF_DELAY, 121, 1) == 23 &&
          efx_need(EF_DRIVE, 0, 0) == 0);
    efx_tempo(60.0f);
    check("the delay's need at 60 BPM: 1/32 7 and 7, 1/16 12 and 12, 1/8 23 and 23",
          efx_need(EF_DELAY, 6, 0) == 7 && efx_need(EF_DELAY, 6, 1) == 7 && efx_need(EF_DELAY, 45, 0) == 12 &&
          efx_need(EF_DELAY, 45, 1) == 12 && efx_need(EF_DELAY, 83, 0) == 23 && efx_need(EF_DELAY, 83, 1) == 23);
    /* the longest division, at this build's line (FX_DLY_LEN 22,400 int16 a side, 1.01 s): a 1/4D is 0.75 s at 120 BPM
     * and 34 blocks a place; at 60 BPM it halves to 0.75 s (34 again) while a 1/4 is the whole line, 1.0 s: 45 blocks,
     * a track's and a send's alike (the states' block) */
    efx_tempo(120.0f);
    check("the delay's longest: a 1/4D 34 blocks a place at 120 BPM",
          efx_need(EF_DELAY, 124, 0) == 34 && efx_need(EF_DELAY, 124, 1) == 34);
    efx_tempo(60.0f);
    check("at 60 BPM the 1/4D halves to 34, while a 1/4 asks 45 blocks (the whole line)",
          efx_need(EF_DELAY, 124, 0) == 34 && efx_need(EF_DELAY, 124, 1) == 34 && efx_need(EF_DELAY, 121, 0) == 45 &&
          efx_need(EF_DELAY, 121, 1) == 45);
    efx_tempo(120.0f);                        /* (the module's tempo, back where the next check finds it) */
    check("the reverb's need follows its mode", efx_need(EF_REVERB, RV_LUSH, 0) > efx_need(EF_REVERB, RV_PLATE, 0));
    /* the numbers as this tree's kernels are: the plate addresses its own places (11,432 int16, inside 12 blocks beside
     * the states), while lush and the SPU modes are masked with FX_RV_LEN - 1 (psxrev.h's spu_rd / spu_wr), so their
     * ring is the whole 32,768 int16 and the states sit after it (33). A port that gives a mode its own ring changes
     * this on purpose */
    check("the reverb's need: the plate 12, lush and the SPU modes the whole ring and its states, 33",
          efx_need(EF_REVERB, RV_PLATE, 0) == 12 && efx_need(EF_REVERB, RV_LUSH, 0) == 33 &&
          efx_need(EF_REVERB, RV_ROOM, 0) == 33 && efx_need(EF_REVERB, RV_CHAOS_ECHO, 0) == 33);
    check("shimmer on lush's ring (its window after lush's lines) 33; lush S on its own masked ring of 16,384, 17",
          efx_need(EF_REVERB, RV_SHIMMER, 0) == 33 && efx_need(EF_REVERB, RV_LUSH_S, 0) == 17 &&
          efx_need(EF_REVERB, RV_LUSH_S, 1) == 17);
    check("the chorus and the lofi ask three blocks (their line and the states); the phaser one (its states alone)",
          efx_need(EF_CHORUS, 0, 0) == 3 && efx_need(EF_LOFI, 0, 0) == 3 && efx_need(EF_PHASER, 0, 0) == 1 &&
          efx_need(EF_CHORUS, 0, 1) == 3);
    {   /* a stored mode past the thirteen is the plate, everywhere: the ask (efx_need), the slot's identity
         * (efx_slot_set) and so the page, which prints through the same efx_mode_run (pages/slots.c slot_mode, fx_label). The
         * byte itself is never rewritten -- the project keeps what it has (the review, round 2: the Sends label wrapped
         * 127 with NRV and read "PSX half echo" while the audio ran the plate) */
        static const uint8_t rk[4] = {100, 40, 44, 72};
        efx_slot_t *s = (efx_slot_t *)(void *)slb;
        memset(slb, 0, sizeof slb);
        efx_slot_set(s, EF_REVERB, 127, rk);
        check("a mode past the thirteen is the plate: the slot's identity, and the ask, are the plate's",
              efx_slot_ef(s) == EF_REVERB && efx_mode_run(127) == RV_PLATE &&
              efx_need(EF_REVERB, 127, 0) == efx_need(EF_REVERB, RV_PLATE, 0) && efx_need(EF_REVERB, 127, 0) == 12);
        efx_slot_set(s, EF_REVERB, RV_LUSH, rk);
        check("and a mode inside them is its own", efx_mode_run(RV_LUSH) == RV_LUSH && efx_need(EF_REVERB, RV_LUSH, 0) == 33);
        memset(slb, 0, sizeof slb);
    }

    /* ---- the pool (efx.h): 2 KB blocks, first fit, the clear a slice a call ---- */
    {
        efx_mask_t m = {{0}}, a = {{0}}, e = {{0}};
        int at, n, left, i, total;
        efx_pool_set(pool, EFX_MAX);
        efx_pool_reset();
        check("a fresh pool: EFX_MAX blocks installed and the sends waiting for a load",
              efx_nb == (int)EFX_MAX && efx_send_wait == 2 && efx_fit(&m, 3) == 0);
        check("first fit: the first run wide enough, and none of a taken one",
              efx_fit(&m, 3) == 0 && (efx_mark(&m, 0, 4), efx_fit(&m, 22) == 4));
        check("meets: the taken run's blocks, not the block past its end",
              efx_meets(&m, 0, 4) && efx_meets(&m, 3, 2) && !efx_meets(&m, 4, 18));
        for (n = 0; n < 4 && (at = efx_fit(&a, 22)) >= 0; n++)
            efx_mark(&a, at, 22);         /* (the pool filled with 22-block runs: the longest delay at 120 BPM; four at
                                           * most, so a fit that ignored the marks fails here instead of hanging) */
        check("two asks never share a run: three 22-block runs fill the pool, the fourth refused",
              n == 3 && efx_meets(&a, 0, 66) && !efx_meets(&a, 66, (int)EFX_MAX - 66));
        efx_mark(&a, 0, efx_nb);
        check("a full mask has no run at all", efx_fit(&a, 1) == -1);
        efx_mark(&efx_send_used, 4, 22);
        efx_pool_reset();
        check("a reset empties the pool's masks and waits two blocks before a load claims memory",
              efx_send_wait == 2 && !efx_meets(&efx_send_used, 0, (int)EFX_MAX) && efx_fit(&e, efx_nb) == 0);
        /* the clear: 64 int16 a call from a cursor, the pool a reset leaves stale zeroed as the calls come */
        for (i = 0; i < efx_nb * EFX_INS_N; i++)
            pool[i] = (int16_t)0x5A5A;
        efx_pool_reset();
        total = efx_nb * EFX_INS_N;
        left = efx_clear_step();
        check("the clear step: 64 int16 its first call, the rest of the pool still to zero",
              left == total - 64 && pool[0] == 0 && pool[63] == 0 && pool[64] != 0);
        while ((left = efx_clear_step()) > 0)
            ;
        for (i = 0; i < total; i++)
            if (pool[i] != 0)
                break;
        check("the clear step: the pool zero after its calls, and nothing left to clear",
              i == total && left == 0 && efx_clear_step() == 0);
        /* a reset inside a clear step (the audio interrupt's C_ALL: a project load): the reset's invariant (efx.h
         * efx_pool_reset) is that no block reads clear until the cursor has zeroed it. One block, so the interrupted
         * step is the one that completes it: a step that took its bit through the reset would report the pool clear
         * while the block still held another holder's samples */
        efx_pool_set(pool, 1);
        pool[0] = (int16_t)0x5A5A;
        efx_pool_reset();
        efx_host_clear_hook = pool_mark_hook;
        hook_grant = 0;
        hook_n = 0;
        hook_at = (int)EFX_INS_N / 64;            /* (the call that completes the block) */
        for (i = 0; i < hook_at; i++)
            left = efx_clear_step();
        check("a reset inside a clear step leaves the pool reporting stale bytes, never clear",
              hook_n == hook_at && left == (int)EFX_INS_N);
        hook_at = -1;                              /* (disarmed: no call is the -1th) */
        while (efx_clear_step() > 0)
            ;
        for (i = 0; i < (int)EFX_INS_N && pool[i] == 0; i++)
            ;
        check("and the pool clears to zero after it", i == (int)EFX_INS_N);
        efx_host_clear_hook = 0;
        /* the reset where the machine's own code put the window (the review's probe, round 2): the step is finishing a
         * block that is not block 0, and block 0 is stale again -- given back and re-granted while the cursor was past
         * it. Block 0 was not this pass's, so a step whose bookkeeping crossed the reset would retire block 0's bit
         * (the reset's cursor) while its bytes are another holder's; the step starts over and the pool reports every
         * block stale */
        {
            efx_slot_t *sa = (efx_slot_t *)(void *)slb, *sb = (efx_slot_t *)(void *)slb2;
            const uint8_t ph[4] = {50, 90, 50, 127};
            efx_pool_set(pool, 3);
            efx_pool_reset();
            memset(slb, 0, sizeof slb);
            memset(slb2, 0, sizeof slb2);
            efx_slot_set(sa, EF_PHASER, 0, ph);
            efx_slot_alloc(sa, 0);                 /* (block 0) */
            efx_slot_set(sb, EF_PHASER, 0, ph);
            efx_slot_alloc(sb, 0);                 /* (block 1: block 0 is sa's) */
            for (i = 0; i < 3 * (int)EFX_INS_N; i++)
                pool[i] = (int16_t)0x5A5A;
            for (i = 0; i < 2 * ((int)EFX_INS_N / 64) - 1; i++)   /* (block 0 clear, block 1's last slice to go) */
                left = efx_clear_step();
            efx_slot_free(sa);
            efx_slot_alloc(sa, 0);                 /* (block 0 stale again, the cursor past it) */
            efx_host_clear_hook = pool_mark_hook;
            hook_grant = 0;
            hook_n = 0;
            hook_at = 1;                           /* (the next call finishes block 1) */
            left = efx_clear_step();
            check("a reset under a step that is not at block 0 leaves every block stale (block 0 not retired)",
                  hook_n == 1 && left == 3 * (int)EFX_INS_N);
            hook_at = -1;
            while (efx_clear_step() > 0)
                ;
            for (i = 0; i < 3 * (int)EFX_INS_N && pool[i] == 0; i++)
                ;
            check("and the pool clears from block 0 after it", i == 3 * (int)EFX_INS_N);
            efx_host_clear_hook = 0;
        }
        /* a grant inside a clear step (the interrupt's other mark): the map moved, so the step's own block is stale
         * again too -- a step that retired it would report the grant's block alone, and the grant's block is the one
         * its holder waits on */
        {
            efx_slot_t *sa = (efx_slot_t *)(void *)slb, *sb = (efx_slot_t *)(void *)slb2;
            const uint8_t ph[4] = {50, 90, 50, 127};
            efx_pool_set(pool, 4);
            efx_pool_reset();
            memset(slb, 0, sizeof slb);
            memset(slb2, 0, sizeof slb2);
            efx_slot_set(sa, EF_PHASER, 0, ph);
            efx_slot_alloc(sa, 0);                 /* (block 0: the step's) */
            while (efx_clear_step() > 0)
                ;
            efx_slot_free(sa);
            efx_slot_alloc(sa, 0);                 /* (block 0 stale again: the step's one block) */
            efx_slot_set(sb, EF_PHASER, 0, ph);    /* (the hook's grant, at block 1) */
            hook_slot = sb;
            hook_grant = 1;
            hook_n = 0;
            hook_at = (int)EFX_INS_N / 64;
            efx_host_clear_hook = pool_mark_hook;
            for (i = 0; i < hook_at; i++)
                left = efx_clear_step();
            check("a grant inside a clear step leaves both its block and the step's stale",
                  hook_n == hook_at && left == 2 * (int)EFX_INS_N);
            efx_host_clear_hook = 0;
            while (efx_clear_step() > 0)
                ;
            check("and the two blocks clear after it", pool[0] == 0 && pool[EFX_INS_N] == 0);
        }
        /* the storage is handed in: no pool gives nothing, and the count installed is the extent fitted */
        efx_pool_set(0, 0);
        check("no pool: every ask but a zero one is refused",
              efx_nb == 0 && efx_fit(&e, 1) == -1 && efx_fit(&e, (int)EFX_MAX) == -1 && efx_fit(&e, 0) == 0);
        efx_pool_set(pool, 8);
        check("eight blocks installed: an eight-block ask at the start, a nine-block one refused",
              efx_nb == 8 && efx_fit(&e, 8) == 0 && efx_fit(&e, 9) == -1);
        efx_pool_set(pool, EFX_MAX + 40);
        check("a count past the masks' extent is clamped to EFX_MAX", efx_nb == (int)EFX_MAX);
        /* the masks' word edges (31/32 and 63/64) and their last block: the arithmetic a bit index and a byte's
         * disagree on, and the cases nothing else walks */
        {
            efx_mask_t w = {{0}};
            efx_mark(&w, 30, 5);              /* 30..34, across the first word's edge */
            check("a run across a mask word's edge: both words see their blocks, the block past it is free",
                  efx_meets(&w, 30, 32) && efx_meets(&w, 32, 34) && !efx_meets(&w, 35, 45));
            memset(&w, 0, sizeof w);           /* (the hole 30..34: it straddles the first word's edge) */
            efx_mark(&w, 0, 30);
            efx_mark(&w, 35, 45);
            check("first fit finds the 30..34 hole exactly, and a run one block wider has none",
                  efx_fit(&w, 5) == 30 && efx_fit(&w, 6) == -1);
            memset(&w, 0, sizeof w);
            efx_mark(&w, 0, 62);
            efx_mark(&w, 67, 13);
            check("the same across the second word's edge: 62..66 a run, 62..67 none",
                  efx_fit(&w, 5) == 62 && efx_fit(&w, 6) == -1);
            memset(&w, 0, sizeof w);
            efx_mark(&w, 0, (int)EFX_MAX - 1);
            check("0..78 taken leaves the last block free (a one-block run), and none of two",
                  !efx_meets(&w, (int)EFX_MAX - 1, 1) && efx_fit(&w, 1) == (int)EFX_MAX - 1 && efx_fit(&w, 2) == -1);
            efx_mark(&w, (int)EFX_MAX - 1, 1);
            check("the last block taken: the pool is full", efx_fit(&w, 1) == -1);
        }
    }

    /* ---- the slot runner (efx.h): one mix, the glides, the kernels reused ---- */
    sig_fill(rin, RN * NB);
    {
        efx_slot_t *sl = (efx_slot_t *)(void *)slb;
        fxslot_t *rf = (fxslot_t *)(void *)refb;
        const uint8_t k[4] = {83, 56, 64, 127};    /* the delay: time 1/8, repeats, tone, the mix wet */
        const uint8_t x[4] = {64, 127, 0, 0};      /* its extras: fine at the centre, the ping width */
        const uint8_t fk[4] = {83, 64, 56, 64};    /* the same four as fx.c takes them: time, fine, repeats, tone */
        int send, b, i, differ;
        efx_tempo(120.0f);
        memset(slb, 0, sizeof slb);
        efx_slot_set(sl, EF_DELAY, 0, k);
        efx_slot_extras(sl, x);
        check("the slot's need at 1/8, 120 BPM: 12 blocks a track and a send (the states, the two lines, the smear)",
              efx_slot_need(sl, 0) == 12 && efx_slot_need(sl, 1) == 12);
        efx_tempo(55.0f);                          /* (where a send's 256 more int16 cross a block's edge) */
        {
            const uint8_t k32[4] = {6, 56, 64, 127};
            efx_slot_set(sl, EF_DELAY, 0, k32);
            check("a send's run carries the lag it hides: 1/32 at 55 BPM, 7 blocks a track and 8 a send",
                  efx_slot_need(sl, 0) == 7 && efx_slot_need(sl, 1) == 8);
            efx_tempo(120.0f);
        }
        for (send = 0; send < 2; send++) {         /* (a track's run in time, a send's a block behind: the engine's) */
            const int lag = send ? (int)RN : 0;
            slot_ready(sl, EF_DELAY, 0, k, x, send);
            memset(refb, 0, sizeof refb);
            fx_init(rf, dl1, dr1, 0);
            fx_tempo(rf, 120.0f);
            fx_set(rf, FXT_DELAY, fk);
            differ = 0;
            for (b = 0; b < NB; b++) {
                float wl[RN], wr[RN];
                for (i = 0; i < RN; i++)
                    wl[i] = wr[i] = 0.0f;
                slot_block_lag(sl, b, lag);
                fx_process_lag(rf, rin + b * RN, wl, wr, RN, lag);
                if (b >= NB - 8)
                    for (i = 0; i < RN; i++)
                        differ |= rl[b * RN + i] != wl[i] || rr[b * RN + i] != wr[i];
            }
            check(send ? "the delay at a send's run: a block behind, fx_process_lag's block sample for sample"
                       : "the delay at a track's run: fx_process_lag's block, sample for sample (lag 0)",
                  !differ);
        }
        {   /* the send's own entry, a block late (fx_process_lag's 256): the send arrives 256 frames after the dry, and
             * the delay writes it into its line's past -- the same block, but for the line's int16 rounding (fx_test's
             * own claim for the send effects) */
            float wl[RN], wr[RN], blk[RN], err = 0.0f, pk = 0.0f;
            slot_ready(sl, EF_DELAY, 0, k, x, 1);
            memset(refb, 0, sizeof refb);
            fx_init(rf, dl1, dr1, 0);
            fx_tempo(rf, 120.0f);
            fx_set(rf, FXT_DELAY, fk);
            for (b = 0; b < NB; b++) {
                for (i = 0; i < RN; i++) {
                    wl[i] = wr[i] = 0.0f;
                    blk[i] = b ? rin[(b - 1) * RN + i] : 1e-30f;   /* (not 0: a sleeping line would skip the block) */
                }
                memcpy(rl + b * RN, blk, sizeof(float) * RN);
                memcpy(rr + b * RN, blk, sizeof(float) * RN);
                efx_slot_run_lag(sl, rl + b * RN, rr + b * RN, RN, 256);
                fx_process_lag(rf, blk, wl, wr, RN, 256);
                if (b >= NB - 8)
                    for (i = 0; i < RN; i++) {
                        pk = fm_maxf(pk, fm_maxf(fm_fabsf(wl[i]), fm_fabsf(wr[i])));
                        err = fm_maxf(err, fm_maxf(fm_fabsf(rl[b * RN + i] - wl[i]),
                                                   fm_fabsf(rr[b * RN + i] - wr[i])));
                    }
            }
            check("the delay at a send's run, a block late: the lag's block, its line's rounding 60 dB under it",
                  pk > 0.01f && 20.0f * 0.30103f * fm_log2f(pk / (err + 1e-30f)) > 60.0f);
        }
    }
    {   /* a character entry: the pair through char_bus, mixed dry and wet by its knob 4 */
        efx_slot_t *sl = (efx_slot_t *)(void *)slb;
        static uint8_t chb[sizeof(chbus_t)] __attribute__((aligned(8)));
        chbus_t *ch = (chbus_t *)(void *)chb;
        uint8_t par[TP_CMIX + 1];
        const uint8_t k[4] = {100, 64, 0, 127};    /* drive: amount, tone, -, the mix wet */
        const uint8_t half[4] = {100, 64, 0, 64};  /* the same at half the mix */
        const uint8_t x[4] = {0, 0, 0, 0};
        const float mw = (float)half[3] * (1.0f / 127.0f);
        int b, i, j, differ;
        /* the wet itself: char_bus on the same pieces, its own mix at 127 (the runner mixes outside it) */
        memset(chb, 0, sizeof chb);
        memset(par, 0, sizeof par);
        par[TP_CTYPE] = CT_DRIVE; par[TP_CAMT] = 100; par[TP_CTONE] = 64; par[TP_CMIX] = 127;
        for (b = 0; b < NB; b++)
            for (j = 0; j < RN; j += 32) {
                for (i = 0; i < 32; i++)
                    wet[b * RN + j + i] = wetr[b * RN + j + i] = rin[b * RN + j + i];
                char_bus(ch, par, wet + b * RN + j, wetr + b * RN + j, 32, 127);
            }
        efx_pool_set(0, 0);                        /* (the character needs no memory) */
        memset(slb, 0, sizeof slb);
        efx_slot_set(sl, EF_DRIVE, 0, k);
        efx_slot_extras(sl, x);
        for (b = 0; b < NB; b++)
            slot_block(sl, b);
        differ = 0;
        for (i = (NB - 8) * RN; i < NB * RN; i++)
            differ |= rl[i] != wet[i] || rr[i] != wetr[i];
        check("a character entry at the mix's wet end: char_bus's own wet, sample for sample", !differ);
        memset(slb, 0, sizeof slb);
        efx_slot_set(sl, EF_DRIVE, 0, half);
        for (b = 0; b < NB; b++)
            slot_block(sl, b);
        differ = 0;
        for (i = (NB - 8) * RN; i < NB * RN; i++) {
            const float d = rin[i];
            differ |= rl[i] != d + mw * (wet[i] - d) || rr[i] != d + mw * (wetr[i] - d);
        }
        check("a character entry at half the mix: dry + 64/127 of the wet (dry and wet, by its knob 4)", !differ);
        /* the character's seven need no memory at all (their stage's state is the slot's): the wet on a pool-less
         * build, and the pair dry with nothing picked */
        memset(slb, 0, sizeof slb);
        efx_slot_set(sl, EF_PHASER, 0, (const uint8_t[4]){50, 90, 50, 127});
        efx_pool_set(0, 0);
        for (b = 0; b < NB; b++)
            slot_block(sl, b);
        differ = 0;
        for (i = (NB - 8) * RN; i < NB * RN; i++)
            differ |= rl[i] != rin[i];             /* (refused: the phaser's states are a run it has none of) */
        check("the phaser asks a block of its own, and refuses dry on no pool",
              efx_slot_need(sl, 0) == 1 && efx_slot_held(sl) == 0 && !differ);
        efx_pool_set(pool, 1);
        memset(slb, 0, sizeof slb);
        efx_slot_set(sl, EF_PHASER, 0, (const uint8_t[4]){50, 90, 50, 127});
        efx_slot_alloc(sl, 0);
        while (efx_clear_step() > 0)
            ;
        for (b = 0; b < NB; b++)
            slot_block(sl, b);
        differ = 0;
        for (i = (NB - 8) * RN; i < NB * RN; i++)
            differ |= rl[i] != rin[i];             /* (the same pair both sides: the phaser's wet differs) */
        check("one block of its own: the phaser's wet on the pair", efx_slot_held(sl) && differ);
    }
    {   /* a slot's clear writes only the run it holds: a phaser's is one block -- the smallest grant the pool hands --
         * with the kernel's states (FX_STATE_BYTES) at its head (efx_slot_clear, fx_clear's granted lengths) */
        efx_slot_t *sl = (efx_slot_t *)(void *)slb;
        const uint8_t ph[4] = {50, 90, 50, 127};
        const int st = (int)(FX_STATE_BYTES / 2), run = (int)EFX_INS_N;
        int i, outside = 0, inside = 0;
        efx_pool_set(pool, 3);
        efx_pool_reset();
        memset(slb, 0, sizeof slb);
        efx_slot_set(sl, EF_PHASER, 0, ph);
        efx_slot_alloc(sl, 0);                     /* (first fit: block 0, one block) */
        slot_block(sl, 0);                         /* (the run is not clear: the runner grants it and waits, no start) */
        for (i = st; i < 3 * run; i++)
            pool[i] = (int16_t)0x5A5A;             /* (its line, and the canaries past the run) */
        efx_slot_clear(sl);                        /* (a run whose head the slot has not laid out: nothing to clear) */
        for (i = st; i < 3 * run; i++)
            outside |= pool[i] != (int16_t)0x5A5A;
        check("a slot's clear on a run it has not started writes nothing at all", !outside);
        efx_pool_reset();                          /* (a fresh pool: the run's bytes the pool's to clear) */
        memset(slb, 0, sizeof slb);
        efx_slot_set(sl, EF_PHASER, 0, ph);
        efx_slot_alloc(sl, 0);
        while (efx_clear_step() > 0)
            ;
        slot_block(sl, 0);                         /* (its states laid out: now the run is the slot's to clear) */
        for (i = st; i < 3 * run; i++)
            pool[i] = (int16_t)0x5A5A;             /* (its line, then the canaries past its one-block run) */
        efx_slot_clear(sl);
        for (i = run; i < 3 * run; i++)
            outside |= pool[i] != (int16_t)0x5A5A;
        for (i = st; i < run; i++)
            inside |= pool[i] != 0;
        check("a phaser's clear zeroes its own line and writes nothing past its one-block run", !outside && !inside);
    }
    {   /* a change of effect while the sound plays: the old one fades to dry over a block, the new from silence */
        efx_slot_t *sl = (efx_slot_t *)(void *)slb;
        const uint8_t dr[4] = {100, 64, 0, 127}, ph[4] = {50, 90, 50, 127};
        int b, faded, fromsilent, moved;
        efx_pool_set(pool, EFX_MAX);               /* (the phaser's states are a block of the pool: efx.h) */
        efx_pool_reset();
        memset(slb, 0, sizeof slb);
        efx_slot_set(sl, EF_DRIVE, 0, dr);
        for (b = 0; b < 9; b++) {                  /* (the main loop's: alloc, the pool's clear, then the block) */
            efx_slot_alloc(sl, 0);
            while (efx_clear_step() > 0)
                ;
            if (b == 8)
                efx_slot_set(sl, EF_PHASER, 0, ph);   /* (the page's pick: another effect while the drive sounds) */
            slot_block(sl, b);
        }
        faded = rl[8 * RN + RN - 1] == rin[8 * RN + RN - 1] && rr[8 * RN + RN - 1] == rin[8 * RN + RN - 1] &&
                rl[8 * RN] != rin[8 * RN];         /* (the block is the old effect's, its mix reaching 0) */
        efx_slot_alloc(sl, 0);
        while (efx_clear_step() > 0)
            ;
        slot_block(sl, 9);
        fromsilent = rl[9 * RN] == rin[9 * RN] && rr[9 * RN] == rin[9 * RN];   /* (the new one: its mix from 0) */
        moved = rl[9 * RN + RN - 1] != rin[9 * RN + RN - 1];                  /* (and up by the block's end) */
        check("an effect changed while it plays: the old fades to dry over one block", faded);
        check("and the new one starts from silence", fromsilent && moved);
    }
    {   /* the overload guard's step on a slot (efx_slot_shed, engine.c's ladder): its own bounded ramp -- ~441 frames,
         * not the mix's ~10 ms time constant, which still had the stage working 90 ms on -- takes the wet to nothing,
         * and from there the kernel does not run at all (efx_host_renders stops) and the signal passes dry, with its run
         * and its states kept. The return is the same effect's mix gliding back up: nothing is cleared and the effect
         * does not start again, so a shed cycle costs no clear (a 64 KB line passing silent for 46 ms would be a hole,
         * not a saving) */
        efx_slot_t *sl = (efx_slot_t *)(void *)slb;
        const uint8_t k[4] = {83, 56, 64, 120};    /* the delay at 1/8, nearly wet */
        const uint8_t x[4] = {64, 127, 0, 0};
        uint32_t clears0, renders0;
        int b, i, dry = 0, wet = 0, hadrun;
        efx_tempo(120.0f);
        efx_pool_set(pool, EFX_MAX);
        slot_ready(sl, EF_DELAY, 0, k, x, 0);
        for (b = 0; b < 8; b++)
            slot_block(sl, b);
        check("a slot whose place runs its effect is not shed", !efx_slot_shedding(sl) && !efx_slot_dry(sl));
        hadrun = efx_host_run(sl) != 0;
        clears0 = efx_host_clear_steps;
        efx_slot_shed(sl, 1);
        check("shed: the slot's bus stage is what the guard holds dry", efx_slot_shedding(sl) &&
              efx_slot_ef(sl) == EF_DELAY && !efx_slot_dry(sl));
        slot_block(sl, 8);                         /* (the ramp's first block: 256 of its 441 frames) */
        check("the step's ramp is bounded: one block in, it is still fading", !efx_slot_dry(sl));
        slot_block(sl, 9);                         /* (the block that crosses 441 frames: the wet reaches nothing) */
        check("and the block that crosses it takes the wet to nothing, where the mix's glide needed fifteen",
              rl[9 * RN + RN - 1] == rin[9 * RN + RN - 1] && rr[9 * RN + RN - 1] == rin[9 * RN + RN - 1]);
        slot_block(sl, 10);                        /* (the first block that takes no work: the place owes nothing) */
        check("the first block after the ramp takes none (efx_slot_dry, what the ladder's last level waits for)",
              efx_slot_dry(sl));
        renders0 = efx_host_renders;
        for (b = 11; b < 27; b++) {
            efx_slot_alloc(sl, 0);
            while (efx_clear_step() > 0)
                ;
            slot_block(sl, b);
        }
        for (i = 10 * RN; i < 27 * RN; i++)
            dry |= rl[i] != rin[i] || rr[i] != rin[i];
        check("a shed slot's signal passes dry", !dry);
        check("and its kernel does not run at all (the runner takes no block)", efx_host_renders == renders0);
        check("and keeps its run, nothing cleared on the way", hadrun && efx_slot_held(sl) && efx_host_run(sl) != 0 &&
              efx_host_clear_steps == clears0);
        efx_slot_shed(sl, 0);
        for (b = 27; b < 43; b++) {
            efx_slot_alloc(sl, 0);
            while (efx_clear_step() > 0)
                ;
            slot_block(sl, b);
        }
        for (i = 35 * RN; i < 43 * RN; i++)
            wet |= fm_fabsf(rl[i] - rin[i]) > 0.01f;
        check("its return: the wet back on the effect it kept, no clear and no restart", wet &&
              efx_host_clear_steps == clears0);
    }
    {   /* the ramp counts frames, not render calls (the review's finding): armed on a 256-frame block, it needs 185 more
         * FRAMES however they are cut -- a block rendered a frame at a time fades for as long as a whole one, where a
         * call count would have it dry in two frames */
        efx_slot_t *sl = (efx_slot_t *)(void *)slb;
        const uint8_t k[4] = {83, 56, 64, 120}, x[4] = {64, 127, 0, 0};
        int b, f, calls = 0;
        efx_tempo(120.0f);
        efx_pool_set(pool, EFX_MAX);
        slot_ready(sl, EF_DELAY, 0, k, x, 0);
        for (b = 0; b < 8; b++)
            slot_block(sl, b);
        efx_slot_shed(sl, 1);
        slot_block(sl, 8);                          /* (the arming block: 256 of the ramp's 441 frames) */
        for (f = 0; f < 400 && !efx_slot_dry(sl); f++) {
            float a0 = 0.0f, b0 = 0.0f;
            efx_slot_forget(sl);
            efx_slot_run_lag(sl, &a0, &b0, 1, 0);
            calls++;
        }
        check("the shed's ramp is frames, not calls: 441 - 256 of them, a frame at a time", calls == 186);
    }
    {   /* a fade armed inside a ONE-FRAME stretch is a block's worth of audio, not a frame (the review's finding): the
         * sequencer's stretches can be a frame long, and a grow's four blocks must still be four blocks */
        efx_slot_t *sl = (efx_slot_t *)(void *)slb;
        const uint8_t k[4] = {6, 56, 64, 100}, x[4] = {64, 127, 0, 0}, xg[4] = {127, 127, 0, 0};
        int b, off = 8 * RN;
        float a0 = 0.0f, b0 = 0.0f;
        efx_tempo(120.0f);
        efx_block(256);                             /* (the app's own block: engine_init sets it) */
        efx_pool_set(pool, EFX_MAX);
        slot_ready(sl, EF_DELAY, 0, k, x, 0);
        for (b = 0; b < 8; b++)
            slot_block(sl, b);
        efx_slot_extras(sl, xg);                    /* (the fine up: the line must grow) */
        efx_slot_alloc(sl, 0);
        while (efx_clear_step() > 0)
            ;
        efx_slot_forget(sl);
        efx_slot_run_lag(sl, &a0, &b0, 1, 0);       /* (the split's first stretch: one frame, the grow armed here) */
        {
            static const int part[3] = {255, 256, 256};   /* (the rest of that block, then two whole ones: 768) */
            for (b = 0; b < 3; b++) {
                memcpy(rl + off, rin + off, sizeof(float) * (size_t)part[b]);
                memcpy(rr + off, rin + off, sizeof(float) * (size_t)part[b]);
                efx_slot_forget(sl);
                efx_slot_run_lag(sl, rl + off, rr + off, part[b], 0);
            }
        }
        check("a grow armed inside a one-frame stretch still works at 768 frames (four blocks is 1024)",
              efx_slot_awake(sl) != 0);
        efx_slot_forget(sl);
        efx_slot_run_lag(sl, rl + off, rr + off, RN, 0);     /* (1024: the fade's fourth block) */
        check("and the grow's four blocks are over at 1024", efx_slot_awake(sl) == 0);
    }
    {   /* a delay whose line grew and is then asked to shrink back to the run it holds, while shed (the review's
         * finding): the fitted ask is not a start -- the kernel does not run again until the ladder lets go, and the
         * grow's held dry (the share its mix leaves it) is what the pair passes */
        efx_slot_t *sl = (efx_slot_t *)(void *)slb;
        const uint8_t k[4] = {6, 56, 64, 100}, x[4] = {64, 127, 0, 0}, xg[4] = {127, 127, 0, 0};
        const float dg = 1.0f - (float)k[3] * (1.0f / 127.0f);
        uint32_t renders0;
        int b, i, held = 1, back = 0;
        efx_tempo(120.0f);
        efx_pool_set(pool, EFX_MAX);
        slot_ready(sl, EF_DELAY, 0, k, x, 0);
        for (b = 0; b < 8; b++)
            slot_block(sl, b);
        efx_slot_extras(sl, xg);                    /* (the fine up: the line must grow) */
        efx_slot_alloc(sl, 0);
        while (efx_clear_step() > 0)
            ;
        slot_block(sl, 8);                          /* (the grow's fade begins) */
        efx_slot_shed(sl, 1);                       /* (the trip lands on it) */
        efx_slot_extras(sl, x);                     /* (and the fine comes back down: the run it holds does again) */
        for (b = 9; b < 16; b++) {
            efx_slot_alloc(sl, 0);
            while (efx_clear_step() > 0)
                ;
            slot_block(sl, b);
        }
        renders0 = efx_host_renders;
        for (b = 16; b < 24; b++) {
            efx_slot_alloc(sl, 0);
            while (efx_clear_step() > 0)
                ;
            slot_block(sl, b);
        }
        for (i = 16 * RN; i < 24 * RN; i++)
            held &= fm_fabsf(rl[i] - dg * rin[i]) < 1e-5f && fm_fabsf(rr[i] - dg * rin[i]) < 1e-5f;
        check("a grown line asked to shrink back while shed: the kernel takes no block, the held dry is what passes",
              efx_host_renders == renders0 && held);
        efx_slot_shed(sl, 0);
        for (b = 24; b < 40; b++) {
            efx_slot_alloc(sl, 0);
            while (efx_clear_step() > 0)
                ;
            slot_block(sl, b);
        }
        for (i = 32 * RN; i < 40 * RN; i++)
            back |= fm_fabsf(rl[i] - dg * rin[i]) > 0.01f;
        check("and on the return it starts on the line it kept", back);
    }
    {   /* an effect picked under a shed: the old one fades out as it would and the new one waits for the ladder's
         * return rather than starting under it -- it starts from silence then, as any start does */
        efx_slot_t *sl = (efx_slot_t *)(void *)slb;
        const uint8_t dr[4] = {100, 64, 0, 127}, ph[4] = {50, 90, 50, 127};
        const uint8_t none[4] = {0, 0, 0, 0};
        int b, i, dry = 0, after = 0;
        efx_pool_set(pool, EFX_MAX);
        slot_ready(sl, EF_DRIVE, 0, dr, none, 0);
        slot_block(sl, 0);
        efx_slot_shed(sl, 1);
        for (b = 1; b < 24; b++) {
            efx_slot_alloc(sl, 0);
            while (efx_clear_step() > 0)
                ;
            if (b == 4)
                efx_slot_set(sl, EF_PHASER, 0, ph);   /* (the page's pick, under the shed) */
            slot_block(sl, b);
        }
        for (i = 16 * RN; i < 24 * RN; i++)
            dry |= rl[i] != rin[i] || rr[i] != rin[i];
        check("an effect picked under a shed: the old one fades, the new waits, the signal dry",
              !dry && efx_slot_ef(sl) == EF_PHASER && efx_slot_dry(sl));
        efx_slot_shed(sl, 0);
        for (b = 24; b < 40; b++) {
            efx_slot_alloc(sl, 0);
            while (efx_clear_step() > 0)
                ;
            slot_block(sl, b);
        }
        for (i = 36 * RN; i < 40 * RN; i++)
            after |= fm_fabsf(rl[i] - rin[i]) > 0.01f;
        check("and on the return the new one starts", after);
    }
    {   /* a slot the pool refused passes dry already: the ladder holds nothing there, so the track is not reported as
         * shed and does not hold the voice cap back */
        efx_slot_t *sl = (efx_slot_t *)(void *)slb;
        const uint8_t k[4] = {83, 56, 64, 120}, x[4] = {64, 127, 0, 0};
        efx_tempo(120.0f);
        efx_pool_set(pool, 2);                     /* (a delay at 1/8 asks twelve blocks: refused) */
        slot_ready(sl, EF_DELAY, 0, k, x, 0);
        efx_slot_shed(sl, 1);
        check("a slot the pool refused is no shed stage, and is dry at once",
              !efx_slot_shedding(sl) && efx_slot_dry(sl) && !efx_slot_held(sl));
        efx_pool_set(pool, EFX_MAX);
    }
    {   /* a shed that lands while a delay's line is growing (the review's finding): the grow's own fade runs out at its
         * own dry share and from its own mix, so the seam is invisible -- the same blocks, bit for bit, as the same
         * grow without a shed -- the run it holds is the one it keeps (the pool is not asked, so nothing goes stale
         * while it is dry), and the wider line it was waiting for is asked for on the return */
        efx_slot_t *sl = (efx_slot_t *)(void *)slb;
        const uint8_t k[4] = {6, 56, 64, 100};     /* the delay: 1/32, repeats, tone, the mix not quite wet */
        const uint8_t x[4] = {64, 127, 0, 0}, xg[4] = {127, 127, 0, 0};
        const float dg = 1.0f - (float)k[3] * (1.0f / 127.0f);   /* (the share the grow leaves the dry) */
        static float refl[RN * 32], refr[RN * 32];
        uint32_t clears0;
        int free0;
        int b, i, same = 1, differs = 0, helddry = 1, back = 0;
        efx_tempo(120.0f);
        /* the run without a shed: the grow, the wider line, its clear and its restart on the empty line */
        efx_pool_set(pool, EFX_MAX);
        slot_ready(sl, EF_DELAY, 0, k, x, 0);
        for (b = 0; b < 8; b++)
            slot_block(sl, b);
        efx_slot_extras(sl, xg);                   /* (the fine turned up: the line has to grow) */
        for (b = 8; b < 32; b++) {
            efx_slot_alloc(sl, 0);
            while (efx_clear_step() > 0)
                ;
            slot_block(sl, b);
        }
        memcpy(refl, rl, sizeof refl);
        memcpy(refr, rr, sizeof refr);
        /* and with the trip landing on the grow's first block */
        efx_pool_set(pool, EFX_MAX);
        slot_ready(sl, EF_DELAY, 0, k, x, 0);
        for (b = 0; b < 8; b++)
            slot_block(sl, b);
        efx_slot_extras(sl, xg);
        efx_slot_alloc(sl, 0);
        while (efx_clear_step() > 0)
            ;
        slot_block(sl, 8);                         /* (the grow's fade has begun: four blocks of it) */
        free0 = efx_free_blocks();                 /* (the run it holds: the same count after, or it was re-granted) */
        clears0 = efx_host_clear_steps;
        efx_slot_shed(sl, 1);
        for (b = 9; b < 32; b++) {
            efx_slot_alloc(sl, 0);                 /* (the engine's own: a shed place asks the pool for nothing) */
            while (efx_clear_step() > 0)
                ;
            slot_block(sl, b);
        }
        for (i = 0; i < 12 * RN; i++)              /* (the grow's fade: 8..11, and the blocks before it) */
            same &= rl[i] == refl[i] && rr[i] == refr[i];
        for (i = 12 * RN; i < 32 * RN; i++)        /* (after it: the shed holds the place, where the unshed run
                                                    * re-granted and started on the wider line) */
            differs |= fm_fabsf(rl[i] - refl[i]) > 1e-6f;
        for (i = 12 * RN; i < 20 * RN; i++)        /* (held dry, before the unshed run's echoes are in) */
            helddry &= fm_fabsf(rl[i] - dg * rin[i]) < 1e-5f && fm_fabsf(rr[i] - dg * rin[i]) < 1e-5f;
        check("a shed on a growing line: the grow's fade is bit for bit the unshed run's (no step at the seam)", same);
        check("and after it the place is held dry at the share its mix leaves the dry", helddry && differs);
        check("the run is the one it held, and nothing was cleared while it was shed",
              efx_free_blocks() == free0 && efx_host_clear_steps == clears0);
        efx_slot_shed(sl, 0);                      /* (the return asks for the wider line: the grow resumes) */
        for (b = 32; b < 52; b++) {
            efx_slot_alloc(sl, 0);
            while (efx_clear_step() > 0)
                ;
            slot_block(sl, b);
        }
        for (i = 44 * RN; i < 52 * RN; i++)
            back |= fm_fabsf(rl[i] - dg * rin[i]) > 0.01f;
        check("and its return resumes the grow: the wider line, and its echoes on it", back &&
              efx_host_clear_steps > clears0);
    }
    {   /* Both entries see the same send: startup, settled wet, knob move, effect change and restart. */
        efx_slot_t *s = (efx_slot_t *)(void *)slb;
        const uint8_t k[4] = {6, 56, 64, 127}, x[4] = {64, 64, 0, 0};
        int pass, b;
        for (pass = 0; pass < 2; pass++) {
            efx_pool_set(pool, EFX_MAX);
            slot_ready(s, EF_DELAY, 0, k, x, 1);
            for (b = 0; b < 64; b++) {
                if (b == 24)
                    efx_slot_extras(s, (const uint8_t[]){80, 64, 0, 0});
                if (b == 32)
                    efx_slot_set(s, EF_CHORUS, 0, k);
                efx_slot_alloc(s, 1);
                while (efx_clear_step() > 0)
                    ;
                if (pass == 0)
                    slot_block_lag(s, b, RN);
                else
                    efx_send_run_lag(s, rin + b * RN, wet + b * RN, wetr + b * RN, RN);
            }
        }
        check("mono send matches both channels of the pair runner through transitions",
              !memcmp(rl, wet, 64 * RN * sizeof(float)) && !memcmp(rr, wetr, 64 * RN * sizeof(float)));
    }
    {   /* a send and the master are never shed: a send's return is its own wet path (dropping it is a hole, not a drier
         * mix). So the same blocks with the shed asked of a send are bit for bit the run without it -- not merely
         * "differs from the input", which a return forced to silence also does */
        efx_slot_t *sd = (efx_slot_t *)(void *)slb2;
        const uint8_t k[4] = {50, 86, 20, 127}, x[4] = {127, 0, 0, 0}, none[4] = {0, 0, 0, 0};
        static float refl[RN * 12], refr[RN * 12];
        int b, i, same = 1;
        float wet;
        efx_pool_set(pool, EFX_MAX);
        slot_ready(sd, EF_CHORUS, 0, k, x, 1);     /* (a send's place: its return is its wet alone) */
        for (b = 0; b < 12; b++)
            slot_block_lag(sd, b, (int)RN);
        memcpy(refl, rl, sizeof refl);
        memcpy(refr, rr, sizeof refr);
        slot_ready(sd, EF_CHORUS, 0, k, x, 1);     /* (the same run again, from the same clear pool) */
        efx_slot_shed(sd, 1);
        for (b = 0; b < 12; b++) {
            efx_slot_alloc(sd, 1);
            while (efx_clear_step() > 0)
                ;
            slot_block_lag(sd, b, (int)RN);
        }
        for (i = 0; i < 12 * RN; i++)
            same &= rl[i] == refl[i] && rr[i] == refr[i];
        wet = 0.0f;                                /* (and the reference is a wet return, not two zero buffers, which
                                                    * an equality would satisfy on its own) */
        for (i = 0; i < 12 * RN; i++)
            wet += fm_fabsf(refl[i]) + fm_fabsf(refr[i]);
        check("a send is never shed: its return is bit for bit the run without the shed",
              !efx_slot_shedding(sd) && same && wet > 1.0f);
        slot_ready(sd, EF_CHORUS, 0, k, x, 2);     /* (the master's place) */
        efx_slot_shed(sd, 1);
        check("nor is the master's colour", !efx_slot_shedding(sd));
        slot_ready(sd, EF_RING, 0, none, none, 0);  /* (a `voice` entry: it runs on the voices) */
        efx_slot_shed(sd, 1);
        check("a `voice` entry is no bus stage: shedding it holds nothing dry",
              !efx_slot_shedding(sd) && efx_slot_dry(sd));
    }
    {   /* a delay whose line has to grow: its wet to dry, the dry held at the share its mix leaves it while the pool
         * clears the wider run, and the effect back at its mix on the empty line (no swell: the same level throughout) */
        efx_slot_t *sl = (efx_slot_t *)(void *)slb;
        const uint8_t k[4] = {6, 56, 64, 100};     /* the delay: 1/32, repeats, tone, the mix not quite wet */
        const uint8_t x[4] = {64, 127, 0, 0};      /* its fine at the centre: four blocks a track */
        const uint8_t xg[4] = {127, 127, 0, 0};    /* the fine turned up: the line has to grow (five) */
        const float dg = 1.0f - (float)k[3] * (1.0f / 127.0f);   /* (efx.c's mix01, and the share it leaves the dry) */
        int b, i, held, risen;
        efx_tempo(120.0f);
        efx_pool_set(pool, EFX_MAX);
        slot_ready(sl, EF_DELAY, 0, k, x, 0);      /* (the 1/32 line: four blocks a track) */
        for (b = 0; b < 8; b++)
            slot_block(sl, b);
        efx_slot_extras(sl, xg);                   /* (the page's SEL, turned up while it plays) */
        for (b = 8; b < NB; b++) {
            int c;
            efx_slot_alloc(sl, 0);                 /* (the main loop's, each block: the wider run, then its clear) */
            for (c = 0; c < RN / 64; c++)          /* (a slice a call, a block's worth of int16 a block) */
                efx_clear_step();
            slot_block(sl, b);
        }
        held = 1;
        for (i = 12 * RN; i < 16 * RN; i++)        /* (the fade's four blocks end at 12: the pool's clear, the dry at
                                                    * the share the mix leaves it, then the effect back at its mix) */
            held &= fm_fabsf(rl[i] - dg * rin[i]) < 1e-5f && fm_fabsf(rr[i] - dg * rin[i]) < 1e-5f;
        risen = 0;
        for (i = (NB - 8) * RN; i < NB * RN; i++)  /* (its echoes, back once they have crossed the cleared line) */
            risen |= fm_fabsf(rl[i] - dg * rin[i]) > 0.01f;
        check("a delay whose line grows: the dry held at its mix's share through the clear to its restart", held);
        check("and its echoes back once the emptied line has refilled", risen);
    }
    {   /* the tempo's new time waits for the wider line: a 120 -> 90 BPM change makes the 1/8 send ask more blocks, and
         * the kernel's read (fx.c's dcur, chasing the target at half a sample a frame) would run past the line it holds
         * if it retargeted first -- efx.c slot_render keeps the old target through the fade; slot_start takes the new
         * one on the empty, wider run */
        efx_slot_t *sl = (efx_slot_t *)(void *)slb;
        const uint8_t k[4] = {83, 56, 64, 127};    /* the delay at 1/8 (twelve blocks a send at 120) */
        const uint8_t x[4] = {64, 127, 0, 0};
        int b, old, want, stayed = 1;
        efx_tempo(120.0f);
        efx_pool_set(pool, EFX_MAX);
        slot_ready(sl, EF_DELAY, 0, k, x, 1);
        for (b = 0; b < 8; b++)
            slot_block_lag(sl, b, (int)RN);
        old = (int)efx_host_delay_target(sl);
        want = 2 * (int)fx_delay_line(k[0], x[0], 120.0f);       /* (the line's arithmetic, a sample's rounding) */
        check("the delay at 1/8 120 holds the line it has as its target", old - want <= 2 && want - old <= 2);
        want = 2 * (int)fx_delay_line(k[0], x[0], 90.0f);
        efx_tempo(90.0f);
        for (b = 8; b < 12; b++) {                 /* (the grow's four-block fade, and the wait that follows it) */
            efx_slot_alloc(sl, 1);
            while (efx_clear_step() > 0)
                ;
            slot_block_lag(sl, b, (int)RN);            /* (a send's run: the effects' job, a block behind) */
            stayed &= (int)efx_host_delay_target(sl) == old;
        }
        check("a 120 -> 90 BPM change keeps the old target through the fade (a longer one would wrap the read)", stayed);
        efx_slot_alloc(sl, 1);                     /* (the wider run: fifteen blocks, cleared, then started empty) */
        while (efx_clear_step() > 0)
            ;
        slot_block_lag(sl, 12, (int)RN);
        b = (int)efx_host_delay_target(sl);
        check("and takes the new time once it has the wider run", b - want <= 2 && want - b <= 2);
        efx_tempo(120.0f);
    }
    {   /* the lag an effect can hide is the effect's own, never a head the slot has not laid out: a zeroed run head
         * reads as the chorus (FXT_CHORUS 0), which would start a waiting phaser or lofi on the previous block's input
         * (efx.h efx_slot_lags; fx_lags' three) */
        efx_slot_t *sl = (efx_slot_t *)(void *)slb;
        const uint8_t lo[4] = {80, 80, 64, 127}, ph[4] = {50, 90, 50, 127}, ch[4] = {50, 86, 20, 127};
        const uint8_t lox[4] = {40, 0, 0, 0}, phx[4] = {80, 0, 0, 0}, chx[4] = {127, 0, 0, 0};
        const uint8_t dl[4] = {83, 56, 64, 127}, dx[4] = {64, 127, 0, 0};
        efx_pool_set(pool, EFX_MAX);
        efx_pool_reset();
        memset(slb, 0, sizeof slb);
        efx_slot_set(sl, EF_LOFI, 0, lo);
        efx_slot_alloc(sl, 1);
        memset(pool, 0, FX_STATE_BYTES);           /* (a run head the pool has not played on: zeros, which read as
                                                    * the chorus -- the fault this pins) */
        slot_block(sl, 0);                         /* (the run is not clear: the runner grants and waits, no start) */
        check("a lofi waiting for its run hides no lag, and works nothing", !efx_slot_lags(sl) && !efx_slot_awake(sl));
        slot_ready(sl, EF_LOFI, 0, lo, lox, 1);
        slot_block(sl, 0);
        check("a running lofi has no line to hide one in either", !efx_slot_lags(sl) && efx_slot_awake(sl));
        slot_ready(sl, EF_PHASER, 0, ph, phx, 1);
        slot_block(sl, 0);
        check("a running phaser neither", !efx_slot_lags(sl) && efx_slot_awake(sl));
        slot_ready(sl, EF_CHORUS, 0, ch, chx, 1);
        slot_block_lag(sl, 0, (int)RN);
        check("a running chorus has its line to hide one in", efx_slot_lags(sl) && efx_slot_awake(sl));
        /* the effect that is about to start is classified before the lag path decides: the engine's fx_lag_on is this
         * one answer, so a starting delay or chorus is started by the lag job on the previous block and never also
         * run live in the same block -- which would write that block into its line twice */
        slot_ready(sl, EF_DELAY, 0, dl, dx, 1);
        check("a delay ready to start already reports its line (the lag job starts it, not the live path)",
              efx_slot_lags(sl) == 1 && !efx_slot_awake(sl));
        memcpy(rl, rin, sizeof(float) * RN);
        memcpy(rr, rin, sizeof(float) * RN);
        efx_slot_run_lag(sl, rl, rr, RN, RN);      /* (the engine's lag job: the block behind, started one behind) */
        check("and once it has started, one block behind", efx_slot_lags(sl) == 1 && efx_slot_awake(sl) == 1);
        slot_ready(sl, EF_CHORUS, 0, ch, chx, 1);
        check("a chorus ready to start reports its line too", efx_slot_lags(sl) == 1);
        slot_ready(sl, EF_LOFI, 0, lo, lox, 1);
        check("a lofi ready to start does not (its head is never read for it)", efx_slot_lags(sl) == 0);
        memset(slb, 0, sizeof slb);
        efx_slot_set(sl, EF_CHORUS, 0, ch);
        efx_slot_extras(sl, chx);
        efx_slot_alloc(sl, 1);
        efx_slot_run(sl, rl, rr, RN);              /* (granted, not started: a waiting chorus says nothing yet) */
        check("and a chorus waiting for its run does not say so yet", !efx_slot_lags(sl) && !efx_slot_awake(sl));
    }
    {   /* a block rendered in pieces (the review, rounds 3 and 4): the engine classifies a block once, at its entry
         * (engine.c fx_lag_on, from efx_slot_lags), and then renders it as several stretches. A send whose effect is
         * changed from the lofi to the chorus between two of them: the piece the change lands on fades the lofi, and
         * the piece after it must be the send's silence -- the following block's lag job starts the chorus and feeds it
         * that whole block, so a start made here would put that piece through the effect twice. Only the lag path
         * (lag > 0, the effects' job) starts a send's line effect (the reviewer's 3 x 64-frame case, at this test's
         * RN-frame pieces) */
        efx_slot_t *sl = (efx_slot_t *)(void *)slb;
        const uint8_t lo[4] = {80, 80, 64, 127}, ch[4] = {50, 86, 20, 127};
        const uint8_t lox[4] = {40, 0, 0, 0}, chx[4] = {127, 0, 0, 0};
        int i, wet, silent;
        efx_tempo(120.0f);
        efx_pool_set(pool, EFX_MAX);
        slot_ready(sl, EF_LOFI, 0, lo, lox, 1);    /* (a send: the lofi's three-block run, clear) */
        slot_block(sl, 0);                          /* (piece 0: the lofi runs, the block's entry says no line) */
        check("a send's lofi runs: the block it is on has no lag to hide", efx_slot_lags(sl) == 0 && efx_slot_awake(sl));
        efx_slot_set(sl, EF_CHORUS, 0, ch);         /* (the page's pick, between piece 0 and piece 1) */
        efx_slot_extras(sl, chx);
        slot_block(sl, 1);                          /* (piece 1: the last the lofi plays, fading out) */
        for (i = 0, wet = 0; i < RN; i++)
            wet |= rl[RN + i] != 0.0f || rr[RN + i] != 0.0f;
        check("the piece the change lands on is the old effect's: the lofi fades, the chorus has not started",
              wet && !efx_slot_awake(sl));
        slot_block(sl, 2);                          /* (piece 2: the one that would start the chorus in time. A
                                                     * chorus's own wet is silent for its first piece -- its line's
                                                     * 15 ms centre -- so the silence below is the runner's: nothing
                                                     * runs, not something running quietly) */
        for (i = 0, silent = 1; i < RN; i++)
            silent &= rl[2 * RN + i] == 0.0f && rr[2 * RN + i] == 0.0f;
        check("and the piece after it is the send's silence: a send's line effect does not start in time",
              silent && !efx_slot_awake(sl));
        check("the next block's entry says the send has a line", efx_slot_lags(sl) == 1);
        for (i = 0; i < RN; i++)
            rl[i] = rr[i] = rin[i];
        efx_slot_run_lag(sl, rl, rr, RN, RN);       /* (the job: the block behind, once) */
        check("and the lag job starts it there, once", efx_slot_awake(sl) && efx_slot_lags(sl) == 1);
    }

    /* ---- the places (efx.h): whose run the pool gives first, and what a refusal returns ---- */
    {
        static uint8_t plm[4][EFX_SLOT_BYTES] __attribute__((aligned(8)));
        static efx_slot_t *pl[EP_TRACK(NTRK - 1, 1) + 1];      /* by place: a 0 entry is a place with no slot */
        efx_slot_t *fx1 = (efx_slot_t *)(void *)plm[0], *mst = (efx_slot_t *)(void *)plm[1];
        efx_slot_t *t10 = (efx_slot_t *)(void *)plm[2], *t11 = (efx_slot_t *)(void *)plm[3];
        const uint8_t k[4] = {83, 56, 64, 127};   /* the delay at 1/8: twelve blocks a track and a send */
        const uint8_t x[4] = {64, 127, 0, 0};
        int p, b, j, same, differ;
        check("the places' numbers are their claim order: the two sends, the master, then the tracks Insert 1 then 2",
              EP_FX1 == 0 && EP_FX2 == 1 && EP_MSTR == 2 && EP_TRK0 == 3 && EP_TRACK(0, 0) == 3 &&
              EP_TRACK(0, 1) == 4 && EP_TRACK(1, 0) == 5 && EP_TRACK(NTRK - 1, 1) + 1 == 2 * NTRK + 3 &&
              ep_is_send(EP_FX1) && ep_is_send(EP_FX2) && !ep_is_send(EP_MSTR) && !ep_is_send(EP_TRACK(0, 0)));
        efx_tempo(120.0f);
        for (p = 0; p < 4; p++) {
            memset(plm[p], 0, EFX_SLOT_BYTES);
            efx_slot_set((efx_slot_t *)(void *)plm[p], EF_DELAY, 0, k);
            efx_slot_extras((efx_slot_t *)(void *)plm[p], x);
        }
        /* one 1/8 delay's twelve blocks: the send claims it, the track's slot of the same ask is refused */
        efx_pool_set(pool, 12);
        efx_pool_reset();
        memset(pl, 0, sizeof pl);
        pl[EP_FX1] = fx1;
        pl[EP_TRK0] = t10;
        efx_place(pl, (int)(sizeof pl / sizeof pl[0]));
        check("the sends claim first: a pool of twelve blocks is FX 1's, and the track's same ask is refused",
              efx_slot_held(fx1) && !efx_slot_held(t10));
        /* and it is the order that does it: the track's claim first leaves the send refused */
        efx_pool_reset();
        efx_slot_alloc(t10, 0);
        efx_place(pl, (int)(sizeof pl / sizeof pl[0]));
        check("the order is the pool's: a track that claimed first leaves the send refused",
              efx_slot_held(t10) && !efx_slot_held(fx1));
        /* the master before the tracks, and Insert 1 before Insert 2 */
        efx_pool_reset();
        memset(pl, 0, sizeof pl);
        pl[EP_MSTR] = mst;
        pl[EP_TRK0] = t10;
        efx_place(pl, (int)(sizeof pl / sizeof pl[0]));
        check("the master claims before a track", efx_slot_held(mst) && !efx_slot_held(t10));
        efx_pool_reset();
        memset(pl, 0, sizeof pl);
        pl[EP_TRACK(0, 0)] = t10;
        pl[EP_TRACK(0, 1)] = t11;
        efx_place(pl, (int)(sizeof pl / sizeof pl[0]));
        check("within a track: Insert 1 claims before Insert 2", efx_slot_held(t10) && !efx_slot_held(t11));
        /* a delay running on a run laid out with SMEAR's room, SMEAR off since, and the pool starts over (a load): the room
         * went with the run, so its ask is what a slot new to the project asks */
        {
            const uint8_t xs[4] = {64, 127, 0, 90}, x0[4] = {64, 127, 0, 0};
            static float l[RN], r[RN];
            int wide;
            efx_pool_set(pool, 66);
            efx_pool_reset();
            memset(pl, 0, sizeof pl);
            pl[EP_TRK0] = t10;
            efx_slot_free(t10);
            efx_slot_extras(t10, xs);
            efx_place(pl, (int)(sizeof pl / sizeof pl[0]));
            while (efx_clear_step() > 0)
                ;
            memcpy(l, rin, sizeof l);
            memcpy(r, rin, sizeof r);
            efx_slot_run(t10, l, r, RN);
            wide = 66 - efx_free_blocks();
            efx_slot_extras(t10, x0);
            efx_place(pl, (int)(sizeof pl / sizeof pl[0]));
            check("a running delay keeps its run when SMEAR goes off", efx_slot_run_ef(t10) == EF_DELAY && 66 - efx_free_blocks() == wide);
            efx_pool_reset();
            efx_place(pl, (int)(sizeof pl / sizeof pl[0]));
            check("across a reset it is given its own ask, without SMEAR's room", 66 - efx_free_blocks() < wide &&
                  66 - efx_free_blocks() == efx_slot_need(t11, EFXP_TRACK));
            efx_slot_free(t10);
        }
        /* the same runs after a load: the pool starts over, and the claims land where they did */
        {
            static float r1[RN * 4], r2[RN * 4], w1[RN * 4], w2[RN * 4];
            efx_pool_set(pool, 12);
            efx_pool_reset();
            memset(pl, 0, sizeof pl);
            pl[EP_FX1] = fx1;
            for (j = 0; j < 2; j++) {
                efx_pool_reset();
                efx_slot_free(fx1);
                efx_place(pl, (int)(sizeof pl / sizeof pl[0]));
                while (efx_clear_step() > 0)
                    ;
                for (b = 0; b < 4; b++) {
                    float *l = j ? r2 : r1, *r = j ? w2 : w1;
                    memcpy(l + b * RN, rin + b * RN, sizeof(float) * RN);
                    memcpy(r + b * RN, rin + b * RN, sizeof(float) * RN);
                    efx_slot_run(fx1, l + b * RN, r + b * RN, RN);
                }
            }
            same = memcmp(r1, r2, sizeof r1) == 0 && memcmp(w1, w2, sizeof w1) == 0;
            check("a second place after the pool starts over gives the same run (the same samples)",
                  efx_slot_held(fx1) && same);
        }
        /* a refusal per place: a track's slot passes its signal dry, a send's return is silence */
        memset(plm[0], 0, EFX_SLOT_BYTES);         /* (a fresh place: what ran before it is done) */
        memset(plm[2], 0, EFX_SLOT_BYTES);
        efx_slot_set(fx1, EF_DELAY, 0, k);
        efx_slot_extras(fx1, x);
        efx_slot_set(t10, EF_DELAY, 0, k);
        efx_slot_extras(t10, x);
        efx_pool_set(pool, 1);                     /* (one block: twelve are refused) */
        efx_pool_reset();
        memset(pl, 0, sizeof pl);
        pl[EP_FX1] = fx1;
        pl[EP_TRK0] = t10;
        efx_place(pl, (int)(sizeof pl / sizeof pl[0]));
        differ = 0;
        for (b = 0; b < 4; b++) {
            memcpy(rl + b * RN, rin + b * RN, sizeof(float) * RN);
            memcpy(rr + b * RN, rin + b * RN, sizeof(float) * RN);
            efx_slot_run(t10, rl + b * RN, rr + b * RN, RN);
            differ |= memcmp(rl + b * RN, rin + b * RN, sizeof(float) * RN) != 0;
        }
        check("a track's slot whose ask cannot be met reports no run and passes its signal dry",
              !efx_slot_held(t10) && !differ);
        differ = 0;
        for (b = 0; b < 4; b++) {
            memcpy(rl + b * RN, rin + b * RN, sizeof(float) * RN);
            memcpy(rr + b * RN, rin + b * RN, sizeof(float) * RN);
            efx_slot_run(fx1, rl + b * RN, rr + b * RN, RN);
            for (j = 0; j < RN; j++)
                differ |= rl[b * RN + j] != 0.0f || rr[b * RN + j] != 0.0f;
        }
        check("a send in the same state returns silence (a zeroed wet), not its dry",
              !efx_slot_held(fx1) && !differ);
    }
    {   /* a load, and two 34-block asks in a 66-block pool: the place that was running claims first again, in
         * efx_place's order. A reset gives every run back at once, so a place still on one lets go at its own turn --
         * else the refused place behind it takes the run it was first for, and it stays silent for good */
        static uint8_t ldm[2][EFX_SLOT_BYTES] __attribute__((aligned(8)));
        efx_slot_t *fx1 = (efx_slot_t *)(void *)ldm[0], *fx2 = (efx_slot_t *)(void *)ldm[1];
        efx_slot_t *pl[2];
        const uint8_t k[4] = {124, 56, 64, 127};   /* the delay at 1/4D: 34 blocks a send at 120 */
        const uint8_t x[4] = {64, 127, 0, 0};
        efx_tempo(120.0f);
        efx_pool_set(pool, 66);                    /* (this build's count: two 34s do not both fit) */
        memset(ldm, 0, sizeof ldm);
        efx_slot_set(fx1, EF_DELAY, 0, k);
        efx_slot_extras(fx1, x);
        efx_slot_set(fx2, EF_DELAY, 0, k);
        efx_slot_extras(fx2, x);
        pl[0] = fx1;
        pl[1] = fx2;
        efx_pool_reset();
        efx_place(pl, 2);                          /* (FX 1 first: the run is its own) */
        while (efx_clear_step() > 0)
            ;
        slot_block(fx1, 0);                        /* (and it plays) */
        efx_slot_alloc(fx2, 1);                    /* (32 blocks left: refused) */
        check("two 1/4D sends in a 66-block pool: FX 1 has the run, FX 2 is refused",
              efx_slot_held(fx1) && !efx_slot_held(fx2));
        efx_pool_reset();                          /* (a project load: every run given back, the marks gone) */
        efx_place(pl, 2);                          /* (FX 1 still running on the old run when the load lands) */
        while (efx_clear_step() > 0)
            ;
        slot_block(fx1, 9);
        slot_block(fx2, 9);
        check("after the load FX 1 claims first again: not left silent while FX 2, refused before, plays",
              efx_slot_held(fx1) && !efx_slot_held(fx2));
    }

    /* ---- a track's two inserts on its bus (synth.h synth_slot, synth.c synth_bus_out) ----
     * The slots run after the voices and before the level and the sends, in the page's order -- Insert 1 then Insert 2
     * -- and a `voice` entry (ring, tape) is never a stage here: it runs on the voices (synth.c). Insert 1 is the
     * character, read where its fields are (TP_CTYPE..TP_CMIX): the test sets the character page's own bytes, and
     * synth_prepare hands them to the slot (trk_t bus_ch) */
    {
        static uint8_t smem[SYNTH_BYTES];
        static uint8_t spar[NTRK + 1][NTP];
        static float L[RN], R[RN], S1[RN], S2[RN];
        static float e1[RN], e2[RN], f1[RN], f2[RN];
#define BL 24                              /* (the glides settle: the mix snaps to its knob by then) */
        const uint8_t kc[4] = {90, 40, 0, 127};    /* crush: amount, which, -, the mix wet */
        const uint8_t kd[4] = {100, 64, 0, 127};   /* drive: amount, tone, -, the mix wet */
        uint8_t pc[TP_CMIX + 1], pd[TP_CMIX + 1];
        /* each order its own stages: a shared one would walk twice the blocks, and its phase with them */
        chbus_t cc = {0}, cd = {0}, ec = {0}, ed = {0};
        float lev;
        int b, j, differ;
        memset(spar, 0, sizeof spar);
        for (b = 0; b < NTRK; b++)
            sound_default(spar[b], EG_HYBRID);
        lev = tp_level_gain(spar[0][TP_LEVEL]) * (100.0f / 127.0f);   /* (the bus's level: synth_bus_out) */
        /* the pair through the two stages, in an order, as char_bus does each: the references'. They walk the same
         * blocks as the bus (the stages carry state: a phase, a filter), so the last block is the pair's comparable one */
        memset(pc, 0, sizeof pc);
        memset(pd, 0, sizeof pd);
        pc[TP_CTYPE] = CT_CRUSH; pc[TP_CAMT] = kc[0]; pc[TP_CTONE] = kc[1]; pc[TP_CMIX] = 127;
        pd[TP_CTYPE] = CT_DRIVE; pd[TP_CAMT] = kd[0]; pd[TP_CTONE] = kd[1]; pd[TP_CMIX] = 127;
        for (b = 0; b < BL; b++) {
            for (j = 0; j < RN; j++) {
                e1[j] = e2[j] = f1[j] = f2[j] = qbus(rin[b * RN + j]);
            }
            char_bus(&cc, pc, e1, e2, RN, 127);
            char_bus(&cd, pd, e1, e2, RN, 127);         /* (the page's order: crush, then drive) */
            char_bus(&ed, pd, f1, f2, RN, 127);
            char_bus(&ec, pc, f1, f2, RN, 127);         /* (and the other way: what the order would be) */
        }
        spar[0][TP_CTYPE] = CT_CRUSH;              /* (Insert 1's own fields: the character page's) */
        spar[0][TP_CAMT] = kc[0];
        spar[0][TP_CTONE] = kc[1];
        spar[0][TP_CMIX] = 127;
        memset(smem, 0, sizeof smem);
        synth_init((synth_t *)(void *)smem, spar);
        synth_tempo((synth_t *)(void *)smem, 120.0f);
        synth_prepare((synth_t *)(void *)smem, RN);
        efx_slot_set(synth_slot((synth_t *)(void *)smem, 0, 1), EF_DRIVE, 0, kd);
        differ = 0;
        for (b = 0; b < BL; b++) {
            float *q1 = synth_host_bus((synth_t *)(void *)smem, 0, 0);
            float *q2 = synth_host_bus((synth_t *)(void *)smem, 0, 1);
            qbus_load(q1, rin + b * RN, RN);   /* (the bus pair holds the voices' Q9.23 sum) */
            qbus_load(q2, rin + b * RN, RN);
            memset(L, 0, sizeof L);
            memset(R, 0, sizeof R);
            memset(S1, 0, sizeof S1);
            memset(S2, 0, sizeof S2);
            synth_host_stretch((synth_t *)(void *)smem);   /* (each block a stretch: one prepare, a pair loaded a block) */
            synth_bus_out((synth_t *)(void *)smem, 0, 0, &(fq_sink_t){L, R, S1, S2, 0, 0}, RN);
            if (b == BL - 1)
                for (j = 0; j < RN; j++)
                    differ |= fm_fabsf(L[j] - e1[j] * lev) > 1e-6f || fm_fabsf(R[j] - e2[j] * lev) > 1e-6f;
        }
        check("two bus entries on one track: the page's order (Insert 1's crush, then Insert 2's drive)", !differ);
        check("Insert 1 is the character: the slot holds the page's type (a bus entry, not a voice one)",
              !efx_slot_voice(synth_slot((synth_t *)(void *)smem, 0, 0)));
        differ = 0;
        for (j = 0; j < RN; j++)
            differ |= fm_fabsf(e1[j] - f1[j]) > 1e-3f;   /* (the other order would be another sound) */
        check("and the other order is a different sound (so the check above is not blind)", differ);
        /* a `voice` entry is never a stage: Insert 1's ring runs on the voices, so the bus hears Insert 2 alone */
        spar[0][TP_CTYPE] = CT_RING;
        spar[0][TP_CAMT] = 64;
        spar[0][TP_CTONE] = 64;
        spar[0][TP_CMIX] = 127;
        memset(smem, 0, sizeof smem);
        synth_init((synth_t *)(void *)smem, spar);
        synth_tempo((synth_t *)(void *)smem, 120.0f);
        synth_prepare((synth_t *)(void *)smem, RN);
        efx_slot_set(synth_slot((synth_t *)(void *)smem, 0, 1), EF_DRIVE, 0, kd);
        for (b = 0; b < BL; b++) {
            float *q1 = synth_host_bus((synth_t *)(void *)smem, 0, 0);
            float *q2 = synth_host_bus((synth_t *)(void *)smem, 0, 1);
            qbus_load(q1, rin + b * RN, RN);   /* (the bus pair holds the voices' Q9.23 sum) */
            qbus_load(q2, rin + b * RN, RN);
            memset(L, 0, sizeof L);
            memset(R, 0, sizeof R);
            memset(S1, 0, sizeof S1);
            memset(S2, 0, sizeof S2);
            synth_host_stretch((synth_t *)(void *)smem);   /* (each block a stretch: one prepare, a pair loaded a block) */
            synth_bus_out((synth_t *)(void *)smem, 0, 0, &(fq_sink_t){L, R, S1, S2, 0, 0}, RN);
        }
        memset(&cd, 0, sizeof cd);
        for (b = 0; b < BL; b++) {
            for (j = 0; j < RN; j++)
                e1[j] = e2[j] = qbus(rin[b * RN + j]);
            char_bus(&cd, pd, e1, e2, RN, 127);         /* (Insert 2's drive alone: the ring is no bus stage) */
        }
        differ = 0;
        for (j = 0; j < RN; j++)
            differ |= fm_fabsf(L[j] - e1[j] * lev) > 1e-6f || fm_fabsf(R[j] - e2[j] * lev) > 1e-6f;
        check("a `voice` entry (Insert 1's ring) is no bus stage: Insert 2's drive runs alone", !differ);
        check("Insert 1's slot holds the ring, and the voices are where it runs (char_prep)",
              efx_slot_voice(synth_slot((synth_t *)(void *)smem, 0, 0)));
    }

    {   /* the designed sound change's own evidence: a sum-then-drive signature out of two DFT bins. The five
         * level-dependent types run on the track's bus, one stage on the summed, post-amp, post-pan pair; a voice each
         * ran a stage of its own before. Two tones, 110 and 165 Hz, through a drive: once as the bus has it (one stage
         * on their sum) and once as the voices had it (two independent stages, summed after). The 275 Hz bin is the
         * sum tone, an intermodulation product only a stage that sees both tones makes, so its ratio to the
         * fundamental's (110 Hz) is the greater on the bus */
        static float in_l[NOTE_N], in_r[NOTE_N], bus_l[NOTE_N], bus_r[NOTE_N];
        static float p_l[NOTE_N], p_r[NOTE_N], a_l[NOTE_N], a_r[NOTE_N], b_l[NOTE_N], b_r[NOTE_N];
        uint8_t par[TP_CMIX + 1];
        chbus_t cb = {0}, ca = {0}, cbb = {0};
        double rb, rp;
        int i;
        memset(par, 0, sizeof par);
        par[TP_CTYPE] = CT_DRIVE; par[TP_CAMT] = 110; par[TP_CTONE] = 127; par[TP_CMIX] = 127;
        for (i = 0; i < NOTE_N; i++) {
            const double u = (double)i / 44100.0;
            in_l[i] = in_r[i] = 0.5f * (float)sin(6.283185307179586 * 110.0 * u) +
                                  0.5f * (float)sin(6.283185307179586 * 165.0 * u);
            a_l[i] = a_r[i] = 0.5f * (float)sin(6.283185307179586 * 110.0 * u);
            b_l[i] = b_r[i] = 0.5f * (float)sin(6.283185307179586 * 165.0 * u);
        }
        memcpy(bus_l, in_l, sizeof bus_l);
        memcpy(bus_r, in_r, sizeof bus_r);
        char_bus(&cb, par, bus_l, bus_r, NOTE_N, 127);    /* (one stage, the pair -- the bus's) */
        char_bus(&ca, par, a_l, a_r, NOTE_N, 127);        /* (a stage a voice, then the voices' sum) */
        char_bus(&cbb, par, b_l, b_r, NOTE_N, 127);
        for (i = 0; i < NOTE_N; i++) {
            p_l[i] = a_l[i] + b_l[i];
            p_r[i] = a_r[i] + b_r[i];
        }
        rb = bin_at(bus_l, NOTE_N, 275.0) / bin_at(bus_l, NOTE_N, 110.0);
        rp = bin_at(p_l, NOTE_N, 275.0) / bin_at(p_l, NOTE_N, 110.0);
        printf("    two-tone drive: 275/110 is %.5f on the bus, %.5f a stage a voice\n", rb, rp);
        check("a drive on the pair makes the sum tone: 275/110 greater than a stage a voice's", rb > rp * 2.0);
    }

    {   /* the `voice` entry Task 4's hand-off left, run where it belongs: a ring on Insert 1 (the character page's own
         * fields) runs on the voices -- char_prep, its state the voice's, its sine on the note's own pitch -- so it
         * changes a sounding note's sound, and off leaves it exactly as it was */
        static float off1[NOTE_N], off2[NOTE_N], ring[NOTE_N];
        double s_off, s_ring, worst = 0.0;
        int i;
        note_render(off1, CT_OFF, EG_HYBRID, 110, 0);
        note_render(off2, CT_OFF, EG_HYBRID, 110, 0);
        note_render(ring, CT_RING, EG_HYBRID, 110, 0);
        s_off = s_ring = 0.0;
        for (i = 0; i < NOTE_N; i++) {
            double d = (double)ring[i] - (double)off1[i];
            s_off += (double)off1[i] * (double)off1[i];
            s_ring += d * d;
            if (fabs(d) > worst)
                worst = fabs(d);
        }
        printf("    a ring on Insert 1: the change's energy %.1f dB under the note's, %.3f at most a sample\n",
               10.0 * log10((s_ring + 1e-30) / (s_off + 1e-30)), worst);
        check("a ring on Insert 1 changes a sounding note's sound", s_off > 0.0 && s_ring > 0.01 * s_off);
        check("and with it off the note is unchanged (the same render, sample for sample)",
              memcmp(off1, off2, sizeof off1) == 0);
        /* per voice, at each note's own pitch: two notes an octave and a fourth apart ring at 0.5 and 2.5 times their
         * own frequencies (55 and 275 Hz, 82 and 412 Hz), not at one carrier for the track's sum (a bus stage's) */
        {
            const double f1 = 110.0, f2 = 164.81;
            double lo1 = bin_at(ring, NOTE_N, f1 * 0.5), lo0 = bin_at(off1, NOTE_N, f1 * 0.5);
            double hi1 = bin_at(ring, NOTE_N, f1 * 2.5), hi0 = bin_at(off1, NOTE_N, f1 * 2.5);
            double lo3 = bin_at(ring, NOTE_N, f2 * 0.5), lo2 = bin_at(off1, NOTE_N, f2 * 0.5);
            double hi3 = bin_at(ring, NOTE_N, f2 * 2.5), hi2 = bin_at(off1, NOTE_N, f2 * 2.5);
            printf("    ring sidebands, each note's own: 55 Hz %.4f/%.4f, 275 %.4f/%.4f, 82 %.4f/%.4f, 412 %.4f/%.4f\n",
                   lo1, lo0, hi1, hi0, lo3, lo2, hi3, hi2);
            check("the ring runs on the voices: each note rings at its own pitch",
                  lo1 > lo0 * 4.0 && hi1 > hi0 * 4.0 && lo3 > lo2 * 4.0 && hi3 > hi2 * 4.0);
        }
    }

    {   /* h1's knob that is the Character's amount (PIP's CRUNCH): on the bus the stage has one amount for the track, so
         * the knob reaches it from the track's stored values (synth.c h1_char_amt, char_prep's own expression). A pip
         * track's stored amount is 0 -- a 16-bit crush on the bus -- and its CRUNCH turned up is a hard one */
        static float quiet[NOTE_N], loud[NOTE_N];
        double s_q = 0.0, s_d = 0.0;
        int i;
        note_render(quiet, CT_CRUSH, EG_H1, 0, 0);
        note_render(loud, CT_CRUSH, EG_H1, 0, 127);
        for (i = 0; i < NOTE_N; i++) {
            const double d = (double)loud[i] - (double)quiet[i];
            s_q += (double)quiet[i] * (double)quiet[i];
            s_d += d * d;
        }
        printf("    a pip crush: the knob up changes %.1f dB of the note's energy\n",
               10.0 * log10((s_d + 1e-30) / (s_q + 1e-30)));
        check("h1's own knob reaches the bus's character amount (PIP's CRUNCH crushes)", s_q > 0.0 && s_d > 0.01 * s_q);
    }

    {   /* a kit's slot on its pair (landing 8): ring and tape are stages there, and what keeps a kit rendering */
        static uint8_t kb[EFX_SLOT_BYTES] __attribute__((aligned(8)));
        efx_slot_t *sl = (efx_slot_t *)(void *)kb;
        const uint8_t rg[4] = {64, 64, 0, 127}, dr[4] = {90, 64, 0, 127}, dl[4] = {6, 20, 0, 90}, dx[4] = {0, 0, 0, 0};
        const uint8_t ph[4] = {60, 60, 60, 127}, pl[4] = {64, 64, 0, 100}, hr[4] = {40, 0, 0, 0};
        static float zl[RN], zr[RN];
        int i, b, still;
        efx_tempo(120.0f);
        efx_block(1024);                           /* (the engine's block: a fade lasts a block's frames) */
        efx_pool_set(pool, EFX_MAX);
        slot_ready(sl, EF_RING, 0, rg, dx, 0);
        check("pair: an unmarked slot holding ring is a voice entry, never shed", efx_slot_voice(sl) == 1 &&
              (efx_slot_shed(sl, 1), efx_slot_shedding(sl) == 0));
        efx_slot_shed(sl, 0);
        efx_slot_pair(sl, 1);
        check("pair: marked a pair's, ring is no voice entry", efx_slot_voice(sl) == 0);
        efx_slot_shed(sl, 1);
        check("pair: and shedding counts it (held, a stage to hold)", efx_slot_shedding(sl) == 1);
        efx_slot_pair(sl, 0);
        efx_slot_shed(sl, 0);
        check("pair: the mark cleared, a voice entry again", efx_slot_voice(sl) == 1);

        slot_ready(sl, EF_DRIVE, 0, dr, dx, 0);
        for (b = 0; b < 8; b++)
            slot_block(sl, b);
        check("rings: a drive at rest is 0", efx_slot_rings(sl) == 0);
        efx_slot_set(sl, EF_LOFI, 0, dr);
        slot_block(sl, 8);
        check("rings: an effect changed rings through its fade", efx_slot_rings(sl) == 1);
        slot_ready(sl, EF_DRIVE, 0, dr, dx, 0);
        for (b = 0; b < 4; b++)
            slot_block(sl, b);
        efx_slot_set(sl, EF_OFF, 0, dr);
        slot_block(sl, 4);
        check("rings: a just-turned-off effect rings through its fade", efx_slot_rings(sl) == 1);
        for (b = 5; b < 12; b++)
            slot_block(sl, b);
        check("rings: and not once the fade has ended", efx_slot_rings(sl) == 0 && efx_slot_off(sl));

        slot_ready(sl, EF_PHASER, 0, ph, dx, 0);
        for (b = 0; b < 12; b++)
            slot_block(sl, b);
        check("rings: a running phaser at rest is 0 (fx_awake says 1 always)", efx_slot_awake(sl) == 1 &&
              efx_slot_rings(sl) == 0);
        slot_ready(sl, EF_CHORUS, 0, ph, dx, 0);
        for (b = 0; b < 12; b++)
            slot_block(sl, b);
        check("rings: and a running chorus", efx_slot_awake(sl) == 1 && efx_slot_rings(sl) == 0);

        slot_ready(sl, EF_DELAY, 0, dl, dx, 0);
        for (b = 0; b < 4; b++)
            slot_block(sl, b);
        check("rings: a running delay while it is awake", efx_slot_awake(sl) == 1 && efx_slot_rings(sl) == 1);
        for (i = 0, still = 1; i < 2000 && still; i++) {
            efx_slot_forget(sl);
            efx_slot_run(sl, zl, zr, RN);        /* (silence: the line empties, its quiet count runs up) */
            still = efx_slot_awake(sl);
        }
        check("rings: a delay driven with silence stops ringing when fx_awake says so", !still && efx_slot_rings(sl) == 0);

        slot_ready(sl, EF_REVERB, RV_PLATE, pl, hr, 0);
        for (b = 0; b < 4; b++)
            slot_block(sl, b);
        check("rings: a running plate", efx_slot_awake(sl) == 1 && efx_slot_rings(sl) == 1);
        efx_slot_shed(sl, 1);
        for (b = 4; b < 8; b++)
            slot_block(sl, b);
        check("rings: a shed plate whose fade has ended is 0, though its line still rings",
              efx_slot_rings(sl) == 0 && efx_slot_awake(sl) == 1);
        efx_slot_shed(sl, 0);
        check("rings: unshed, state kept, it is 1 again", efx_slot_rings(sl) == 1);

        check("hears: no row has it", !efx_hears(EF_DRIVE) && !efx_hears(EF_REVERB) && !efx_hears(-1) && !efx_hears(NEF));
        efx_host_hears = 1u << EF_DELAY;
        check("hears: the host's mask answers for an id", efx_hears(EF_DELAY) == 1 && !efx_hears(EF_DRIVE));
        efx_host_hears = 0;
        /* the side input is a parameter, never stored: a run with one is the run without (no kernel reads it yet) */
        {
            static uint8_t kb2[EFX_SLOT_BYTES] __attribute__((aligned(8)));
            efx_slot_t *s2 = (efx_slot_t *)(void *)kb2;
            static float al[RN], ar[RN], bl[RN], br[RN];
            int same = 1;
            slot_ready(s2, EF_DRIVE, 0, dr, dx, 0);
            slot_ready(sl, EF_DRIVE, 0, dr, dx, 0);
            for (b = 0; b < 4; b++) {
                memcpy(al, rin + b * RN, sizeof al);
                memcpy(ar, rin + b * RN, sizeof ar);
                memcpy(bl, al, sizeof bl);
                memcpy(br, ar, sizeof br);
                efx_slot_run_in(s2, al, ar, rin + (NB - 1 - b) * RN, RN);
                efx_slot_run(sl, bl, br, RN);
                for (i = 0; i < RN; i++)
                    same &= al[i] == bl[i] && ar[i] == br[i];
            }
            check("run_in: the side input changes no sample while no kernel reads it", same);
        }
        efx_block(256);
    }

    {   /* landing 4's plumbing (the residual rows, none offered yet): the kinds in upstream's order, the LFO's rate as
         * synth.c's, the list in upstream's order, and a run that is not one of the five's never touched as fx.c's
         * states (spec §3: the kern gates) */
        static const char *const UP[] = {"off", "drive", "rat", "fold", "crush", "ring", "tilt", "tape", "sampler",
                                         "lofi", "tremolo", "gate", "phaser", "univibe", "chorus", "juno", "autowah",
                                         "delay", "rumble", "reverb"};   /* (upstream's list: 7c312d88 efx.c EFX_ORDER,
                                                                          * the gate beside the tremolo) */
        const int nup = (int)(sizeof UP / sizeof UP[0]);
        static uint8_t kb[EFX_SLOT_BYTES] __attribute__((aligned(8)));
        static uint8_t kb2[EFX_SLOT_BYTES] __attribute__((aligned(8)));
        efx_slot_t *sl = (efx_slot_t *)(void *)kb, *s2 = (efx_slot_t *)(void *)kb2;
        const uint8_t kd[4] = {64, 64, 0, 127}, kl[4] = {80, 80, 100, 127}, dx[4] = {0, 0, 0, 0};
        int seen[NEF], i, b, once = 1, order = 1, last = -1;
        check("kinds: EK_SYNC 3 and EK_LIST 4, upstream's order", EK_SYNC == 3 && EK_LIST == 4 && EK_DIV == 5 &&
              EK_RATIO == 6);
        check("lfo: efx_lfo_hz(3, 120) is 2 Hz (a quarter), (127, 120) 30 Hz within the cheap exp2's 1.02e-4",
              efx_lfo_hz(3, 120.0f) == 2.0f && fabsf(efx_lfo_hz(127, 120.0f) - 30.0f) < 30.0f * 1.02e-4f);
        for (i = 0; i < NEF; i++)
            seen[i] = 0;
        for (i = 0; i < NEF; i++) {
            const int e = EF_ORDER[i];
            int u;
            if (e >= NEF || seen[e]++) {
                once = 0;
                continue;
            }
            for (u = 0; u < nup && strcmp(UP[u], EF_NAME[e]); u++)
                ;
            if (u >= nup || u <= last)
                order = 0;
            else
                last = u;
        }
        check("order: EF_ORDER holds every id once, in upstream's order", once && order);
        check("order: the gate after the tremolo, before the phaser (7c312d88)", EF_ORDER[10] == EF_TREMOLO &&
              EF_ORDER[11] == EF_GATE && EF_ORDER[12] == EF_PHASER);
        {   /* (LOOM 7c312d88) the groups in the list's order: each one run, the dirt, then the colours from the tilt on */
            int up = 1;                              /* (from the first effect after off: the groups never go back) */
            for (i = 2; i < NEF; i++)
                up &= EFX[EF_ORDER[i]].group >= EFX[EF_ORDER[i - 1]].group;
            check("groups: each one run in EF_ORDER, the tilt among the colours (7c312d88)",
                  up && EFX[EF_TILT].group == EFG_COLOR && EFX[EF_RING].group == EFG_DIRT);
        }
        check("rows: no row rings by its kernel yet (efx_info_t tail)", !EFX[EF_DELAY].tail && !EFX[EF_REVERB].tail &&
              !EFX[EF_DRIVE].tail);

        /* a row's run (efx_host_row: the drive made one, asking 1 block and running an empty kernel), between two
         * blocks of the pool: its run and both neighbours filled with a pattern after the clear, the place's filter set
         * every block as the engine sets a send's (engine.c send_setup), blocks run, then the questions that read a
         * run's head as fx.c's states -- none of them may write it or read it so */
        efx_pool_set(pool, EFX_MAX);
        efx_tempo(120.0f);
        for (int send = 0; send < 2; send++) {
            const int16_t *run;
            int at, intact = 1;
            memset(sl, 0, EFX_SLOT_BYTES);
            efx_pool_reset();
            efx_host_row = EF_DRIVE;
            efx_mark(&efx_send_used, 0, 1);        /* (block 0 held: the run is block 1, a block either side) */
            efx_slot_set(sl, EF_DRIVE, 0, kd);
            efx_slot_alloc(sl, send ? EFXP_SEND : EFXP_TRACK);
            while (efx_clear_step() > 0)
                ;
            run = efx_host_run(sl);
            at = run ? (int)((run - pool) / EFX_INS_N) : -1;
            for (i = 0; i < 3 * EFX_INS_N; i++)
                pool[i] = (int16_t)(0x5A5A ^ i);
            for (b = 0; b < 8; b++) {
                efx_slot_filter(sl, 40, 90);
                slot_block(sl, b);
            }
            check(send ? "row: a send's row has its run at block 1 and ran" : "row: a track's row has its run at block 1 and ran",
                  at == 1 && efx_slot_run_ef(sl) == EF_DRIVE);
            check(send ? "row: and its questions answer 0 (awake, rings, the delay's target)" :
                         "row: its questions answer 0 (awake, rings, the delay's target)",
                  efx_slot_awake(sl) == 0 && efx_slot_rings(sl) == 0 && efx_host_delay_target(sl) == 0);
            for (i = 0; i < 3 * EFX_INS_N; i++)
                intact &= pool[i] == (int16_t)(0x5A5A ^ i);
            check(send ? "row: and the run and its neighbours are intact" :
                         "row: the run and its neighbours are intact (no fx_grant, fx_filter, fx_awake on it)", intact);
            efx_host_row = 0;
        }

        /* the third knob's glide snapped at the start, the settled seam off: a row with a third knob (the lofi made one,
         * its smooth the third) reads its glide at the knob on its first block */
        efx_host_row = EF_LOFI;
        efx_host_settled = 0;
        slot_ready(sl, EF_LOFI, 0, kl, dx, EFXP_TRACK);
        slot_block(sl, 0);
        check("row: a row's third glide starts at its knob (100 on its first block)", efx_slot_run_ef(sl) == EF_LOFI &&
              efx_host_g3(sl) == 100.0f);
        efx_host_row = 0;

        {   /* the control: a send holding the drive (no run: mem 0) still filters -- landing 2's rule -- and asking it
             * whether it is awake reads no kernel's states (fx_awake on address 0, host.c's load model's call) */
            double d = 0.0;
            slot_ready(s2, EF_DRIVE, 0, kd, dx, EFXP_SEND);
            slot_ready(sl, EF_DRIVE, 0, kd, dx, EFXP_SEND);
            efx_slot_filter(sl, 100, 60);
            for (b = 0; b < 8; b++) {
                float al[RN], ar[RN];
                memcpy(al, rin + b * RN, sizeof al);
                memcpy(ar, rin + b * RN, sizeof ar);
                slot_block(sl, b);
                efx_slot_run(s2, al, ar, RN);
                for (i = 0; i < RN; i++)
                    d += fabs((double)rl[b * RN + i] - (double)al[i]);
            }
            check("send: a drive with its HP/LP set filters (the control for a row's)", d > 1.0);
            check("send: a drive's awake reads no kernel (mem 0)", efx_slot_awake(sl) == 0);
            slot_ready(sl, EF_DRIVE, 0, kd, dx, EFXP_TRACK);
            for (b = 0; b < 4; b++)
                slot_block(sl, b);
            check("track: a running character answers 0 to awake (its own branch: no kernel's states)",
                  efx_slot_run_ef(sl) == EF_DRIVE && efx_slot_awake(sl) == 0);
        }
    }

    {   /* tremolo (landing 4, Task 4): the row is upstream's (6bcf91c efx.c:49, its words :33), it asks no memory in
         * any place, it sounds and is bounded on noise at its defaults and at both knob extremes, at mix 0 it is the dry
         * bit for bit, and its slot's questions answer from the row (awake while it runs, never ringing: no tail) */
        static uint8_t kb[EFX_SLOT_BYTES] __attribute__((aligned(8)));
        efx_slot_t *sl = (efx_slot_t *)(void *)kb;
        const efx_info_t *e = &EFX[EF_TREMOLO];
        const uint8_t dx[4] = {0, 0, 0, 0};
        static const uint8_t KS[3][4] = {{4, 80, 0, 127}, {0, 0, 0, 127}, {127, 127, 127, 127}};
        uint32_t r = 99u;
        int i, b, k, sounds = 1, bounded = 1, dry = 1, awake = 1;
        check("tremolo: id 13, named tremolo in both lists", EF_TREMOLO == 13 && !strcmp(e->name, "tremolo") &&
              !strcmp(EF_NAME[EF_TREMOLO], "tremolo"));
        check("tremolo: movement, not on the voices, no hears, no tail", e->group == EFG_MOVE && !e->voice &&
              !e->hears && !e->tail);
        check("tremolo: its words rate, depth, pan, no extras", !strcmp(efx_knob_name(EF_TREMOLO, 0), "rate") &&
              !strcmp(efx_knob_name(EF_TREMOLO, 1), "depth") && !strcmp(efx_knob_name(EF_TREMOLO, 2), "pan") &&
              !efx_knob_name(EF_TREMOLO, 3) && !efx_knob_name(EF_TREMOLO, 4) && !efx_knob_name(EF_TREMOLO, 5) &&
              !efx_knob_name(EF_TREMOLO, 6));
        check("tremolo: its defaults 4 80 0, kinds sync pct pct (upstream's row)", e->def[0] == 4 && e->def[1] == 80 &&
              e->def[2] == 0 && e->kind[0] == EK_SYNC && e->kind[1] == EK_PCT && e->kind[2] == EK_PCT &&
              !e->xdef[0] && !e->xdef[1] && !e->xdef[2] && !e->xdef[3]);
        check("tremolo: no memory on a track, a send, the master", efx_need(EF_TREMOLO, 0, EFXP_TRACK) == 0 &&
              efx_need(EF_TREMOLO, 0, EFXP_SEND) == 0 && efx_need(EF_TREMOLO, 0, EFXP_MASTER) == 0);
        for (i = 0; i < RN * NB; i++) {            /* (noise, 0.3) */
            r = r * 1664525u + 1013904223u;
            rin[i] = 0.3f * (float)(int32_t)r * (1.0f / 2147483648.0f);
        }
        efx_pool_set(pool, EFX_MAX);
        efx_tempo(120.0f);
        for (k = 0; k < 3; k++) {
            double en = 0.0;
            float pk = 0.0f;
            slot_ready(sl, EF_TREMOLO, 0, KS[k], dx, EFXP_TRACK);
            for (b = 0; b < NB; b++) {
                slot_block(sl, b);
                awake &= efx_slot_run_ef(sl) == EF_TREMOLO && efx_slot_awake(sl) == 1 && efx_slot_rings(sl) == 0;
            }
            for (i = 0; i < RN * NB; i++) {
                en += (double)rl[i] * (double)rl[i] + (double)rr[i] * (double)rr[i];
                pk = fmaxf(pk, fmaxf(fabsf(rl[i]), fabsf(rr[i])));
            }
            sounds &= en > 0.0;
            bounded &= pk < 4.0f && isfinite(pk);
        }
        check("tremolo: it sounds at its defaults and both extremes (energy > 0)", sounds);
        check("tremolo: and it is bounded (peak < 4)", bounded);
        check("tremolo: awake while it runs, never ringing (the row's answers, not fx_awake)", awake);
        {
            const uint8_t k0[4] = {4, 80, 40, 0};
            slot_ready(sl, EF_TREMOLO, 0, k0, dx, EFXP_TRACK);
            for (b = 0; b < NB; b++) {
                slot_block(sl, b);
                for (i = 0; i < RN; i++)
                    dry &= !memcmp(&rl[b * RN + i], &rin[b * RN + i], 4) && !memcmp(&rr[b * RN + i], &rin[b * RN + i], 4);
            }
            check("tremolo: at mix 0 the dry bit for bit", dry);
        }
        {   /* the third knob's glide snapped at the start (Task 3's check, on the row): started with pan 100, the
             * settled seam off, it reads its third glide at 100 on its first block */
            const uint8_t kp[4] = {4, 80, 100, 127};
            efx_host_settled = 0;
            slot_ready(sl, EF_TREMOLO, 0, kp, dx, EFXP_TRACK);
            slot_block(sl, 0);
            check("tremolo: its third glide starts at its knob (pan 100 on its first block)",
                  efx_slot_run_ef(sl) == EF_TREMOLO && efx_host_g3(sl) == 100.0f);
        }
    }

    {   /* autowah (landing 4, Task 5): the row is upstream's (6bcf91c efx.c:59, its words :25), it asks no memory in
         * any place, it sounds and is bounded on noise at its defaults and at both knob extremes -- the pair mono (run
         * once) and stereo -- at mix 0 it is the dry bit for bit, and its slot's questions answer from the row */
        static uint8_t kb[EFX_SLOT_BYTES] __attribute__((aligned(8)));
        efx_slot_t *sl = (efx_slot_t *)(void *)kb;
        const efx_info_t *e = &EFX[EF_AUTOWAH];
        const uint8_t dx[4] = {0, 0, 0, 0};
        static const uint8_t KS[3][4] = {{80, 70, 50, 127}, {0, 0, 0, 127}, {127, 127, 127, 127}};
        uint32_t r = 7u;
        int i, b, k, st, sounds = 1, bounded = 1, dry = 1, awake = 1;
        check("autowah: id 14, named autowah in both lists", EF_AUTOWAH == 14 && !strcmp(e->name, "autowah") &&
              !strcmp(EF_NAME[EF_AUTOWAH], "autowah"));
        check("autowah: movement, not on the voices, no hears, no tail", e->group == EFG_MOVE && !e->voice &&
              !e->hears && !e->tail);
        check("autowah: its words sense, reso, decay, no extras", !strcmp(efx_knob_name(EF_AUTOWAH, 0), "sense") &&
              !strcmp(efx_knob_name(EF_AUTOWAH, 1), "reso") && !strcmp(efx_knob_name(EF_AUTOWAH, 2), "decay") &&
              !efx_knob_name(EF_AUTOWAH, 3) && !efx_knob_name(EF_AUTOWAH, 4) && !efx_knob_name(EF_AUTOWAH, 5) &&
              !efx_knob_name(EF_AUTOWAH, 6));
        check("autowah: its defaults 80 70 50, kinds nn nn nn (upstream's row)", e->def[0] == 80 && e->def[1] == 70 &&
              e->def[2] == 50 && e->kind[0] == EK_NN && e->kind[1] == EK_NN && e->kind[2] == EK_NN &&
              !e->xdef[0] && !e->xdef[1] && !e->xdef[2] && !e->xdef[3]);
        check("autowah: no memory on a track, a send, the master", efx_need(EF_AUTOWAH, 0, EFXP_TRACK) == 0 &&
              efx_need(EF_AUTOWAH, 0, EFXP_SEND) == 0 && efx_need(EF_AUTOWAH, 0, EFXP_MASTER) == 0);
        for (i = 0; i < RN * NB; i++) {            /* (noise, 0.3) */
            r = r * 1664525u + 1013904223u;
            rin[i] = 0.3f * (float)(int32_t)r * (1.0f / 2147483648.0f);
        }
        efx_pool_set(pool, EFX_MAX);
        efx_tempo(120.0f);
        for (st = 0; st < 2; st++)                 /* (0: the pair mono, as slot_block gives it; 1: the right side the
                                                    * left a frame late, a stereo pair) */
            for (k = 0; k < 3; k++) {
                double en = 0.0;
                float pk = 0.0f;
                slot_ready(sl, EF_AUTOWAH, 0, KS[k], dx, EFXP_TRACK);
                for (b = 0; b < NB; b++) {
                    memcpy(rl + b * RN, rin + b * RN, sizeof(float) * RN);
                    for (i = 0; i < RN; i++)
                        rr[b * RN + i] = st && b * RN + i > 0 ? rin[b * RN + i - 1] : rin[b * RN + i];
                    efx_slot_forget(sl);
                    efx_slot_run_lag(sl, rl + b * RN, rr + b * RN, RN, 0);
                    awake &= efx_slot_run_ef(sl) == EF_AUTOWAH && efx_slot_awake(sl) == 1 && efx_slot_rings(sl) == 0;
                }
                for (i = 0; i < RN * NB; i++) {
                    en += (double)rl[i] * (double)rl[i] + (double)rr[i] * (double)rr[i];
                    pk = fmaxf(pk, fmaxf(fabsf(rl[i]), fabsf(rr[i])));
                }
                sounds &= en > 0.0;
                bounded &= pk < 4.0f && isfinite(pk);
            }
        check("autowah: it sounds at its defaults and both extremes, mono and stereo (energy > 0)", sounds);
        check("autowah: and it is bounded (peak < 4)", bounded);
        check("autowah: awake while it runs, never ringing (the row's answers, not fx_awake)", awake);
        {
            const uint8_t k0[4] = {80, 70, 50, 0};
            slot_ready(sl, EF_AUTOWAH, 0, k0, dx, EFXP_TRACK);
            for (b = 0; b < NB; b++) {
                slot_block(sl, b);
                for (i = 0; i < RN; i++)
                    dry &= !memcmp(&rl[b * RN + i], &rin[b * RN + i], 4) && !memcmp(&rr[b * RN + i], &rin[b * RN + i], 4);
            }
            check("autowah: at mix 0 the dry bit for bit", dry);
        }
    }

    {   /* univibe (landing 4, Task 6): the row is upstream's (6bcf91c efx.c:53, its words :25), it asks no memory in
         * any place, it sounds and is bounded on noise at its defaults and at both knob extremes -- the pair mono (run
         * once) and stereo -- at mix 0 it is the dry bit for bit, and its slot's questions answer from the row */
        static uint8_t kb[EFX_SLOT_BYTES] __attribute__((aligned(8)));
        efx_slot_t *sl = (efx_slot_t *)(void *)kb;
        const efx_info_t *e = &EFX[EF_UNIVIBE];
        const uint8_t dx[4] = {0, 0, 0, 0};
        static const uint8_t KS[3][4] = {{70, 90, 0, 127}, {0, 0, 0, 127}, {127, 127, 127, 127}};
        uint32_t r = 7u;
        int i, b, k, st, sounds = 1, bounded = 1, dry = 1, awake = 1;
        check("univibe: id 15, named univibe in both lists", EF_UNIVIBE == 15 && !strcmp(e->name, "univibe") &&
              !strcmp(EF_NAME[EF_UNIVIBE], "univibe"));
        check("univibe: movement, not on the voices, no hears, no tail", e->group == EFG_MOVE && !e->voice &&
              !e->hears && !e->tail);
        check("univibe: its words rate, depth, vibrato, no extras", !strcmp(efx_knob_name(EF_UNIVIBE, 0), "rate") &&
              !strcmp(efx_knob_name(EF_UNIVIBE, 1), "depth") && !strcmp(efx_knob_name(EF_UNIVIBE, 2), "vibrato") &&
              !efx_knob_name(EF_UNIVIBE, 3) && !efx_knob_name(EF_UNIVIBE, 4) && !efx_knob_name(EF_UNIVIBE, 5) &&
              !efx_knob_name(EF_UNIVIBE, 6));
        check("univibe: its defaults 70 90 0, kinds sync pct pct (upstream's row)", e->def[0] == 70 && e->def[1] == 90 &&
              e->def[2] == 0 && e->kind[0] == EK_SYNC && e->kind[1] == EK_PCT && e->kind[2] == EK_PCT &&
              !e->xdef[0] && !e->xdef[1] && !e->xdef[2] && !e->xdef[3]);
        check("univibe: no memory on a track, a send, the master", efx_need(EF_UNIVIBE, 0, EFXP_TRACK) == 0 &&
              efx_need(EF_UNIVIBE, 0, EFXP_SEND) == 0 && efx_need(EF_UNIVIBE, 0, EFXP_MASTER) == 0);
        for (i = 0; i < RN * NB; i++) {            /* (noise, 0.3) */
            r = r * 1664525u + 1013904223u;
            rin[i] = 0.3f * (float)(int32_t)r * (1.0f / 2147483648.0f);
        }
        efx_pool_set(pool, EFX_MAX);
        efx_tempo(120.0f);
        for (st = 0; st < 2; st++)                 /* (0: the pair mono, as slot_block gives it; 1: the right side the
                                                    * left a frame late, a stereo pair) */
            for (k = 0; k < 3; k++) {
                double en = 0.0;
                float pk = 0.0f;
                slot_ready(sl, EF_UNIVIBE, 0, KS[k], dx, EFXP_TRACK);
                for (b = 0; b < NB; b++) {
                    memcpy(rl + b * RN, rin + b * RN, sizeof(float) * RN);
                    for (i = 0; i < RN; i++)
                        rr[b * RN + i] = st && b * RN + i > 0 ? rin[b * RN + i - 1] : rin[b * RN + i];
                    efx_slot_forget(sl);
                    efx_slot_run_lag(sl, rl + b * RN, rr + b * RN, RN, 0);
                    awake &= efx_slot_run_ef(sl) == EF_UNIVIBE && efx_slot_awake(sl) == 1 && efx_slot_rings(sl) == 0;
                }
                for (i = 0; i < RN * NB; i++) {
                    en += (double)rl[i] * (double)rl[i] + (double)rr[i] * (double)rr[i];
                    pk = fmaxf(pk, fmaxf(fabsf(rl[i]), fabsf(rr[i])));
                }
                sounds &= en > 0.0;
                bounded &= pk < 4.0f && isfinite(pk);
            }
        check("univibe: it sounds at its defaults and both extremes, mono and stereo (energy > 0)", sounds);
        check("univibe: and it is bounded (peak < 4)", bounded);
        check("univibe: awake while it runs, never ringing (the row's answers, not fx_awake)", awake);
        {
            const uint8_t k0[4] = {70, 90, 0, 0};
            slot_ready(sl, EF_UNIVIBE, 0, k0, dx, EFXP_TRACK);
            for (b = 0; b < NB; b++) {
                slot_block(sl, b);
                for (i = 0; i < RN; i++)
                    dry &= !memcmp(&rl[b * RN + i], &rin[b * RN + i], 4) && !memcmp(&rr[b * RN + i], &rin[b * RN + i], 4);
            }
            check("univibe: at mix 0 the dry bit for bit", dry);
        }
    }

    {   /* juno (landing 4, Task 7): the row is upstream's (6bcf91c efx.c:57, its words :25), it asks one block in every
         * place (its line), its modes are named I, II, I+II (a byte past 2 still a mode, modulo 3), it sounds and is
         * bounded on noise at its defaults and at both knob extremes, mono and stereo; at mix 0 it is the dry bit for bit
         * (the spec's stated difference from upstream's 0.99999785: a fade ends on the dry) -- the slot's mix glided down
         * to 0, and the kernel itself at mix 0 on a dry with -0 in it -- and its slot's questions answer from the row */
        static uint8_t kb[EFX_SLOT_BYTES] __attribute__((aligned(8)));
        efx_slot_t *sl = (efx_slot_t *)(void *)kb;
        const efx_info_t *e = &EFX[EF_JUNO];
        const uint8_t dx[4] = {0, 0, 0, 0};
        static const uint8_t KS[4][4] = {{0, 70, 0, 127}, {0, 0, 0, 127}, {127, 127, 127, 127}, {2, 70, 0, 64}};
        uint32_t r = 31u;
        int i, b, k, st, sounds = 1, bounded = 1, dry = 1, awake = 1;
        check("juno: id 16, named juno in both lists", EF_JUNO == 16 && !strcmp(e->name, "juno") &&
              !strcmp(EF_NAME[EF_JUNO], "juno"));
        check("juno: movement, not on the voices, no hears, no tail", e->group == EFG_MOVE && !e->voice && !e->hears &&
              !e->tail);
        check("juno: its words mode, tone, none, no extras", !strcmp(efx_knob_name(EF_JUNO, 0), "mode") &&
              !strcmp(efx_knob_name(EF_JUNO, 1), "tone") && !strcmp(efx_knob_name(EF_JUNO, 2), "-") &&
              !efx_knob_name(EF_JUNO, 3) && !efx_knob_name(EF_JUNO, 4) && !efx_knob_name(EF_JUNO, 5) &&
              !efx_knob_name(EF_JUNO, 6));
        check("juno: its defaults 0 70 0, kinds list nn nn (upstream's row)", e->def[0] == 0 && e->def[1] == 70 &&
              e->def[2] == 0 && e->kind[0] == EK_LIST && e->kind[1] == EK_NN && e->kind[2] == EK_NN && !e->xdef[0] &&
              !e->xdef[1] && !e->xdef[2] && !e->xdef[3]);
        check("juno: one block on a track, a send, the master (its line)", efx_need(EF_JUNO, 0, EFXP_TRACK) == 1 &&
              efx_need(EF_JUNO, 0, EFXP_SEND) == 1 && efx_need(EF_JUNO, 0, EFXP_MASTER) == 1);
        check("juno: its modes I, II, I+II, a byte past 2 modulo 3 (upstream's efx_list_name)",
              !strcmp(efx_list_name(EF_JUNO, 0, 0), "I") && !strcmp(efx_list_name(EF_JUNO, 0, 1), "II") &&
              !strcmp(efx_list_name(EF_JUNO, 0, 2), "I+II") && !strcmp(efx_list_name(EF_JUNO, 0, 3), "I") &&
              !strcmp(efx_list_name(EF_JUNO, 0, 127), "II"));
        check("juno: no list name elsewhere (its tone, another row)", !strcmp(efx_list_name(EF_JUNO, 1, 0), "") &&
              !strcmp(efx_list_name(EF_CHORUS, 0, 0), "") && !strcmp(efx_list_name(EF_TREMOLO, 0, 1), ""));
        for (i = 0; i < RN * NB; i++) {            /* (noise, 0.3) */
            r = r * 1664525u + 1013904223u;
            rin[i] = 0.3f * (float)(int32_t)r * (1.0f / 2147483648.0f);
        }
        efx_pool_set(pool, EFX_MAX);
        efx_tempo(120.0f);
        for (st = 0; st < 2; st++)                 /* (0: the pair mono; 1: the right side the left a frame late) */
            for (k = 0; k < 4; k++) {
                double en = 0.0;
                float pk = 0.0f;
                slot_ready(sl, EF_JUNO, 0, KS[k], dx, EFXP_TRACK);
                for (b = 0; b < NB; b++) {
                    memcpy(rl + b * RN, rin + b * RN, sizeof(float) * RN);
                    for (i = 0; i < RN; i++)
                        rr[b * RN + i] = st && b * RN + i > 0 ? rin[b * RN + i - 1] : rin[b * RN + i];
                    efx_slot_forget(sl);
                    efx_slot_run_lag(sl, rl + b * RN, rr + b * RN, RN, 0);
                    awake &= efx_slot_run_ef(sl) == EF_JUNO && efx_slot_awake(sl) == 1 && efx_slot_rings(sl) == 0;
                }
                for (i = 0; i < RN * NB; i++) {
                    en += (double)rl[i] * (double)rl[i] + (double)rr[i] * (double)rr[i];
                    pk = fmaxf(pk, fmaxf(fabsf(rl[i]), fabsf(rr[i])));
                }
                sounds &= en > 0.0;
                bounded &= pk < 4.0f && isfinite(pk);
            }
        check("juno: it sounds at its defaults, both extremes and I+II, mono and stereo (energy > 0)", sounds);
        check("juno: and it is bounded (peak < 4)", bounded);
        check("juno: awake while it runs, never ringing (the row's answers, not fx_awake)", awake);
        {   /* the mix turned from 100 to 0 while it runs: the slot keeps its run, the mix glides down (juno given it a
             * piece at a time) and, settled, the pair is the dry bit for bit */
            const uint8_t k1[4] = {0, 70, 0, 100}, k0[4] = {0, 70, 0, 0};
            slot_ready(sl, EF_JUNO, 0, k1, dx, EFXP_TRACK);
            for (b = 0; b < NB / 2; b++)
                slot_block(sl, b);
            efx_slot_set(sl, EF_JUNO, 0, k0);
            for (b = NB / 2; b < NB; b++) {
                slot_block(sl, b);
                if (b >= NB - 8)
                    for (i = 0; i < RN; i++)
                        dry &= !memcmp(&rl[b * RN + i], &rin[b * RN + i], 4) &&
                               !memcmp(&rr[b * RN + i], &rin[b * RN + i], 4);
            }
            check("juno: its mix glided to 0, still running, the dry bit for bit", dry &&
                  efx_slot_run_ef(sl) == EF_JUNO);
        }
        {   /* the kernel itself at mix 0, after it ran at 64 (its line and poles full): the dry as it came, a -0 kept */
            static int16_t ln[EFX_INS_N];
            efx_ins_st_t js;
            float al[RN], ar[RN];
            const float kn[3] = {2.0f, 40.0f, 0.0f};
            int same = 1;
            memset(&js, 0, sizeof js);
            memset(ln, 0, sizeof ln);
            for (b = 0; b < 4; b++) {
                memcpy(al, rin + b * RN, sizeof al);
                memcpy(ar, rin + b * RN, sizeof ar);
                efx_ins_run(EF_JUNO, 0, &js, ln, 1, kn, zxt, 64, 120.0f, 0.0f, 0.0f, 0, al, ar, RN);
            }
            memcpy(al, rin + 4 * RN, sizeof al);
            memcpy(ar, rin + 5 * RN, sizeof ar);
            al[3] = -0.0f, ar[7] = -0.0f;
            {
                float dl0[RN], dr0[RN];
                memcpy(dl0, al, sizeof al);
                memcpy(dr0, ar, sizeof ar);
                efx_ins_run(EF_JUNO, 0, &js, ln, 1, kn, zxt, 0, 120.0f, 0.0f, 0.0f, 0, al, ar, RN);
                same = !memcmp(al, dl0, sizeof al) && !memcmp(ar, dr0, sizeof ar);
            }
            check("juno: the kernel at mix 0 passes the dry bit for bit (-0 kept)", same);
        }

        /* on a send with its HP/LP set (spec §3, Task 3's pattern): its run at block 1 between two neighbours, all three
         * filled with a pattern after the clear, blocks run. The neighbours are intact, the run holds only what the row
         * wrote -- the same line as a run that started clear (its writes cover it twice in 8 blocks; nothing but the row
         * wrote there: no fx_grant, fx_filter, fx_awake) -- the output is bounded, and the send's filter shaped what the
         * row was given (the line unlike the same run's with no filter) */
        {
            static int16_t got[3][EFX_INS_N];
            const uint8_t kj[4] = {1, 70, 0, 100};
            int at[3], intact = 1, pass, bnd = 1;
            for (pass = 0; pass < 3; pass++) {      /* (0: the pattern, filtered; 1: clear, filtered; 2: clear, none) */
                const int16_t *run;
                memset(sl, 0, EFX_SLOT_BYTES);
                efx_pool_reset();
                efx_mark(&efx_send_used, 0, 1);    /* (block 0 held: the run is block 1, a block either side) */
                efx_slot_set(sl, EF_JUNO, 0, kj);
                efx_slot_alloc(sl, EFXP_SEND);
                while (efx_clear_step() > 0)
                    ;
                run = efx_host_run(sl);
                at[pass] = run ? (int)((run - pool) / EFX_INS_N) : -1;
                if (pass == 0)
                    for (i = 0; i < 3 * EFX_INS_N; i++)
                        pool[i] = (int16_t)(0x5A5A ^ i);
                for (b = 0; b < 8; b++) {
                    if (pass < 2)
                        efx_slot_filter(sl, 40, 90);
                    slot_block(sl, b);
                    for (i = 0; i < RN; i++)
                        bnd &= fabsf(rl[b * RN + i]) < 4.0f && fabsf(rr[b * RN + i]) < 4.0f;
                }
                if (pass == 0) {
                    for (i = 0; i < EFX_INS_N; i++)
                        intact &= pool[i] == (int16_t)(0x5A5A ^ i) &&
                                  pool[2 * EFX_INS_N + i] == (int16_t)(0x5A5A ^ (2 * EFX_INS_N + i));
                }
                if (run)
                    memcpy(got[pass], run, sizeof got[pass]);
            }
            check("juno send: its run at block 1 each time, and it ran", at[0] == 1 && at[1] == 1 && at[2] == 1 &&
                  efx_slot_run_ef(sl) == EF_JUNO);
            check("juno send: the neighbouring blocks intact", intact);
            {   /* (the line the row writes, made here: the send's filter on the input, as slot_filt runs it -- a
                 * piece of EFX_PIECE 32 frames, its states flushed after each -- the pair's middle at 1/8192, frame f
                 * at f & (EFX_INS_N - 1); its last 1,024 frames are the whole line) */
                static int16_t want[EFX_INS_N];
                float fk[2], fs[4] = {0.0f, 0.0f, 0.0f, 0.0f};
                fx_filt_coefs(40, 90, fk);
                for (i = 0; i < 8 * RN; i++) {
                    const float a = fx_filt_step(fk[0], fk[1], &fs[0], &fs[1], rin[i], 1, 1);
                    const float c = fx_filt_step(fk[0], fk[1], &fs[2], &fs[3], rin[i], 1, 1);
                    want[i & (EFX_INS_N - 1)] = (int16_t)fm_clampf(0.5f * (a + c) * 8192.0f, -32767.0f, 32767.0f);
                    if (i % 32 == 31)
                        for (k = 0; k < 4; k++)
                            fs[k] = fm_flush(fs[k]);
                }
                check("juno send: the run holds only the row's writes (the line its input makes, bit for bit)",
                      !memcmp(got[0], want, sizeof want) && !memcmp(got[1], want, sizeof want));
            }
            check("juno send: the send's filter shapes the row's input (unlike no filter)",
                  memcmp(got[1], got[2], sizeof got[1]) != 0);
            check("juno send: bounded (peak < 4)", bnd);
        }
    }

    {   /* rat (landing 4, Task 8): the row is upstream's (6bcf91c efx.c:33, its words :20-25), it asks no memory in any
         * place, it sounds and is bounded on noise at its defaults and at both knob extremes -- the pair mono (run once)
         * and stereo -- at mix 0 it is the dry bit for bit, and its slot's questions answer from the row. Its low extreme
         * is the level at 1, not 0: level 0 is silence by upstream's design (its gain (level / 80)^2), checked as such */
        static uint8_t kb[EFX_SLOT_BYTES] __attribute__((aligned(8)));
        efx_slot_t *sl = (efx_slot_t *)(void *)kb;
        const efx_info_t *e = &EFX[EF_RAT];
        const uint8_t dx[4] = {0, 0, 0, 0};
        static const uint8_t KS[4][4] = {{70, 50, 80, 127}, {0, 0, 1, 127}, {127, 127, 127, 127}, {0, 0, 0, 127}};
        uint32_t r = 11u;
        int i, b, k, st, sounds = 1, bounded = 1, dry = 1, awake = 1, silent = 1;
        check("rat: id 17, named rat in both lists", EF_RAT == 17 && !strcmp(e->name, "rat") &&
              !strcmp(EF_NAME[EF_RAT], "rat"));
        check("rat: dirt, not on the voices, no hears, no tail", e->group == EFG_DIRT && !e->voice && !e->hears &&
              !e->tail);
        check("rat: its words distort, filter, level, no extras", !strcmp(efx_knob_name(EF_RAT, 0), "distort") &&
              !strcmp(efx_knob_name(EF_RAT, 1), "filter") && !strcmp(efx_knob_name(EF_RAT, 2), "level") &&
              !efx_knob_name(EF_RAT, 3) && !efx_knob_name(EF_RAT, 4) && !efx_knob_name(EF_RAT, 5) &&
              !efx_knob_name(EF_RAT, 6));
        check("rat: its defaults 70 50 80, kinds nn nn nn (upstream's row)", e->def[0] == 70 && e->def[1] == 50 &&
              e->def[2] == 80 && e->kind[0] == EK_NN && e->kind[1] == EK_NN && e->kind[2] == EK_NN && !e->xdef[0] &&
              !e->xdef[1] && !e->xdef[2] && !e->xdef[3]);
        check("rat: no memory on a track, a send, the master", efx_need(EF_RAT, 0, EFXP_TRACK) == 0 &&
              efx_need(EF_RAT, 0, EFXP_SEND) == 0 && efx_need(EF_RAT, 0, EFXP_MASTER) == 0);
        for (i = 0; i < RN * NB; i++) {            /* (noise, 0.3) */
            r = r * 1664525u + 1013904223u;
            rin[i] = 0.3f * (float)(int32_t)r * (1.0f / 2147483648.0f);
        }
        efx_pool_set(pool, EFX_MAX);
        efx_tempo(120.0f);
        for (st = 0; st < 2; st++)                 /* (0: the pair mono, as slot_block gives it; 1: the right side the
                                                    * left a frame late, a stereo pair) */
            for (k = 0; k < 4; k++) {
                double en = 0.0;
                float pk = 0.0f;
                slot_ready(sl, EF_RAT, 0, KS[k], dx, EFXP_TRACK);
                for (b = 0; b < NB; b++) {
                    memcpy(rl + b * RN, rin + b * RN, sizeof(float) * RN);
                    for (i = 0; i < RN; i++)
                        rr[b * RN + i] = st && b * RN + i > 0 ? rin[b * RN + i - 1] : rin[b * RN + i];
                    efx_slot_forget(sl);
                    efx_slot_run_lag(sl, rl + b * RN, rr + b * RN, RN, 0);
                    awake &= efx_slot_run_ef(sl) == EF_RAT && efx_slot_awake(sl) == 1 && efx_slot_rings(sl) == 0;
                }
                for (i = 0; i < RN * NB; i++) {
                    en += (double)rl[i] * (double)rl[i] + (double)rr[i] * (double)rr[i];
                    pk = fmaxf(pk, fmaxf(fabsf(rl[i]), fabsf(rr[i])));
                }
                if (k < 3)
                    sounds &= en > 0.0;
                else {                             /* (past the mix's glide up from 0 at the start, the dry in it;
                                                    * under -120 dB: upstream's gain at 0 is held at 1e-9, z[10], and
                                                    * each call ramps from there) */
                    for (i = RN * NB / 2; i < RN * NB; i++)
                        silent &= fabsf(rl[i]) < 1e-6f && fabsf(rr[i]) < 1e-6f;
                }
                bounded &= pk < 4.0f && isfinite(pk);
            }
        check("rat: it sounds at its defaults and both extremes, mono and stereo (energy > 0)", sounds);
        check("rat: and it is bounded (peak < 4)", bounded);
        check("rat: at level 0 silent once its mix has glided up (upstream's (level / 80)^2)", silent);
        check("rat: awake while it runs, never ringing (the row's answers, not fx_awake)", awake);
        {
            const uint8_t k0[4] = {70, 50, 80, 0};
            slot_ready(sl, EF_RAT, 0, k0, dx, EFXP_TRACK);
            for (b = 0; b < NB; b++) {
                slot_block(sl, b);
                for (i = 0; i < RN; i++)
                    dry &= !memcmp(&rl[b * RN + i], &rin[b * RN + i], 4) && !memcmp(&rr[b * RN + i], &rin[b * RN + i], 4);
            }
            check("rat: at mix 0 the dry bit for bit", dry);
        }
    }

    {   /* rumble (landing 4, Task 9): the row is upstream's (6bcf91c efx.c:63) with the two flags only it sets (it hears
         * a kit's kicks, its kernel answers whether it rings), it asks two blocks in every place (its places, diffusers
         * and lines: 1,820 int16), it sounds -- what it adds to the dry, which passes whole -- and is bounded on noise at
         * its defaults and at both knob extremes, at mix 0 it passes a noise dry bit for bit (upstream's arithmetic:
         * dry + wet x 0, so only a -0 dry would come out +0; the noise has none), and its slot's questions answer from
         * the row: awake while it runs, ringing while its input sounds, and quiet from its start on silence (a fresh
         * state has nothing to ring out) */
        static uint8_t kb[EFX_SLOT_BYTES] __attribute__((aligned(8)));
        efx_slot_t *sl = (efx_slot_t *)(void *)kb;
        const efx_info_t *e = &EFX[EF_RUMBLE];
        const uint8_t dx[4] = {0, 0, 0, 0};
        static const uint8_t KS[3][4] = {{55, 80, 0, 127}, {0, 0, 0, 127}, {127, 127, 127, 127}};
        uint32_t r = 23u;
        int i, b, k, st, sounds = 1, bounded = 1, dry = 1, awake = 1;
        check("rumble: id 18, named rumble in both lists", EF_RUMBLE == 18 && !strcmp(e->name, "rumble") &&
              !strcmp(EF_NAME[EF_RUMBLE], "rumble"));
        check("rumble: space, not on the voices, it hears (a kit's kicks) and has a tail (its kernel's answer)",
              e->group == EFG_SPACE && !e->voice && e->hears == 1 && e->tail == 1 && efx_hears(EF_RUMBLE));
        {
            int only = 1;
            for (i = 0; i < NEF; i++)
                only &= i == EF_RUMBLE || (!EFX[i].hears && !EFX[i].tail);
            check("rumble: the only row that hears or has a tail", only);
        }
        check("rumble: its words decay, tone, none, no extras", !strcmp(efx_knob_name(EF_RUMBLE, 0), "decay") &&
              !strcmp(efx_knob_name(EF_RUMBLE, 1), "tone") && !strcmp(efx_knob_name(EF_RUMBLE, 2), "-") &&
              !efx_knob_name(EF_RUMBLE, 3) && !efx_knob_name(EF_RUMBLE, 4) && !efx_knob_name(EF_RUMBLE, 5) &&
              !efx_knob_name(EF_RUMBLE, 6));
        check("rumble: its defaults 55 80 0, kinds nn nn nn (upstream's row)", e->def[0] == 55 && e->def[1] == 80 &&
              e->def[2] == 0 && e->kind[0] == EK_NN && e->kind[1] == EK_NN && e->kind[2] == EK_NN && !e->xdef[0] &&
              !e->xdef[1] && !e->xdef[2] && !e->xdef[3]);
        check("rumble: two blocks on a track, a send, the master (1,820 int16)", efx_need(EF_RUMBLE, 0, EFXP_TRACK) == 2 &&
              efx_need(EF_RUMBLE, 0, EFXP_SEND) == 2 && efx_need(EF_RUMBLE, 0, EFXP_MASTER) == 2);
        for (i = 0; i < RN * NB; i++) {            /* (noise, 0.3) */
            r = r * 1664525u + 1013904223u;
            rin[i] = 0.3f * (float)(int32_t)r * (1.0f / 2147483648.0f);
        }
        efx_pool_set(pool, EFX_MAX);
        efx_tempo(120.0f);
        for (st = 0; st < 2; st++)                 /* (0: the pair mono; 1: the right side the left a frame late) */
            for (k = 0; k < 3; k++) {
                double en = 0.0;
                float pk = 0.0f;
                slot_ready(sl, EF_RUMBLE, 0, KS[k], dx, EFXP_TRACK);
                for (b = 0; b < NB; b++) {
                    memcpy(rl + b * RN, rin + b * RN, sizeof(float) * RN);
                    for (i = 0; i < RN; i++)
                        rr[b * RN + i] = st && b * RN + i > 0 ? rin[b * RN + i - 1] : rin[b * RN + i];
                    efx_slot_forget(sl);
                    efx_slot_run_lag(sl, rl + b * RN, rr + b * RN, RN, 0);
                    awake &= efx_slot_run_ef(sl) == EF_RUMBLE && efx_slot_awake(sl) == 1 && efx_slot_rings(sl) == 1;
                }
                for (i = 0; i < RN * NB; i++) {    /* (what it added: the dry passes whole) */
                    const float dl = rl[i] - rin[i];
                    en += (double)dl * (double)dl;
                    pk = fmaxf(pk, fmaxf(fabsf(rl[i]), fabsf(rr[i])));
                }
                sounds &= en > 0.0;
                bounded &= pk < 4.0f && isfinite(pk);
            }
        check("rumble: it adds its tail at its defaults and both extremes, mono and stereo (energy > 0)", sounds);
        check("rumble: and it is bounded (peak < 4)", bounded);
        check("rumble: awake while it runs, ringing while its input sounds (the row's answers, not fx_awake)", awake);
        {
            const uint8_t k0[4] = {55, 80, 0, 0};
            slot_ready(sl, EF_RUMBLE, 0, k0, dx, EFXP_TRACK);
            for (b = 0; b < NB; b++) {
                slot_block(sl, b);
                for (i = 0; i < RN; i++)
                    dry &= !memcmp(&rl[b * RN + i], &rin[b * RN + i], 4) && !memcmp(&rr[b * RN + i], &rin[b * RN + i], 4);
            }
            check("rumble: at mix 0 a noise dry bit for bit (no -0 in it: upstream's + wet x 0)", dry &&
                  efx_slot_run_ef(sl) == EF_RUMBLE);
        }
        {   /* started on silence: running from its first block, never ringing (a zeroed state is quiet), and the
             * kernel's own answer on a zeroed state is 0 */
            const uint8_t kq[4] = {55, 80, 0, 100};
            efx_ins_st_t z0;
            int ran = 0, rang = 0;
            memset(&z0, 0, sizeof z0);
            slot_ready(sl, EF_RUMBLE, 0, kq, dx, EFXP_TRACK);
            for (b = 0; b < NB; b++) {
                memset(rl + b * RN, 0, sizeof(float) * RN);
                memset(rr + b * RN, 0, sizeof(float) * RN);
                efx_slot_forget(sl);
                efx_slot_run_lag(sl, rl + b * RN, rr + b * RN, RN, 0);
                ran |= efx_slot_run_ef(sl) == EF_RUMBLE;
                rang |= efx_slot_run_ef(sl) == EF_RUMBLE && efx_slot_rings(sl);
            }
            check("rumble: started on silence it never rings (quiet from its first block)", ran && !rang &&
                  !efx_ins_rings(EF_RUMBLE, &z0));
        }
        {   /* the fault's heal (efx_slot_clear) puts a row's run at rest as well as its states: rumble and juno at mix
             * 100 after noise (their lines full), cleared, then silence in -- nothing out (a row's lines kept would play
             * their old tail over the healed place) */
            static const int efs[2] = {EF_RUMBLE, EF_JUNO};
            const uint8_t kh[2][4] = {{55, 80, 0, 100}, {2, 70, 0, 100}};
            int e;
            for (e = 0; e < 2; e++) {
                float pk = 0.0f;
                char what[112];
                slot_ready(sl, efs[e], 0, kh[e], dx, EFXP_TRACK);
                for (b = 0; b < NB / 2; b++)
                    slot_block(sl, b);
                efx_slot_clear(sl);
                for (b = NB / 2; b < NB; b++) {
                    memset(rl + b * RN, 0, sizeof(float) * RN);
                    memset(rr + b * RN, 0, sizeof(float) * RN);
                    efx_slot_forget(sl);
                    efx_slot_run_lag(sl, rl + b * RN, rr + b * RN, RN, 0);
                    for (i = 0; i < RN; i++)
                        pk = fmaxf(pk, fmaxf(fabsf(rl[b * RN + i]), fabsf(rr[b * RN + i])));
                }
                snprintf(what, sizeof what, "%s: after efx_slot_clear (the heal) silence in is silence out (peak %g)",
                         EF_NAME[efs[e]], (double)pk);
                check(what, pk == 0.0f && efx_slot_run_ef(sl) == efs[e]);
            }
        }

        /* on a send with its HP/LP set (spec §3, Task 3's pattern): its run at blocks 1..2 between two neighbours filled
         * with a pattern after the clear, blocks run. The neighbours are intact; the run holds only what the row wrote --
         * bit for bit the same run with no pattern beside it, and its places (the first six int16: where its two
         * diffusers and four lines are) each 64 after 8 blocks, 64 ticks, the gap after them 0: nothing but the row
         * wrote its head (no fx_grant, fx_filter, fx_awake) -- the output is bounded, and the send's filter shaped what
         * the row was given (the run unlike the same run's with no filter) */
        {
            static int16_t got[3][2 * EFX_INS_N];
            const uint8_t kj[4] = {55, 80, 0, 100};
            int at[3], intact = 1, pass, bnd = 1, head = 1;
            for (pass = 0; pass < 3; pass++) {      /* (0: the pattern beside, filtered; 1: none, filtered; 2: none,
                                                     * no filter) */
                const int16_t *run;
                memset(sl, 0, EFX_SLOT_BYTES);
                efx_pool_reset();
                efx_mark(&efx_send_used, 0, 1);    /* (block 0 held: the run is blocks 1..2, a block either side) */
                efx_slot_set(sl, EF_RUMBLE, 0, kj);
                efx_slot_alloc(sl, EFXP_SEND);
                while (efx_clear_step() > 0)
                    ;
                run = efx_host_run(sl);
                at[pass] = run ? (int)((run - pool) / EFX_INS_N) : -1;
                if (pass == 0)
                    for (i = 0; i < EFX_INS_N; i++) {
                        pool[i] = (int16_t)(0x5A5A ^ i);
                        pool[3 * EFX_INS_N + i] = (int16_t)(0x5A5A ^ (3 * EFX_INS_N + i));
                    }
                for (b = 0; b < 8; b++) {
                    if (pass < 2)
                        efx_slot_filter(sl, 40, 90);
                    slot_block(sl, b);
                    for (i = 0; i < RN; i++)
                        bnd &= fabsf(rl[b * RN + i]) < 4.0f && fabsf(rr[b * RN + i]) < 4.0f;
                }
                if (pass == 0)
                    for (i = 0; i < EFX_INS_N; i++)
                        intact &= pool[i] == (int16_t)(0x5A5A ^ i) &&
                                  pool[3 * EFX_INS_N + i] == (int16_t)(0x5A5A ^ (3 * EFX_INS_N + i));
                if (run) {
                    memcpy(got[pass], run, sizeof got[pass]);
                    for (i = 0; i < 6; i++)
                        head &= run[i] == 64;
                    head &= run[6] == 0 && run[7] == 0;
                }
            }
            check("rumble send: its run at blocks 1..2 each time, and it ran", at[0] == 1 && at[1] == 1 && at[2] == 1 &&
                  efx_slot_run_ef(sl) == EF_RUMBLE);
            check("rumble send: the neighbouring blocks intact", intact);
            check("rumble send: its head the row's places alone (64 ticks each, the gap 0)", head);
            check("rumble send: the run holds only the row's writes (the same run with nothing beside it)",
                  !memcmp(got[0], got[1], sizeof got[0]));
            check("rumble send: the send's filter shapes the row's input (unlike no filter)",
                  memcmp(got[1], got[2], sizeof got[1]) != 0);
            check("rumble send: bounded (peak < 4)", bnd);
        }
    }

    {   /* rumble's tail, what comes back after the stop (spec §4): on a host copy of the slot (its state and its two
         * blocks), a 200 Hz tone burst of 1, 4, 12 or 36 ticks at 0.3 or 1.0, decay 0, 55 or 127, then silence, the kernel
         * run a tick (32 frames) a call. It stops at the first tick where efx_ins_rings answers 0; for 2 s past it no read
         * (the four line reads, |v0| + .. + |v3|, what the next tick reads) and no output reaches -60 dB (1e-3): 0 early
         * stops of 24. The control: the same runs stopped instead where the input's count has passed and the reads have
         * been under -60 dB for 32 ticks (a 32-tick network hold, the test's own count) -- early in some (simulated 17 of
         * 24), so the check above can fail. At decay 0 the stop comes at most a line's length (503 ticks) after the
         * reads' last tick at -60 dB */
        static const int DUR[4] = {1, 4, 12, 36}, DEC[3] = {0, 55, 127};
        static const float AMP[2] = {0.3f, 1.0f};
        static const int LN[4] = {234, 234 + 293, 234 + 652, 234 + 1083};   /* (the lines' starts: 6bcf91c RB_L) */
        enum { TMAX = 20 * 44100 / 32 + 2 * 44100 / 32 + 64 };   /* ticks: 20 s to the stop at most, then 2 s */
        static int16_t rm[2 * EFX_INS_N];
        static float rd[TMAX], ro[TMAX];
        float l[32], rr2[32];
        int early = 0, early32 = 0, never = 0, dec0 = 1, d, a, c;
        double t0max = 0.0, t0min = 1e9;
        for (d = 0; d < 4; d++)
            for (a = 0; a < 2; a++)
                for (c = 0; c < 3; c++) {
                    efx_ins_st_t rs;
                    const float kn[3] = {(float)DEC[c], 80.0f, 0.0f};
                    int t, stop = -1, stop32 = -1, c32 = 0, loud = -1, j, end = TMAX;
                    memset(&rs, 0, sizeof rs);
                    memset(rm, 0, sizeof rm);
                    for (t = 0; t < end; t++) {
                        float rv = 0.0f, mo = 0.0f;
                        for (j = 0; j < 4; j++)
                            rv += fabsf((float)rm[LN[j] + rm[2 + j]] * (1.0f / 8192.0f));
                        for (j = 0; j < 32; j++)
                            l[j] = rr2[j] = t < DUR[d] ? AMP[a] * sinf(6.2831853f * 200.0f * (float)(t * 32 + j) / 44100.0f)
                                                       : 0.0f;
                        efx_ins_run(EF_RUMBLE, 0, &rs, rm, 2, kn, zxt, 127, 120.0f, 0.0f, 0.0f, 0, l, rr2, 32);
                        for (j = 0; j < 32; j++)
                            mo = fmaxf(mo, fmaxf(fabsf(l[j]), fabsf(rr2[j])));
                        rd[t] = rv, ro[t] = t < DUR[d] ? 0.0f : mo;
                        if (rv >= 1e-3f)
                            loud = t, c32 = 0;
                        else
                            c32++;
                        if (stop32 < 0 && (rs.quiet & 0xFFFFu) == 0u && c32 >= 32)
                            stop32 = t;
                        if (stop < 0 && !efx_ins_rings(EF_RUMBLE, &rs)) {
                            stop = t;
                            end = t + 1 + 2 * 44100 / 32;
                        }
                    }
                    if (stop < 0) {
                        never++;
                        continue;
                    }
                    {
                        float m = 0.0f, m32 = 0.0f;
                        for (t = stop + 1; t < end; t++)
                            m = fmaxf(m, fmaxf(rd[t], ro[t]));
                        for (t = stop32 + 1; t < stop32 + 1 + 2 * 44100 / 32 && t < end; t++)
                            m32 = fmaxf(m32, fmaxf(rd[t], ro[t]));
                        early += m >= 1e-3f;
                        early32 += stop32 >= 0 && m32 >= 1e-3f;
                    }
                    if (DEC[c] == 0) {
                        const double s = (double)(stop + 1) * 32.0 / 44100.0;
                        dec0 &= stop <= loud + 504;
                        t0max = s > t0max ? s : t0max;
                        t0min = s < t0min ? s : t0min;
                    }
                }
        printf("    rumble's stop: early %d of 24 (a 32-tick hold: %d), never %d; at decay 0 %.2f .. %.2f s after the burst\n",
               early, early32, never, t0min, t0max);
        check("rumble tail: it stops in every run (within 20 s)", never == 0);
        check("rumble tail: nothing comes back above -60 dB in 2 s past the stop (0 early stops of 24)", early == 0);
        check("rumble tail: the control -- a 32-tick network hold stops early (some come back)", early32 > 0);
        check("rumble tail: at decay 0 the stop within a line's length (503 ticks) of the reads' last at -60 dB", dec0);
    }
    {   /* tape's wow in a pool block (the master's, a send's: Master FX, spec 2.3; LOOM cb4bf4d's wow_run) */
        static wow_ref_t ref;
        static const float dep[3] = {4.0f, 18.0f, 32.0f};            /* (depth in samples: (4 + 28 a) * mix at a = 0, 0.5, 1) */
        static int16_t wmem[EFX_INS_N] __attribute__((aligned(8)));
        static float al[RN * 8], ar[RN * 8], bl[RN * 8], br[RN * 8];
        enum { LN = 44100 * 6, LB = 147 };       /* (6 s, past a whole wow, in pieces of 147: no power of two) */
        static float pl[LN], pr[LN], ql[LN], qr[LN], cl[LN], cr[LN];
        static wow_ref_t col;
        int d, ident = 1, moved = 1, longid = 1;
        double worst = -1e9, cworst = -1e9;
        for (d = 0; d < 3; d++) {
            int i, b;
            memset(&ref, 0, sizeof ref);
            memset(wmem, 0, sizeof wmem);
            for (i = 0; i < RN * 8; i++) {                 /* (a pair whose sides differ) */
                al[i] = bl[i] = 0.9f * rin[i];
                ar[i] = br[i] = 0.9f * rin[RN * 8 + i];
            }
            for (b = 0; b < 8; b++) {
                wow_ref(&ref, 1, dep[d], al + b * RN, ar + b * RN, RN);
                efx_host_wow(wmem, dep[d], bl + b * RN, br + b * RN, RN);
            }
            for (i = 0; i < RN * 8; i++)
                ident &= al[i] == bl[i] && ar[i] == br[i];
            for (i = 600; i < RN * 8; i++)
                moved &= bl[i] != 0.9f * rin[i];
        }
        for (d = 0; d < 3; d++) {                          /* (6 s of two tones, in uneven pieces: the phasors across
                                                            * many wraps, against the precise sines' wow) */
            int i, j;
            double e2 = 0.0, c2 = 0.0, s2 = 0.0;
            for (i = 0; i < LN; i++) {
                pl[i] = ql[i] = cl[i] = 0.5f * sinf(6.2831853f * 1000.0f * (float)i / 44100.0f);
                pr[i] = qr[i] = cr[i] = 0.5f * sinf(6.2831853f * 3100.0f * (float)i / 44100.0f);
            }
            memset(wmem, 0, sizeof wmem);
            memset(&ref, 0, sizeof ref);
            memset(&col, 0, sizeof col);
            for (j = 0; j < LN; j += LB) {
                const int m = LN - j < LB ? LN - j : LB;
                efx_host_wow(wmem, dep[d], pl + j, pr + j, (uint32_t)m);
                wow_ref(&ref, 2, dep[d], ql + j, qr + j, m);
                wow_ref(&col, 0, dep[d], cl + j, cr + j, m);
            }
            memset(wmem, 0, sizeof wmem);                  /* (the same 6 s whole: the same samples) */
            for (i = 0; i < LN; i++) {
                const float x = 0.5f * sinf(6.2831853f * 1000.0f * (float)i / 44100.0f);
                al[i % (RN * 8)] = x;
                ar[i % (RN * 8)] = 0.5f * sinf(6.2831853f * 3100.0f * (float)i / 44100.0f);
                if (i % (RN * 8) == RN * 8 - 1 || i == LN - 1) {
                    const int m = i % (RN * 8) + 1;
                    efx_host_wow(wmem, dep[d], al, ar, (uint32_t)m);
                    for (j = 0; j < m; j++)
                        longid &= al[j] == pl[i - m + 1 + j] && ar[j] == pr[i - m + 1 + j];
                }
            }
            for (i = 4410; i < LN; i++) {
                const double el = (double)(pl[i] - ql[i]), er = (double)(pr[i] - qr[i]);
                const double kl = (double)(cl[i] - ql[i]), kr = (double)(cr[i] - qr[i]);
                e2 += el * el + er * er;
                c2 += kl * kl + kr * kr;
                s2 += (double)ql[i] * (double)ql[i] + (double)qr[i] * (double)qr[i];
            }
            if (10.0 * log10(e2 / s2) > worst)
                worst = 10.0 * log10(e2 / s2);
            if (10.0 * log10(c2 / s2) > cworst)
                cworst = 10.0 * log10(c2 / s2);
        }
        printf("  tape's wow against exact sines: the phasors' difference %.1f dB under the signal, the colour's float "
               "phase's %.1f\n", -worst, -cworst);
        check("tape's wow_run is the colour's wow with its phasors, bit for bit, at three depths (the frozen "
              "color_block reference, the cheap-maths change patched in)", ident);
        check("the wow called in pieces of 147 and in blocks of 2,048 is the same samples (the phasors' "
              "renormalisation rides the line's wrap, not the call)", longid);
        check("the phasors' wow is exact sines' within -60 dB (two tones, 6 s, three depths: spec 4.3's sine budget)",
              worst < -60.0);
        check("and closer than the colour's float phase was (the control: the measure can fail)",
              cworst > worst + 20.0);
        check("and it moves the pair (not the dry samples)", moved);
        check("a master's tape asks one block, its sampler none, a chorus three",
              efx_need(EF_TAPE, 0, EFXP_MASTER) == 1 && efx_need(EF_SAMPLER, 0, EFXP_MASTER) == 0 &&
              efx_need(EF_CHORUS, 0, EFXP_MASTER) == 3);
        check("a send's tape asks one block (its wow), a track's none (it bends its voices)",
              efx_need(EF_TAPE, 0, EFXP_SEND) == 1 && efx_need(EF_TAPE, 0, EFXP_TRACK) == 0 &&
              efx_need(EF_SAMPLER, 0, EFXP_SEND) == 0);
        check("the wow's state and its lines are one block", sizeof(int16_t) * 2 * EFX_WOW_N + 20 <= EFX_BLOCK &&
              EFX_WOW_N == 128 && EFX_WOW_AT == 64.0f);
    }
    {   /* a heal (efx_slot_clear) puts the master's wow at rest whole -- its line, its place and its phasors back at
         * phase 0: two tapes whose wows stand at different places (61 blocks along, and 60 and a 100-sample piece of other
         * audio: their lines, places and phases all differ, their knobs' glides settled), healed, play the same samples
         * from the heal on (the review: a clear that left the phasors, the line or the place was seen by nothing here) */
        static uint8_t ha[EFX_SLOT_BYTES] __attribute__((aligned(8))), hb[EFX_SLOT_BYTES] __attribute__((aligned(8)));
        static float xl[RN], xr[RN], yl[RN], yr[RN];
        efx_slot_t *sa = (efx_slot_t *)(void *)ha, *sb = (efx_slot_t *)(void *)hb;
        const uint8_t kn[4] = {127, 64, 0, 127};
        int b, i, same = 1, moved = 0;
        efx_tempo(120.0f);
        efx_block(RN);
        efx_pool_set(pool, EFX_MAX);
        efx_pool_reset();
        memset(ha, 0, sizeof ha);
        memset(hb, 0, sizeof hb);
        efx_slot_set(sa, EF_TAPE, 0, kn);
        efx_slot_pair(sa, 1);
        efx_slot_alloc(sa, EFXP_MASTER);
        efx_slot_set(sb, EF_TAPE, 0, kn);
        efx_slot_pair(sb, 1);
        efx_slot_alloc(sb, EFXP_MASTER);
        while (efx_clear_step() > 0)
            ;
        for (b = 0; b < 61; b++) {
            for (i = 0; i < RN; i++) {
                xl[i] = yl[i] = rin[(b % 8) * RN + i];
                xr[i] = yr[i] = rin[RN * 8 + (b % 8) * RN + i];
            }
            efx_slot_run(sa, xl, xr, RN);
            if (b)
                efx_slot_run(sb, yl, yr, RN);
        }
        for (i = 0; i < 100; i++)
            yl[i] = -0.7f * rin[RN * 3 + i], yr[i] = 0.7f * rin[RN * 5 + i];
        efx_slot_run(sb, yl, yr, 100);
        efx_slot_clear(sa);
        efx_slot_clear(sb);
        for (b = 0; b < 16; b++) {
            for (i = 0; i < RN; i++) {
                xl[i] = yl[i] = 0.5f * rin[(b % 8) * RN + i];
                xr[i] = yr[i] = 0.5f * rin[RN * 8 + (b % 8) * RN + i];
            }
            efx_slot_run(sa, xl, xr, RN);
            efx_slot_run(sb, yl, yr, RN);
            for (i = 0; i < RN; i++) {
                same &= xl[i] == yl[i] && xr[i] == yr[i];
                moved |= yl[i] != 0.5f * rin[(b % 8) * RN + i];
            }
        }
        check("tape: two masters' wows healed at different places play the same samples (line, place, phasors at rest)",
              same && moved && efx_slot_held(sa) && efx_slot_held(sb) && efx_host_run(sa) != efx_host_run(sb));
    }
    {   /* the runner's fast paths against its pieces (O1): tape at rest runs its wow and stage once a block, and fully wet
         * (mix 127, dg 1) it skips the dry's copy and the mix loop. Each case runs a slot through 40 blocks at rest, a change,
         * and 40 more, twice -- the fast paths on, and off (efx_host_slow: the pieces' own loops) -- and the two outputs and the
         * slot's state afterwards must match bit for bit */
        static uint8_t tb[EFX_SLOT_BYTES] __attribute__((aligned(8)));
        efx_slot_t *sl = (efx_slot_t *)(void *)tb;
        static const char *const what[] = {
            "the mix 127 -> 100", "knob 0 moved", "a fade: the effect changed to drive", "the place's filter on", "the mix to 0",
            "the mix 127 -> 100 -> 127", "the mix 127 -> 126"};
        int place, c, same = 1, drift = 0;
        efx_tempo(120.0f);
        efx_block(RN);
        efx_pool_set(pool, EFX_MAX);
        for (place = 0; place < 3; place++) {
            static const int pl[3] = {EFXP_MASTER, EFXP_TRACK, EFXP_SEND};
            for (c = 0; c < 7; c++) {
                uint32_t h[2];
                int slow;
                for (slow = 0; slow < 2; slow++) {
                    uint8_t kn[4] = {64, 64, 0, 127};
                    uint32_t hh = 2166136261u;
                    int b, i;
                    efx_host_slow = slow;
                    memset(tb, 0, sizeof tb);
                    efx_pool_reset();
                    efx_slot_set(sl, EF_TAPE, 0, kn);
                    if (pl[place] != EFXP_SEND)
                        efx_slot_pair(sl, 1);
                    efx_slot_alloc(sl, pl[place]);
                    while (efx_clear_step() > 0)
                        ;
                    for (b = 0; b < 80; b++) {
                        if (b == 40) {
                            if (c == 0) kn[3] = 100;
                            if (c == 1) kn[0] = 100;
                            if (c == 3) efx_slot_filter(sl, 40, 100);
                            if (c == 4) kn[3] = 0;
                            if (c == 5 || c == 6) kn[3] = c == 5 ? 100 : 126;
                            if (c == 2)
                                efx_slot_set(sl, EF_DRIVE, 0, kn);
                            else if (c != 3)
                                efx_slot_set(sl, EF_TAPE, 0, kn);
                        }
                        if (b == 60 && c == 5) {
                            kn[3] = 127;
                            efx_slot_set(sl, EF_TAPE, 0, kn);
                        }
                        memcpy(rl, rin + (b % NB) * RN, sizeof(float) * RN);
                        memcpy(rr, rin + ((b + 7) % NB) * RN, sizeof(float) * RN);
                        efx_slot_forget(sl);
                        if (pl[place] == EFXP_SEND)
                            efx_send_run_lag(sl, rl, rl, rr, RN);
                        else
                            efx_slot_run_lag(sl, rl, rr, RN, 0);
                        for (i = 0; i < RN; i++) {
                            uint32_t u, v;
                            memcpy(&u, &rl[i], 4);
                            memcpy(&v, &rr[i], 4);
                            hh = (hh ^ u) * 16777619u;
                            hh = (hh ^ v) * 16777619u;
                        }
                    }
                    h[slow] = hh;
                }
                efx_host_slow = 0;
                if (h[0] != h[1]) {
                    printf("  place %d, %s: fast %08x, pieces %08x\n", place, what[c], h[0], h[1]);
                    same = 0;
                }
                drift += h[0] == 2166136261u;
            }
        }
        check("the fast paths (tape at rest, fully wet) are the pieces' samples across a change, all places", same && !drift);
    }
    {   /* the gate (landing 6, spec §2): upstream's row (7c312d88), no memory in any place, awake, never ringing */
        const efx_info_t *e = &EFX[EF_GATE];
        check("gate: id 19, named gate in both lists", EF_GATE == 19 && !strcmp(e->name, "gate") &&
              !strcmp(EF_NAME[EF_GATE], "gate"));
        check("gate: movement, not on the voices, no hears, no tail", e->group == EFG_MOVE && !e->voice && !e->hears &&
              !e->tail);
        check("gate: its words pattern, rate, length; vary, smooth, swing", !strcmp(efx_knob_name(EF_GATE, 0), "pattern") &&
              !strcmp(efx_knob_name(EF_GATE, 1), "rate") && !strcmp(efx_knob_name(EF_GATE, 2), "length") &&
              !strcmp(efx_knob_name(EF_GATE, 3), "vary") && !strcmp(efx_knob_name(EF_GATE, 4), "smooth") &&
              !strcmp(efx_knob_name(EF_GATE, 5), "swing") && !efx_knob_name(EF_GATE, 6));
        check("gate: its defaults 1 45 114, kinds list div pct, extras 0 19 0 0 (trance, 1/16, 90 % open; 1 ms)",
              e->def[0] == 1 && e->def[1] == 45 && e->def[2] == 114 && e->kind[0] == EK_LIST && e->kind[1] == EK_DIV &&
              e->kind[2] == EK_PCT && !e->xdef[0] && e->xdef[1] == 19 && !e->xdef[2] && !e->xdef[3] &&
              fx_delay_div(45) == 3);
        check("gate: no memory on a track, a send, the master", efx_need(EF_GATE, 0, EFXP_TRACK) == 0 &&
              efx_need(EF_GATE, 0, EFXP_SEND) == 0 && efx_need(EF_GATE, 0, EFXP_MASTER) == 0);
        check("gate: a row, wet-only (the runner mixes it)", efx_ins_row(EF_GATE) && !efx_ins_mixes(EF_GATE));
        gate_test();
        {
            efx_slot_t *s = (efx_slot_t *)(void *)slb;
            const uint8_t kn[4] = {1, 45, 114, 100}, xt[4] = {0, 19, 0, 0};
            gate_ready(s, kn, xt);
            efx_song_set(0.0f, 256.0f / 1411200.0f);
            slot_block(s, 0);
            check("gate: its slot awake while it runs, never ringing", efx_slot_run_ef(s) == EF_GATE &&
                  efx_slot_awake(s) == 1 && efx_slot_rings(s) == 0);
            efx_host_settled = 0;
        }
    }
    jet_test();
    delay_extras_test();
    lush_at_once_test();
    send_job_cases();
    pool_pack_test();
    delay_hold_test();
    printf("%s\n", bad ? "FAIL" : "ok");
    return bad != 0;
}
