/* SPDX-License-Identifier: MIT */
/* The h1 engine's DSP bricks: what TIDE, KNOT, PIP, LAVA, TURBO, KOI, URCHIN, INK, HAUNT and ORBIT use of h1's
 * core/mathx.h and core/dsp.h (h1 c7734d9), copied as they are, and nothing else of them. Copyright (c) 2026 Jake Handy; MIT,
 * app/dsp/h1/LICENSE.
 *
 * One adaptation (docs/upstream/SYNC.md, "h1"): tsin is RESON-8's quick polynomial (app/dsp/qsin.h qsin: a
 * parabola with Blinn's correction, harmonics under -60 dB), not h1's 2,049-float table — the owner heard no difference
 * on any of TIDE's and KNOT's sixteen algorithms (2026-11-25, the h1 plan's Task 1b). The gate's reference carries the
 * same substitution (tests/host/h1_ref/patches/tsin.patch).
 *
 * Included by the instruments' files only (tide.c, knot.c, pip.c, lava.c, turbo.c, koi.c, urchin.c, ink.c,
 * haunt.c, orbit.c): its short names (sat, minf, ...) stay out of synth.c. */
#pragma once
#include "h1_inst.h"                   /* f32 */
#include "../qsin.h"                   /* tsin */
#include "../qmath.h"                  /* qm_exp2, qm_coef, qm_decay: h1's exp2fx and its decays */

/* ---- core/mathx.h ---- */
#define H1_PI 3.14159265f
#define H1_TAU 6.28318531f
/* (a call costs more than any of these, also in what is built for size) */
#define H1_IN static inline __attribute__((always_inline))
H1_IN f32 clampf(f32 x, f32 lo, f32 hi) { return x < lo ? lo : (x > hi ? hi : x); }
H1_IN f32 sat(f32 x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }
H1_IN f32 lerpf(f32 a, f32 b, f32 t) { return a + (b - a) * t; }
static inline f32 absf(f32 x) { return x < 0.0f ? -x : x; }
H1_IN f32 minf(f32 a, f32 b) { return a < b ? a : b; }
static inline f32 maxf(f32 a, f32 b) { return a > b ? a : b; }
static inline int32_t iclamp(int32_t x, int32_t lo, int32_t hi) { return x < lo ? lo : (x > hi ? hi : x); }

H1_IN int32_t ifloor(f32 x)
{
    int32_t i = (int32_t)x;
    return (f32)i > x ? i - 1 : i;
}
H1_IN f32 fractf(f32 x) { return x - (f32)ifloor(x); }

/* 1/sqrt(x), x > 0: the bit trick and two Newton steps (rel. error ~5e-6), h1's (core/mathx.h:29-40). URCHIN's is
 * the first port to need it (index = k1 x sqrt(k1) x idx), and it is h1's seed, not fm_rsqrtf's (base/include/
 * fastmath.h:204, 0x5F375A86 and one Newton step, documented for gains): the two give different bits for the same
 * value, and the gate compares them (DEPTH 38 and 90 are bytes where they differ, the defaults are not) */
static inline f32 rsqrtf(f32 x)
{
    union { f32 f; uint32_t u; } v;
    f32 y;
    v.f = x;
    v.u = 0x5f3759dfu - (v.u >> 1);
    y = v.f;
    y = y * (1.5f - 0.5f * x * y * y);
    y = y * (1.5f - 0.5f * x * y * y);
    return y;
}
static inline f32 sqrtfx(f32 x) { return x <= 1e-12f ? 0.0f : x * rsqrtf(x); }

/* sin(2*pi*t), t in turns, any value. A degree-9 odd polynomial on a quarter turn: |error| < 4e-6 (the rotations'
 * start and step: knot.c, tide.c). The device: copex, abs 2.3e-7, t within 64 turns */
static inline f32 sin_turns(f32 t)
{
#ifdef __PI32V2__
    return qm_sin_turns(t);
#else
    f32 x, x2;
    t -= (f32)ifloor(t);                       /* 0..1 */
    if (t > 0.5f) t -= 1.0f;                   /* -0.5..0.5 */
    if (t > 0.25f) t = 0.5f - t;               /* fold to -0.25..0.25 */
    else if (t < -0.25f) t = -0.5f - t;
    x = t * 6.28318531f;
    x2 = x * x;
    return x * (1.0f + x2 * (-0.16666667f + x2 * (0.0083333310f + x2 * (-0.00019840874f + x2 * 2.7525562e-06f))));
#endif
}
/* sin_turns of t and of t a quarter turn on: a rotation's pair (the device: one copex) */
static inline void sincos_turns(f32 t, f32 *s, f32 *c)
{
#ifdef __PI32V2__
    qm_sincos_turns(t, s, c);
#else
    *s = sin_turns(t);
    *c = sin_turns(t + 0.25f);
#endif
}

/* 2^x: h1's exp2fx (degree 5) is qmath.h's qm_exp2_fine here (degree 4: h1 compounds its exp2s, a pitch from mtof
 * times a ratio, where degree 3's 0.18 cents added up to 0.77), as in the reference (h1_ref/patches/qmath.patch: the
 * cheap maths spec's 7.3) */
/* xorshift32 */
static inline uint32_t rng_next(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *s = x;
}
static inline f32 rng_f(uint32_t *s) { return (f32)(rng_next(s) >> 8) * (1.0f / 16777216.0f); }   /* 0..1 */
static inline f32 rng_s(uint32_t *s) { return rng_f(s) * 2.0f - 1.0f; }                            /* -1..1 */

/* tan(x) for 0 <= x < ~1.3 (filter prewarp): Pade [3/2] */
static inline f32 tanfx(f32 x)
{
    f32 x2 = x * x;
    return x * (15.0f - x2) / (15.0f - 6.0f * x2);
}

/* soft clip, monotone, |y| < 1 */
static inline f32 softclip(f32 x)
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    if (x != x) return 0.0f;                     /* not a number: silence, not whatever the cast makes of it */
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}

/* ---- core/internal.h ---- */
/* An FM index by the note's velocity: the full index at 127 (every key of the panel), 0.3 of it at the softest */
#define VEL_FM(v) (0.3f + 0.7f * (f32)(v)->vel * (1.0f / 127.0f))

/* ---- core/dsp.h ---- */
/* sin(2*pi*t), t in turns, within 64 of 0 (else qsin_any): RESON-8's quick sine, qsin.h (above) */
static inline f32 tsin(f32 t)
{
    return qsin(t);
}
/* tsin(t) + k tsin(2t), a sine and its octave (the device: one copex, the octave as 2 sin cos) */
static inline f32 tsin_oct(f32 t, f32 k)
{
#ifdef __PI32V2__
    f32 s, c;
    qm_sincos_turns(t, &s, &c);
    return s + (k + k) * s * c;
#else
    return tsin(t) + k * tsin(t * 2.0f);
#endif
}

/* tsin(t) and tsin(2t) apart, as tsin_oct has them, of the doubled phase x = 2 t */
static inline void tsin_two(f32 x, f32 *s1, f32 *s2)
{
#ifdef __PI32V2__
    f32 s, c;
    fm1_cx_sincospi(x, &s, &c);
    *s1 = s;
    *s2 = (s + s) * c;
#else
    *s1 = tsin(0.5f * x);
    *s2 = tsin(x);
#endif
}

/* g2 tsin(x) + g3 tsin(1.5 x): the second and third partials of a sine at x / 2 (the device: one copex, sin 2a = 2 s c and
 * sin 3a = s (4 c c - 1)) */
static inline f32 tsin_two_three(f32 x, f32 g2, f32 g3)
{
#ifdef __PI32V2__
    f32 s, c;
    fm1_cx_sincospi(fm1_cx_own(x), &s, &c);
    return s * ((4.0f * g3 * c + 2.0f * g2) * c - g3);
#else
    return g2 * tsin(x) + g3 * tsin(x * 1.5f);
#endif
}

/* tsin of a doubled phase: x is 2 t, exact in a float, and what copex takes. On the device x is copied first, so a phase
 * a loop carries keeps one register: copex wants a register pair with 0 in its other half, and phases left in pairs of
 * their own cost a loop of three sines two registers, which it then spills */
static inline f32 tsin_x2(f32 x)
{
#ifdef __PI32V2__
    f32 s, c;
    fm1_cx_sincospi(fm1_cx_own(x), &s, &c);
    return s;
#else
    return tsin(0.5f * x);
#endif
}

/* MIDI note to Hz (fractional notes fine) */
static inline f32 mtof(f32 n) { return 440.0f * qm_exp2_fine((n - 69.0f) * (1.0f / 12.0f)); }

/* the polynomial band-limited step: subtract at a saw's wrap, add/subtract at a pulse's edges */
static inline f32 blep(f32 t, f32 dt)
{
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}
static inline f32 saw_bl(f32 ph, f32 dt) { return 2.0f * ph - 1.0f - blep(ph, dt); }
static inline f32 pulse_bl(f32 ph, f32 dt, f32 duty)
{
    f32 p2 = ph + 1.0f - duty;
    if (p2 >= 1.0f) p2 -= 1.0f;
    return (ph < duty ? 1.0f : -1.0f) + blep(ph, dt) - blep(p2, dt) - (2.0f * duty - 1.0f);
}

/* The band-limited saw and pulse a pass at a time, one copy of each for every instrument (h1.c): a whole control block
 * (H1_CTRL samples) of g x the oscillator into out, or onto it (add); the phase, 0..1, is left where the block ends.
 * The samples are saw_bl's and pulse_bl's, times g */
void h1_saw(f32 *restrict out, f32 *ph, f32 dt, f32 g, int add);
void h1_pulse(f32 *restrict out, f32 *ph, f32 dt, f32 duty, f32 g, int add);
/* a phase nobody plays, moved on a control block: h1 moves every phase in every algorithm, and a later one reads it */
void h1_turns(f32 *ph, f32 dt);

/* two samples a turn, where the registers hold them */
#define H1_TWO(i, j) for (int i = 0; i < H1_CTRL; i += 2) for (int j = i; j < i + 2; j++)

/* g x a sine onto out, a control block: the phase x and its step d doubled (tsin_x2), taken past a turn (the sine takes
 * any), so whoever calls wraps its phase once a block */
void h1_sine(f32 *restrict out, f32 x, f32 d, f32 g);

/* white noise from a 32-bit state */
static inline f32 noise_s(uint32_t *s) { return (f32)(int32_t)rng_next(s) * (1.0f / 2147483648.0f); }

/* a one-pole coefficient for a time constant in seconds, used once per control block */
static inline f32 onepole_k(f32 seconds, f32 rate)
{
    if (seconds <= 0.0f) return 1.0f;
    return qm_coef(1.0f / (seconds * rate));         /* (1 - e^(-1 / (seconds rate)), its size kept) */
}

/* a state-variable filter (trapezoidal): stable at any cutoff, clean under modulation */
typedef struct Svf { f32 g, k, a1, a2, a3; } Svf;
static inline void svf_set(Svf *f, f32 fc, f32 q, f32 isr)
{
    f32 x = fc * isr;
    if (x > 0.42f) x = 0.42f;
    if (x < 0.0002f) x = 0.0002f;
    f->g = tanfx(H1_PI * x);
    f->k = 1.0f / q;
    f->a1 = 1.0f / (1.0f + f->g * (f->g + f->k));
    f->a2 = f->g * f->a1;
    f->a3 = f->g * f->a2;
}
/* one sample; s = two state floats. lp is returned, *bp and *hp optional by the macro below */
#define SVF_TICK(f, s, x, lp, bp) do { \
        f32 v3_ = (x) - (s)[1]; \
        f32 v1_ = (f).a1 * (s)[0] + (f).a2 * v3_; \
        f32 v2_ = (s)[1] + (f).a2 * (s)[0] + (f).a3 * v3_; \
        (s)[0] = 2.0f * v1_ - (s)[0]; \
        (s)[1] = 2.0f * v2_ - (s)[1]; \
        (lp) = v2_; (bp) = v1_; \
    } while (0)

/* The same filter's two states alone, for who reads no low-pass or mixes the two itself: the band-pass comes out twice its
 * size, n0 + s0, and the low-pass is n1 + s1, twice too */
typedef struct { f32 c1, c2, c3; } h1_bp_t;
void h1_bp_set(h1_bp_t *bp, f32 fc, f32 q, f32 isr);
#define H1_BP(f, s0, s1, x, bp2) do { \
        const f32 v3_ = (x) - (s1), n0_ = (f).c1 * (s0) + (f).c2 * v3_; \
        (s1) += (f).c2 * (s0) + (f).c3 * v3_; \
        (bp2) = (s0) + n0_; \
        (s0) = n0_; \
    } while (0)
#define H1_NZ 2147483648.0f                      /* a pass takes the noise as the generator's integer: what hears it is this */
                                                 /* much larger inside (a power of two: exact) */
/* a wind, a control block: noise through that band-pass (twice its size), times g, onto out */
void h1_wind(f32 *restrict out, uint32_t *u, f32 s[2], const h1_bp_t *f, f32 g);

/* a draw, 0..1, for what runs once a block */
f32 h1_draw01(uint32_t *u);
/* a note's start: the noise's seed the first time, and from silence the states at 0 and the phases apart by spread */
void h1_fresh(h1_voice_t *v, uint32_t seed, f32 spread);
