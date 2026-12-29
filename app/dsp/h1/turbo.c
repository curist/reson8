/* SPDX-License-Identifier: MIT */
/* The sound half of h1 c7734d9 core/inst_turbo.c. Copyright (c) 2026 Jake Handy; MIT, app/dsp/h1/LICENSE.
 * The picture is not ported. The caller owns the parameters (h1's T), and seeds the three phases h1 keeps as file
 * statics (the tape's wow and flutter, ARCADE's sixteenths) from the track's instrument clocks. The filter stays with
 * TURBO: each note plucks it open, each algorithm shapes it, DRIVE clips before it, and GLARE is both its cutoff and
 * the FM index. block is h1's in two parts: turbo_knobs, what the knobs and the algorithm make alone (h1 makes it in
 * render, every call), and the clocks. render is the rest of h1's set-up, then the algorithm's oscillators, a pass each,
 * and the clip and the filter over their sum (the FM ones' sines in that loop); every sample is h1's (2026-11-26-h1-turbo.md).
 */
#include "h1_dsp.h"

/* the algorithms by h1's own numbers (X2's positions, the gate's and algo_gain's index) */
enum { TURBO_CRUISE, TURBO_KEYS, TURBO_SLAP, TURBO_BRASS, TURBO_MALL, TURBO_LEAD, TURBO_ARCADE, TURBO_NIGHT };

typedef struct {
    f32 wow_ph, flut_ph, step_ph;                /* the clocks (turbo_block, every call) */
    f32 wow;                                     /* and the tape's offset they make, semitones */
    /* made of the algorithm and the knobs alone (turbo_knobs) */
    f32 r1, r2;                                  /* CHORUS: the second and the third saw's ratios to the first */
    f32 cut, a1, a2, a3;                         /* GLARE: the cutoff, Hz, where the note moves it (turbo_sweeps); else
                                                  * the filter itself, SVF_TICK's three */
    f32 fmi;                                     /* GLARE: the FM index at full velocity */
    f32 drive, comp;                             /* DRIVE: into the clip, and out of it */
    f32 fall;                                    /* what a call leaves of the pluck */
} turbo_par_t;

_Static_assert(sizeof(turbo_par_t) <= H1_PAR_MAX, "TURBO's parameters must fit the voice");

/* the algorithms whose cutoff the pluck or the age moves; the others' filter is GLARE's alone */
static inline int turbo_sweeps(int algo)
{
    return algo == TURBO_CRUISE || algo == TURBO_BRASS || algo == TURBO_ARCADE;
}

static inline f32 turbo_wow_step(f32 ph, f32 dt)
{
    return fractf(ph + 0.55f * dt);
}

static inline f32 turbo_flut_step(f32 ph, f32 dt)
{
    return fractf(ph + 6.3f * dt);
}

static inline f32 turbo_step_step(f32 ph, f32 bpm, f32 dt)
{
    return fractf(ph + bpm * (1.0f / 15.0f) * dt);
}

static void turbo_clock(f32 clk[H1_NCLK], const f32 k[4], f32 dt, f32 bpm)
{
    (void)k;
    clk[0] = turbo_wow_step(clk[0], dt);
    clk[1] = turbo_flut_step(clk[1], dt);
    clk[2] = turbo_step_step(clk[2], bpm, dt);
}

static void turbo_seed(void *par, const f32 clk[H1_NCLK], f32 last)
{
    turbo_par_t *D = par;
    (void)last;
    D->wow_ph = clk[0];
    D->flut_ph = clk[1];
    D->step_ph = clk[2];
}

/* what the algorithm and the knobs make on their own: worked when one of them moved */
static void turbo_knobs(turbo_par_t *D, const h1_blk_t *b)
{
    f32 det = 0.05f + 0.3f * b->k[0], glare = b->k[2], drive = b->k[3];
    f32 cut = 180.0f, open = 6.2f, q = 1.1f, idx = 0.5f, fall = 0.16f;
    Svf fl = {0};
    switch (b->algo) {
    default: break;
    case TURBO_KEYS: cut = 900.0f; open = 4.2f; fall = 0.22f; break;
    case TURBO_SLAP: cut = 900.0f; open = 4.2f; fall = 0.07f; idx = 0.9f; break;
    case TURBO_NIGHT: cut = 900.0f; open = 4.2f; fall = 0.9f; idx = 0.35f; break;
    case TURBO_MALL: det *= 1.8f; break;
    case TURBO_LEAD: q = 2.4f; break;
    }
    D->r1 = qm_exp2_fine(det * (1.0f / 12.0f));
    D->r2 = qm_exp2_fine(-det * 0.8f * (1.0f / 12.0f));
    cut *= qm_exp2_fine(glare * open);
    if (b->algo == TURBO_MALL) cut *= 0.55f;
    if (b->algo == TURBO_LEAD) cut *= 2.0f;
    D->cut = cut;
    if (!turbo_sweeps(b->algo))
        svf_set(&fl, minf(cut, 15000.0f), q, b->isr);
    D->a1 = fl.a1;
    D->a2 = fl.a2;
    D->a3 = fl.a3;
    D->fmi = idx * (0.25f + 1.4f * glare);
    D->drive = 1.0f + 5.0f * drive * drive;
    D->comp = 1.0f / (1.0f + 1.6f * drive);
    D->fall = 1.0f - onepole_k(fall, b->sr / (f32)H1_CTRL);
}

static void turbo_block(void *par, const h1_blk_t *b)
{
    turbo_par_t *D = par;
    f32 dt = b->step, tape = b->k[1];
    if (b->moved)
        turbo_knobs(D, b);
    D->wow_ph = turbo_wow_step(D->wow_ph, dt);
    D->flut_ph = turbo_flut_step(D->flut_ph, dt);
    D->wow = tape * tape * (0.55f * tsin(D->wow_ph) + 0.12f * tsin(D->flut_ph)) - 0.25f * tape * tape;
    D->step_ph = turbo_step_step(D->step_ph, b->bpm, dt);       /* sixteenths, for the arcade's echo */
}

static void turbo_note(h1_voice_t *v, const void *par, const h1_blk_t *b)
{
    int i;
    (void)par;
    (void)b;
    if (!v->u[0]) v->u[0] = 0x7B0B0001u + v->idx * 7919u;
    if (v->env < 0.001f) {
        for (i = 0; i < 4; i++)
            v->ph[i] = fractf(v->r1 * (f32)(i + 1) * 0.37f);
        v->s[0] = v->s[1] = 0.0f;
    }
    v->s[2] = 1.0f;                              /* the pluck of the filter, or of the FM */
    v->s[3] = 0.0f;
}

/* The clip, the filter and the gain, and what is before them: IN_OUT the oscillators' sum in out (a pass each), x k;
 * KEYS and SLAP make theirs here, sines that fit in the loop; NIGHT its bell, onto the saw in out. Out of line, each with
 * its own registers. The increments h1 computes per sample from d0 do not change in the loop */
enum { IN_OUT, IN_KEYS, IN_SLAP, IN_NIGHT };
static inline __attribute__((always_inline))
void turbo_loop(h1_voice_t *v, f32 *restrict out, const Svf *fp, int in, f32 k, f32 drive, f32 comp, f32 amp, f32 d0,
                f32 fmi, f32 pk)
{
    const Svf fl = *fp;
    const f32 dm = in == IN_NIGHT ? minf(d0 * 3.5f, 0.45f) : minf(d0 * 14.0f, 0.45f);
    const f32 idx = in == IN_KEYS ? fmi * (0.5f + 2.5f * pk) : in == IN_SLAP ? fmi * (0.3f + 3.6f * pk * pk)
                                                                             : fmi * (0.4f + 1.6f * pk);
    const f32 soft = sat(v->age * 2.0f);         /* (NIGHT's saw fades in) */
    f32 p0 = v->ph[0], p1 = v->ph[1], p2 = v->ph[2], st[2] = {v->s[0], v->s[1]};
    for (int i = 0; i < H1_CTRL; i++) {
        f32 x, lo, bp;
        switch (in) {
        default: x = out[i] * k; break;
        case IN_KEYS:                            /* a tine (a bright bar that dies fast) on a soft body */
            x = tsin(p0 + idx * tsin(p1)) * 0.9f + 0.25f * pk * tsin(p2 + 0.3f * tsin(p1));
            break;
        case IN_SLAP:                            /* the index snaps shut */
            x = tsin(p0 + idx * tsin(p1 + 0.25f * tsin(p1))) * 1.1f;
            break;
        case IN_NIGHT:                           /* a glass bell over a soft saw */
            x = tsin(p0 + idx * tsin(p2)) * 0.8f + out[i] * soft;
            break;
        }
        x = softclip(x * drive) * comp;
        SVF_TICK(fl, st, x, lo, bp);
        (void)bp;
        out[i] = in == IN_OUT ? lo * amp : lo;   /* (h1's amp is 1 in the others: lo itself) */
        if (in != IN_OUT) {
            p0 += d0; if (p0 >= 1.0f) p0 -= 1.0f;
        }
        if (in == IN_KEYS || in == IN_SLAP) {    /* (the piano's modulators: the same pitch, and fourteen times it) */
            p1 += d0; if (p1 >= 1.0f) p1 -= 1.0f;
        }
        if (in == IN_KEYS || in == IN_NIGHT) {
            p2 += dm; if (p2 >= 1.0f) p2 -= 1.0f;
        }
    }
    if (in != IN_OUT)
        v->ph[0] = p0;
    if (in == IN_KEYS || in == IN_SLAP)
        v->ph[1] = p1;
    if (in == IN_KEYS || in == IN_NIGHT)
        v->ph[2] = p2;
    v->s[0] = st[0]; v->s[1] = st[1];
}

static __attribute__((noinline))
void turbo_sum(h1_voice_t *v, f32 *restrict out, const Svf *fl, f32 k, f32 drive, f32 comp, f32 amp)
{
    turbo_loop(v, out, fl, IN_OUT, k, drive, comp, amp, 0.0f, 0.0f, 0.0f);
}
static inline __attribute__((always_inline))
void turbo_keys(h1_voice_t *v, f32 *restrict out, const Svf *fl, f32 drive, f32 comp, f32 d0, f32 fmi, f32 pk)
{
    turbo_loop(v, out, fl, IN_KEYS, 1.0f, drive, comp, 1.0f, d0, fmi, pk);
}
static inline __attribute__((always_inline))
void turbo_slap(h1_voice_t *v, f32 *restrict out, const Svf *fl, f32 drive, f32 comp, f32 d0, f32 fmi, f32 pk)
{
    turbo_loop(v, out, fl, IN_SLAP, 1.0f, drive, comp, 1.0f, d0, fmi, pk);
}
static inline __attribute__((always_inline))
void turbo_night(h1_voice_t *v, f32 *restrict out, const Svf *fl, f32 drive, f32 comp, f32 d0, f32 fmi, f32 pk)
{
    turbo_loop(v, out, fl, IN_NIGHT, 1.0f, drive, comp, 1.0f, d0, fmi, pk);
}

static void turbo_render(h1_voice_t *v, const void *par, const h1_blk_t *b, f32 *restrict out, int n)
{
    const turbo_par_t *D = par;
    Svf fl = {0.0f, 0.0f, D->a1, D->a2, D->a3};
    f32 dt = (f32)n * b->isr, pitch = v->pitch + b->bend + D->wow, f, d0, d1 = 0.0f, d2 = 0.0f;
    f32 pk = v->s[2], amp = 1.0f, fmi = D->fmi * VEL_FM(v), pw = 0.5f, k = 1.0f;
    int algo = b->algo;

    switch (algo) {
    default: break;
    case TURBO_SLAP: pitch -= 12.0f; break;
    case TURBO_BRASS: pitch -= 0.5f * qm_exp2_fine(-v->age * 18.0f); break;            /* BRASS scoops up into the note */
    case TURBO_MALL: amp = sat(v->age * 3.5f); break;                            /* MALL: slow, wide, half asleep */
    case TURBO_LEAD:
        v->s[3] = fractf(v->s[3] + 5.4f * dt);
        pitch += 0.22f * tsin(v->s[3]) * sat(v->age * 3.0f - 0.6f);
        pw = 0.5f + 0.38f * tsin(v->s[3] * 0.23f + v->r2);
        break;
    case TURBO_ARCADE:                           /* ARCADE: the note comes back on every sixteenth, an octave up, fading */
        amp = 0.45f + 1.1f * qm_exp2_fine(-fractf(D->step_ph + 0.001f) * 5.0f) * qm_exp2_fine(-v->age * 1.2f);
        if (((int)(v->age * b->bpm * (1.0f / 15.0f))) & 1)
            pitch += 12.0f;
        break;
    }
    f = mtof(pitch);
    d0 = minf(f * b->isr, 0.45f);
    /* the detuned steps the algorithm's phases take (a phase it leaves silent still moves) */
    if (algo != TURBO_KEYS && algo != TURBO_SLAP) {
        d1 = minf(d0 * D->r1, 0.45f);
        if (algo != TURBO_NIGHT)
            d2 = minf(d0 * D->r2, 0.45f);
    }
    if (turbo_sweeps(algo)) {
        f32 cut = D->cut, q = 1.1f;
        if (algo == TURBO_BRASS) {
            cut *= 0.6f + 5.0f * sat(v->age * 11.0f) * (0.35f + 0.65f * pk);
            q = 1.5f;
        } else
            cut *= 1.0f + 5.0f * pk;
        svf_set(&fl, minf(cut, 15000.0f), q, b->isr);
    }

    /* the oscillators, a pass each; the phases h1 moves on are moved on, played or not */
    switch (algo) {
    default:                                     /* CRUISE, BRASS, MALL: three saws */
        k = 0.55f;
        h1_saw(out, &v->ph[0], d0, 1.0f, 0);
        h1_saw(out, &v->ph[1], d1, 1.0f, 1);
        h1_saw(out, &v->ph[2], d2, 1.0f, 1);
        break;
    case TURBO_KEYS: turbo_keys(v, out, &fl, D->drive, D->comp, d0, fmi, pk); break;
    case TURBO_SLAP: turbo_slap(v, out, &fl, D->drive, D->comp, d0, fmi, pk); break;
    case TURBO_LEAD:
        h1_pulse(out, &v->ph[0], d0, pw, 0.7f, 0);
        h1_saw(out, &v->ph[1], d1, 0.45f, 1);
        h1_turns(&v->ph[2], d2);
        break;
    case TURBO_ARCADE:
        h1_pulse(out, &v->ph[0], d0, 0.5f, 0.6f, 0);
        h1_pulse(out, &v->ph[1], d1, 0.25f, 0.4f, 1);
        h1_turns(&v->ph[2], d2);
        break;
    case TURBO_NIGHT:
        h1_saw(out, &v->ph[1], d1, 0.3f, 0);
        turbo_night(v, out, &fl, D->drive, D->comp, d0, fmi, pk);
        break;
    }
    if (algo != TURBO_KEYS && algo != TURBO_SLAP && algo != TURBO_NIGHT)
        turbo_sum(v, out, &fl, k, D->drive, D->comp, amp);   /* (amp 1 but for MALL's and ARCADE's) */
    v->s[2] = pk * D->fall;
}

#ifdef PLAT_HOST
void turbo_host_phases(const void *par, f32 phase[3]);
void turbo_host_phases(const void *par, f32 phase[3])
{
    const turbo_par_t *D = par;
    phase[0] = D->wow_ph;
    phase[1] = D->flut_ph;
    phase[2] = D->step_ph;
}
#endif

static const uint8_t TURBO_HIDX[H1_NALGO] = {0, 1, 2, 3, 4, 5, 6, 7};
static const f32 TURBO_GAIN[H1_NALGO] = {1.189f, 1.000f, 1.000f, 1.189f, 1.585f, 1.000f, 1.259f, 1.000f, 0.000f};

NAMES_H(TURBO_ALGO, 8, "cruise", "keys", "slap", "brass", "mall", "lead", "arcade", "night");
const h1_inst_t h1_turbo = {
    NM(turbo),
    {NM(chorus), NM(tape), NM(glare), NM(drive)},
    TURBO_ALGO, 0,
    8, {45, 20, 55, 25}, TURBO_HIDX,
    0.26f, TURBO_GAIN,
    sizeof(turbo_par_t), -1, -1, -1,
    0.0f,
    turbo_clock, turbo_seed, 0,
    turbo_block, turbo_note, turbo_render,
};
