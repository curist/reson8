/* SPDX-License-Identifier: MPL-2.0 */
/* PM, the engine (EG_PM): a 2-operator phase-modulation voice, written fresh for the FM-1. This is round 1's shipped
 * rung, pm/int (docs/reson8/30-engine-spikes-round-1.md), moved here so the engine and the spike ladder
 * (app/dsp/spike/pm.h, which builds its other rungs on this state and these helpers) share one source and can never
 * drift (spec docs/superpowers/specs/2026-11-17-pm-pulse-landing-design.md §5.6).
 *
 * The topology:
 *   m = sin(phm + fb*m_1)            a modulator, one sample of its own feedback
 *   out = sin(phc + I*m)             the carrier, phase-modulated by it
 * E1 bright  I = e1^2 * 1.25 turns, times 0.4 + 0.6*vel
 * E2 ratio   one of eight, {0.5, 1, 2, 3, 3.5, 4, 5, 7} (the engine: a list index; the spike: (int)(e2*7.999))
 * E3 edge    fb = e3 * PM_FB_MAX: the whole knob is the feedback the modulator stays clean with (0.45 rad)
 * E4 fall    0 holds the index; above 0 it falls with a 20 ms * 2^(e4*7.64) time constant toward X1's floor
 * X1 floor   the fallen index's floor, x1/127 of it
 * X2 keyscale  the index * 2^(-(x2/127) * log2(hz/130.81)) above C3
 *
 * The alias caps (control rate, after the fall): feedback first, then the index, each keeping the highest sideband a
 * pad of one sideband below Nyquist. At the top of the range they leave the index at 0 (a carrier sine), which the
 * record states; `pm_caps_on(0)` (a test's switch) measures what they are worth.
 *
 * The DC blocker (5 Hz) runs only where the ratio needs it, 0.5 and 1 (pm_dc_choose, pm_run: the shipped rung is
 * pm/int-dcsel since the owner's blind pair of 2026-11-18).
 *
 * Every exp and log is in pm_ctl (the control rate) and none in pm_run (a sample); no libm, no FMA, no 64-bit
 * multiply. pm_ctl keeps the ladder's rung switches (no feedback, the ramp) so the spikes call the same control code;
 * the engine always passes PM_INT. */
#pragma once
#include <stdint.h>
#include "fastmath.h"
#include "qmath.h"                         /* the control rate's maths (the spike's rungs share it) */
#include "qsin.h"
#include "audit.h"                         /* HOST_INSTR: the host's pm_caps */

#define PM_NRUNG 7
enum { PM_REF, PM_INT, PM_INT_Q, PM_INT_NOFB, PM_INT_RAMP, PM_INT_NODC, PM_INT_DCSEL };   /* (the ladder's: app/dsp/spike/pm.h) */

#define PM_RATIO_N 8
static const char *const PM_RATIO_NAME[PM_RATIO_N] = {"0.5", "1", "2", "3", "3.5", "4", "5", "7"};
/* the DC blocker: a one-pole high-pass at 5 Hz (k = 1 - exp(-2 pi 5 / 44100)), every rung, its state flushed */
#define PM_DC_K 7.1214e-4f
#define PM_TURNS_31 2147483648.0f               /* a turn / 2, as the int rungs' convert sees it */
#define PM_TURNS_32 4294967296.0f
#define PM_INC_MAX 0.45f                        /* an increment's ceiling, as a fraction of a turn */
/* The feedback modulator's ceiling, measured on this kernel rather than assumed (tests/host/spike_alias.py): at 523 Hz,
 * ratio 2, bright 1 the carrier's own spectrum is clean with no feedback (-49.6 dB), still -43.5 dB at a feedback
 * deviation of 0.44 rad, and -24 dB at 0.66 rad - the modulator's harmonics act as extra modulators and the carrier's
 * sidebands reach past Nyquist. Past about one radian it is chaotic (0.88 rad: -40.8 dB, 1.32 rad: -10 dB), which a
 * line-based alias measure reads as alias as well. The tighter of that and the caps' own band limit is what the cap
 * takes. E3 is scaled to that ceiling, so the knob's whole travel is usable and the cap only band-limits. */
#define PM_FB_MAX 0.45f                         /* radians */

typedef struct {
    union {
        struct { float pc, pm; } f;              /* the phases in turns (pm/ref) */
        struct { uint32_t ic, im; } i;           /* 2^32 a turn (the int rungs; wrapping is its own wrap) */
    } ph;
    float inc_c, inc_m;                          /* increments, turns a sample */
    uint32_t ic_i, im_i;                         /* the same, an integer phase's */
    float I;                                     /* the index now, turns */
    float It;                                    /* the index the chunk asked for (pm/int-ramp's target) */
    float Ik, cap;                               /* the knob's index and the alias cap's, turns (pm_set) */
    float I_step;                                /* how it moves a sample (pm/int-ramp) */
    float fb;                                    /* the feedback, turns */
    float m1;                                    /* the modulator's last sample */
    float dcy;                                   /* the DC blocker's low-pass state */
    float floor_i;                               /* the fallen index's floor, turns */
    float fall_k;                                /* its per-chunk multiplier (0: no fall) */
    float fall_e4;                               /* the inputs that made fall_k */
    int fall_n;
    float vel;                                   /* the note's velocity */
    uint8_t fresh;                               /* a note not yet turned into an index by a chunk */
    uint8_t nodc;                                /* this chunk runs without the DC blocker (pm_dc_choose) */
    uint8_t ramp;                                /* a re-strike not yet turned into a ramp by a chunk (pm_restrike) */
} pm_t;

#ifdef PLAT_HOST
/* (a test's switch: pm_caps_on(0) measures the caps' worth. Per *file*: it is a static in a header, so a host test
 * sets only the copy its own translation unit compiled -- the engine in the unity build (app.c's synth.c) keeps its
 * own, which is why the switch is used from the spike's own file, where the engine is the test's) */
HOST_INSTR static int pm_caps = 1;
static inline void pm_caps_on(int on) { pm_caps = on; }
#else
#define pm_caps 1                                /* (the device always caps) */
#endif

/* E2's eight ratios: the engine's list index, clamped (a foreign byte never reads past the table) */
static inline float pm_ratio_at(int k)
{
    static const float R[PM_RATIO_N] = {0.5f, 1.0f, 2.0f, 3.0f, 3.5f, 4.0f, 5.0f, 7.0f};
    return R[k < 0 ? 0 : k > PM_RATIO_N - 1 ? PM_RATIO_N - 1 : k];
}
/* the spike's 0..1 knob that lands on one */
static inline float pm_ratio_of(float e2) { return pm_ratio_at((int)(e2 * 7.999f)); }

/* a phase in turns from a uint32_t and back: (int32_t)p * 2^-32 is in [-0.5, 0.5), the polynomials' domain */
static inline float pm_turns(uint32_t p) { return (float)(int32_t)p * 2.32830644e-10f; }
static inline uint32_t pm_bits(float turns_less_than_one)         /* |turns| < 1: a truncating convert, then x2 */
{
    return (uint32_t)(int32_t)(turns_less_than_one * PM_TURNS_31) << 1;
}
/* the quick sine of a phase's bits: qsin.h (qsin_x4 the engine's, qsin_x the spike rungs'); the device: copex, which takes
 * half turns, so the bits are scaled to those at once (p 2^-31, the same argument as twice pm_turns) */
static inline float pm_sin(uint32_t p)
{
#ifdef __PI32V2__
    float s, c;
    fm1_cx_sincospi((float)(int32_t)p * 4.65661287e-10f, &s, &c);
    return s;
#else
    return qsin_x4(pm_turns(p));
#endif
}
/* the DC blocker, both rungs' the same: a one-pole low pass taken off the signal */
static inline float pm_dcblock(pm_t *z, float y)
{
    z->dcy = fm_flush(z->dcy + PM_DC_K * (y - z->dcy));
    return y - z->dcy;
}

static inline void pm_note(pm_t *z, float vel)
{
    z->vel = vel;
    z->fresh = 1;                                /* (the next chunk snaps the index from the knobs; until it
                                                  * comes - a retrigger mid-block - the index is the one there was) */
}

/* a re-strike: a note on a voice that sounds (a mono restart). Its index goes to the knob's as a note's does, but across
 * the next chunk rather than in one step at its boundary, which was a click on every tie (record 45 §7) */
static inline void pm_restrike(pm_t *z, float vel)
{
    z->vel = vel;
    z->ramp = 1;
}

/* the control rate, in two: pm_set what the knobs and the frequency make -- every exp, log and divide -- and pm_step the
 * index's fall, a chunk's step of it. pm_set again with nothing moved makes the same values, so a caller that knows so
 * (synth.c eng_chunk) steps alone. The knobs the same on every rung; E2 arrives as its ratio (the engine reads a list
 * index, the spike a 0..1 knob: pm_ratio_of) */
static inline void pm_set(int rung, pm_t *z, float e1, float ratio, float e3, float e4, const float x[4], float hz,
                          int n)
{
    float dc = hz * (1.0f / 44100.0f), dm = ratio * dc;
    float I = e1 * e1 * 1.25f * (0.4f + 0.6f * z->vel);
    float fb = e3 * (PM_FB_MAX * (1.0f / 6.28318531f));

    if (dm > PM_INC_MAX)
        dm = PM_INC_MAX;
    if (dc > PM_INC_MAX)
        dc = PM_INC_MAX;
    if (x[1] > 0.0f && hz > 130.81f)             /* X2: the index falls with the note above C3 */
        I *= qm_exp2(-(x[1] * (1.0f / 127.0f)) * (qm_log2(hz * (1.0f / 130.81f))));
    z->floor_i = (x[0] * (1.0f / 127.0f)) * I;
    if (e4 != z->fall_e4 || n != z->fall_n) {
        z->fall_k = e4 > 0.0f ? qm_decay((float)n / (0.02f * qm_exp2(e4 * 7.64f) * 44100.0f)) : 0.0f;   /* (1 - k kept) */
        z->fall_e4 = e4;
        z->fall_n = n;
    }
    z->Ik = I;
    z->cap = 3.4e38f;                            /* (none) */
    if (rung == PM_INT_NOFB)
        fb = 0.0f;
    if (pm_caps) {
        float maxb, cap;
        /* At dm <= 0.2 the band limit is at least 0.5 rad, above the feedback ceiling. */
        maxb = dm <= 0.2f ? PM_FB_MAX : 0.5f / dm - 2.0f;
        if (maxb > PM_FB_MAX)
            maxb = PM_FB_MAX;                    /* (and the chaotic modulator's own ceiling) */
        cap = maxb > 0.0f ? maxb * (1.0f / 6.28318531f) : 0.0f;
        if (fb > cap)
            fb = cap;
        /* then the index, on the modulator's own width: (1 + beta_fb) for the deviation, and the feedback's harmonics
         * count as further modulators - measured: without the second factor, 440 Hz at ratio 3.5, bright 1 and edge 1
         * folded sidebands from 23-28 kHz into the band at -28 dB (tests/host/spike_alias.py) */
        maxb = (0.5f - dc) / (dm * (1.0f + 6.28318531f * fb) * (1.0f + 2.0f * 6.28318531f * fb)) - 2.0f;
        z->cap = maxb > 0.0f ? maxb * (1.0f / 6.28318531f) : 0.0f;
    }
    z->fb = fb;
    z->inc_c = dc;
    z->inc_m = dm;
    z->ic_i = (uint32_t)(dc * PM_TURNS_32);
    z->im_i = (uint32_t)(dm * PM_TURNS_32);
}
static inline void pm_step(int rung, pm_t *z, int n)
{
    float Inew;
    if (z->fresh || z->ramp || z->fall_k <= 0.0f)
        Inew = z->Ik;                            /* a new note or a re-strike, or E4 at 0: the knob's index, held */
    else
        Inew = z->floor_i + (z->I - z->floor_i) * z->fall_k;
    if (Inew > z->cap)
        Inew = z->cap;
    if ((rung == PM_INT_RAMP && !z->fresh) || z->ramp) {   /* (a step a sample toward it; a new note's index is
                                                            * snapped; a re-strike's ramps, on every rung) */
        z->It = Inew;
        z->I_step = (Inew - z->I) * (1.0f / (float)n);
    } else {
        z->I = Inew;
        z->It = Inew;
        z->I_step = 0.0f;
    }
    z->fresh = 0;
    z->ramp = 0;
}
static inline void pm_ctl(int rung, pm_t *z, float e1, float ratio, float e3, float e4, const float x[4], float hz,
                          int n)
{
    pm_set(rung, z, e1, ratio, e3, e4, x, hz, n);
    pm_step(rung, z, n);
}

/* The two loop variants are selected outside the sample loop. Below one turn of index the modulator's excursion
 * is already inside the signed phase conversion's range. Scaling the coefficients by a power of two once gives
 * the same phase bits as scaling each product. */
static inline void pm_samples(pm_t *z, float *out, int m, int fold)
{
    const float fb_scale = z->fb * PM_TURNS_31;
    const float index = z->I, index_scale = index * PM_TURNS_31;
    const uint32_t step_c = z->ic_i, step_m = z->im_i;
    uint32_t carrier = z->ph.i.ic, modulator = z->ph.i.im;
    float previous = z->m1, *const end = out + m;
    for (; out < end; out++) {
        uint32_t fb_bits = (uint32_t)(int32_t)(fb_scale * previous) << 1;
        uint32_t phase_mod;
        previous = pm_sin(modulator + fb_bits);
        if (fold) {
            float t = index * previous;
            t -= (float)(int)t;
            phase_mod = pm_bits(t);
        } else {
            phase_mod = (uint32_t)(int32_t)(index_scale * previous) << 1;
        }
        *out = pm_sin(carrier + phase_mod);
        carrier += step_c;
        modulator += step_m;
    }
    z->ph.i.ic = carrier;
    z->ph.i.im = modulator;
    z->m1 = previous;
}
/* the DC blocker over what pm_samples wrote, a pass of its own: the same sums in the same order as inside the loop,
 * where it takes more live values than there are registers */
static inline void pm_dc_pass(pm_t *z, float *out, int m)
{
    float low = z->dcy;
    int i;
    for (i = 0; i < m; i++) {
        float y = out[i];
        low = fm_flush(low + PM_DC_K * (y - low));
        out[i] = y - low;
    }
    z->dcy = low;
}
/* the loop without the blocker (pm/int-nodc's) */
static inline void pm_run_plain(pm_t *z, float *out, int m)
{
    if (z->I < 1.0f)
        pm_samples(z, out, m, 0);
    else
        pm_samples(z, out, m, 1);
}
/* and with it (pm/int's) */
static inline void pm_run_dc(pm_t *z, float *out, int m)
{
    pm_run_plain(z, out, m);
    pm_dc_pass(z, out, m);
}
/* the blocker only where the ratio needs it (the landing's spec §6, told this from
 * pm/int on no row): ratio 0.5 puts a sideband at 0 Hz (-37 dB of mean at worst without it) and ratio 1 comes near
 * (-39.6); from ratio 2 up the mean is -88 dB or lower at every edge and register, and the blocker is 0.98 of pm/int's
 * 7.53 device ticks. Chosen once a chunk, after pm_ctl. The blocker's state is held at 0 while it is off, so a lock that
 * moves the ratio below 2 mid-note starts it from rest, never from a stale mean */
static inline void pm_dc_choose(pm_t *z, float ratio)
{
    z->nodc = ratio >= 2.0f;
    if (z->nodc)
        z->dcy = 0.0f;
}
/* the run that ships (pm/int-dcsel): pm/int's loop, or the same without the blocker, as the chunk chose. A state
 * whose chunk never chose (nodc 0: the ladder's pm/int) is pm/int */
static inline void pm_run(pm_t *z, float *out, int m)
{
    while (m > 0) {                              /* (one piece, unless a re-strike's ramp runs: then 8 samples a piece,
                                                  * the index moved between them, toward It and no further) */
        int k = z->I_step != 0.0f && m > 8 ? 8 : m;
        pm_run_plain(z, out, k);                 /* (pm_run_dc's two passes, the second as the chunk chose) */
        if (!z->nodc)
            pm_dc_pass(z, out, k);
        if (z->I_step != 0.0f) {
            z->I += z->I_step * (float)k;
            if ((z->I_step > 0.0f && z->I >= z->It) || (z->I_step < 0.0f && z->I <= z->It)) {
                z->I = z->It;
                z->I_step = 0.0f;
            }
        }
        out += k;
        m -= k;
    }
}
