/* SPDX-License-Identifier: MPL-2.0 */
/* PM, written fresh for the FM-1 and nothing else: a 2-operator phase-modulation voice and its ladder of rungs (spec
 * docs/superpowers/specs/2026-11-17-next-engines-design.md §2.4a; plan docs/superpowers/plans/2026-11-17-engine-spikes.md
 * Task 2). Nothing of LOOM's rayon is here: this is a fixed topology of its own, with the cost dimensions the spec names.
 *
 * The topology (one, for every rung; the knobs mean the same on each):
 *   m = sin(phm + fb*m_1)            a modulator, one sample of its own feedback
 *   out = sin(phc + I*m)             the carrier, phase-modulated by it
 * E1 bright  I = e1^2 * 1.25 turns, times 0.4 + 0.6*vel
 * E2 ratio   (int)(e2*7.999) into {0.5, 1, 2, 3, 3.5, 4, 5, 7}
 * E3 edge    fb = e3 * PM_FB_MAX: the whole knob is the feedback the modulator stays clean with (0.45 rad)
 * E4 fall    0 holds the index; above 0 it falls with a 20 ms * 2^(e4*7.64) time constant toward X1's floor
 * X1 floor   the fallen index's floor, x1/127 of it
 * X2 keyscale  the index * 2^(-(x2/127) * log2(hz/130.81)) above C3
 *
 * The alias caps (control rate, after the fall): feedback first, then the index, each keeping the highest sideband a
 * pad of one sideband below Nyquist. They are the design's bounded screen risk - at the top of the range they are tight
 * enough to leave the index at 0, so a high note with the knobs at their hottest is a carrier sine: the cost table and
 * the record say so rather than hiding it, and `pm_caps_on(0)` (a test's and the alias script's switch) measures what
 * they are worth.
 *
 * The rungs, and only the cost dimensions differ (a rung's state is one struct, 60 B):
 *   pm/ref        float turns, wrapped by compare;  fm_sin_turns (with its floorf);  feedback;  index stepped
 *   pm/int        uint32_t phase, wrapping for free; qsin_x4 (qsin.h);             feedback;  index stepped
 *   pm/int-q      the same, qsin_x (one multiply on the input where qsin_x4 does two)
 *   pm/int-nofb   the same, no feedback
 *   pm/int-ramp   the same, the index ramped a sample instead of stepped a chunk
 *   pm/int-nodc   pm/int without its DC blocker: what the blocker costs (the landing's spec §6), never a sound
 *   pm/int-dcsel  pm/int's loop or pm/int-nodc's, chosen once a chunk by the ratio: the blocker where the DC table
 *                 says it is needed (ratios 0.5 and 1), none from ratio 2 up (the landing's spec §6, its blind pair)
 * qsin_x4 and qsin_x are the same parabola-plus-Blinn curve, so int-q measures the arithmetic's form, not its accuracy.
 *
 * Every exp and log is in `chunk` (a control rate of n samples) and none in `run` (a sample); no libm, no FMA, no
 * 64-bit multiply.
 *
 * The shipped rung, pm/int-dcsel (pm/int's loop with the blocker chosen by ratio), lives in app/dsp/pm.h (the engine
 * EG_PM): its state, helpers, control (pm_ctl, pm_dc_choose) and run loops (pm_run, pm_run_dc, pm_run_plain). pm/int,
 * pm/int-nodc and pm/int-dcsel call them; the other rungs are built on the same state and control, so the ladder cannot
 * drift from the engine. */
#pragma once
#include <stdint.h>
#include "fastmath.h"
#include "spike.h"
#include "../pm.h"

_Static_assert(sizeof(pm_t) <= SPIKE_STATE, "pm_t must fit a spike's block");

static inline float pm_e2_of(float ratio)        /* pm_ratio_of's inverse, for the tests and the patches */
{
    static const float R[PM_RATIO_N] = {0.5f, 1.0f, 2.0f, 3.0f, 3.5f, 4.0f, 5.0f, 7.0f};
    int k = 0;
    for (int j = 1; j < PM_RATIO_N; j++)
        if (fm_fabsf(R[j] - ratio) < fm_fabsf(R[k] - ratio))
            k = j;
    return ((float)k + 0.5f) * (1.0f / 8.0f);
}

/* the rungs' run loops: a sample each, no exp, no log, no divide */
static void pm_run_ref(pm_t *z, float *out, int m)
{
    int i;
    for (i = 0; i < m; i++) {
        float mo = fm_sin_turns(z->ph.f.pm + z->fb * z->m1);
        float y;
        z->m1 = mo;
        y = fm_sin_turns(z->ph.f.pc + z->I * mo);
        z->ph.f.pc += z->inc_c;
        if (z->ph.f.pc >= 0.5f)
            z->ph.f.pc -= 1.0f;
        else if (z->ph.f.pc < -0.5f)
            z->ph.f.pc += 1.0f;
        z->ph.f.pm += z->inc_m;
        if (z->ph.f.pm >= 0.5f)
            z->ph.f.pm -= 1.0f;
        else if (z->ph.f.pm < -0.5f)
            z->ph.f.pm += 1.0f;
        out[i] = pm_dcblock(z, y);
    }
}
static void pm_run_int_q(pm_t *z, float *out, int m)
{
    int i;
    for (i = 0; i < m; i++) {
        uint32_t fb_bits = (uint32_t)(int32_t)((z->fb * z->m1) * PM_TURNS_31) << 1;
        float mo = qsin_x(pm_turns(z->ph.i.im + fb_bits));
        float t = z->I * mo;
        z->m1 = mo;
        t -= (float)(int)t;
        out[i] = pm_dcblock(z, qsin_x(pm_turns(z->ph.i.ic + pm_bits(t))));
        z->ph.i.ic += z->ic_i;
        z->ph.i.im += z->im_i;
    }
}
/* no feedback at all: the modulator is a plain oscillator (the rung that has to buy its multiply back) */
static void pm_run_int_nofb(pm_t *z, float *out, int m)
{
    int i;
    for (i = 0; i < m; i++) {
        float mo = qsin_x4(pm_turns(z->ph.i.im));
        float t = z->I * mo;
        t -= (float)(int)t;
        out[i] = pm_dcblock(z, qsin_x4(pm_turns(z->ph.i.ic + pm_bits(t))));
        z->ph.i.ic += z->ic_i;
        z->ph.i.im += z->im_i;
    }
}
/* the index ramped a sample: the same loop, and the step lands on the chunk's target and stops there (a chunk asked
 * twice inside one 64 samples moves it once) */
static void pm_run_ramp(pm_t *z, float *out, int m)
{
    int i;
    for (i = 0; i < m; i++) {
        uint32_t fb_bits = (uint32_t)(int32_t)((z->fb * z->m1) * PM_TURNS_31) << 1;
        float mo = qsin_x4(pm_turns(z->ph.i.im + fb_bits));
        float t = z->I * mo;
        z->m1 = mo;
        t -= (float)(int)t;
        out[i] = pm_dcblock(z, qsin_x4(pm_turns(z->ph.i.ic + pm_bits(t))));
        z->ph.i.ic += z->ic_i;
        z->ph.i.im += z->im_i;
        z->I += z->I_step;
        if ((z->I_step > 0.0f && z->I >= z->It) || (z->I_step < 0.0f && z->I <= z->It)) {
            z->I = z->It;
            z->I_step = 0.0f;
        }
    }
}

#define PM_RUNG(tag, k, run)                                                                          \
    static void pm_##tag##_note(void *z, float vel) { pm_note((pm_t *)z, vel); }                      \
    static void pm_##tag##_chunk(void *z, const float e[4], const float x[4], float hz, int n)        \
    {                                                                                                 \
        pm_ctl(k, (pm_t *)z, e[0], pm_ratio_of(e[1]), e[2], e[3], x, hz, n);                         \
    }                                                                                                 \
    static void pm_##tag##_run(void *z, float *out, int m) { run((pm_t *)z, out, m); }

PM_RUNG(ref, PM_REF, pm_run_ref)
PM_RUNG(int_, PM_INT, pm_run_dc)
PM_RUNG(intq, PM_INT_Q, pm_run_int_q)
PM_RUNG(intnofb, PM_INT_NOFB, pm_run_int_nofb)
PM_RUNG(intramp, PM_INT_RAMP, pm_run_ramp)
PM_RUNG(intnodc, PM_INT_NODC, pm_run_plain)
static void pm_intdcsel_note(void *z, float vel) { pm_note((pm_t *)z, vel); }
/* a re-strike's ramp (pm_restrike), for the two rungs whose run moves the index by I_step: the one that ships
 * (pm_run's pieces) and pm/int-ramp's; the others' runs hold the index, so they keep the plain note (restrike 0) */
static void pm_restrike_v(void *z, float vel) { pm_restrike((pm_t *)z, vel); }
static void pm_intdcsel_chunk(void *z, const float e[4], const float x[4], float hz, int n)
{
    float ratio = pm_ratio_of(e[1]);
    pm_ctl(PM_INT, (pm_t *)z, e[0], ratio, e[2], e[3], x, hz, n);
    pm_dc_choose((pm_t *)z, ratio);
}
static void pm_intdcsel_run(void *z, float *out, int m) { pm_run((pm_t *)z, out, m); }

static const spike_t PM_RUNGS[PM_NRUNG] = {
    {"pm/ref", pm_ref_note, pm_ref_chunk, pm_ref_run, 0},
    {"pm/int", pm_int__note, pm_int__chunk, pm_int__run, 0},
    {"pm/int-q", pm_intq_note, pm_intq_chunk, pm_intq_run, 0},
    {"pm/int-nofb", pm_intnofb_note, pm_intnofb_chunk, pm_intnofb_run, 0},
    {"pm/int-ramp", pm_intramp_note, pm_intramp_chunk, pm_intramp_run, pm_restrike_v},
    {"pm/int-nodc", pm_intnodc_note, pm_intnodc_chunk, pm_intnodc_run, 0},
    {"pm/int-dcsel", pm_intdcsel_note, pm_intdcsel_chunk, pm_intdcsel_run, pm_restrike_v}
};
#define PM_I(in) (((pm_t *)(in)->z)->I)
