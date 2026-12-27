/* SPDX-License-Identifier: MPL-2.0 */
/* The integer sinks' helpers (docs/superpowers/specs/2026-12-10-data-centric-render-design.md, 1.4). A sink is float
 * storage holding an integer's bits (a sample times 2^q, in uint32_t, wrapping, defined) from its zeroing to its one
 * settle; between them it is touched only through fq_put / fq_add / fq_get / fq_settle (memcpy: defined C, no union).
 * A sink is zeroed with zerof (0.0f's bits are the integer 0).
 *
 * The conversion, one instruction a sample and the safety once a loop: fq_cvt rounds to nearest, ties to even, and is
 * defined for every input -- on the device the FPU's ftoi (even) (base/bsp/chip/fm1_fpu.h; the FPU saturates: NaN and
 * >= 2^31 give 2^31 - 1, < -2^31 gives -2^31), on the host the same function in C. A contribution is not clamped: the
 * loop keeps the range of what it converted (fq_rng_t, an smax and an smin a sample) and fq_rng_end flags the core once
 * at the loop's end if the range passed +-(FQ_LIM_RAW - 1) (a non-finite contribution converts to an end of the int32 range,
 * so it always passes). The flag makes the engine's block check zero that block and heal (engine.c), and the heal
 * clears every state a sink reaches, so a wrapped sink is never heard; in a block with no flag every contribution lay
 * within +-(FQ_LIM_RAW - 1), and 24 of them -- the most any sink takes a sample -- cannot wrap. Every helper is always
 * inline: the flash's -Os outlined them otherwise (a call a sample, the range in memory) */
#ifndef FIXQ_H
#define FIXQ_H
#include <stdint.h>
#ifndef PLAT_HOST
#include "fm1_fpu.h"
#else
#include <assert.h>
#endif

#define FQ_INL static inline __attribute__((always_inline))
#define FQ_LIM_RAW 0x05555500u                   /* 89,478,400: every sink's contribution limit in raw units (under range / 24:
                                                  * a track's bus takes the sixteen voices and the pool's eight tails) */
/* the sinks' scales (spec 1.4): the bits after the point of each kind -- a track's bus, the melodic group's pair, the
 * melodic sends. Each is tools/headroom.py's pick (the finest Q whose limit is four times the largest contribution),
 * over dsp_hash's cases, the demo scores and tests/scenarios/hot_mix.xy (16 reed notes at velocity 127, every level
 * and send full: post 16.1 into the pair and the sends, so Q12.20 for both). A joined sink shares one scale (mel_* and
 * c2_*, s1/s2 and c2_s1/c2_s2). A change goes through make lint-headroom (every demo song) and re-bases dsp_hash
 * (spec 1.7). The track's bus is one coarser than the pick (Q8.24): 24 contributions there leave 5.3 each, and a voice or a
 * tail through a filter at full resonance reaches 5.7; Q9.23's is 10.7 */
enum { FQ_TRK = 23, FQ_GRP = 20, FQ_SND = 20 };
#define FQ_ONE(q) ((float)(1u << (q)))           /* 2^q: a power of two, exact */
/* the contributions' kinds, for the host's peaks (FQ_PEAK; tools/headroom.py) */
enum { FQK_VOICE_TRK, FQK_POST_GRP, FQK_RET_GRP, FQK_POST_SND, FQK_RET_SND, FQK_N };

extern volatile uint8_t fq_flag[2];              /* a core's (no global written by two cores): set by fq_rng_end(_at), cleared
                                                  * only by the engine's block check; a host that links the synth
                                                  * without the engine reports a set flag per case and clears it */

#ifdef PLAT_HOST
void fq_peak_note(int kind, float x);            /* (fixq.c: the host's table of each kind's largest contribution, |x| in
                                                  * samples, unscaled) */
void fq_peaks_dump(const char *path);            /* the table to path, a line a kind: "kind sink peak notes" (none: no
                                                  * file; tools/headroom.py reads it) */
#define FQ_PEAK(kind, x) fq_peak_note((kind), (x))
/* a host that links the synth without the engine (dsp_hash, synth_test, bus_test, the render tools): 1 when either
 * core's flag was set since the last call, both cleared -- the case it ends is named and reported */
static inline int fq_flag_take(void)
{
    const int f = (fq_flag[0] | fq_flag[1]) != 0;
    fq_flag[0] = fq_flag[1] = 0u;
    return f;
}
#else
#define FQ_PEAK(kind, x) ((void)0)
#endif

FQ_INL uint32_t fq_get(const float *cell)
{
    uint32_t u;
    __builtin_memcpy(&u, cell, 4);
    return u;
}
FQ_INL void fq_add(float *cell, uint32_t x)
{
    uint32_t u;
    __builtin_memcpy(&u, cell, 4);
    u += x;
    __builtin_memcpy(cell, &u, 4);
}
/* xs (a sample already scaled by 2^q) to the nearest integer, ties to even; saturating, defined for every input */
FQ_INL int32_t fq_cvt(float xs)
{
#ifdef PLAT_HOST
    if (!(xs > -2147483648.0f))                  /* (NaN, or at or under -2^31: the FPU's ends) */
        return xs == xs ? INT32_MIN : INT32_MAX;
    if (xs >= 2147483648.0f)
        return INT32_MAX;
    return (int32_t)__builtin_rintf(xs);         /* (the host's rounding mode, never changed: nearest, ties to even) */
#else
    return fm1_ftoi_even(xs);
#endif
}
typedef struct { int32_t hi, lo; } fq_rng_t;     /* a loop's range of converted contributions; start at {0, 0} */
/* xs (scaled by 2^q) converted and its value noted in g: a contribution's integer (fq_put's) */
FQ_INL uint32_t fq_note(float xs, fq_rng_t *g)
{
    int32_t i = fq_cvt(xs);
    g->hi = i > g->hi ? i : g->hi;
    g->lo = i < g->lo ? i : g->lo;
    return (uint32_t)i;
}
/* xs (scaled by 2^q) converted, noted in g and added to the sink cell */
FQ_INL void fq_put(float *cell, float xs, fq_rng_t *g)
{
    fq_add(cell, fq_note(xs, g));
}
/* A loop may keep the largest magnitude of what it converts in place of the range: xs's bits less the sign, an integer
 * compare a sample (magnitudes order as their bits do, a NaN over every number). fq_unmag: as a float again. FQ_MAG_CLEAR:
 * every contribution of that magnitude or less is within the limit -- the largest float under it converts to
 * FQ_LIM_RAW - 8 -- and false for a NaN; where it is false the loop's owner takes the ranges (fq_note) and flags */
FQ_INL uint32_t fq_mag(float xs)
{
    uint32_t u;
    __builtin_memcpy(&u, &xs, 4);
    return u & 0x7FFFFFFFu;
}
FQ_INL float fq_unmag(uint32_t m)
{
    float x;
    __builtin_memcpy(&x, &m, 4);
    return x;
}
#define FQ_MAG_CLEAR(x) ((x) < (float)FQ_LIM_RAW)
/* once a loop: a contribution past the limit (or non-finite) flags the core for the block check -- through the flag the
 * caller holds (fq_rng_end_at: the voice path's and the sink's, their core contexts', synth.c core_own_t and
 * sink_core_t), or the core by its number (fq_rng_end: engine.c's), the test the same. Not one a wrapper of the other: the address computed
 * before the test held a value live across the sink's loops (bus_out_any's two heaviest +2 stack operands each), and
 * the test as an inline function's value lost its branch's weight (the cold stores moved in line, the sink's loops
 * changed again) -- Task 8d's census */
#define FQ_RNG_OVER(g) ((g)->hi > (int32_t)(FQ_LIM_RAW - 1u) || (g)->lo < -(int32_t)(FQ_LIM_RAW - 1u))
FQ_INL void fq_rng_end_at(const fq_rng_t *g, volatile uint8_t *flag)
{
    if (__builtin_expect(FQ_RNG_OVER(g), 0))
        *flag = 1u;
}
FQ_INL void fq_rng_end(const fq_rng_t *g, int core)
{
    if (__builtin_expect(FQ_RNG_OVER(g), 0))
        fq_flag[core != 0] = 1u;
}
FQ_INL float fq_float(uint32_t u, int q)
{
    return (float)(int32_t)u * (1.0f / (float)(1u << q));
}
#ifdef PLAT_HOST
/* (the host's FQ_PEAK) a range's larger end, in samples of a sink at q */
static inline float fq_rng_peak(const fq_rng_t *g, int q)
{
    return (float)(g->hi > -(int64_t)g->lo ? (int64_t)g->hi : -(int64_t)g->lo) / (float)(1u << q);
}
#endif
/* A group's sinks, as synth_bus_out and synth_render_trk are handed them (spec 1.4): its pair (l, r) and its sends (s1,
 * s2). q != 0: integer sinks, the pair at Q(32-q).q and the sends at qs -- the melodic group's (mel_*, s1 / s2 on the
 * first core, c2_* on the second: FQ_GRP, FQ_SND), added through fq_put and settled by the engine after its join.
 * q == 0: float buffers, added as floats -- the drums' group (perc_*, dsn*), and a host test's own buffers */
typedef struct {
    float *l, *r, *s1, *s2;
    uint8_t q, qs;
} fq_sink_t;
/* a sink's n cells back to float, in place: its one settle. It reads no flag: a flagged block's wrapped values reach
 * only states the heal clears, and a mix the block check zeroes (spec 1.4) */
FQ_INL void fq_settle(float *buf, int q, uint32_t n)
{
    uint32_t j;
    for (j = 0; j < n; j++)
        buf[j] = fq_float(fq_get(&buf[j]), q);
}
/* a pair's two settles in one pass, four samples a turn: a taken branch costs the FM-1 about 7 cycles, more than a cell's
 * work here. It settles n rounded up to a multiple of four, so a and b hold that many
 * cells, and what they hold past n is nobody's (any bits: the conversion is defined for them all) */
FQ_INL void fq_settle2_up4(float *restrict a, float *restrict b, int q, uint32_t n)
{
    uint32_t k;
    for (k = (n + 3u) >> 2; k; k--, a += 4, b += 4) {
        a[0] = fq_float(fq_get(&a[0]), q);
        a[1] = fq_float(fq_get(&a[1]), q);
        a[2] = fq_float(fq_get(&a[2]), q);
        a[3] = fq_float(fq_get(&a[3]), q);
        b[0] = fq_float(fq_get(&b[0]), q);
        b[1] = fq_float(fq_get(&b[1]), q);
        b[2] = fq_float(fq_get(&b[2]), q);
        b[3] = fq_float(fq_get(&b[3]), q);
    }
}
/* four sinks' settles fused with their join (the engine's melodic group, spec 1.4): each cell of a and b (at q) and of s
 * and t (at qs) gets the matching cell of ja .. jt (the second core's sinks, at the same scale) added as integers, then
 * converted once -- the bits of fq_add(&a[j], fq_get(&ja[j])) over the stretch followed by fq_settle(a, q, n), in one
 * pass, one branch for the four. fs / ft, when not null, are float buffers then added to s's and t's settled cells
 * (s[j] + fs[j]: add_in's sum after the settle). The streams are kept apart (restrict: the sinks, their join and the
 * floats are separate buffers) */
FQ_INL void fq_settle_join4(float *restrict a, float *restrict b, float *restrict s, float *restrict t,
                            const float *restrict ja, const float *restrict jb, const float *restrict js,
                            const float *restrict jt, const float *restrict fs, const float *restrict ft, int q, int qs,
                            uint32_t n)
{
    uint32_t j;
#ifdef PLAT_HOST
    assert((fs == 0) == (ft == 0));              /* (both added or neither: the loop reads both or none) */
#endif
    if (fs)
        for (j = 0; j < n; j++) {
            a[j] = fq_float(fq_get(&a[j]) + fq_get(&ja[j]), q);
            b[j] = fq_float(fq_get(&b[j]) + fq_get(&jb[j]), q);
            s[j] = fq_float(fq_get(&s[j]) + fq_get(&js[j]), qs) + fs[j];
            t[j] = fq_float(fq_get(&t[j]) + fq_get(&jt[j]), qs) + ft[j];
        }
    else
        for (j = 0; j < n; j++) {
            a[j] = fq_float(fq_get(&a[j]) + fq_get(&ja[j]), q);
            b[j] = fq_float(fq_get(&b[j]) + fq_get(&jb[j]), q);
            s[j] = fq_float(fq_get(&s[j]) + fq_get(&js[j]), qs);
            t[j] = fq_float(fq_get(&t[j]) + fq_get(&jt[j]), qs);
        }
}
#endif
