/* SPDX-License-Identifier: MIT */
/* The sound half of h1 c7734d9 core/inst_haunt.c: HAUNT, the spooky one. Slow, cold, mostly air: a few sines that drift
 * against each other, a wind that whistles at the note's pitch, and an octave of dark under them. Copyright (c) 2026
 * Jake Handy; MIT, app/dsp/h1/LICENSE. The picture is not ported.
 * The adaptations (docs/upstream/SYNC.md, the h1 round):
 * - h1's file-scope H is the caller's haunt_par_t, made when a knob or the algorithm moved (h1_blk_t.moved), with what
 *   h1's render makes of those alone every call; the hum (STATIC's 50 Hz) is apart, made every call.
 * - its file-scope hum_ph is the track's clock 0: haunt_clock moves it, haunt_seed copies it into a voice at its note,
 *   and haunt_block moves the copy on.
 * - every filter stays in the voice, for each is the timbre: the wind at the note's pitch, CHOIR's two formants, and the
 *   one-pole DEPTH closes. No knob is the track's cutoff.
 * - h1's per-sample switch is a pass for the oscillators, the shadow with them or after them, one for the wind (CHOIR's two
 *   formants a pass each) and one for the octave below and the low-pass, two samples a turn where the registers hold.
 * - a sine's phase is wrapped once a block, p + 32 d, not every sample, and the wind's gain, BELLS' partials' and VOID's
 *   octave with its shadow are each one coefficient; the wind and the formants work out the filter's band-pass alone.
 *   The same change is applied to the gate's reference
 *   (tests/host/h1_ref/patches/haunt-turns.patch): a rounding's size, WRAITH's low notes apart, whose sine hunts on its
 *   own last sample and settles another way (tests/host/h1_drift.sh).
 * Every sample is the reference's (tests/host/h1_match.sh). */
#include "h1_dsp.h"

/* the algorithms by h1's own numbers (X2's positions, the gate's and algo_gain's index) */
enum { HAUNT_SEANCE, HAUNT_CRYPT, HAUNT_WRAITH, HAUNT_STATIC, HAUNT_CHOIR, HAUNT_BELLS, HAUNT_DEEP, HAUNT_VOID };

typedef struct {
    f32 hum_ph, hum;                             /* the hum's phase and its level: every call; the rest is the knobs' and */
    f32 shadow, wander, sub, wind;               /* the algorithm's alone */
    f32 r1;                                      /* the second voice's ratio to the first */
    f32 lpk;                                     /* DEPTH's low-pass */
} haunt_par_t;
_Static_assert(sizeof(haunt_par_t) <= H1_PAR_MAX, "HAUNT's parameters must fit the voice");

static inline f32 haunt_hum_step(f32 ph, f32 dt) { return fractf(ph + 50.0f * dt); }

static void haunt_clock(f32 clk[H1_NCLK], const f32 k[4], f32 dt, f32 bpm)
{
    (void)k;
    (void)bpm;
    clk[0] = haunt_hum_step(clk[0], dt);
}

static void haunt_seed(void *par, const f32 clk[H1_NCLK], f32 last)
{
    haunt_par_t *D = par;
    (void)last;
    D->hum_ph = clk[0];
}

static __attribute__((noinline)) void haunt_knobs(haunt_par_t *D, const h1_blk_t *b)
{
    const f32 fog = b->k[0], dread = b->k[1], depth = b->k[3];
    f32 det = 0.08f + 0.5f * dread, wind = fog * fog * 5.0f, sub = depth * 0.8f;
    switch (b->algo) {
    case HAUNT_CRYPT: det += 0.12f; sub += 0.3f; break;
    case HAUNT_STATIC: wind = wind * 1.5f + 1.6f; break;
    case HAUNT_CHOIR: wind = fog * 0.5f; break;  /* (the breath in its source, not a wind) */
    case HAUNT_DEEP: sub += 0.5f; break;
    default: break;
    }
    D->shadow = dread * dread * 0.55f;
    D->wander = 0.6f + 3.5f * dread;
    D->sub = sub;
    D->wind = wind;
    D->r1 = qm_exp2_fine(det * (1.0f / 12.0f));
    D->lpk = onepole_k(1.0f / (H1_TAU * (7000.0f * qm_exp2_fine(-depth * 3.8f))), b->sr);
}

static void haunt_block(void *par, const h1_blk_t *b)
{
    haunt_par_t *D = par;
    if (b->moved)
        haunt_knobs(D, b);
    D->hum_ph = haunt_hum_step(D->hum_ph, b->step);
    D->hum = D->hum_ph < 0.5f ? 1.0f : 0.35f;
}

static void haunt_note(h1_voice_t *v, const void *par, const h1_blk_t *b)
{
    (void)par;
    (void)b;
    h1_fresh(v, 0x0DDBA11u, 0.31f);
    v->s[8] = 1.0f;                              /* BELLS: struck */
    v->s[9] = 1.4f + 2.5f * v->r2;
}

/* ---- the passes, each a control block, out of line so its registers are its own, and cut so that none spills on the
 * FM-1 (tools/loop_census.py). A sine's phase is carried doubled (tsin_x2), goes on past a turn inside a pass (the sine
 * takes any) and is wrapped once, by haunt_on: no wrap a sample ---- */
static inline f32 haunt_on(f32 *ph, f32 d)       /* a phase where the block starts, doubled; *ph moved on past it */
{
    const f32 p = *ph;
    *ph = fractf(p + (f32)H1_CTRL * d);
    return 2.0f * p;
}

/* WRAITH: a sine bent by its own last sample */
static __attribute__((noinline))
void haunt_wraith(h1_voice_t *v, f32 *restrict out, const f32 d[3])
{
    const f32 d0 = 2.0f * d[0], d1 = 2.0f * d[1];
    f32 p0 = haunt_on(&v->ph[0], d[0]), p1 = haunt_on(&v->ph[1], d[1]), fbk = v->s[12];
    for (int i = 0; i < H1_CTRL; i++) {
        fbk = tsin_x2(p0 + 0.38f * fbk);
        out[i] = 0.65f * fbk + 0.2f * tsin_x2(p1);
        p0 += d0;
        p1 += d1;
    }
    v->s[12] = fbk;
}

/* DEEP: a sine bent by the octave of the other, which one copex gives with it */
static __attribute__((noinline))
void haunt_deep(f32 *ph, f32 *restrict out, const f32 d[3], f32 bend)
{
    const f32 d0 = 2.0f * d[0], d1 = 2.0f * d[1];
    f32 p0 = haunt_on(&ph[0], d[0]), p1 = haunt_on(&ph[1], d[1]);
    bend *= 2.0f;
    for (int i = 0; i < H1_CTRL; i++) {
        f32 s1, s2;
        tsin_two(p1, &s1, &s2);
        out[i] = 0.7f * tsin_x2(p0 + bend * s2) + 0.4f * s1;
        p0 += d0;
        p1 += d1;
    }
}

/* three sines at doubled phases p, steps d and gains g: the two sines and the shadow, or BELLS' partials (apart from
 * where they are made: made there, it spills) */
static __attribute__((noinline))
void haunt_three(f32 *restrict out, const f32 p[3], const f32 d[3], const f32 g[3])
{
    const f32 d0 = d[0], d1 = d[1], d2 = d[2], g0 = g[0], g1 = g[1], g2 = g[2];
    f32 p0 = p[0], p1 = p[1], p2 = p[2];
    for (int i = 0; i < H1_CTRL; i++) {
        f32 x = g0 * tsin_x2(p0);                /* (one sine at a time, its phase on at once: in one line it spills) */
        p0 += d0;
        x += g1 * tsin_x2(p1);
        p1 += d1;
        x += g2 * tsin_x2(p2);
        p2 += d2;
        out[i] = x;
    }
}

/* where a block of haunt_three starts, from three phases and their steps in turns */
static __attribute__((noinline)) void haunt_start(f32 *ph, const f32 d[3], f32 p[3], f32 step[3])
{
    for (int k = 0; k < 3; k++) {
        step[k] = 2.0f * d[k];
        p[k] = haunt_on(&ph[k], d[k]);
    }
}

/* the two sines and the shadow */
static void haunt_sines(f32 *ph, f32 *restrict out, const f32 d[3], f32 g, f32 shade)
{
    const f32 gain[3] = {g, 0.8f * g, shade};
    f32 p[3], step[3];
    haunt_start(ph, d, p, step);
    haunt_three(out, p, step, gain);
}

/* BELLS: three partials (the last two's phases are s[10] and s[11], a step on before they are heard) */
static void haunt_partials(h1_voice_t *v, f32 *restrict out, const f32 d[3], f32 bell)
{
    /* the partials at 2.76 and 5.4 times the note fade out on the way to half the rate: past it they
     * came back down as other notes */
    const f32 e[3] = {d[2], d[0] * 5.4f, d[0] * 1.19f};
    const f32 g[3] = {bell * (1.1f * sat((0.45f - d[0] * 2.76f) * 20.0f)), bell * (0.5f * sat((0.45f - e[1]) * 20.0f)),
                      bell * 0.7f};
    f32 ph[3] = {v->ph[2], v->s[10], v->s[11]}, p[3], step[3];
    haunt_start(ph, e, p, step);
    v->ph[2] = ph[0];
    v->s[10] = ph[1];
    v->s[11] = ph[2];
    p[1] += step[1];
    p[2] += step[2];
    haunt_three(out, p, step, g);
}

/* ...then the two sines with them */
static __attribute__((noinline))
void haunt_bells(f32 *ph, f32 *restrict out, const f32 d[3])
{
    const f32 d0 = 2.0f * d[0], d1 = 2.0f * d[1];
    f32 p0 = haunt_on(&ph[0], d[0]), p1 = haunt_on(&ph[1], d[1]);
    H1_TWO(i, j) {
        out[j] = (tsin_x2(p0) + 0.8f * tsin_x2(p1) + out[j]) * (0.35f * 0.5f);
        p0 += d0;
        p1 += d1;
    }
}

/* CHOIR: the breath in with the voices in out, then a formant each pass */
static __attribute__((noinline))
void haunt_choir(h1_voice_t *v, f32 *restrict out, const h1_bp_t f[2], f32 breath)
{
    f32 tmp[H1_CTRL];
    {
        const h1_bp_t fw = f[0];
        f32 s0 = v->s[0], s1 = v->s[1];
        uint32_t u = v->u[0];
        breath *= 1.0f / H1_NZ;
        H1_TWO(i, j) {
            const f32 src = out[j] + breath * (f32)(int32_t)rng_next(&u);
            out[j] = src;
            H1_BP(fw, s0, s1, src, tmp[j]);
        }
        v->u[0] = u;
        v->s[0] = s0;
        v->s[1] = s1;
    }
    const h1_bp_t f2 = f[1];
    f32 s0 = v->s[10], s1 = v->s[11];
    H1_TWO(i, j) {
        f32 a2;
        H1_BP(f2, s0, s1, out[j], a2);
        out[j] = (tmp[j] + 0.7f * a2) * (0.22f * 0.5f);
    }
    v->s[10] = s0;
    v->s[11] = s1;
}

/* the octave below, DEPTH's low-pass, the offset the wraith's feedback leaves taken out, the level */
static __attribute__((noinline))
void haunt_end(h1_voice_t *v, f32 *restrict out, f32 d, f32 sub, f32 lpk, f32 amp)
{
    f32 p = haunt_on(&v->ph[3], d), lp = v->s[6], dc = v->s[7];
    d *= 2.0f;
    H1_TWO(i, j) {
        const f32 x = out[j] + sub * tsin_x2(p);
        lp += (x - lp) * lpk;
        dc += (lp - dc) * 0.0008f;
        out[j] = (lp - dc) * amp;
        p += d;
    }
    v->s[6] = lp;
    v->s[7] = dc;
}

/* ---- the set-up, once a block ---- */
typedef struct {
    f32 f, d[3];                                 /* the note's Hz, and the sines' steps */
    f32 amp, swell, shade, g;                    /* levels: the voice, its swell, the shadow, the two sines */
    f32 q, rq;                                   /* the wind's band, and 1 / q */
} haunt_set_t;

/* what the passes play this block. Built for size (tools/size_fns.py), as what only it calls is: so it calls no pass */
static __attribute__((noinline))
void haunt_setup(h1_voice_t *v, const haunt_par_t *D, const h1_blk_t *b, f32 dt, haunt_set_t *S)
{
    f32 pitch = v->pitch + b->bend, amp, vib = 0.0f, r2 = 1.0595f;
    S->shade = D->shadow * 0.5f;
    S->q = 9.0f;
    S->rq = 1.0f / 9.0f;
    S->g = 0.5f;

    /* every voice wanders by itself, and shivers by itself */
    v->s[3] += (h1_draw01(&v->u[0]) * 2.0f - 1.0f - v->s[3]) * 0.004f;
    v->s[2] += (v->s[3] - v->s[2]) * 0.012f;
    v->s[5] += (h1_draw01(&v->u[0]) * 2.0f - 1.0f - v->s[5]) * 0.09f;
    v->s[4] += (v->s[5] - v->s[4]) * 0.2f;
    v->ph[4] = fractf(v->ph[4] + (0.11f + 0.05f * v->r2) * dt);
    v->ph[5] = fractf(v->ph[5] + 4.3f * dt);
    S->swell = 0.5f + 0.5f * tsin(v->ph[4]);
    pitch += v->s[2] * D->wander + b->k[2] * v->s[4] * 1.2f;
    amp = 1.0f - b->k[2] * (0.5f + 0.5f * clampf(v->s[4] * 4.0f, -1.0f, 1.0f)) * 0.85f;

    switch (b->algo) {
    default: break;
    case HAUNT_CRYPT: pitch -= 12.0f; S->q = 2.5f; S->rq = 1.0f / 2.5f; break;
    case HAUNT_WRAITH:
        pitch -= 0.8f * qm_exp2_fine(-v->age * 1.1f);
        vib = 0.3f * sat(v->age * 0.6f);
        break;
    case HAUNT_STATIC: S->q = 24.0f; S->rq = 1.0f / 24.0f; S->g = 0.12f * 0.5f; amp *= D->hum; break;
    case HAUNT_BELLS: r2 = 2.76f; break;
    case HAUNT_DEEP: pitch -= 24.0f; amp *= 0.75f; break;
    case HAUNT_VOID:                             /* every swell runs backwards */
        v->s[13] = fractf(v->s[13] + 0.62f * dt);
        amp *= 0.12f + v->s[13] * v->s[13] * 1.5f;
        S->shade += 0.35f * v->s[13];            /* (its octave is the shadow's sine, up there too) */
        r2 = v->s[13] > 0.0f ? 2.0f : 1.0595f;
        break;
    }
    S->amp = amp;
    pitch += vib * tsin(v->ph[5]);
    S->f = mtof(pitch);
    S->d[0] = minf(S->f * b->isr, 0.4f);
    S->d[1] = S->d[0] * D->r1;
    S->d[2] = minf(S->d[0] * r2, 0.45f);         /* the shadow: a semitone up */
}

static void haunt_render(h1_voice_t *v, const void *par, const h1_blk_t *b, f32 *restrict out, int n)
{
    const haunt_par_t *D = par;
    const int algo = b->algo;
    const f32 dt = (f32)n * b->isr;
    haunt_set_t S;
    h1_bp_t fw[2];
    haunt_setup(v, D, b, dt, &S);
    const f32 *d = S.d;

    if (algo == HAUNT_CHOIR) {                   /* two formants, sliding between OO and AH */
        const f32 m = 0.5f + 0.5f * tsin(v->ph[4] + v->r1);
        h1_bp_set(&fw[0], lerpf(320.0f, 720.0f, m), 9.0f, b->isr);
        h1_bp_set(&fw[1], lerpf(820.0f, 1150.0f, m), 10.0f, b->isr);
        for (int i = 0; i < 3; i++) {
            static const f32 G[2] = {1.0f, 0.6f};
            h1_pulse(out, &v->ph[i], d[i], 0.3f, i < 2 ? G[i] : D->shadow, i);
        }
        haunt_choir(v, out, fw, D->wind);
    } else {
        switch (algo) {
        case HAUNT_WRAITH:
            haunt_wraith(v, out, d);
            h1_sine(out, haunt_on(&v->ph[2], d[2]), 2.0f * d[2], S.shade);   /* (in its loop it would spill) */
            break;
        case HAUNT_DEEP:
            haunt_deep(v->ph, out, d, 0.2f * S.swell);
            h1_sine(out, haunt_on(&v->ph[2], d[2]), 2.0f * d[2], S.shade);
            break;
        case HAUNT_BELLS:                        /* it tolls again, when it likes */
            v->s[9] -= dt;
            if (v->s[9] <= 0.0f && v->gate) {
                v->s[8] = 0.7f + 0.3f * h1_draw01(&v->u[0]);
                v->s[9] = 1.0f + 3.0f * h1_draw01(&v->u[0]);
            }
            haunt_partials(v, out, d, v->s[8]);
            haunt_bells(v->ph, out, d);
            v->s[8] *= 1.0f - onepole_k(1.3f, 44100.0f / (f32)H1_CTRL);
            break;
        default: haunt_sines(v->ph, out, d, S.g, S.shade); break;
        }
        if (D->wind > 0.001f) {
            const f32 wf = algo == HAUNT_CRYPT ? 1.5f : (algo == HAUNT_STATIC ? 4.0f : 2.5f + 1.5f * S.swell);
            h1_bp_set(&fw[0], minf(S.f * wf, 9000.0f), S.q, b->isr);
            h1_wind(out, &v->u[0], &v->s[0], &fw[0], D->wind * (0.6f + 0.4f * S.swell) * S.rq * 2.2f * 0.5f);
        } else                                   /* (no wind: its noise moves on, the wander draws from it) */
            for (int i = 0; i < H1_CTRL; i++)
                rng_next(&v->u[0]);
    }
    haunt_end(v, out, algo == HAUNT_DEEP ? d[0] : d[0] * 0.5f, D->sub, D->lpk, S.amp);   /* (DEEP is two octaves down
                                                  * already: an octave under that is not a sound) */
}

static const uint8_t HAUNT_HIDX[H1_NALGO] = {0, 1, 2, 3, 4, 5, 6, 7};
static const f32 HAUNT_GAIN[H1_NALGO] = {0.794f, 0.841f, 0.750f, 1.679f, 0.668f, 1.413f, 1.000f, 1.000f, 0.0f};

NAMES_H(HAUNT_ALGO, 8, "seance", "crypt", "wraith", "static", "choir", "bells", "deep", "void");
const h1_inst_t h1_haunt = {
    NM(haunt),
    {NM(fog), NM(dread), NM(shiver), NM(depth)},
    HAUNT_ALGO, 0,
    8, {35, 30, 20, 30}, HAUNT_HIDX,
    0.3f, HAUNT_GAIN,
    sizeof(haunt_par_t), -1, -1, -1,             /* (its filters are its own) */
    0.0f,
    haunt_clock, haunt_seed, 0,
    haunt_block, haunt_note, haunt_render,
};
