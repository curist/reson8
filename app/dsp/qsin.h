/* SPDX-License-Identifier: MPL-2.0 */
/* The one quick sine: sin(2*pi*ph) for a phase in turns, a parabola with Blinn's correction (within 0.1 %, harmonics
 * under -60 dB), a third of fm_sin_pi's cost. fm_sinf (fastmath.h) is the accurate tier; digisophie's Q15 table is
 * vendored and stays.
 *
 * Written two ways, each kept because the samples made with it are: on paper the same curve, in floats different in the
 * last bit on 85,344,234 of the 2,113,929,217 inputs in [-0.5, 0.5) (4.0 %, measured 2026-11-25), so folding one into
 * the other would move the drums' or the fold's output (dsp_hash). Before this header they were five copies (synth.c
 * sin_q, pm.h pm_sin_q and pm_sin_t, drumline.c sin_t, h1's tsin): docs/superpowers/specs/
 * 2026-11-25-lpbp-filter-and-one-sine-design.md §3.4.
 *   qsin_x  y = 8x - 16x|x|          the fold character type (synth.c), h1 (tsin), PM's spike rungs
 *   qsin_x4 y = 4(2x)(1 - |2x|)      the drums (drumline.c), the PM engine
 * The parabolas are the host's samples. The device takes all four from copex (qsin_cx), the exact sine to 2.2e-7. */
#pragma once
#include "fastmath.h"
#ifdef __PI32V2__
#include "fm1_fpu.h"
/* sin 2 pi x by the math coprocessor's copex, x in turns to 64 either way (measured on an FM-1: abs 2.3e-7, the same in
 * every octave): exactly 1 at the quarter, +-9.3e-10 (not 0) at 0 and the half turns, -1.4e-7 at -0. A not-a-number, an infinity or a
 * huge x gives 9.3e-10 (1e6 does), so a site fed audio must not count on one passing through */
static inline __attribute__((always_inline)) float qsin_cx(float x)
{
    float s, c;
    fm1_cx_sincospi(x + x, &s, &c);
    return s;
}
#endif

/* the parabola, x in [-0.5, 0.5): the host's samples */
static inline float qsin_par_x(float x)
{
    float y = 8.0f * x - 16.0f * x * fm_fabsf(x);
    return y + 0.225f * (y * fm_fabsf(y) - y);
}
/* the same curve written from the doubled phase */
static inline float qsin_par_x4(float x)
{
    float t = x + x, y = 4.0f * t * (1.0f - fm_fabsf(t));
    return y + 0.225f * (y * fm_fabsf(y) - y);
}

/* x in [-0.5, 0.5). On the device copex (LOOM 68b855fb), on the host the parabola (dsp_hash pins it) */
static inline float qsin_x(float x)
{
#ifdef __PI32V2__
    return qsin_cx(x);
#else
    return qsin_par_x(x);
#endif
}
/* a phase in turns with no bound (audio as a phase; a time that runs as long as a key is held): the turns taken off */
static inline float qsin_any(float ph) { return qsin_x(ph - fm_floorf(ph + 0.5f)); }
/* a phase within 64 turns of 0: the device's copex needs no turns taken off, the host's parabola does */
static inline float qsin(float ph)
{
#ifdef __PI32V2__
    return qsin_cx(ph);
#else
    return qsin_any(ph);
#endif
}
/* x in [-0.5, 0.5): the same curve written from the doubled phase (the drums' and the PM engine's samples) */
static inline float qsin_x4(float x)
{
#ifdef __PI32V2__
    return qsin_cx(x);
#else
    return qsin_par_x4(x);
#endif
}
/* a phase within 64 turns of 0, as qsin */
static inline float qsin4(float ph)
{
#ifdef __PI32V2__
    return qsin_cx(ph);
#else
    return qsin_par_x4(ph - fm_floorf(ph + 0.5f));
#endif
}
