/* SPDX-License-Identifier: MIT */
/* The sound half of h1 c7734d9 core/inst_lava.c. Copyright (c) 2026 Jake Handy; MIT, app/dsp/h1/LICENSE.
 * The caller owns the parameters and seeds both phases from the track's instrument clocks. The filter stays with
 * LAVA because its cutoff, resonance and output mix shape each algorithm (2026-11-26-h1-lava.md). block is in two
 * parts: lava_knobs, what the knobs and the algorithm make alone, when one of them moved (h1_blk_t.moved), and the
 * clocks, every call.
 */
#include "h1_dsp.h"

/* the algorithms by h1's own numbers (X2's positions, the gate's and algo_gain's index) */
enum { LAVA_MOLTEN, LAVA_ACID, LAVA_SQUARE, LAVA_GROWL, LAVA_REED, LAVA_HOLLOW, LAVA_SHRED, LAVA_QUAKE, LAVA_HOOVER };

typedef struct {
    int algo;
    f32 fold, cut, lean, sub, wob, pwm;          /* (wob, pwm and the phases: the clocks', every call; the rest */
    f32 wob_ph, pwm_ph;                          /* the knobs' and the algorithm's alone, lava_knobs) */
    f32 bias, norm;                              /* LEAN: the offset into the folder, and the level that answers it */
} lava_par_t;

_Static_assert(sizeof(lava_par_t) <= H1_PAR_MAX, "LAVA's parameters must fit the voice");

static inline f32 lava_wob_step(f32 ph, f32 bpm, f32 dt)
{
    return fractf(ph + bpm * (1.0f / 60.0f) * dt);
}

static inline f32 lava_pwm_step(f32 ph, f32 dt)
{
    return fractf(ph + 0.43f * dt);
}

static void lava_clock(f32 clk[H1_NCLK], const f32 k[4], f32 dt, f32 bpm)
{
    (void)k;
    clk[0] = lava_wob_step(clk[0], bpm, dt);
    clk[1] = lava_pwm_step(clk[1], dt);
}

static void lava_seed(void *par, const f32 clk[H1_NCLK], f32 last)
{
    lava_par_t *D = par;
    (void)last;
    D->wob_ph = clk[0];
    D->pwm_ph = clk[1];
}

static void lava_knobs(lava_par_t *D, const h1_blk_t *b)
{
    D->algo = b->algo;
    D->fold = 0.8f + b->k[0] * b->k[0] * 9.0f;
    D->cut = 90.0f * qm_exp2_fine(b->k[1] * 6.6f);
    D->lean = b->k[2];
    D->bias = b->algo == LAVA_HOOVER ? 0.0f : b->k[2] * 0.9f;
    D->norm = 0.75f / (1.0f + 0.25f * absf(D->bias));
    D->sub = b->k[3];
}

static void lava_block(void *par, const h1_blk_t *b)
{
    lava_par_t *D = par;
    if (b->moved)
        lava_knobs(D, b);
    D->wob_ph = lava_wob_step(D->wob_ph, b->bpm, b->step);      /* QUAKE wobbles in time */
    D->wob = 0.5f - 0.5f * tsin(D->wob_ph + 0.25f);
    D->pwm_ph = lava_pwm_step(D->pwm_ph, b->step);   /* HOOVER's sweep: slow, and not in time */
    D->pwm = 0.5f + (0.08f + 0.34f * b->k[0]) * tsin(D->pwm_ph);
}

static void lava_note(h1_voice_t *v, const void *par, const h1_blk_t *b)
{
    (void)par;
    (void)b;
    if (!v->u[0]) v->u[0] = 0x1A7A1A7Au + v->idx * 2221u;
    if (v->env < 0.001f) {
        v->s[0] = v->s[1] = v->s[2] = v->s[3] = 0.0f;
        v->ph[0] = 0.0f;
        v->ph[1] = 0.25f;
        v->ph[2] = v->r1;
    }
}

static inline f32 fold_sin(f32 x) { return tsin(x * 0.25f); }
static inline f32 fold_tri(f32 x) { return 4.0f * absf(fractf(x * 0.25f + 0.25f) - 0.5f) - 1.0f; }

/* what a render call works out once for its loop */
typedef struct {
    Svf f;
    f32 d, d2, dsub, gdyn, bias, norm;
} lava_set_t;

/* HOOVER's second saw off a phase: saw_bl of the phase and off, a pass as h1_saw's (h1.c), the phase left where it is */
static __attribute__((noinline)) void lava_saw_off(f32 *restrict out, f32 p, f32 d, f32 off)
{
    for (int i = 0; i < H1_CTRL; i += 4, out += 4) {
        const f32 p1 = p + d, p2 = p1 + d, p3 = p2 + d, p4 = p3 + d;
        const f32 turn = p + off >= 1.0f ? 1.0f : 0.0f, q = p + off - turn;
        if (q >= d && p4 < 0.9999f && p4 + off - turn < 0.9999f) {
            out[0] += 2.0f * q - 1.0f;
            out[1] += 2.0f * (p1 + off - turn) - 1.0f;
            out[2] += 2.0f * (p2 + off - turn) - 1.0f;
            out[3] += 2.0f * (p3 + off - turn) - 1.0f;
            p = p4;
        } else
            for (int k = 0; k < 4; k++) {
                f32 r = p + off;
                if (r >= 1.0f) r -= 1.0f;
                out[k] += saw_bl(r, d);
                p += d; if (p >= 1.0f) p -= 1.0f;
            }
    }
}

/* One loop: the fold, the filter, the lean's offset and the sub, over a source that is a constant of the loop. The saws
 * and the pulse are in out already, a pass each (h1_saw, h1_pulse); a sine or a triangle is made here, where it fits. */
enum { SRC_SAWS, SRC_SHRED, SRC_SQUARE, SRC_SINE, SRC_TRI, SRC_HOLLOW, SRC_QUAKE };
static inline __attribute__((always_inline))
void lava_loop(h1_voice_t *v, const lava_par_t *D, f32 *restrict out, int src, const lava_set_t *S, f32 k)
{
    const f32 sub = D->sub * 0.9f, fold = D->fold;
    const Svf f = S->f;
    const f32 d = S->d, dsub = S->dsub, gdyn = S->gdyn, bias = S->bias, norm = S->norm;
    const int own = src >= SRC_SQUARE;           /* (the first two phases move on here; h1 moves both in every algorithm) */
    const f32 d2 = S->d2;
    f32 pa = v->ph[0], pb = v->ph[1], pc = v->ph[2], st[2] = {v->s[0], v->s[1]}, dc = v->s[2];
    for (int i = 0; i < H1_CTRL; i++) {
        f32 x, lo, bp, s = tsin(pc);
        switch (src) {
        default: x = fold_sin(out[i] * k * gdyn + bias); break;
        case SRC_SHRED: x = fold_tri(fold_sin(out[i] * gdyn + bias) * 2.2f); break;              /* folded twice */
        case SRC_SQUARE: x = fold_tri(out[i] * gdyn + tsin(pa) * gdyn * 0.5f); break;
        case SRC_SINE: x = fold_sin(tsin(pa) * gdyn + bias); break;
        case SRC_TRI: x = fold_tri((4.0f * absf(pa - 0.5f) - 1.0f) * gdyn + bias); break;
        case SRC_HOLLOW: x = fold_sin(tsin(pa + 0.35f * fold * 0.2f * s) * gdyn * 0.8f + bias); break;
        case SRC_QUAKE: x = fold_sin(tsin(pa) * gdyn + bias) + 0.5f * s; break;
        }
        SVF_TICK(f, st, x, lo, bp);
        if (src == SRC_SHRED)                                                               /* SHRED: the high-pass mixed in */
            x = lo - 0.5f * (lo - (x - lo - bp * f.k)) * 0.5f;
        else                                                                             /* (h1's hp 0: lo itself) */
            x = lo;
        dc += (x - dc) * 0.0006f;                                                        /* the lean leaves a DC offset: take it out */
        out[i] = (x - dc) * norm + sub * s;
        if (own) {
            pa += d; if (pa >= 1.0f) pa -= 1.0f;
            pb += d2; if (pb >= 1.0f) pb -= 1.0f;
        }
        pc += dsub; if (pc >= 1.0f) pc -= 1.0f;
    }
    if (own) {
        v->ph[0] = pa; v->ph[1] = pb;
    }
    v->ph[2] = pc;
    v->s[0] = st[0]; v->s[1] = st[1]; v->s[2] = dc;
}

/* Out of line, so the loops' registers do not depend on what the set-up holds (inline, a change here put stack reloads
 * in loops it does not touch). */
static __attribute__((noinline))
void lava_setup(lava_set_t *S, const h1_voice_t *v, const lava_par_t *D, const h1_blk_t *b)
{
    int algo = D->algo;
    f32 pitch = v->pitch + b->bend - 12.0f - (algo == LAVA_QUAKE ? 12.0f : 0.0f);
    f32 d = minf(mtof(pitch) * b->isr, 0.3f), d2 = d * 1.0065f, dsub = d * 0.5f, g = D->fold;
    f32 q = 0.8f, oct, gdyn = 0.0f;

    /* the octaves the filter opens above HEAT, as the note ages */
    switch (algo) {
    case LAVA_ACID: oct = 3.6f * qm_exp2_fine(-v->age * 9.0f); break;
    case LAVA_HOOVER: oct = 0.8f + 1.6f * qm_exp2_fine(-v->age * 3.0f) + (pitch - 36.0f) * (1.0f / 30.0f); break;
    case LAVA_QUAKE: oct = -1.0f + 3.4f * D->wob; break;
    default: oct = 2.6f * qm_exp2_fine(-v->age * 6.0f) + (pitch - 36.0f) * (1.0f / 24.0f); break;
    }
    /* the drive into the folder; HOOVER's loop has its own, off FOLD alone
     * (the higher the note, the fewer the folds: up there every fold is partials past what the rate holds,
     * a fizz and not a bass) */
    if (algo != LAVA_HOOVER) {
        gdyn = g * (0.55f + 0.45f * qm_exp2_fine(-v->age * 2.5f));
        gdyn *= clampf(qm_exp2_fine((36.0f - pitch) * (1.0f / 36.0f)), 0.45f, 1.0f);
    }

    switch (algo) {
    case LAVA_ACID: q = 5.5f; gdyn *= 0.6f; break;
    case LAVA_GROWL: q = 2.2f; oct += 0.9f * qsin_any(v->age * 2.7f + v->r1); break;
    case LAVA_REED: q = 1.4f; break;
    case LAVA_HOOVER: q = 1.1f;                          /* (dsub stays the note's own: the sub does not swoop) */
        pitch -= 7.0f * qm_exp2_fine(-v->age * 14.0f);                                         /* the swoop up into the note */
        d = minf(mtof(pitch) * b->isr, 0.3f);
        d2 = d * (1.0f + 0.004f + 0.022f * D->lean);
        break;
    case LAVA_SHRED: gdyn *= 1.5f; oct += 1.0f; break;
    case LAVA_QUAKE: q = 2.6f; break;
    default: break;
    }
    svf_set(&S->f, D->cut * qm_exp2_fine(oct), q, b->isr);
    S->d = d; S->d2 = d2; S->dsub = dsub;
    S->gdyn = gdyn;
    S->bias = D->bias;
    S->norm = D->norm;
}

static void lava_render(h1_voice_t *v, const void *par, const h1_blk_t *b, f32 *restrict out, int n)
{
    const lava_par_t *D = par;
    const int algo = D->algo;
    f32 pa = v->ph[0], pb = v->ph[1];
    lava_set_t S;

    (void)n;                                     /* (H1_CTRL always: h1_eng.h) */
    lava_setup(&S, v, D, b);
    if (algo == LAVA_SQUARE)                     /* (its phase moves on in the loop, which reads it too) */
        h1_pulse(out, &pa, S.d, 0.5f - 0.38f * D->lean, 0.6f, 0);
    else if (algo == LAVA_ACID || algo == LAVA_SHRED || algo == LAVA_GROWL || algo == LAVA_HOOVER)
        h1_saw(out, &v->ph[0], S.d, 1.0f, 0);
    if (algo == LAVA_HOOVER)
        lava_saw_off(out, pa, S.d, D->pwm);
    if (algo == LAVA_GROWL || algo == LAVA_HOOVER)
        h1_saw(out, &v->ph[1], S.d2, 1.0f, 1);
    else if (algo == LAVA_ACID || algo == LAVA_SHRED)
        h1_turns(&v->ph[1], S.d2);
    if (algo == LAVA_HOOVER)
        lava_saw_off(out, pb, S.d2, 1.0f - D->pwm);

    if (algo == LAVA_HOOVER)                     /* the drive off FOLD alone, and no lean (bias 0) */
        S.gdyn = 1.0f + 0.08f * D->fold;
    switch (algo) {
    case LAVA_HOOVER:                            /* two PWM saws */
    case LAVA_GROWL:                             /* two saws */
    case LAVA_ACID:                              /* a saw, squelched */
        lava_loop(v, D, out, SRC_SAWS, &S, algo == LAVA_ACID ? 1.0f : algo == LAVA_GROWL ? 0.5f : 0.25f);
        break;
    case LAVA_SHRED: lava_loop(v, D, out, SRC_SHRED, &S, 1.0f); break;
    case LAVA_SQUARE: lava_loop(v, D, out, SRC_SQUARE, &S, 1.0f); break;
    case LAVA_REED: lava_loop(v, D, out, SRC_TRI, &S, 1.0f); break;                       /* a triangle, folded square */
    case LAVA_HOLLOW: lava_loop(v, D, out, SRC_HOLLOW, &S, 1.0f); break;
    case LAVA_QUAKE: lava_loop(v, D, out, SRC_QUAKE, &S, 1.0f); break;
    default: lava_loop(v, D, out, SRC_SINE, &S, 1.0f); break;                             /* MOLTEN: a sine, folded */
    }
}

#ifdef PLAT_HOST
void lava_host_phases(const void *par, f32 phase[2]);
void lava_host_phases(const void *par, f32 phase[2])
{
    const lava_par_t *D = par;
    phase[0] = D->wob_ph;
    phase[1] = D->pwm_ph;
}
#endif

static const uint8_t LAVA_HIDX[H1_NALGO] = {0, 1, 2, 3, 4, 5, 6, 7, 8};
static const f32 LAVA_GAIN[H1_NALGO] = {0.841f, 0.794f, 1.000f, 0.891f, 1.000f, 0.891f, 1.496f, 1.000f, 1.426f};

NAMES_H(LAVA_ALGO, 9, "molten", "acid", "square", "growl", "reed", "hollow", "shred", "quake", "hoover");
const h1_inst_t h1_lava = {
    NM(lava),
    {NM(fold), NM(heat), NM(lean), NM(sub)},
    LAVA_ALGO, 0,
    H1_NALGO, {35, 50, 0, 30}, LAVA_HIDX,
    0.3f, LAVA_GAIN,
    sizeof(lava_par_t), -1, -1, -1,
    0.0f,
    lava_clock, lava_seed, 0,
    lava_block, lava_note, lava_render,
};
