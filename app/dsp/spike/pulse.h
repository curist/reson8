/* SPDX-License-Identifier: MPL-2.0 */
/* A minimal pulse, written fresh for the FM-1: one oscillator and its ladder of rungs (spec
 * docs/superpowers/specs/2026-11-17-next-engines-design.md §2.4a; plan docs/superpowers/plans/2026-11-17-engine-spikes.md
 * Task 3). The chip/digital family's floor, and the second candidate for the families §8 puts beside PM.
 *
 * The topology, one for every rung:
 *   w   E1 width: 0.5 (a square) down to 0.05 (narrow): w = 0.5 - 0.45*e1. PWM is the track's LFO on E1.
 *   out = pulse(p, w) - (2w - 1)      the mean taken off analytically, so nothing of the DC blocker is needed
 * The voice's own SVF and filter envelope are its subtractive part: a pulse through the synth's filter is the sound, and
 * an oscillator with no filter is a chip. E2..E4 and the X page are unused - there is nothing else in it - and that is
 * stated rather than left looking like an omission.
 *
 * The rungs (a state of 28 B, one struct):
 *   pulse/ref     float turns; two float PolyBLEP residuals a sample (app/dsp/bench.c's `blep`, restated here)
 *   pulse/int     uint32_t phase, the width a uint32_t threshold; the integer PolyBLEP (drumline.c x_blep's form,
 *                 restated here, 1/inc kept by the chunk) applied only when an edge is within a step
 *   pulse/naive   uint32_t; no band-limiting: the floor, and the chip sound
 *
 * No libm, no FMA, no 64-bit multiply in a run loop; no exp or log at all after a chunk.
 *
 * The shipped rung, pulse/naive, lives in app/dsp/pulse.h (the engine EG_PULSE): its state, width, control
 * (pulse_ctl) and run loop (pulse_run). The other rungs here are built on that same state and control. */
#pragma once
#include <stdint.h>
#include "fastmath.h"
#include "spike.h"
#include "../pulse.h"

#define PULSE_NRUNG 3
enum { PULSE_REF, PULSE_INT, PULSE_NAIVE };

_Static_assert(sizeof(pulse_t) <= SPIKE_STATE, "pulse_t must fit a spike's block");

/* the float PolyBLEP residual at an edge (bench.c's blep, the same three cases) */
static inline float pulse_blep(float t, float dt, float idt)
{
    if (t < dt) {
        t *= idt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) * idt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}
/* the integer PolyBLEP residual at an edge (drumline.c:1119 x_blep, restated: the same curve, the phase as a count;
 * idt is 1 / i in samples a count). Its two tests are the edge test: an edge within a step of this phase, after it or
 * before it - nothing else, so it is no branch more than it needs */
static inline float pulse_blep_i(uint32_t p, uint32_t i, float idt)
{
    if (p < i) {
        float x = (float)p * idt;
        return x + x - x * x - 1.0f;
    }
    if (p > 0u - i) {
        float x = -(float)(0u - p) * idt;
        return x * x + x + x + 1.0f;
    }
    return 0.0f;
}

static void pulse_run_ref(pulse_t *z, float *out, int m)
{
    int i;
    float idt = z->inc > 0.0f ? 1.0f / z->inc : 0.0f;
    for (i = 0; i < m; i++) {
        float p = z->ph.f.p, q = p - z->w, y;
        if (q < 0.0f)
            q += 1.0f;
        y = p < z->w ? 1.0f : -1.0f;
        y += pulse_blep(p, z->inc, idt);
        y -= pulse_blep(q, z->inc, idt);
        out[i] = y - z->mean;
        p += z->inc;
        if (p >= 1.0f)
            p -= 1.0f;
        z->ph.f.p = p;
    }
}
static void pulse_run_int(pulse_t *z, float *out, int m)
{
    int i;
    const uint32_t inc = z->inc_i, wi = z->wi;
    const float idt = z->idt;
    uint32_t p = z->ph.i.p;
    for (i = 0; i < m; i++) {
        uint32_t q = p - wi;
        float y = p < wi ? 1.0f : -1.0f;
        y += pulse_blep_i(p, inc, idt);
        y -= pulse_blep_i(q, inc, idt);
        out[i] = y - z->mean;
        p += inc;
    }
    z->ph.i.p = p;
}
#define PULSE_RUNG(tag, run)                                                                          \
    static void pulse_##tag##_note(void *z, float vel) { pulse_note((pulse_t *)z, vel); }             \
    static void pulse_##tag##_chunk(void *z, const float e[4], const float x[4], float hz, int n)     \
    {                                                                                                 \
        (void)x;                                                                                      \
        (void)n;                                                                                      \
        pulse_ctl((pulse_t *)z, e[0], hz);                                                            \
    }                                                                                                 \
    static void pulse_##tag##_run(void *z, float *out, int m) { run((pulse_t *)z, out, m); }

PULSE_RUNG(ref, pulse_run_ref)
PULSE_RUNG(int_, pulse_run_int)
PULSE_RUNG(naive, pulse_run)

static const spike_t PULSE_RUNGS[PULSE_NRUNG] = {
    {"pulse/ref", pulse_ref_note, pulse_ref_chunk, pulse_ref_run, 0},
    {"pulse/int", pulse_int__note, pulse_int__chunk, pulse_int__run, 0},
    {"pulse/naive", pulse_naive_note, pulse_naive_chunk, pulse_naive_run, 0}
};
