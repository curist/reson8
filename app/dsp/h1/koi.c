/* SPDX-License-Identifier: MIT */
/* The sound half of h1 c7734d9 core/inst_koi.c. Copyright (c) 2026 Jake Handy; MIT, app/dsp/h1/LICENSE.
 * The picture is not ported. The caller owns the parameters (h1's K). SINK's water, h1's koi_post (two one-pole
 * low-passes in series on the instrument's sum), runs inside each voice, on its own SINK, with its state in the voice
 * (s[11], s[12]): the filter is linear, so the voices filtered apart and summed are h1's sum filtered, provided each
 * starts from zero on a cold note (its share of the sum was zero before) — koi_note zeroes it there, and a warm
 * retrigger keeps it; it sits before our amp envelope, where h1's is after its own. render is h1's set-up (what only
 * the knobs move worked out by koi_block when they move), then h1's loop as one pass a partial over the block, each
 * with its state in locals (the spec's §7.4, and its sum in h1's order), but none for a partial whose level is 0 (its
 * phase still moves on). Every sample is h1's render and post (2026-12-09-h1-koi.md), but for partials under
 * KOI_QUIET, silent here.
 */
#include "h1_dsp.h"

/* the algorithms by h1's own numbers (X2's positions, the gate's and algo_gain's index) */
enum { KOI_PAN, KOI_TONGUE, KOI_KALIMBA, KOI_MARIMBA, KOI_DROPS, KOI_GAMELAN, KOI_BOWL, KOI_RAIN };

typedef struct {
    f32 r[4];                    /* where the partials sit */
    f32 a[4];                    /* how loud */
    f32 d[4];                    /* seconds each takes to die, at middle C with LINGER half way */
    f32 strike;                  /* the knock of the mallet itself */
    f32 beat;                    /* Hz of beating it has even with RIPPLE at nothing */
} koi_algo_t;
static const koi_algo_t KA[8] = {
    /* PAN     */ {{1.0f, 2.0f, 3.0f, 5.04f}, {1.0f, 0.5f, 0.32f, 0.07f}, {1.5f, 1.0f, 0.7f, 0.12f}, 0.5f, 0.0f},
    /* TONGUE  */ {{1.0f, 2.0f, 3.01f, 6.3f}, {1.0f, 0.22f, 0.1f, 0.05f}, {3.2f, 1.8f, 0.9f, 0.25f}, 0.25f, 0.4f},
    /* KALIMBA */ {{1.0f, 2.0f, 5.8f, 12.3f}, {1.0f, 0.12f, 0.3f, 0.1f}, {1.1f, 0.5f, 0.09f, 0.03f}, 0.6f, 0.0f},
    /* MARIMBA */ {{1.0f, 3.98f, 9.9f, 2.0f}, {1.0f, 0.32f, 0.1f, 0.04f}, {0.55f, 0.13f, 0.045f, 0.3f}, 0.7f, 0.0f},
    /* DROPS   */ {{1.0f, 2.0f, 3.2f, 4.7f}, {1.0f, 0.15f, 0.06f, 0.0f}, {0.3f, 0.12f, 0.06f, 0.05f}, 0.08f, 0.0f},
    /* GAMELAN */ {{1.0f, 2.76f, 5.4f, 8.93f}, {1.0f, 0.5f, 0.28f, 0.14f}, {2.4f, 1.5f, 0.7f, 0.3f}, 0.6f, 2.2f},
    /* BOWL    */ {{1.0f, 2.71f, 5.15f, 8.4f}, {1.0f, 0.55f, 0.26f, 0.1f}, {7.0f, 5.0f, 2.6f, 1.2f}, 0.15f, 0.7f},
    /* RAIN    */ {{1.0f, 3.0f, 6.2f, 10.1f}, {1.0f, 0.3f, 0.14f, 0.05f}, {0.35f, 0.16f, 0.07f, 0.03f}, 0.4f, 0.0f},
};

typedef struct {
    /* render's set-up that only MALLET, RIPPLE, LINGER and the algorithm move */
    f32 lev[4];                  /* the partials' levels at the strike */
    f32 strike, nk, hk, da;      /* the knock: its level, its noise's low-pass and its fall; the attack's step */
    f32 rd, inv, beat;           /* the second bar's share, 1 over both bars', and the Hz it is off by */
    f32 lmul;                    /* LINGER */
    f32 kc;                      /* and SINK's: the water's coefficient (five divides and two exp2fx in all) */
} koi_par_t;

/* A partial below this is taken as silent and costs no pass: -100 dB of a full strike's first partial. The high ones of
 * KALIMBA and MARIMBA are there long before the note ends. Its decay and phase move on. (RESON-8's: h1 plays it out) */
#define KOI_QUIET 1e-5f

_Static_assert(sizeof(koi_par_t) <= H1_PAR_MAX, "KOI's parameters must fit the voice");

/* h1's block, and the part of h1's render set-up that only the knobs and the algorithm move, worked out when one of
 * them does (h1_blk_t.moved). SINK's own part, the water's coefficient, apart: a lock on SINK moves it alone, and every
 * voice still ringing glides to the lock, a new SINK each chunk for ~28 chunks (synth.c E_GLIDE) -- rainy_sunday's
 * kalimba locks it on almost every note -- so it costs those blocks two exp2fx and two divides, not the whole set-up's
 * three and five */
static void koi_block(void *par, const h1_blk_t *b)
{
    koi_par_t *D = par;
    if (b->moved & 7) {
        const koi_algo_t *a = &KA[b->algo];
        const f32 m = b->k[0], ripple = b->k[1], soft = 1.0f - m;
        const f32 atk = 0.007f * soft * soft + (b->algo == KOI_DROPS ? 0.004f : 0.0f)
                        + (b->algo == KOI_BOWL ? 0.012f : 0.0f);
        D->lev[0] = a->a[0];
        D->lev[1] = a->a[1] * (0.35f + 1.3f * m);
        D->lev[2] = a->a[2] * (0.12f + 1.8f * m);
        D->lev[3] = a->a[3] * (0.05f + 2.2f * m);
        D->strike = a->strike * (0.12f + 1.5f * m * m);
        D->nk = 0.06f + 0.7f * m;
        D->hk = 1.0f - b->isr / (0.003f + 0.012f * soft);
        D->da = atk > 0.0f ? b->isr / atk : 1.0f;
        D->rd = minf(0.85f, a->beat > 0.0f ? 0.3f + ripple : ripple * 1.5f);
        D->inv = 1.0f / (1.0f + D->rd * 0.6f);
        D->beat = a->beat + ripple * (0.5f + 6.0f * ripple);
        D->lmul = qm_exp2_fine((b->k[2] - 0.5f) * 4.0f);
    }
    if (b->moved & 8)                            /* (h1's koi_post: SINK's water, its coefficient) */
        D->kc = onepole_k(1.0f / (H1_TAU * (16000.0f * qm_exp2_fine(-b->k[3] * 4.6f))), b->sr);
}

static void koi_note(h1_voice_t *v, const void *par, const h1_blk_t *b)
{
    int i;
    (void)par;
    (void)b;
    if (!v->u[0]) v->u[0] = 0x0C01F157u + v->idx * 7919u;
    if (v->env < 0.001f) {
        for (i = 0; i < 6; i++)
            v->ph[i] = 0.0f;
        v->s[11] = v->s[12] = 0.0f;              /* SINK's water from still: this voice's share of the sum was 0 */
    }
    for (i = 0; i < 4; i++)
        v->s[i] = 1.0f;                          /* every partial struck at once */
    v->s[4] = 1.0f;                              /* the knock */
    v->s[5] = 1.0f;                              /* DROPS: how far below the note it still is */
    v->s[6] = 0.1f + 0.3f * rng_f(&v->u[0]);     /* RAIN: until the next drop */
    v->s[7] = 0.0f;
    v->s[8] = 1.0f;
    v->s[9] = 0.0f;                              /* the soft mallet's way in */
}

/* The partials as phasors (the cheap-maths spec's §5.4, h1's reference patched alike: patches/koi-phasor.patch): each
 * render call takes a partial's phasor from its phase p, in turns, and its step d -- s = sin p, c = cos(p - d/2), the
 * coupled form's pair, and e = 2 sin(d/2) its rate -- and a sample is s, then c -= e s; s += e c (two multiplies and
 * two adds, no polynomial, no wrap). The phase moves on once a call, p + n d wrapped below 1, so a call starts from
 * the true phase and the step can change at every call (the pitch's glides and bends) with nothing carried over
 * (the device: two copex, qmath.h) */
static inline __attribute__((always_inline)) void koi_rot(f32 p, f32 d, f32 *s, f32 *c, f32 *e)
{
#ifdef __PI32V2__
    qm_cx_rot(p, d, s, c, e);
#else
    *s = sin_turns(p);
    *c = sin_turns(p + 0.25f - 0.5f * d);
    *e = 2.0f * sin_turns(0.5f * d);
#endif
}

static inline f32 koi_on(f32 p, int n, f32 d) { return fractf(p + (f32)n * d); }

/* The loop, one pass a partial, H1_CTRL samples always (h1_eng.h) and two or four of them a turn: h1's sample is
 * ((((bar + p1) + p2) + p3) + knock), so the bar's pass writes out[] and each partial's pass adds its term to it in
 * h1's order, the last pass adding the knock and running h1's koi_post (kc its coefficient) — the same operations in
 * the same order as h1's one loop, each pass with its few values in registers (the one loop spilled a third of them
 * every sample). The phases move on after the passes, render's.
 *
 * A silent partial's pass is left out: its level is 0, so its every term is a zero, and leaving out a zero is exact but
 * for the sum's sign when all of it is 0. That sign ends in koi_water: the knock's term, if it is not 0, hides it, and
 * else y is a zero whose sign w0 += (y - w0) kc does not keep (a w0 of +0 or -0 becomes +0 from either zero, any other
 * w0 subtracts the same). */
static inline __attribute__((always_inline))
void koi_bar(f32 *restrict out, f32 p0, f32 p4, f32 g0, f32 d0, f32 d4, f32 rd, f32 inv)
{
    f32 s0, c0, e0, s4, c4, e4;
    koi_rot(p0, d0, &s0, &c0, &e0);
    koi_rot(p4, d4, &s4, &c4, &e4);
    for (int i = 0; i < H1_CTRL; i += 2)
        for (int k = i; k < i + 2; k++) {
            out[k] = g0 * (s0 + rd * s4) * inv;
            c0 -= e0 * s0; s0 += e0 * c0;
            c4 -= e4 * s4; s4 += e4 * c4;
        }
}

static inline __attribute__((always_inline)) void koi_partial(f32 *restrict out, f32 p, f32 g, f32 d)
{
    f32 s, c, e;
    koi_rot(p, d, &s, &c, &e);
    for (int i = 0; i < H1_CTRL; i += 4)
        for (int k = i; k < i + 4; k++) {
            out[k] = out[k] + g * s;
            c -= e * s; s += e * c;
        }
}

/* the knock, the sample and the water. done: the attack is over (att is 1 all block: it is clamped there and only
 * grows), so the sample is x * trim, h1's (x * trim) * 1.0f being exact, and att stays. rain: the drop's amp is read;
 * outside RAIN amp is 1.0f (render sets s[8] so), and the same exactness leaves it out. */
static inline __attribute__((always_inline))
void koi_water(h1_voice_t *v, f32 *restrict out, int done, int rain, f32 strike, f32 nk, f32 hk, f32 da,
               f32 trim, f32 amp, f32 kc)
{
    f32 hit = v->s[4], att = v->s[9], nlp = v->s[10], w0 = v->s[11], w1 = v->s[12];
    uint32_t u = v->u[0];
    for (int i = 0; i < H1_CTRL; i++) {
        f32 x, y;
        nlp += (noise_s(&u) - nlp) * nk;
        x = out[i] + nlp * hit * strike;
        y = done ? (rain ? x * trim * amp : x * trim) : x * trim * att * amp;
        w0 += (y - w0) * kc; w1 += (w0 - w1) * kc;   /* SINK: heard through the water */
        out[i] = w1;
        hit *= hk;
        if (!done) { att += da; if (att > 1.0f) att = 1.0f; }
    }
    v->s[4] = hit;
    v->s[9] = att;
    v->s[10] = nlp;
    v->s[11] = w0;
    v->s[12] = w1;
    v->u[0] = u;
}

static void koi_render(h1_voice_t *v, const void *par, const h1_blk_t *b, f32 *restrict out, int n)
{
    const koi_par_t *D = par;
    const koi_algo_t *a = &KA[b->algo];
    f32 dt = (f32)n * b->isr, pitch = v->pitch + b->bend, ks, f, d0, d[5], g[4], amp;
    const f32 sink = b->k[3], rd = D->rd, strike = D->strike, nk = D->nk, hk = D->hk, da = D->da, kc = D->kc;
    int algo = b->algo, k;
    f32 trim = algo == KOI_DROPS ? 0.8f : (algo == KOI_RAIN || algo == KOI_MARIMBA ? 0.68f : 0.55f);

    if (algo == KOI_RAIN) {                      /* RAIN: while you hold it, it keeps landing, here and octaves up */
        if (v->gate) {
            v->s[6] -= dt;
            if (v->s[6] <= 0.0f) {
                static const f32 UP[6] = {0.0f, 12.0f, 12.0f, 24.0f, 19.0f, 0.0f};
                v->s[7] = UP[(rng_next(&v->u[0]) >> 8) % 6u];
                v->s[8] = 0.3f + 0.7f * rng_f(&v->u[0]);
                for (k = 0; k < 4; k++) v->s[k] = 1.0f;
                v->s[4] = 1.0f;
                v->s[6] = 0.05f + rng_f(&v->u[0]) * (0.55f - 0.42f * b->k[1]);
            }
        }
    } else {
        v->s[7] = 0.0f;
        v->s[8] = 1.0f;
    }
    amp = v->s[8];
    pitch += v->s[7];
    pitch -= sink * sink * 5.0f * (1.0f - qm_exp2_fine(-v->age * 4.0f));  /* SINK: the note bends as it goes under */
    if (algo == KOI_DROPS) {                     /* DROPS: it comes up to the note from below, fast */
        pitch -= 15.0f * v->s[5];
        v->s[5] *= qm_decay(dt * (1.0f / 0.028f));
    }
    ks = clampf(qm_exp2_fine((60.0f - pitch) * (1.0f / 30.0f)), 0.35f, 2.2f);       /* low bars ring longer */
    f = mtof(pitch);
    d0 = minf(f * b->isr, 0.45f);
    for (k = 0; k < 4; k++) {
        d[k] = d0 * a->r[k];
        g[k] = D->lev[k] * v->s[k];
        if (d[k] > 0.42f) { d[k] = 0.0f; g[k] = 0.0f; }                          /* too high to be a pitch any more */
        if (g[k] < KOI_QUIET) g[k] = 0.0f;
    }
    /* RIPPLE: a second bar a few cycles a second away from the first */
    d[4] = d0 + D->beat * b->isr;

    d[0] = d0;                                   /* (the first bar is never too high to turn) */
    if (rd == 0.0f || g[0] == 0.0f) {            /* no second bar (its term 0, inv 1), or neither: the first is a partial
                                                  * as the others are, on a sum from 0 */
        for (k = 0; k < H1_CTRL; k += 4)
            out[k] = out[k + 1] = out[k + 2] = out[k + 3] = 0.0f;
        k = 0;
    } else {
        koi_bar(out, v->ph[0], v->ph[4], g[0], d0, d[4], rd, D->inv);
        k = 1;
    }
    /* Level 0: too high or died away (above), or DROPS's fourth (a[3] 0) */
#pragma clang loop unroll(disable)           /* (one copy of the pass) */
    for (; k < 4; k++)
        if (g[k] != 0.0f)
            koi_partial(out, v->ph[k], g[k], d[k]);
#pragma clang loop unroll(disable)
    for (k = 0; k < 5; k++)
        v->ph[k] = koi_on(v->ph[k], n, d[k]);
    if (v->s[9] < 1.0f)                          /* the attack's blocks: the first few ms of a note */
        koi_water(v, out, 0, 1, strike, nk, hk, da, trim, amp, kc);
    else if (algo == KOI_RAIN)
        koi_water(v, out, 1, 1, strike, nk, hk, da, trim, amp, kc);
    else
        koi_water(v, out, 1, 0, strike, nk, hk, da, trim, amp, kc);
    for (k = 0; k < 4; k++)
        v->s[k] *= qm_decay(dt / (a->d[k] * D->lmul * ks));
}

static const uint8_t KOI_HIDX[H1_NALGO] = {0, 1, 2, 3, 4, 5, 6, 7};
static const f32 KOI_GAIN[H1_NALGO] = {1.000f, 1.000f, 1.189f, 1.189f, 1.122f, 1.000f, 0.750f, 1.259f, 0.000f};

NAMES_H(KOI_ALGO, 8, "pan", "tongue", "kalimba", "marimba", "drops", "gamelan", "bowl", "rain");
const h1_inst_t h1_koi = {
    NM(koi),
    {NM(mallet), NM(ripple), NM(linger), NM(sink)},
    KOI_ALGO, 0,
    8, {50, 30, 50, 8}, KOI_HIDX,
    0.3f, KOI_GAIN,
    sizeof(koi_par_t), -1, -1, -1,
    0.0f,
    0, 0, 0,
    koi_block, koi_note, koi_render,
};
