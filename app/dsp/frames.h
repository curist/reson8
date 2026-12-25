/* SPDX-License-Identifier: MPL-2.0 */
/* frames, engine 7: our LOOM fork's wavetable engine, its kernel in this tree's voice path. The three bodies are
 * fm1-loom rated-320 83f206e's wt_prep / wt_chunk / wt_run (app/dsp/synth.c:453-477, :478-523, :524-629) and its
 * Sub page's coefficient branch (:2956-2966, lifted whole into wt_sub); the oracle they are judged against, sample
 * for sample, is tests/host/frames_ref (that fork, frozen). wt_run is cut into stages that make the fork's samples; a
 * change to what one of these bodies computes is a change to the sound, and tests/host/frames_match.sh is what says so.
 *
 * FIVE ADAPTATIONS, and no others, so a diff against the fork reads (and one cheap-maths change, the ripple as a
 * phasor, wt_rot below, with the reference patched alike: frames_ref/patches/ripple-phasor.patch):
 *   1. every `v->o[k]` is `z->o[k]`: the oscillator's per-sample state is this header's wt_t, a voice's own block of
 *      the extras arena (synth.c's wt_sync), not a field of voice_t;
 *   2. `v->c.ex[]` is the `ex` pointer: the caller passes `v->c.ex` (23 floats; the kernel uses ex[0..14], as the fork
 *      does), because the per-chunk coefficients are the voice's config block, where this tree keeps every engine's;
 *   3. `v->c.e[]`, `c->ek[]` and `c->freq` are the `e`, `ek` and `hz` arguments: the glided knobs (0..1), the knob
 *      bytes and the note's frequency, as voice_chunk has them when it calls the engine;
 *   4. `c->stereo = 0` and wt_run's `xr` are gone: this tree's cfg_t has no stereo field and every voice is mono (the
 *      fork's wt_run already did `(void)xr`);
 *   5. the tables are the resource region's, not a compiled-in WT[][][]: wt_prep takes their base (`wt`, the whole
 *      WT_NTABLE x WT_NFRAME x WT_FRAME block, WT[t][f] being wt + (t * WT_NFRAME + f) * WT_FRAME) and keeps it in
 *      wt_t, once a chunk, and wt_run reads only that latched copy, so a chunk reads one table or none, whole, even if
 *      the pointer moves under it (the host's `res 0`). A latched 0 makes wt_run write silence and return. That guard
 *      is the no-crash floor, not a fallback, and it is safe to lean on only because the latch is always made before
 *      the first render: wt_sync's cold-note case zeroes the whole block, the latch with it, and eng_chunk (wt_sync,
 *      then wt_prep) runs before eng_run for any new note (synth.c's render loop makes a chunk's coefficients at
 *      pos 0 and at a fresh note's first slot), so eng_run's own wt_sync can only see a pending note if no chunk ran
 *      first, which that cadence rules out.
 *
 * THE CADENCE (what each function is called on, as the fork's voice_chunk / eng_prep / eng_chunk / eng_run do):
 *   wt_sub    once a chunk, before the coefficients: the Sub page's four bytes (X1 depth, X2 attack, X3 decay,
 *             X4 up / down) into ex[10..14], its times made only when their bytes moved;
 *   wt_prep   once a chunk, after the knobs and the pitch are settled: ex[0..9], the note's rate, the table, the frame
 *             and its blend, the warp point, the ripple, the level pair's gains;
 *   wt_chunk  once a chunk, after wt_prep: the scan envelope and the scan's position ramp, the level gains' ramp;
 *   wt_run    a render call's samples (m <= SY_CHUNK), before the filter: the oscillator.
 * A note's state is the caller's too: what the fork's eng_init (this engine's arm) and voice_start write into o[] on a
 * cold note, a steal or a mono retrigger is synth.c's wt_sync, which applies it to this block.
 *   tests/host/frames_match.c, tests/host/frames_ref */
#pragma once
#include "synth.h"                 /* SY_SR, SY_CHUNK, VOICE_EXTRA (wt_t's budget) */
#include "wavetables.h"            /* build/gen (tools/gen_wavetables.py): the sizes, WT_NFRAME, WT_NLEVEL, WT_UNGAIN (no WT:
                                    * the bytes are the region's, wt_prep takes their base) */
#include "fastmath.h"              /* fm_floorf, fm_minf, fm_clampf, fm_fabsf, fm_sin_turns (wt_rot's set-up) */
#include "qmath.h"                 /* qm_exp2, qm_decay (the reference patched alike: frames_ref/patches/qmath.patch) */

/* the fork's per-sample state (voice_t.o[0..12]; it reserves sixteen, this engine reads thirteen), and after it the
 * tables' base the chunk latched (the fifth adaptation; after o[] because synth_test and the steal and mono checks read
 * o[0..12] from offset 0) */
typedef struct {
    float o[13];
    const int8_t *wt;
} wt_t;
_Static_assert(sizeof(wt_t) <= VOICE_EXTRA, "frames' state must fit the block a voice owns");

/* (names of this header's own: synth.c, which includes it, already defines INV_SR and CHUNK_S) */
#define WT_INV_SR (1.0f / SY_SR)
#define WT_CHUNK_S ((float)SY_CHUNK / SY_SR)

/* THE FOUR BODIES' LINKAGE: `static inline` in every build, and forced in when this build is the hardware profiler's
 * (XY_BENCH, dsp/bench.h). A bench row is the loop's own cost, and the inliner decides body by body: called from an outer
 * loop once a chunk (synth.c's synth_bench_frames), it outlines wt_chunk and wt_run and the row's figure carries a call a
 * chunk that the loop does not. The audio path is not part of that claim and is left as it was — the shipping image does
 * not change (XY_BENCH 0: plain `static inline`). */
#if XY_BENCH && (defined(__GNUC__) || defined(__clang__))
#define WT_INLINE static inline __attribute__((always_inline))
#else
#define WT_INLINE static inline
#endif

static inline float wt_wrap1(float p) { return p - fm_floorf(p); }        /* the fork's wrap1, synth.c:307 */
static inline float wt_step1(float p, float d)     /* a phase accumulator: p + d wrapped to [0, 1), d < 1 (:308) */
{
    p += d;
    return p >= 1.0f ? p - 1.0f : p;
}
static inline float wt_env_seconds(float p)        /* the fork's env_seconds (:318): 1 ms .. 10 s */
{
    return p < 0.001f ? 0.001f : 0.001f * qm_exp2(p * 13.2877124f);
}

/* the coefficients (:453-477), by what moves them. The note's: its rate, and the ripple's (E4 dr of it) */
WT_INLINE void wt_pitch(const float e[4], float *ex, float hz)
{
    const float dr = e[3];
    ex[0] = fm_minf(hz * WT_INV_SR, 0.45f);
    ex[5] = dr > 0.001f ? hz * qm_exp2_fine(-7.0f + 8.0f * dr) * WT_INV_SR : 0.0f;   /* 1/128 .. 2x the note */
}
/* the scan's (E2) frame and its blend */
WT_INLINE void wt_place(const float e[4], float *ex)
{
    const float pos = e[1] * (float)(WT_NFRAME - 1);
    ex[2] = fm_minf(fm_floorf(pos), (float)(WT_NFRAME - 2));
    ex[3] = pos - ex[2];
}
/* all of them: with the two above the table, the warp point, the ripple's depth, and the level pair's gains for this rate
 * (WT_NLEVEL 1: the one level, whatever the rate, so wt_pitch leaves them) */
WT_INLINE void wt_prep(wt_t *z, const int8_t *wt, const float e[4], const float ek[4], float *ex, float hz)
{
    float dr = e[3], rate, u = 0.0f;
    int t, l;
    z->wt = wt;                                  /* the latch: the tables' base, once a chunk (the fifth adaptation) */
    wt_pitch(e, ex, hz);
    wt_place(e, ex);
    ex[1] = fm_clampf(fm_floorf(ek[0] + 0.5f), 0.0f, (float)(WT_NTABLE - 1));
    ex[4] = 0.5f + e[2] * 0.45f;                 /* the warp point: 0.5 = straight */
    ex[6] = dr * dr * 0.6f;                      /* depth, turns */
    rate = ex[0];                                /* (the note's rate: bend's faster half left to alias, as it did) */
    for (l = 0; l < WT_NLEVEL - 1; l++) {
        u = (rate * (float)WT_CAP[l] - WT_FADE_LO) * (1.0f / (WT_FADE_HI - WT_FADE_LO));
        if (u < 1.0f)
            break;
    }
    u = l == WT_NLEVEL - 1 ? 0.0f : fm_clampf(u, 0.0f, 1.0f);
    t = (int)ex[1];
    ex[7] = (float)l;
    ex[8] = (1.0f - u) * WT_UNGAIN[t][l];
    ex[9] = l < WT_NLEVEL - 1 ? u * WT_UNGAIN[t][l + 1] : 0.0f;
}

/* :478-523 — the scan envelope (o[7], o[8] 1 while it rises) and the scan's frame position, ramped across the chunk
 * (o[9] the position, o[10] its step a sample, o[11] -1 no position yet, o[12] 1 while it differs from the knob's);
 * then the level pair's gains, ramped (o[2], o[3] and their steps o[4], o[5]; o[6] the level they belong to, -1 none) */
WT_INLINE void wt_chunk(wt_t *z, const float e[4], const float *ex)
{
    float l = ex[7], t0 = ex[8], t1 = ex[9];
    float base = e[1] * (float)(WT_NFRAME - 1), at, off;
    if (z->o[8] > 0.0f) {                        /* the envelope: rising, then falling to rest */
        z->o[7] += ex[11];
        if (z->o[7] >= 1.0f)
            z->o[7] = 1.0f, z->o[8] = 0.0f;
    } else if (z->o[7] > 0.0f) {
        z->o[7] *= ex[12];
        if (z->o[7] < 0.001f)
            z->o[7] = 0.0f;
    }
    off = ex[10] * z->o[7];                      /* (0: the scan where the knob and the LFO put it, as it was) */
    at = off != 0.0f ? fm_clampf(e[1] + off, 0.0f, 1.0f) * (float)(WT_NFRAME - 1) : base;
    if (z->o[11] < 0.0f || fm_fabsf(at - z->o[9]) < (off == 0.0f ? 1e-3f : 1e-5f) || (off == 0.0f && z->o[12] == 0.0f)) {
        z->o[9] = at;                            /* (no position yet, there, or at rest: at once; home within a
                                                  * thousandth of a frame: there, else a ramp's rounding could leave
                                                  * steps too small to move a float, and the voice on the moving read) */
        z->o[10] = 0.0f;
        z->o[11] = 0.0f;
    } else
        z->o[10] = (at - z->o[9]) * (1.0f / (float)SY_CHUNK);
    z->o[12] = z->o[10] != 0.0f || off != 0.0f ? 1.0f : 0.0f;
    if (z->o[6] < 0.0f ||                        /* none yet, or a leap */
        (WT_NLEVEL > 1 && l != z->o[6] && l != z->o[6] + 1.0f && l != z->o[6] - 1.0f)) {
        z->o[2] = t0;
        z->o[3] = t1;
        z->o[4] = z->o[5] = 0.0f;
        z->o[6] = l;
        return;
    }
    if (WT_NLEVEL > 1 && l == z->o[6] + 1.0f) {  /* up a level: the old one out first, then the pair moves up */
        if (z->o[2] != 0.0f)
            t1 = t0, t0 = 0.0f;
        else
            z->o[2] = z->o[3], z->o[3] = 0.0f, z->o[6] = l;
    } else if (WT_NLEVEL > 1 && l == z->o[6] - 1.0f) {   /* down a level: the top one out first, then the pair moves down */
        if (z->o[3] != 0.0f)
            t0 = t1, t1 = 0.0f;
        else
            z->o[3] = z->o[2], z->o[2] = 0.0f, z->o[6] = l;
    }
    z->o[4] = (t0 - z->o[2]) * (1.0f / (float)SY_CHUNK);
    z->o[5] = (t1 - z->o[3]) * (1.0f / (float)SY_CHUNK);   /* (a gain going out lands on 0 exactly: wt_run) */
}

/* BODY 3 IN STAGES (docs/reson8/96-loop-splits.md): the fork answers its sample in one loop of some 25 live values; here the
 * phase, the bend, the ripple, the table's read and a moving gain are a pass each over the call's samples, in the output
 * buffer. One value crosses from each to the next, each is written once, and one at rest (no bend, no ripple, a steady
 * gain) does not run. A sample's expressions are the fork's in their order: the same samples, byte for byte
 * (tests/host/frames_match.sh, dsp_hash's "synth 6" cases). The tables have one level (WT_NLEVEL 1): the level pair's gain
 * g1 stays 0 and no second level is read. */
_Static_assert(WT_NLEVEL == 1, "wt_run reads one level: a second needs its own read (wt_read) and gain");

/* the ripple as a phasor (the cheap-maths spec's 5.4, KOI's form; the reference patched alike, frames_ref/patches/
 * ripple-phasor.patch): taken from its phase at each call -- the first sample's phase p + d, s its sine, c the cosine
 * half a step back, e = 2 sin(d/2) the coupled form's rate -- and a sample is s, then c -= e s; s += e c. A step past
 * half a turn (the ripple runs to twice the note) is taken as d - 1, the same samples, where e stays under 2.
 * The device: qmath.h's two copex; e's error is absolute there (4.5e-7), a slow ripple's alone and of one call's samples,
 * since each call takes its phase afresh */
static inline void wt_rot(float p, float d, float *s, float *c, float *e)
{
    float t = d > 0.5f ? d - 1.0f : d;
#ifdef __PI32V2__
    qm_cx_rot(p + d, t, s, c, e);
#else
    *s = fm_sin_turns(p + d);                    /* lint_qm: a phasor's set-up, once a call: the run's phase */
    *c = fm_sin_turns(p + d - 0.5f * t + 0.25f); /* lint_qm: a phasor's set-up, once a call */
    *e = 2.0f * fm_sin_turns(0.5f * t);          /* lint_qm: the phasor's rate: an error here is a pitch, held */
#endif
}

/* the phase, moved on and wrapped a sample at a time; -> the last one */
static inline float wt_phase(float p, float d, float *x, int m)
{
    int i;
#pragma clang loop unroll_count(4)
    for (i = 0; i < m; i++)
        x[i] = p = wt_step1(p, d);
    return p;
}
/* the same, bent about the warp point w */
static inline float wt_bent(float p, float d, float w, float *x, int m)
{
    float ka = 0.5f / w, kb = 0.5f / (1.0f - w);
    int i;
#pragma clang loop unroll_count(4)
    for (i = 0; i < m; i++) {
        p = wt_step1(p, d);
        x[i] = p < w ? p * ka : 0.5f + (p - w) * kb;
    }
    return p;
}
/* ripple: a second oscillator's sine, depth turns of it, onto the phase */
static inline void wt_ripple(float mp, float md, float depth, float *x, int m)
{
    float s, c, e;
    int i;
    wt_rot(mp, md, &s, &c, &e);
#pragma clang loop unroll_count(2)
    for (i = 0; i < m; i++) {
        x[i] = wt_wrap1(x[i] + depth * s);
        c -= e * s;
        s += e * c;
    }
}
/* n phases read from the frame at ta and the one after it, the scan moving ps a sample and staying between the two, ff the
 * first's number; -> the scan's last position */
static __attribute__((noinline)) float wt_read(const int8_t *ta, float ff, float pos, float ps, float g, float *x, int n)
{
    const int8_t *tb = ta + WT_FRAME;
#define WT_READ(i)                                                                    \
    {                                                                                 \
        float s = x[i] * (float)WT_FRAME, fa, a, b;                                   \
        int k = (int)s, j;                                                            \
        fa = s - (float)k;                                                            \
        j = (k + 1) & (WT_FRAME - 1);                                                 \
        k &= WT_FRAME - 1;                                                            \
        a = (float)(ta[j] - ta[k]) * fa;                                              \
        b = (float)(tb[j] - tb[k]) * fa;                                              \
        a = (float)ta[k] + a;                                                         \
        b = (float)tb[k] + b;                                                         \
        pos += ps;                                                                    \
        x[i] = (a + (b - a) * (pos - ff)) * g;                                        \
    }
    for (; n >= 2; n -= 2, x += 2) {             /* (the two frames side by side: a float's result is not ready the next
                                                  * cycle) */
        WT_READ(0)
        WT_READ(1)
    }
    if (n > 0)
        WT_READ(0)
#undef WT_READ
    return pos;
}
/* the scan, in runs that stay in one frame, a still one (ps 0) the call whole. A moving run's positions lie between its
 * first, taken here as its samples take it, and its last, estimated and WT_EDGE inside the frame (a run's rounding is under
 * 64 x 2^-20). A run that would leave the frame is halved; one sample alone is clamped to the table's ends */
#define WT_EDGE 1e-4f
static inline float wt_scan(const int8_t *t0, float pos, float ps, float g, float *x, int m)
{
    while (m > 0) {
        const float at = fm_clampf(pos + ps, 0.0f, (float)(WT_NFRAME - 1));
        float ff;
        int f = (int)at, n = m;
        f = f > WT_NFRAME - 2 ? WT_NFRAME - 2 : f;
        ff = (float)f;
        while (n > 1 && ps != 0.0f) {
            const float end = pos + ps * (float)n - ff;
            if (end > WT_EDGE && end < 1.0f - WT_EDGE)
                break;
            n >>= 1;
        }
        pos = wt_read(t0 + f * WT_FRAME, ff, n > 1 ? pos : at, n > 1 ? ps : 0.0f, g, x, n);
        x += n;
        m -= n;
    }
    return pos;
}

/* :524-629 — the oscillator: a frame crossfade (scan) through one of nine tables, bend bending the phase about the
 * warp point, ripple phase-modulating it by a second oscillator */
WT_INLINE void wt_run(wt_t *z, const float *ex, float *xl, int m)
{
    const int8_t *t0 = z->wt;                    /* the chunk's latch (wt_prep), the only read of the tables' base */
    float g0 = z->o[2], s0 = z->o[4], g;
    int i, ramp;
    if (!t0) {                                   /* no tables latched (no region): silence for this sub-block. Not a
                                                  * fallback: a note's chunk (wt_sync, then wt_prep) always runs before
                                                  * its first run, and wt_sync's cold case, which zeroes the block and
                                                  * this latch with it, sits right before wt_prep re-latching it; a
                                                  * pending note that eng_run's own wt_sync meets would need a run
                                                  * with no chunk first, which synth.c's cadence rules out */
        for (i = 0; i < m; i++)
            xl[i] = 0.0f;
        return;
    }
    t0 += (int)ex[1] * (WT_NFRAME * WT_FRAME);
    if (ex[4] == 0.5f)                           /* (straight: bending there gives the phase back, to the bit) */
        z->o[0] = wt_phase(z->o[0], ex[0], xl, m);
    else
        z->o[0] = wt_bent(z->o[0], ex[0], ex[4], xl, m);
    if (ex[5] > 0.0f) {
        wt_ripple(z->o[1], ex[5], ex[6], xl, m);
        z->o[1] = wt_wrap1(z->o[1] + (float)m * ex[5]);   /* (the ripple's phase, moved on once a call) */
    }
    ramp = g0 + s0 != g0;                        /* (a table's change ramps its gain; the ramp's last steps round to nothing) */
    g = ramp ? 1.0f : g0 * (1.0f / 128.0f);
    z->o[9] = wt_scan(t0, z->o[9], z->o[10], g, xl, m);   /* (at rest: where the knob put it, wt_chunk, the step 0) */
    if (ramp)
        for (i = 0; i < m; i++) {
            xl[i] *= g0 * (1.0f / 128.0f);
            g0 += s0;
        }
    z->o[2] = (s0 < 0.0f && g0 < 1e-6f) || g0 < 0.0f ? 0.0f : g0;   /* (a gain going out: 0 exactly at its end) */
}

/* the Sub page's coefficients, the fork's voice_chunk branch (:2956-2966) lifted whole — not a fifth adaptation of the
 * kernel: the filter's times are made once from their bytes, and ex[13] / ex[14] are what they were made from, so a
 * note (whose cold case unmakes them) rebuilds them at its first chunk. x: the track's TP_X1..TP_X4 */
WT_INLINE void wt_sub(float *ex, const float x[4])
{
    float at = x[1], dc = x[2];
    ex[10] = x[0] * (1.0f / 127.0f) * (x[3] != 0.0f ? -1.0f : 1.0f);
    if (at != ex[13]) {
        ex[13] = at;
        ex[11] = at != 0.0f ? WT_CHUNK_S / wt_env_seconds(at * (1.0f / 127.0f)) : 2.0f;   /* (0: at once) */
    }
    if (dc != ex[14]) {
        ex[14] = dc;
        ex[12] = qm_decay(6.9f * WT_CHUNK_S / wt_env_seconds(dc * (1.0f / 127.0f)));   /* (1 - k kept) */
    }
}
