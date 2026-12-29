/* SPDX-License-Identifier: MIT */
/* h1 - PIP: the chiptune instrument. Pulse, stepped triangle, wave RAM and shift-register
 * noise.
 *
 *   K1 SHAPE   pulse width (or the algorithm's own shape)
 *   K2 WOBBLE  delayed vibrato
 *   K3 ZAP     pitch sweep into each note, down or up
 *   K4 CRUNCH  sample-rate and bit reduction
 *
 * The sound half of h1 c7734d9 core/inst_pip.c (the picture, the creature of fat pixels, is not ported, nor its lines
 * in the comment above). Copyright (c) 2026 Jake Handy; MIT, app/dsp/h1/LICENSE. Adapted (docs/upstream/SYNC.md,
 * "h1"): the file-scope B is pip_par_t, the caller's, through `par`; Voice, Blk and NALGO are h1_voice_t, h1_blk_t
 * and H1_NALGO; the InstDef is an h1_inst_t. Three more:
 *   - PWM's sweep, h1's pwm_ph (one phase for all the instrument's voices, moved on in block), is the track's clock
 *     (pip_clock: synth.c synth_prepare) copied into the voice's own parameters at its note (pip_seed), which the voice
 *     then moves on in block as h1 does: the voices of a track sweep together, two tracks apart.
 *   - The wave table, built by h1 on its first block, is built once by pip_init (h1_init, from synth_init): two
 *     cores never race to build it.
 *   - CRUNCH, h1's post on the instrument's mix, is the track's Character amount (char_knob below; synth.c char_prep,
 *     the design's §5): pip_post is not ported. */
#include "h1_dsp.h"

/* ---- sound ------------------------------------------------------------------------------ */
/* the algorithms by h1's own numbers (the kernel's, the gate's and algo_gain's index) */
enum { PIP_PULSE, PIP_STAIRS, PIP_PWM, PIP_TRIAD, PIP_LEAP, PIP_WAVE, PIP_NOISE, PIP_DUO };

typedef struct {
    int algo, chord;
    f32 duty, vib, vibrate, zap, pwm, pwm_ph;
} pip_par_t;
_Static_assert(sizeof(pip_par_t) <= H1_PAR_MAX, "PIP's parameters must fit a voice's par");

static f32 pip_wt[4][32];

static const int8_t CHORDS[5][4] = {{0, 4, 7, 12}, {0, 3, 7, 12}, {0, 5, 7, 12}, {0, 7, 12, 19}, {0, 12, 24, 12}};

void pip_init(void)
{
    int i;
    for (i = 0; i < 32; i++) {
        f32 p = ((f32)i + 0.5f) / 32.0f;
        pip_wt[0][i] = sin_turns(p);
        pip_wt[1][i] = 0.55f * sin_turns(p) + 0.35f * sin_turns(2.0f * p) + 0.3f * sin_turns(3.0f * p);
        pip_wt[2][i] = 0.5f * (2.0f * p - 1.0f) + 0.5f * sin_turns(4.0f * p);
        pip_wt[3][i] = (p < 0.5f ? 0.6f : -0.6f) + 0.4f * sin_turns(3.0f * p);
    }
}

/* PWM's phase moved on: the one expression pip_block and the track's clock share, so they stay bit for bit together */
static inline f32 pip_pwm_step(f32 ph, f32 k0, f32 dt) { return fractf(ph + (0.12f + 5.0f * k0 * k0) * dt); }

static void pip_clock(f32 clk[H1_NCLK], const f32 k[4], f32 dt, f32 bpm)
{
    (void)bpm;
    clk[0] = pip_pwm_step(clk[0], k[0], dt);
}

static void pip_seed(void *par, const f32 clk[H1_NCLK], f32 last)
{
    (void)last;
    ((pip_par_t *)par)->pwm_ph = clk[0];
}

static void pip_block(void *par, const h1_blk_t *b)
{
    pip_par_t *D = par;
    D->algo = b->algo;
    D->duty = lerpf(0.5f, 0.06f, b->k[0]);
    D->vib = b->k[1] * b->k[1] * 0.9f;
    D->vibrate = 5.2f + b->k[1] * 2.2f;
    D->zap = (b->k[2] - 0.5f) * 2.0f;
    if (absf(D->zap) < 0.06f) D->zap = 0.0f;
    D->chord = iclamp((int)(b->k[0] * 4.99f), 0, 4);
    D->pwm_ph = pip_pwm_step(D->pwm_ph, b->k[0], b->step);
    D->pwm = 0.5f + 0.42f * tsin(D->pwm_ph);
}

static void pip_note(h1_voice_t *v, const void *par, const h1_blk_t *b)
{
    (void)par;
    (void)b;
    v->ph[2] = 0.0f;
    v->s[1] = 0.0f;
    if (!v->u[0]) v->u[0] = 1;
}

static void pip_render(h1_voice_t *v, const void *par, const h1_blk_t *b, f32 *restrict out, int n)
{
    const pip_par_t *D = par;
    f32 pitch = v->pitch + b->bend, f, dt, ph = v->ph[0];
    int i;
    /* delayed vibrato, then the zap */
    v->ph[2] = fractf(v->ph[2] + D->vibrate * (f32)n * b->isr);
    pitch += D->vib * tsin(v->ph[2]) * sat((v->age - 0.12f) * 4.0f);
    if (D->zap > 0.0f)
        pitch += D->zap * 26.0f * qm_exp2_fine(-v->age * 30.0f);
    else if (D->zap < 0.0f)
        pitch += D->zap * 14.0f * qm_exp2_fine(-v->age * 20.0f);

    switch (D->algo) {
    case PIP_TRIAD:                              /* a chord, one note at a time, very fast */
        pitch += (f32)CHORDS[D->chord][(int)(v->age * 44.0f) & 3];
        break;
    case PIP_LEAP:                               /* an octave blip in front of the note */
        if (v->age < 0.032f) pitch += 12.0f;
        break;
    default: break;
    }
    f = mtof(pitch);
    if (f > 0.45f * b->sr) f = 0.45f * b->sr;
    dt = f * b->isr;

    switch (D->algo) {
    default:
    case PIP_PULSE:
    case PIP_TRIAD:
    case PIP_LEAP: {
        f32 duty = D->algo == PIP_PULSE ? D->duty : (D->algo == PIP_TRIAD ? 0.25f : lerpf(0.5f, 0.12f, b->k[0]));
        h1_pulse(out, &v->ph[0], dt, duty, 1.0f, 0);
        return;
    }
    case PIP_STAIRS: {                           /* the 16-step triangle, skewed towards a saw */
        f32 pk = lerpf(0.5f, 0.95f, b->k[0]), ipk = 1.0f / pk, ifl = 1.0f / (1.0f - pk);
        for (i = 0; i < n; i++) {
            f32 x = ph < pk ? ph * ipk : (1.0f - ph) * ifl;
            out[i] = ((f32)(int)(x * 15.99f) * (1.0f / 7.5f) - 1.0f) * 1.25f;
            ph += dt;
            if (ph >= 1.0f) ph -= 1.0f;
        }
        break;
    }
    case PIP_PWM:                                /* the width sweeps by itself */
        h1_pulse(out, &v->ph[0], dt, D->pwm, 1.0f, 0);
        return;
    case PIP_WAVE: {                             /* 32 steps of 4 bits, morphing through four shapes */
        f32 m = b->k[0] * 2.999f;
        int a = (int)m;
        f32 fr = m - (f32)a;
        for (i = 0; i < n; i++) {
            int j = (int)(ph * 32.0f) & 31;
            f32 x = pip_wt[a][j] + (pip_wt[a + 1][j] - pip_wt[a][j]) * fr;
            out[i] = (f32)ifloor(x * 7.5f + 0.5f) * (1.0f / 7.5f) * 1.1f;
            ph += dt;
            if (ph >= 1.0f) ph -= 1.0f;
        }
        break;
    }
    case PIP_NOISE: {                            /* a shift register clocked by the key */
        f32 rate = minf(f * 8.0f * b->isr, 1.0f), acc = v->s[1];
        f32 amp = maxf(0.3f, qm_exp2_fine(-v->age * 9.0f)) * 1.1f;
        int shortm = b->k[0] >= 0.5f;
        uint32_t l = v->u[0];
        for (i = 0; i < n; i++) {
            acc += rate;
            if (acc >= 1.0f) {
                uint32_t bit = (l ^ (l >> (shortm ? 6 : 1))) & 1u;
                acc -= 1.0f;
                l = (l >> 1) | (bit << 14);
            }
            out[i] = (l & 1u) ? amp : -amp;
        }
        v->u[0] = l ? l : 1;
        v->s[1] = acc;
        break;
    }
    case PIP_DUO: {                              /* two pulses, detuned and then a fifth or an octave apart */
        f32 off = b->k[0] < 0.5f ? b->k[0] * 0.7f : (b->k[0] < 0.75f ? 7.0f : 12.0f);
        f32 dt2 = dt * qm_exp2_fine(off * (1.0f / 12.0f));
        if (dt2 > 0.45f) dt2 = 0.45f;
        h1_pulse(out, &v->ph[0], dt, 0.25f, 1.0f, 0);
        h1_pulse(out, &v->ph[1], dt2, 0.5f, 1.0f, 1);
        for (i = 0; i < n; i++)
            out[i] = 0.6f * out[i];
        return;
    }
    }
    v->ph[0] = ph;
}

#ifdef PLAT_HOST
float pip_host_pwm_ph(const void *par);
float pip_host_pwm_ph(const void *par) { return par ? ((const pip_par_t *)par)->pwm_ph : -1.0f; }   /* (synth_test) */
#endif

static const uint8_t PIP_HIDX[8] = {0, 1, 2, 3, 4, 5, 6, 7};   /* (X2's eight: h1's own, in its order) */
/* (h1 core/synth.c:29, PIP's row) */
static const f32 PIP_GAIN[8] = {0.841f, 1.000f, 1.000f, 1.000f, 0.841f, 1.585f, 1.000f, 1.000f};

NAMES_H(PIP_ALGO, 8, "pulse", "stairs", "pwm", "triad", "leap", "wave", "noise", "duo");
const h1_inst_t h1_pip = {
    NM(pip),
    {NM(shape), NM(wobble), NM(zap), NM(crunch)},
    PIP_ALGO, 0,
    8, {35, 20, 50, 0}, PIP_HIDX,
    0.2f, PIP_GAIN,
    sizeof(pip_par_t), -1, -1, 3,                /* no filter of its own; CRUNCH the track's Character amount */
    0.0f,
    pip_clock, pip_seed, 0,
    pip_block, pip_note, pip_render,
};
