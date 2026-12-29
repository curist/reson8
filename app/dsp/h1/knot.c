/* SPDX-License-Identifier: MIT */
/* h1 - KNOT: bells and pure tones, added up from sine partials that each die away at their own
 * rate.
 *
 *   K1 BLOOM   the upper partials
 *   K2 RING    how long it rings
 *   K3 TWIST   the partials stretch out of tune
 *   K4 WARP    the partials bend each other
 *
 * The sound half of h1 c7734d9 core/inst_knot.c (the picture, the harmonograph, is not ported, nor its lines in the
 * comment above). Copyright (c) 2026 Jake Handy; MIT, app/dsp/h1/LICENSE. Adapted (docs/upstream/SYNC.md,
 * "h1"): the file-scope N is knot_par_t, the caller's, through `par`; Voice, Blk, CTRL and NALGO are h1_voice_t,
 * h1_blk_t, H1_CTRL and H1_NALGO; the InstDef is an h1_inst_t. And with no WARP its five sines are rotations, each set
 * from its phase once a call (the 80 % line's rung 2; the reference carries it: tests/host/h1_ref/patches/
 * knot-rotate.patch). block makes all that the knobs and the algorithm make alone, when one of them moved
 * (h1_blk_t.moved; h1 makes it every call, TWIST's, BLOOM's and WARP's in render). */
#include "h1_dsp.h"

/* ---- sound ------------------------------------------------------------------------------ */
#define NPART 4
typedef struct KAlgo {
    f32 rat[NPART], amp[NPART];
    f32 dec;                                     /* how long it rings, against the knob */
    f32 hi;                                      /* how much faster the upper partials die */
    f32 oct;                                     /* octaves up or down */
    f32 swell;                                   /* partials that arrive late (the gong) */
    f32 e1, e2;                                  /* the two petals the picture draws */
} KAlgo;

static const KAlgo KA[H1_NALGO] = {
    {{2.0f, 3.0f, 4.0f, 5.0f}, {0.5f, 0.28f, 0.14f, 0.08f}, 1.0f, 0.5f, 0, 0, 2.0f, 3.0f},                /* PURE */
    {{1.183f, 1.506f, 2.0f, 2.662f}, {0.45f, 0.5f, 0.6f, 0.35f}, 1.3f, 0.35f, 0, 0, 2.0f, 2.662f},        /* BELL */
    {{2.756f, 5.404f, 8.933f, 13.34f}, {0.6f, 0.4f, 0.25f, 0.12f}, 0.7f, 1.3f, 0, 0, 2.756f, 5.404f},     /* GLASS */
    {{2.0f, 3.0f, 4.0f, 6.0f}, {0.6f, 0.5f, 0.4f, 0.3f}, 40.0f, 0.0f, 0, 0, 3.0f, 4.0f},                  /* ORGAN */
    {{1.34f, 1.72f, 2.25f, 2.91f}, {0.6f, 0.55f, 0.5f, 0.4f}, 2.2f, 0.15f, -1, 1.0f, 1.34f, 2.25f},       /* GONG */
    {{4.0f, 6.27f, 10.0f, 17.5f}, {0.4f, 0.3f, 0.16f, 0.08f}, 0.45f, 2.2f, 1, 0, 4.0f, 6.0f},             /* BOX */
    {{2.0f, 3.01f, 4.17f, 5.43f}, {0.55f, 0.6f, 0.45f, 0.3f}, 1.6f, 0.4f, 0, 0, 3.01f, 5.43f},            /* CHIME */
    {{0.5f, 1.004f, 1.498f, 2.007f}, {0.7f, 0.6f, 0.3f, 0.2f}, 3.0f, 0.1f, -1, 0.4f, 0.5f, 1.498f},       /* VOID */
};

typedef struct {                                 /* made of the algorithm and the knobs alone */
    f32 rat[NPART];                              /* TWIST: each partial's ratio to the note */
    f32 lev[NPART];                              /* BLOOM: each partial's level at the strike */
    f32 hit;                                     /* and the strike's */
    f32 warp;                                    /* WARP: turns of the partials' bend at the first; 0 none */
    f32 kd[NPART + 1];                           /* RING: per-block decay of the fundamental and each partial */
} knot_par_t;
_Static_assert(sizeof(knot_par_t) <= H1_PAR_MAX, "KNOT's parameters must fit a voice's par");

static void knot_block(void *par, const h1_blk_t *b)
{
    knot_par_t *N = par;
    const KAlgo *a = &KA[b->algo];
    f32 tau, rate, stretch;
    int i;
    if (!b->moved)
        return;
    tau = 0.18f * qm_exp2_fine(b->k[1] * 5.2f) * a->dec;
    rate = b->sr / (f32)H1_CTRL;
    stretch = b->k[2] * b->k[2];
    N->hit = 0.3f + b->k[0];
    N->warp = b->k[3] * b->k[3] * 0.5f;
    N->kd[0] = 1.0f - onepole_k(tau, rate);
    for (i = 0; i < NPART; i++) {
        f32 r = a->rat[i];
        N->rat[i] = r * (1.0f + stretch * 0.06f * (r - 1.0f) * (i & 1 ? 1.0f : -0.6f));   /* TWIST pulls them apart */
        N->lev[i] = a->amp[i] * (0.15f + 1.1f * b->k[0]);
        N->kd[i + 1] = 1.0f - onepole_k(tau / (1.0f + a->hi * (f32)(i + 1)), rate);
    }
}

static void knot_note(h1_voice_t *v, const void *par, const h1_blk_t *b)
{
    int i;
    (void)par;
    (void)b;
    if (!v->u[0]) v->u[0] = 0x6B4E07A1u + v->idx * 5381u;
    for (i = 0; i <= NPART; i++)
        v->s[i] = 1.0f;                          /* the partials' levels */
    v->s[5] = 1.0f;                              /* the strike */
    if (v->env < 0.001f)
        for (i = 0; i < 6; i++)
            v->ph[i] = 0.0f;
}

/* What a partial starts a call with: its step a sample, and its level. A partial near half the rate fades out, as a
 * glide or TWIST takes it there, instead of being cut off between one block and the next (a click). */
static inline __attribute__((always_inline)) f32 knot_step(const knot_par_t *N, f32 f, int j)
{
    return minf(f * N->rat[j], 0.45f);
}
static inline __attribute__((always_inline))
f32 knot_level(const h1_voice_t *v, const knot_par_t *N, const KAlgo *a, f32 d, int j)
{
    f32 amp = N->lev[j] * v->s[j + 1] * sat((0.42f - d) * 25.0f);
    if (a->swell > 0.0f)
        amp *= lerpf(1.0f, sat(v->age * 1.4f) * (1.0f + (f32)j * 0.3f), a->swell);
    return amp;
}

/* The sum's end where the note still has its strike (a decaying prefix of the note, never a sample here and there):
 * the noise, then the scale. -> the strike as the call leaves it */
static inline __attribute__((always_inline)) f32 knot_strike(h1_voice_t *v, f32 strike, f32 hit, f32 *restrict out)
{
    uint32_t u = v->u[0];
    int i = 0, k;
    for (; i < H1_CTRL && strike > 0.0021f; i += 4)      /* (0.993^3 of it is still past 0.002: four samples a turn) */
        for (k = i; k < i + 4; k++) {
            out[k] = (out[k] + strike * 0.35f * hit * noise_s(&u)) * 0.6f;
            strike *= 0.993f;
        }
    for (; i < H1_CTRL; i++) {                           /* (the strike's last samples, and what the call has after) */
        f32 x = out[i];
        if (strike > 0.002f) {
            x += strike * 0.35f * hit * noise_s(&u);
            strike *= 0.993f;
        }
        out[i] = x * 0.6f;
    }
    v->u[0] = u;
    return strike;
}

/* WARP: the fundamental bends the others, all five in one loop (cut like the plain sines below, the bend stored and
 * loaded for each partial cost more than the reloads it saved). A function of its own, so the plain sines' registers do
 * not depend on it */
static __attribute__((noinline))
void knot_warped(h1_voice_t *v, const knot_par_t *N, const KAlgo *a, f32 f, f32 *restrict out)
{
    f32 d[NPART], amp[NPART], g0 = v->s[0], strike = v->s[5];
    const f32 warp = N->warp;
    int i, j;
    for (j = 0; j < NPART; j++) {
        d[j] = knot_step(N, f, j);
        amp[j] = knot_level(v, N, a, d[j], j);
    }
    for (i = 0; i < H1_CTRL; i++) {
        f32 x0 = tsin(v->ph[0]), pm = x0 * warp, x = x0 * g0;
        for (j = 0; j < NPART; j++) {
            x += amp[j] * tsin(v->ph[j + 1] + pm * (f32)(j + 1));
            v->ph[j + 1] += d[j];
            if (v->ph[j + 1] >= 1.0f) v->ph[j + 1] -= 1.0f;
        }
        if (strike > 0.002f) {
            x += strike * 0.35f * N->hit * noise_s(&v->u[0]);
            strike *= 0.993f;
        }
        v->ph[0] += f;
        if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
        out[i] = x * 0.6f;
    }
    v->s[5] = strike;
}

/* A partial a pass, each a rotation from its phase for the call, its phase moved on once after it; the start and the
 * step from h1's accurate sin_turns, so the pitch is exact. The passes run in h1's order of the sum. A partial's five
 * values, the scale and four samples of temporaries are what the sixteen registers hold; all five partials at once
 * reloaded 36 values a sample. */
#define KNOT_TICK(s, c, rs, rc, g, y) do { \
        f32 a_ = (s) * (rc), b_ = (s) * (rs); \
        (y) = (g) * (s); \
        (s) = a_ + (c) * (rs); \
        (c) = (c) * (rc) - b_; \
    } while (0)

/* h1's block is always H1_CTRL frames (h1_eng.h; tests/host/h1_render_n_test.py checks every call), so the loops take
 * the constant */
static void knot_render(h1_voice_t *v, const void *par, const h1_blk_t *b, f32 *restrict out, int n)
{
    const knot_par_t *N = par;
    const KAlgo *a = &KA[b->algo];
    const f32 f = mtof(v->pitch + b->bend + 12.0f * a->oct) * b->isr;
    int i, j, k;
    if (N->warp != 0.0f)
        knot_warped(v, N, a, f, out);
    else {                                       /* (KNOT's default: five plain sines) */
        const int hit = v->s[5] > 0.002f;        /* (the noise goes in before the scale) */
        f32 s, c, rs, rc, g = v->s[0], y;
        sincos_turns(v->ph[0], &s, &c);
        sincos_turns(f, &rs, &rc);
        for (i = 0; i < H1_CTRL; i += 4)
            for (k = i; k < i + 4; k++) {
                KNOT_TICK(s, c, rs, rc, g, y);
                out[k] = 0.0f + y;               /* (h1's sum starts at 0: never -0) */
            }
        v->ph[0] = fractf(v->ph[0] + f * (f32)n);
#pragma clang loop unroll(disable)
        for (j = 0; j < NPART; j++) {            /* (one copy of the loop, the scale 1 until the sum is whole) */
            const f32 d = knot_step(N, f, j), scale = j == NPART - 1 && !hit ? 0.6f : 1.0f;
            g = knot_level(v, N, a, d, j);
            sincos_turns(v->ph[j + 1], &s, &c);
            sincos_turns(d, &rs, &rc);
            for (i = 0; i < H1_CTRL; i += 4)
                for (k = i; k < i + 4; k++) {
                    KNOT_TICK(s, c, rs, rc, g, y);
                    out[k] = (out[k] + y) * scale;
                }
            v->ph[j + 1] = fractf(v->ph[j + 1] + d * (f32)n);
        }
        if (hit)
            v->s[5] = knot_strike(v, v->s[5], N->hit, out);
    }
#pragma clang loop unroll(disable)
    for (j = 0; j <= NPART; j++)                 /* each partial rings down at its own rate */
        v->s[j] *= N->kd[j];
}

static const uint8_t KNOT_HIDX[8] = {0, 1, 2, 3, 4, 5, 6, 7};   /* (X2's eight: h1's own, in its order) */
/* (h1 core/synth.c:36, KNOT's row) */
static const f32 KNOT_GAIN[8] = {1.000f, 0.891f, 1.000f, 0.668f, 0.841f, 1.259f, 0.841f, 0.841f};

NAMES_H(KNOT_ALGO, 8, "pure", "bell", "glass", "organ", "gong", "box", "chime", "void");
const h1_inst_t h1_knot = {
    NM(knot),
    {NM(bloom), NM(ring), NM(twist), NM(warp)},
    KNOT_ALGO, 0,
    8, {35, 60, 12, 0}, KNOT_HIDX,
    0.27f, KNOT_GAIN,
    sizeof(knot_par_t), -1, -1, -1,
    0.0f,
    0, 0, 0,
    knot_block, knot_note, knot_render,
};
