/* SPDX-License-Identifier: MIT */
/* The sound half of h1 c7734d9 core/inst_orbit.c: ORBIT, synths from a long way out. Slow strings, a pulsar's ticking filter,
 * tuned dust, radio from a dead probe, an endless riser, a hole. Copyright (c) 2026 Jake Handy; MIT, app/dsp/h1/LICENSE.
 * The picture is not ported.
 * The adaptations (docs/upstream/SYNC.md, the h1 round):
 * - h1's file-scope O is the caller's orbit_par_t: what the knobs alone make is made when one moved (h1_blk_t.moved),
 *   what the clocks and the note make once a block in orbit_setup.
 * - its file-scope spin_ph and rise_ph are the track's clocks 0 and 1: orbit_clock moves them, orbit_seed copies them into a
 *   voice at its note, and orbit_block moves the copies on.
 * - h1's ORDER, which put the knob's algorithms in another order than the code's, is gone: the code has the knob's.
 * - the filters stay in the voice: SWEEP's moves with SPIN and with each voice's own tick, NEBULA's are at the note's pitch.
 * - WARP's lowest saw moves on by its own step: h1's phase fell under 0 at a turn's end (h1_ref/patches/orbit-riser.patch).
 * - h1's per-sample switch is a pass for each source (the saws, the pulses, the plain sine and NEBULA's wind are h1.c's, shared
 *   with HAUNT and the others), one for the filter and one for the glitter.
 * - every phase is moved on once a block, p + 32 d, and wrapped then; only the saws and the pulses wrap a sample at a time. The
 *   gains are one coefficient a source, the filter is its two states mixed (H1_BP), RADIO's band keeps its state where the
 *   others' filter does, and on the device the glitter's two sines are one copex (tsin_two_three). The same change is applied
 *   to the gate's reference (tests/host/h1_ref/patches/orbit-turns.patch): a rounding's size (tests/host/h1_drift.sh).
 * Every sample is the reference's (tests/host/h1_match.sh). */
#include "h1_dsp.h"

/* the algorithms in the knob's order (X2's positions, the gate's and algo_gain's index) */
enum { ORBIT_NEBULA, ORBIT_DRIFT, ORBIT_PULSAR, ORBIT_COMET, ORBIT_QUASAR, ORBIT_RADIO, ORBIT_WARP, ORBIT_HOLE };

typedef struct {
    f32 spin_ph, rise_ph;                        /* the clocks' copies */
    f32 rate, cut;                               /* SPIN's turns a second, SWEEP's cutoff: the knobs' alone */
} orbit_par_t;
_Static_assert(sizeof(orbit_par_t) <= H1_PAR_MAX, "ORBIT's parameters must fit the voice");

static inline f32 orbit_rate(f32 spin) { return 0.07f * qm_exp2_fine(spin * 6.2f); }      /* 0.07 .. 5 Hz */
static inline f32 orbit_turn(f32 ph, f32 rate, f32 dt) { return fractf(ph + rate * dt); }
static inline f32 orbit_rise(f32 ph, f32 spin, f32 dt) { return orbit_turn(ph, 0.03f + 0.25f * spin, dt); }

static void orbit_clock(f32 clk[H1_NCLK], const f32 k[4], f32 dt, f32 bpm)
{
    (void)bpm;
    clk[0] = orbit_turn(clk[0], orbit_rate(k[1]), dt);
    clk[1] = orbit_rise(clk[1], k[1], dt);
}

static void orbit_seed(void *par, const f32 clk[H1_NCLK], f32 last)
{
    orbit_par_t *D = par;
    (void)last;
    D->spin_ph = clk[0];
    D->rise_ph = clk[1];
}

static void orbit_block(void *par, const h1_blk_t *b)
{
    orbit_par_t *D = par;
    if (b->moved) {
        D->rate = orbit_rate(b->k[1]);
        D->cut = 110.0f * qm_exp2_fine(b->k[0] * 6.6f);
    }
    D->spin_ph = orbit_turn(D->spin_ph, D->rate, b->step);
    D->rise_ph = orbit_rise(D->rise_ph, b->k[1], b->step);
}

static void orbit_note(h1_voice_t *v, const void *par, const h1_blk_t *b)
{
    (void)par;
    (void)b;
    h1_fresh(v, 0x0B170001u, 0.29f);
    if (v->env < 0.001f)
        v->ph[4] *= 0.5f;                        /* (the glitter's phase is kept in turns of two: orbit_glitter) */
    v->s[5] = 0.0f;                              /* how far it has fallen */
    v->s[7] = 0.0f;
}

/* ---- the passes, each a control block, out of line so its registers are its own (tools/loop_census.py: none spills). A
 * source makes the block or adds to it, the filter runs over it, and sines that go round the filter are put onto it. A sine's
 * phase x and its step d are doubled (tsin_x2) and go on past a turn: orbit_setup has moved the voice's on ---- */
static __attribute__((noinline)) void orbit_noise(f32 *restrict out, uint32_t *seed, f32 g)
{
    uint32_t u = *seed;
    g *= 1.0f / H1_NZ;
    H1_TWO(i, j)
        out[j] = g * (f32)(int32_t)rng_next(&u);
    *seed = u;
}

/* RADIO: one sine times another, onto the noise */
static __attribute__((noinline)) void orbit_ring(f32 *restrict out, f32 x0, f32 d0, f32 x1, f32 d1)
{
    H1_TWO(i, j) {
        out[j] += tsin_x2(x0) * tsin_x2(x1);
        x0 += d0;
        x1 += d1;
    }
}

/* QUASAR: a sine bent by two more */
static __attribute__((noinline))
void orbit_bent(f32 *restrict out, const f32 p[4], const f32 d[4], f32 bend, f32 g)
{
    const f32 d0 = 2.0f * d[0], d1 = 2.0f * d[2], d2 = 2.0f * d[3], b1 = 2.0f * bend, b2 = 0.35f * bend * 2.0f;
    f32 x0 = 2.0f * p[0], x1 = 2.0f * p[2], x2 = 2.0f * p[3];
    for (int i = 0; i < H1_CTRL; i++) {
        f32 x = x0 + b1 * tsin_x2(x1);           /* (one sine at a time, its phase on at once) */
        x1 += d1;
        x += b2 * tsin_x2(x2);
        x2 += d2;
        x0 += d0;
        out[i] = g * tsin_x2(x);
    }
}

/* HOLE: a sine bent by half a turn of another, over and over (h1 wraps the phase whose half it takes: a size), onto out */
static __attribute__((noinline)) void orbit_hum(f32 *restrict out, f32 x0, f32 d0, f32 x1, f32 d1, f32 g)
{
    H1_TWO(i, j) {
        out[j] += g * tsin_x2(x0 + 0.6f * fm_fabsf(tsin_x2(x1)));
        x0 += d0;
        x1 += d1;
    }
}

/* SHIMMER: the octaves and their fifth, tsin_two_three of a phase in turns of two, onto out */
static __attribute__((noinline)) void orbit_glitter(f32 *restrict out, f32 x, f32 d, f32 g)
{
    const f32 g2 = g * 0.22f, g3 = g * 0.12f;
    H1_TWO(i, j) {
        out[j] += tsin_two_three(x, g2, g3);
        x += d;
    }
}

/* SWEEP's filter over the block: lo and bp halves of what is heard of its low-pass and its band-pass */
static __attribute__((noinline))
void orbit_filter(f32 *restrict s, f32 *restrict out, const h1_bp_t *f, f32 lo, f32 bp)
{
    const h1_bp_t c = *f;
    f32 s0 = s[0], s1 = s[1];
    H1_TWO(i, j) {
        const f32 l0 = s1;
        f32 b2;
        H1_BP(c, s0, s1, out[j], b2);
        out[j] = lo * (l0 + s1) + bp * b2;
    }
    s[0] = s0;
    s[1] = s1;
}

/* ---- the set-up, once a block ---- */
typedef struct {
    f32 p[5], d[5];                              /* where the phases start, and their steps */
    f32 g, tw;                                   /* levels: the voice, its glitter */
    f32 a[3];                                    /* what the algorithm's sources take: a width, a bend, levels */
    f32 lo, bp;                                  /* the filter's two outputs */
    h1_bp_t f[2];
} orbit_set_t;

/* what the passes play this block. Built for size (tools/size_fns.py), as what only it calls is: so it calls no pass */
static __attribute__((noinline))
void orbit_setup(h1_voice_t *v, const orbit_par_t *D, const h1_blk_t *b, f32 *restrict out, orbit_set_t *S)
{
    static const f32 TRIM[8] = {1.6f, 0.5f, 1.0f, 0.55f, 0.65f, 0.75f, 0.55f, 1.0f};
    const f32 sweep = b->k[0], grav = b->k[3], dt = (f32)H1_CTRL * b->isr;
    const int algo = b->algo;
    f32 pitch = v->pitch + b->bend, f, d0, up, cut = D->cut, q = 2.2f, amp = 1.0f, lo = 0.5f, bp = 0.0f, k2 = 2.0f;

    /* GRAVITY: a scoop into the note, and once let go it falls */
    if (!v->gate)
        v->s[5] += dt * (0.3f + 2.0f * grav) * grav;
    pitch -= v->s[5] * 14.0f + grav * 2.5f * qm_exp2_fine(-v->age * 12.0f);
    if (algo == ORBIT_COMET) pitch -= v->age * (0.4f + 2.0f * grav);  /* always falling */
    if (algo == ORBIT_HOLE) pitch -= 12.0f + sat(v->age * 0.1f) * 5.0f * grav;
    f = mtof(pitch);
    d0 = f * b->isr;

    /* SHIMMER: the glitter comes and goes by itself */
    v->s[9] += (h1_draw01(&v->u[0]) - v->s[9]) * 0.05f;

    switch (algo) {
    default: break;
    case ORBIT_NEBULA:                           /* (a band of noise an octave down is half as wide: as loud all the same) */
        for (int i = 0; i < H1_CTRL; i++)        /* (every other algorithm's first source makes the block) */
            out[i] = 0.0f;
        q = 26.0f;
        cut = clampf(f, 60.0f, 9000.0f);
        h1_bp_set(&S->f[1], clampf(f * 2.0f, 60.0f, 12000.0f), q, b->isr);
        amp = sat(v->age * 2.5f) * clampf(sqrtfx(330.0f / f), 0.6f, 2.2f);
        break;
    case ORBIT_DRIFT:
        cut *= qm_exp2_fine(tsin(D->spin_ph) * 0.9f);
        amp = sat(v->age * 4.0f);
        S->a[0] = 0.5f + 0.4f * tsin(D->spin_ph + v->r1);
        break;
    case ORBIT_PULSAR: {                         /* the filter jumps to a new place on every tick */
        const f32 tick = fractf(D->spin_ph * 4.0f);
        if (tick < v->s[7]) v->s[8] = h1_draw01(&v->u[0]);
        v->s[7] = tick;
        cut *= qm_exp2_fine(v->s[8] * 3.2f - 1.2f);
        q = 5.0f;
        amp = 0.55f + 0.45f * qm_exp2_fine(-tick * 6.0f);
        S->a[0] = 0.8f; S->a[1] = 0.4f;
        lo = 0.25f; bp = 0.125f;
        break;
    }
    case ORBIT_COMET: cut *= 1.6f; break;
    case ORBIT_QUASAR:
        S->a[0] = (0.15f + 0.9f * sweep) * (0.6f + 0.4f * tsin(D->spin_ph));
        k2 = 3.01f;
        break;
    case ORBIT_RADIO: {                          /* keyed like a number station */
        const f32 tick = D->spin_ph * 8.0f + v->r1 * 16.0f;
        const uint32_t h = (uint32_t)(int)tick * 2654435761u;
        const f32 gate = (v->age < 0.18f || ((h >> 13) & 3u)) ? 1.0f : 0.3f;   /* a new note always gets through */
        v->s[10] += (gate - v->s[10]) * 0.2f;
        amp = v->s[10];
        cut = 1400.0f * clampf(sqrtfx(f * (1.0f / 400.0f)), 0.5f, 2.0f);  /* (the set's band leans after the note, so
                                                                          * low ones get through) */
        q = 2.0f;
        k2 = 1.5f + 2.5f * sweep;
        lo = 0.0f; bp = 0.45f * 1.2f;
        break;
    }
    case ORBIT_WARP: cut *= 1.0f + 1.5f * D->rise_ph; bp = 0.075f; break;
    case ORBIT_HOLE: amp = 0.25f + 0.75f * sat(v->age * 0.9f); cut *= 0.5f; lo = 0.25f; break;
    }
    h1_bp_set(&S->f[0], minf(cut, 15000.0f), q, b->isr);
    S->g = amp *= TRIM[algo];
    S->tw = b->k[2] * (0.35f + 0.9f * v->s[9]);
    S->lo = lo * amp;
    S->bp = bp * amp;

    S->d[0] = d0 = minf(d0, 0.45f);
    S->d[1] = minf(d0 * 1.0045f, 0.45f);
    S->d[2] = minf(d0 * k2, 0.45f);
    S->d[3] = d0 * 0.5f;
    up = minf(d0 * 2.0f, 0.45f);
    S->d[4] = up * 2.0f > 0.45f ? up * 0.5f : up;    /* the glitter: two octaves up while there is room (in turns of two) */
    if (algo == ORBIT_WARP) {                    /* the riser: when it wraps, each saw hands its place to the one below */
        const f32 r = D->rise_ph;
        if (r < v->s[11] - 0.5f) { v->ph[3] = v->ph[1]; v->ph[1] = v->ph[0]; v->ph[0] = 0.0f; }
        v->s[11] = r;
        for (int k = 0; k < 3; k++) {
            S->d[k < 2 ? k : 3] = minf(d0 * qm_exp2_fine(r + ((f32)k - 1.5f)), 0.45f);
            S->a[k] = 0.75f * sin_turns((r + (f32)k) * (0.5f / 3.0f));
        }
    }
    for (int k = 0; k < 5; k++) {
        S->p[k] = v->ph[k];
        v->ph[k] = fractf(v->ph[k] + (f32)H1_CTRL * S->d[k]);
    }
}

static void orbit_render(h1_voice_t *v, const void *par, const h1_blk_t *b, f32 *restrict out, int n)
{
    const f32 sweep = b->k[0];
    const int algo = b->algo;
    orbit_set_t S;
    uint32_t u;
    (void)n;                                     /* (always H1_CTRL) */
    orbit_setup(v, par, b, out, &S);
    f32 *const p = S.p, *const d = S.d;
    const f32 x0 = 2.0f * p[0], e0 = 2.0f * d[0];

    switch (algo) {
    case ORBIT_NEBULA:                           /* noise that has a pitch, the same noise an octave up, and a breath of sine */
        u = v->u[0];
        h1_wind(out, &u, &v->s[0], &S.f[0], S.g * 0.11f);
        h1_wind(out, &v->u[0], &v->s[2], &S.f[1], S.g * 0.11f * 0.6f * sweep);
        h1_sine(out, x0, e0, S.g * 0.3f * (0.3f + 0.7f * sweep));
        break;
    case ORBIT_DRIFT:
        h1_pulse(out, &p[0], d[0], S.a[0], 0.6f, 0);
        h1_pulse(out, &p[1], d[1], 1.0f - S.a[0] * 0.8f, 0.6f, 1);
        break;
    case ORBIT_PULSAR:
    case ORBIT_WARP:                             /* three saws an octave apart, all climbing, each through a window */
        for (int k = 0; k < (algo == ORBIT_WARP ? 3 : 2); k++)
            h1_saw(out, &p[k < 2 ? k : 3], d[k < 2 ? k : 3], S.a[k], k);
        break;
    case ORBIT_COMET:
        h1_saw(out, &p[1], d[1], 0.5f, 0);
        h1_sine(out, x0, e0, 0.8f);
        break;
    case ORBIT_QUASAR: orbit_bent(out, p, d, S.a[0], S.g * 0.8f); break;
    case ORBIT_RADIO:
        orbit_noise(out, &v->u[0], 0.25f / 1.2f * (1.0f - sweep));
        orbit_ring(out, x0, e0, 2.0f * p[2], 2.0f * d[2]);
        break;
    default: orbit_noise(out, &v->u[0], 1.0f); break;
    }
    if (algo != ORBIT_NEBULA && algo != ORBIT_QUASAR)
        orbit_filter(&v->s[0], out, &S.f[0], S.lo, S.bp);
    if (algo == ORBIT_RADIO)
        h1_sine(out, x0, e0, S.g * 0.2f);
    if (algo == ORBIT_HOLE)
        orbit_hum(out, x0, e0, p[1], d[1], S.g * 0.9f);
    if (S.tw > 0.001f)
        orbit_glitter(out, 2.0f * p[4], 2.0f * d[4], S.g * S.tw);
}

static const uint8_t ORBIT_HIDX[H1_NALGO] = {0, 1, 2, 3, 4, 5, 6, 7};
static const f32 ORBIT_GAIN[H1_NALGO] = {1.122f, 0.794f, 0.794f, 0.794f, 0.794f, 0.668f, 0.668f, 0.750f, 0.0f};

NAMES_H(ORBIT_ALGO, 8, "nebula", "drift", "pulsar", "comet", "quasar", "radio", "warp", "hole");
const h1_inst_t h1_orbit = {
    NM(orbit),
    {NM(sweep), NM(spin), NM(shimmer), NM(gravity)},
    ORBIT_ALGO, 0,
    8, {55, 30, 35, 15}, ORBIT_HIDX,
    0.3f, ORBIT_GAIN,
    sizeof(orbit_par_t), -1, -1, -1,             /* (its filters are its own) */
    0.0f,
    orbit_clock, orbit_seed, 0,
    orbit_block, orbit_note, orbit_render,
};
