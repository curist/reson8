/* SPDX-License-Identifier: MPL-2.0 */
/* The cheap maths (docs/superpowers/specs/2026-12-17-cheap-maths-design.md §4): the audio path's exp, log, sine, tan
 * and roots, each inside the spec's §4.3 budgets by construction, where fastmath.h's fm_* are near libm. Every function
 * states its range, its error in its own terms and in the audio's, and its safety; tests/host/qmath_test.c checks each
 * statement against libm over the whole range (tools/fit_fastmath.py's method for the fits, numpy, 2026-12-17).
 *
 *   qm_exp2, qm_exp, qm_db2lin   2^x, degree 3 on [-0.5, 0.5]: rel 1.01e-4, 0.18 cents, 0.0009 dB; exactly 1 at 0
 *   qm_exp2_fine                 degree 4: rel 2.9e-6, 0.005 cents (a pitch made of several factors)
 *   qm_log2, qm_pow              two atanh terms: abs 6e-6 in log2, 0.007 cents; exactly 0 at 1
 *   qm_sin_turns, qm_cos_turns   sin 2 pi t, any t: x (1/4 - x^2) g(x^2), no fold: rel 5.3e-7 (harmonics -135 dB)
 *   qm_tan_pi                    tan pi r, 0 <= r <= 0.47: Pade [5/4], 0.008 cents of cutoff at most
 *   qm_rsqrt, qm_sqrt            one Newton step: rel 6.5e-4, 0.006 dB (gains), 1.1 cents (cutoffs)
 *   qm_sqrt_fine                 two Newton steps: rel 7.7e-7, 0.0013 cents (a root that sets a pitch)
 *   qm_renorm                    1 / sqrt n2 near 1: a Newton step from 1, exact to a float's rounding there
 *   qm_tanh                      1 - 2 / (qm_exp2(2x log2 e) + 1): abs 5e-5 (-86 dB)
 * and the deviation forms (§5.2), where a small error becomes a large one:
 *   qm_expm1, qm_coef, qm_decay  e^x - 1, 1 - e^-a, e^-a, with the deviation from 1 computed directly: rel 4e-4 of
 *                                the deviation at any size, so a time constant keeps 0.04 % where any exp loses it
 *   qm_res_cos                   cos 2 pi t as 1 - 2 sin^2(pi t): its deviation from 1 keeps twice qm_sin_turns'
 *                                relative error, so a resonator's pitch keeps 0.0012 cents at any frequency
 * The rest stays precise, by name, with the reason on its line (tools/lint_qmath.py): what is shown, saved or compared,
 * the tests' own measurements, and what the spec's §5.2 needs exact.
 *
 * On the device (__PI32V2__; 2026-12-18, the owner's word) the exp, log, sine and tanh forms are the math
 * coprocessor's copex (base/bsp/chip/fm1_fpu.h), one instruction each and more accurate: e^x rel 1.7e-7, ln x abs
 * 5.8e-7, sin and cos abs 2.2e-7 (measured on unit 1). copex is right for -32 <= x < 32 in e^x and 2^-65 <= x < 2^63
 * in ln x (github.com/jvitkauskas/pi32v2-isa docs/COPEX.md); past them its result is a plausible number, wrong and
 * never not-a-number, so an argument is held to the range's ends (|x| <= 46 in 2^x), by the FPU's and the CPU's min and
 * max, no branch. sin pi x and cos pi x are right for |x| <= 128 (abs 2.3e-7, the same in every octave: unit 1), so the
 * sines take their phase as it comes, within 64 turns of 0: the callers' are wrapped as they accumulate or a frequency
 * over the rate; not-a-number, an infinity and 1e6 give sine 9.3e-10 and cosine 1. copex gives exactly 1 at e^0 and
 * 0 at ln 1 (e^-0 is 1 - 6e-8). The host keeps the forms above, so its tests and dsp_hash pin them; the device's
 * values differ from the host's by the two forms' errors, and past the range's ends by the ends (1.3e-14 for 0). The
 * figures in the list are the host's. */
#pragma once
#include "fastmath.h"

#ifdef QMATH_EXACT
#include "qmath_exact.h"                            /* (host only: tests/host, every qm_ in double precision) */
#else

#define QM_LOG2E 1.44269504f
#define QM_LN2 0.693147181f

#ifdef __PI32V2__
#include "fm1_fpu.h"
#define QM_CX_EXP 31.99f                            /* e^x: copex's range is -32 <= x < 32 */
#define QM_CX_LN_LO 0x1F800000                      /* ln x: 2^-64 and the last float under 2^63, their bits */
#define QM_CX_LN_HI 0x5EFFFFFF
/* e^x, any x: under -31.99, and for not-a-number, 1.3e-14; above 31.99, 7.8e13 */
static inline float qm_cx_exp(float x)
{
    return fm1_cx_exp(__builtin_fminf(__builtin_fmaxf(x, -QM_CX_EXP), QM_CX_EXP));
}
#endif

/* 2^x for |x| <= 126 (the caller's range: no clamp; the device: 46). Round to nearest, x = n + f, |f| <= 0.5, then
 * 2^f = 1 + f (c1 + f (c2 + f c3)) and n into the exponent. Rel 1.01e-4: 0.18 cents, 0.0009 dB; exactly 1 at x = 0. */
static inline float qm_exp2_r(float x)
{
#ifdef __PI32V2__
    return fm1_cx_exp(x * QM_LN2);                  /* (the device: copex e^(x ln 2), rel 2e-7 plus the product's) */
#else
    fm_bits_t b;
    float fl = fm_floorf(x + 0.5f), f = x - fl;
    b.f = 1.0f + f * (0.69328290f + f * (0.24221037f + f * 0.055008581f));
    b.u += (uint32_t)(int32_t)fl << 23;                 /* (a negative n too: unsigned wrap is defined) */
    return b.f;
#endif
}
/* 2^x, any x: 0 below -126 (never a denormal) and for not-a-number, 2^126 above 126 (the device: qm_cx_exp's ends, past
 * |x| 46) */
static inline float qm_exp2(float x)
{
#ifdef __PI32V2__
    return qm_cx_exp(x * QM_LN2);
#else
    if (!(x >= -126.0f))
        return 0.0f;
    return qm_exp2_r(x < 126.0f ? x : 126.0f);
#endif
}
/* 2^x for a pitch made of several factors (a zone's root times the note's ratio, each its own exp2: the degree-3 form's
 * 0.18 cents would add up past the 0.2-cent budget). Degree 4: rel 2.9e-6, 0.005 cents; exactly 1 at 0; the clamps
 * as qm_exp2 */
static inline float qm_exp2_fine(float x)
{
#ifdef __PI32V2__
    return qm_exp2(x);                              /* (the device: copex, one form) */
#else
    fm_bits_t b;
    float fl, f;
    if (!(x >= -126.0f))
        return 0.0f;
    x = x < 126.0f ? x : 126.0f;
    fl = fm_floorf(x + 0.5f), f = x - fl;
    b.f = 1.0f + f * (0.69312420f + f * (0.24024099f + f * (0.055906370f + f * 0.0095828184f)));
    b.u += (uint32_t)(int32_t)fl << 23;
    return b.f;
#endif
}
/* e^x, any x: qm_exp2's error and the product's rounding, rel 1.05e-4 on [-80, 80] (no Cody-Waite: the audio path's
 * arguments are small); on the device copex, rel 2e-7 to |x| 31.99 and its ends past it */
static inline float qm_exp(float x)
{
#ifdef __PI32V2__
    return qm_cx_exp(x);
#else
    return qm_exp2(x * QM_LOG2E);
#endif
}
/* 10^(db/20): a gain, 0.0009 dB */
static inline float qm_db2lin(float db) { return qm_exp2(db * 0.166096405f); }

/* log2 x for x > 0 (x <= 0 gives -127, as fm_log2f). The mantissa centred on 1, t = (m - 1)/(m + 1), |t| <= 0.172,
 * log2 m = t (c1 + c3 t^2): abs 6e-6, 0.007 cents; exactly 0 at x = 1, and exact at every power of two. The device:
 * copex's ln, x held to 2^-64 .. 2^63 (so x <= 0 gives -64), abs 8.4e-7 at the audio's sizes and exactly 0 at 1 (the
 * other powers of two not exact) */
static inline float qm_log2(float x)
{
    fm_bits_t b;
#ifdef __PI32V2__
    b.f = x;                                        /* (the bits' order is the values': an integer max and min) */
    b.i = b.i > QM_CX_LN_LO ? b.i : QM_CX_LN_LO;
    b.i = b.i < QM_CX_LN_HI ? b.i : QM_CX_LN_HI;
    return fm1_cx_ln(b.f) * QM_LOG2E;
#else
    float m, t;
    int32_t e;
    b.f = x;
    if (b.i <= 0)
        return -127.0f;
    e = ((b.i >> 23) & 0xFF) - 127;
    b.i = (b.i & 0x007FFFFF) | 0x3F800000;
    m = b.f;
    if (m > 1.41421356f) {
        m *= 0.5f;
        e += 1;
    }
    t = (m - 1.0f) / (m + 1.0f);
    return (float)e + t * (2.8852286f + 0.98353336f * t * t);
#endif
}
/* x^y for x > 0 (x <= 0 gives 0): qm_exp2(y qm_log2 x), its error growing with |y log2 x|: rel 1.1e-4 to 10 */
static inline float qm_pow(float x, float y)
{
    return x > 0.0f ? qm_exp2(y * qm_log2(x)) : 0.0f;
}

/* sin 2 pi t, t in turns, |t| < 2^22 (the device: |t| <= 64, the family's bound, no turns taken off): to [-0.5, 0.5),
 * then x (1/4 - x^2) g(x^2), the zeros at 0 and the half turns built in, g of degree 4 fitted for relative error with
 * g(1/16) = 64/3, so that a quarter turn is exactly 1 (no fold, no branch): rel 5.3e-7, abs 4.7e-7 (harmonics -135
 * dB, 0.0012 cents as a rotation's angle with qm_res_cos); exactly 0 at whole and half turns, exactly +-1 at the
 * quarters. The device: copex of 2x, abs 2.2e-7, exactly 1 at the quarter; near 0 its error is absolute, to 2.3e-7
 * (sin 0 = 9.3e-10, sin -0 = -1.4e-7, not 0; read on a unit, docs/reson8/89) */
static inline float qm_sin_turns(float t)
{
#ifdef __PI32V2__
    float s, c;
    fm1_cx_sincospi(2.0f * t, &s, &c);
    return s;
#else
    float x = t - fm_floorf(t + 0.5f), x2 = x * x;
    return x * (0.25f - x2) * (25.132732f + x2 * (-64.834283f + x2 * (67.032527f + x2 * (-38.032263f + x2 * 12.015363f))));
#endif
}
/* cos 2 pi t: qm_sin_turns a quarter turn on (the device: copex's cosine, the same op as the sine's; -1.7e-8 at a quarter
 * turn, not 0). Not for a cosine near 1 that sets a pitch (qm_res_cos) */
static inline float qm_cos_turns(float t)
{
#ifdef __PI32V2__
    float s, c;
    fm1_cx_sincospi(2.0f * t, &s, &c);
    return c;
#else
    return qm_sin_turns(t + 0.25f);
#endif
}
/* sin and cos of 2 pi t, as qm_sin_turns and qm_cos_turns: one copex on the device, the two calls on the host */
static inline void qm_sincos_turns(float t, float *s, float *c)
{
#ifdef __PI32V2__
    fm1_cx_sincospi(2.0f * t, s, c);
#else
    *s = qm_sin_turns(t);
    *c = qm_cos_turns(t);
#endif
}
/* sin 2 pi t at t and one, two and three quarter turns on; the device: one copex, the last two the first two negated */
static inline void qm_sin_quarters(float t, float s[4])
{
    qm_sincos_turns(t, &s[0], &s[1]);
#ifdef __PI32V2__
    s[2] = -s[0];
    s[3] = -s[1];
#else
    s[2] = qm_sin_turns(t + 0.5f);
    s[3] = qm_sin_turns(t + 0.75f);
#endif
}
/* cos 2 pi t as 1 - 2 sin^2(pi t), any t: the deviation form (§5.2). Its deviation from 1 has twice qm_sin_turns'
 * relative error (1.1e-6, past a float's rounding near 1), so a resonator's or a rotation's angle keeps 0.0012 cents
 * down to DC, where an absolute error of 1e-4 in cos w would be 160 cents at 220 Hz. Abs 1.8e-6. The device: sin pi t
 * from copex, the form kept; its pitch is the host form's at 20, 30 and 100 Hz, where a float's rounding of cos w near 1
 * sets the error, not the sine (unit 1, 2026-12-18, docs/reson8/89) */
static inline float qm_res_cos(float t)
{
#ifdef __PI32V2__
    float s, c;                                     /* (the device: sin pi t from copex) */
    fm1_cx_sincospi(t, &s, &c);
#else
    float s = qm_sin_turns(0.5f * t);
#endif
    return 1.0f - 2.0f * s * s;
}
/* sin 2 pi t and qm_res_cos(t), the deviation form's cosine, of one angle: on the device one copex (sin pi t and
 * cos pi t, the sine by the double angle 2 sin cos), on the host the two calls */
static inline void qm_sin_res_cos(float t, float *s, float *c)
{
#ifdef __PI32V2__
    float sp, cp;
    fm1_cx_sincospi(t, &sp, &cp);
    *s = 2.0f * sp * cp;
    *c = 1.0f - 2.0f * sp * sp;
#else
    *s = qm_sin_turns(t);
    *c = qm_res_cos(t);
#endif
}

#ifdef __PI32V2__
/* a coupled-form phasor's set-up on the device (KOI's, the wavetable's ripple; the host has each one's own three sines):
 * *s = sin p, *c = cos(p - d/2), *e = 2 sin(d/2), p and d in turns: two copex, the cosine by the difference's formula */
static inline void qm_cx_rot(float p, float d, float *s, float *c, float *e)
{
    float sp, cp, sh, ch;
    fm1_cx_sincospi(2.0f * p, &sp, &cp);
    fm1_cx_sincospi(d, &sh, &ch);
    *s = sp;
    *c = cp * ch + sp * sh;
    *e = 2.0f * sh;
}
#endif

/* tan pi r, 0 <= r <= 0.47 (a prewarp's hz / SR): Pade [5/4], 0.0015 cents of cutoff at 0.4 SR, 0.008 at 0.47; one
 * divide. Finite and increasing over the range. The device: copex's sine over its cosine; the sine's error near 0 is
 * absolute (8e-8 at these positive angles), so the cutoff's is largest at the lowest: 0.10 cents at 11 Hz, 0.05 at 21, 0.03 at 86, under
 * 0.001 from 5.5 kHz to 0.47 (from the values read on a unit) */
static inline float qm_tan_pi(float r)
{
#ifdef __PI32V2__
    float s, c;
    fm1_cx_sincospi(r, &s, &c);
    return s / c;
#else
    float x = 3.14159265f * r, x2 = x * x;
    return x * (945.0f + x2 * (-105.0f + x2)) / (945.0f + x2 * (-420.0f + 15.0f * x2));
#endif
}

/* a TPT state-variable filter's three coefficients at r = hz / SR and damping k: g = tan pi r, a1 = 1 / (1 + g (g + k)),
 * a2 = g a1, a3 = g a2. The device: the same over cos^2 (sin^2 + cos^2 = 1), one divide for the two; within a few parts
 * in 1e7 of it, the cutoff as qm_tan_pi's */
static inline void qm_tpt(float r, float k, float *a1, float *a2, float *a3)
{
#ifdef __PI32V2__
    float s, c, d, sd;
    fm1_cx_sincospi(r, &s, &c);
    d = 1.0f / (1.0f + k * s * c);
    sd = s * d;
    *a1 = c * c * d;
    *a2 = c * sd;
    *a3 = s * sd;
#else
    float g = qm_tan_pi(r);
    *a1 = 1.0f / (1.0f + g * (g + k));
    *a2 = g * *a1;
    *a3 = g * *a2;
#endif
}
/* a first-order allpass's coefficient at r = hz / SR, (tan pi r - 1) / (tan pi r + 1); the device: (sin - cos) / (sin +
 * cos), one divide */
static inline float qm_ap_k(float r)
{
#ifdef __PI32V2__
    float s, c;
    fm1_cx_sincospi(r, &s, &c);
    return (s - c) / (s + c);
#else
    float w = qm_tan_pi(r);
    return (w - 1.0f) / (w + 1.0f);
#endif
}

/* 1 / sqrt x, x > 0: Kadlec's seed and one tuned Newton step, rel 6.5e-4 (0.006 dB as a gain, 1.1 cents as a
 * cutoff). Finite for x = 0. Not where it rescales a recurrence a sample (§5.2: its error would compound) */
static inline float qm_rsqrt(float x)
{
    fm_bits_t b;
    float y;
    b.f = x;
    b.u = 0x5F1FFFF9u - (b.u >> 1);
    y = b.f;
    return y * (0.70395225f * (2.38924456f - x * y * y));
}
/* sqrt x, x >= 0: x qm_rsqrt x (0 at 0), rel 6.5e-4 */
static inline float qm_sqrt(float x) { return x * qm_rsqrt(x); }
/* sqrt x, x >= 0, for a root that sets a pitch: one more Newton step, rel 7.7e-7 (0.0013 cents) */
static inline float qm_sqrt_fine(float x)
{
    float y = qm_rsqrt(x);
    return x * y * (1.5f - 0.5f * x * y * y);
}

/* 1 / sqrt n2 for n2 within 1e-3 of 1: a rotation's or a phasor's squared length, which a cheap sine or rounding moves
 * from 1 by 1e-5 at most. One Newton step from 1, 1.5 - 0.5 n2: its error is 3/8 (n2 - 1)^2, under a float's rounding
 * there (4e-11 at 1e-5), so a recurrence it rescales a sample keeps its magnitude where any root's error would compound */
static inline float qm_renorm(float n2) { return 1.5f - 0.5f * n2; }

/* tanh x, any x: 1 - 2 / (e^2x + 1) with qm_exp2, abs 5e-5 (-86 dB under the signal); odd, within [-1, 1]. On the
 * device e^2x is copex's, |x| held to 9 (1 to a float there), abs 2e-7 */
static inline float qm_tanh(float x)
{
#ifdef __PI32V2__
    float a = fm_minf(fm_fabsf(x), 9.0f), r = 1.0f - 2.0f / (fm1_cx_exp(2.0f * a) + 1.0f);
#else
    float a = fm_fabsf(x), r = 1.0f - 2.0f / (qm_exp2(2.0f * QM_LOG2E * a) + 1.0f);
#endif
    return x < 0.0f ? -r : r;
}

/* e^x - 1, any x, with its deviation from 0 kept relative (§5.2): under |x| 0.25 the series to x^4 (rel 2.7e-5),
 * past it qm_exp(x) - 1 (rel 4e-4 at |x| 0.25, falling past it; on the device copex, rel 7e-7 at 0.25).
 * Exactly 0 at 0, the sign of x, never 0 for a normal x */
static inline float qm_expm1(float x)
{
    if (x > -0.25f && x < 0.25f)
        return x * (1.0f + x * (0.5f + x * (0.16666667f + x * 0.041666668f)));
    return qm_exp(x) - 1.0f;
}
/* 1 - e^-a for a >= 0: a one-pole's or a glide's coefficient, rel 3.5e-4 of itself at any a, so its time constant
 * keeps 0.035 % (the budget: 1 %); strictly inside (0, 1) for 0 < a < 16 */
static inline float qm_coef(float a) { return -qm_expm1(-a); }
/* 1 - e^(-1 / (secs rate)): the coefficient of a time constant of secs at rate, secs > 0 */
static inline float qm_coef_time(float secs, float rate) { return qm_coef(1.0f / (secs * rate)); }
/* e^-a for a >= 0: a decay's multiplier, its deviation from 1 kept (rel 3.5e-4 of 1 - k past k's own rounding:
 * 0.035 % of the decay's time) where a cheap e^-a's error would be 100 % of a 2 s decay taken a sample at a time */
static inline float qm_decay(float a) { return 1.0f + qm_expm1(-a); }

#endif
