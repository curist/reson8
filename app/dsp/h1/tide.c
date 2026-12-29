/* SPDX-License-Identifier: MIT */
/* h1 - TIDE: the pad. Detuned saws through a slow filter, and a night sea under whatever the
 * algorithm hangs in the sky. The keyboard lies across the water: every note lifts a swell at its
 * own place and lights a star above it.
 *
 *   K1 GLOW    filter cutoff                           the moon climbs and fills
 *   K2 HALO    resonance                               rings around it
 *   K3 DRIFT   detune and wander                       the sea gets choppy
 *   K4 SURGE   slow swells of filter and level         the whole sea heaves
 *
 * The sound half of h1 c7734d9 core/inst_tide.c (the picture is not ported). Copyright (c) 2026 Jake Handy; MIT,
 * app/dsp/h1/LICENSE. Adapted (docs/upstream/SYNC.md, "h1"): the file-scope D is tide_par_t, the caller's,
 * through `par`; Voice, Blk and CTRL are h1_voice_t, h1_blk_t and H1_CTRL; the InstDef is an h1_inst_t. And its
 * filter is the track's (the design's §5): the state-variable filter is gone from render with everything that only fed
 * it — the cutoff and Q, the octave terms (SURGE's swell of it, the bloom after the note, each algorithm's), the key
 * tracking, the cutoff's smoothing (s[4]), STORM's wandering cutoff (s[5]) and ECLIPSE's and FOG's band-pass mix. GLOW
 * and HALO offset the track's cutoff and resonance instead (cut_knob, res_knob: synth.c voice_chunk); the bloom and
 * the key tracking are the presets' filter envelope and TP_KTRK. The same cut is applied to the gate's reference
 * (tests/host/h1_ref/patches/tide-filter.patch). Its sub's and shimmer's sine is a rotation set from its phase
 * once a call (the 80 % line's rung 2; tests/host/h1_ref/patches/tide-rotate.patch). block makes what DRIFT, SURGE and
 * the algorithm make alone, when one of them moved (h1_blk_t.moved; h1 makes most of it in render, every call). */
#include "h1_dsp.h"

/* ---- sound ------------------------------------------------------------------------------ */
/* the algorithms by h1's own numbers (the kernel's, the gate's and algo_gain's index) */
enum { TIDE_MOON, TIDE_SUN, TIDE_ECLIPSE, TIDE_AURORA, TIDE_STORM, TIDE_FOG, TIDE_COMET, TIDE_ABYSS };

typedef struct {                                 /* made of the algorithm and the knobs alone */
    f32 r1, r2;                                  /* DRIFT: the second and the third saw's ratios to the first */
    f32 drift;                                   /* and how far a voice wanders */
    f32 rate, dip;                               /* SURGE: the swell's rate, Hz, and its depth */
} tide_par_t;
_Static_assert(sizeof(tide_par_t) <= H1_PAR_MAX, "TIDE's parameters must fit a voice's par");

/* (GLOW and HALO are the track's cutoff and resonance: synth.c voice_chunk, cut_knob and res_knob below) */
static void tide_block(void *par, const h1_blk_t *b)
{
    tide_par_t *D = par;
    f32 det = 0.03f + 0.42f * b->k[2] * b->k[2];         /* semitones */
    if (!b->moved)
        return;
    if (b->algo == TIDE_STORM) det *= 2.5f;
    D->r1 = qm_exp2_fine(det * (1.0f / 12.0f));
    D->r2 = qm_exp2_fine(-det * 0.8f * (1.0f / 12.0f));
    D->drift = b->k[2];
    D->rate = 0.07f + 0.5f * b->k[3] * b->k[3];
    D->dip = 0.4f * b->k[3];
}

static void tide_note(h1_voice_t *v, const void *par, const h1_blk_t *b)
{
    (void)par;
    (void)b;
    if (!v->u[0]) v->u[0] = 0x51ED270Bu + v->idx * 3571u;
    if (v->env < 0.001f) {
        v->s[0] = v->s[1] = 0.0f;
        v->ph[4] = v->r1;
        v->ph[5] = v->r2;
    }
}

/* The end of the sum, a loop for each thing an algorithm adds: out x k, that thing, then x amp. The sub's and the
 * shimmer's sine is a rotation set from its phase once a call from h1's accurate sin_turns (rung 2) */
static void tide_plain(f32 *restrict out, f32 k, f32 amp)
{
    for (int i = 0; i < H1_CTRL; i += 4)
        for (int j = i; j < i + 4; j++)
            out[j] = k * out[j] * amp;
}
static void tide_other(f32 *restrict out, const f32 *restrict add, f32 k, f32 amp)
{
    for (int i = 0; i < H1_CTRL; i += 2)
        for (int j = i; j < i + 2; j++)
            out[j] = (k * out[j] + add[j]) * amp;
}
static void tide_noise(f32 *restrict out, uint32_t *seed, f32 k, f32 nz, f32 amp)
{
    uint32_t u = *seed;
    for (int i = 0; i < H1_CTRL; i++)
        out[i] = (k * out[i] + nz * noise_s(&u)) * amp;
    *seed = u;
}
/* sub x the sine, and the octave over it x oct (sin 2a = 2 sin a cos a) */
static inline __attribute__((always_inline))
void tide_sine(f32 *restrict out, f32 pd, f32 dd, f32 k, f32 sub, int has_oct, f32 amp)
{
    f32 sn, cs, rs, rc;
    sincos_turns(pd, &sn, &cs);
    sincos_turns(dd, &rs, &rc);
    for (int i = 0; i < H1_CTRL; i++) {
        const f32 s0 = sn;
        out[i] = (k * out[i] + sub * (has_oct ? s0 + 0.6f * 2.0f * s0 * cs : s0)) * amp;
        sn = s0 * rc + cs * rs;
        cs = cs * rc - s0 * rs;
    }
}

static void tide_render(h1_voice_t *v, const void *par, const h1_blk_t *b, f32 *restrict out, int n)
{
    const tide_par_t *D = par;
    f32 pitch = v->pitch + b->bend, l2, amp, nz = 0.0f, sub = 0.0f, hi = 0.0f, duty = 0.5f;
    f32 da, db, dc, dd, shim = 0.0f;
    int algo = b->algo;

    /* each voice wanders a little by itself, and breathes on its own slow clock */
    v->s[3] += (rng_s(&v->u[0]) - v->s[3]) * 0.004f;
    v->s[2] += (v->s[3] - v->s[2]) * 0.01f;
    pitch += v->s[2] * D->drift * 2.2f;
    v->ph[4] = fractf(v->ph[4] + D->rate * (0.8f + 0.4f * v->r2) * (f32)n * b->isr);
    v->ph[5] = fractf(v->ph[5] + 0.31f * (f32)n * b->isr);
    l2 = tsin(v->ph[5]);
    amp = 1.0f - D->dip * (0.5f - 0.5f * tsin(v->ph[4] + 0.2f));

    switch (algo) {
    default: sub = 0.5f; break;                                       /* (MOON) */
    case TIDE_SUN: hi = 0.3f; break;
    case TIDE_ECLIPSE: duty = 0.5f + 0.38f * l2; break;
    case TIDE_AURORA: shim = sat(v->age * 0.6f) * (0.5f + 0.5f * l2); break;
    case TIDE_STORM: nz = 0.3f; break;
    case TIDE_FOG: nz = 0.9f; sub = 0.45f; break;
    case TIDE_COMET: pitch += 12.0f * qm_exp2_fine(-v->age * 8.0f); break;
    case TIDE_ABYSS: pitch -= 12.0f; sub = 0.9f; break;
    }
    if (algo == TIDE_FOG) amp *= 2.2f;

    da = minf(mtof(pitch) * b->isr, 0.45f);
    db = minf(da * D->r1, 0.45f);
    dc = da * D->r2;
    dd = sub > 0.0f ? da * 0.5f : (shim > 0.0f ? minf(da * 3.0f, 0.45f) : minf(da * 2.0f, 0.45f));

    /* the oscillators, a pass each; every phase moves on, played or not */
    f32 k = 0.36f, pd = v->ph[3], tmp[H1_CTRL];
    if (algo == TIDE_ECLIPSE) {
        k = 0.5f;
        h1_pulse(out, &v->ph[0], da, duty, 1.0f, 0);
        h1_pulse(out, &v->ph[1], db, 1.0f - duty * 0.9f, 1.0f, 1);
        h1_turns(&v->ph[2], dc);
    } else if (algo == TIDE_FOG) {
        k = 1.0f;
        h1_saw(out, &v->ph[0], da, 0.12f, 0);
        h1_turns(&v->ph[1], db);
        h1_turns(&v->ph[2], dc);
    } else {
        h1_saw(out, &v->ph[0], da, 1.0f, 0);
        h1_saw(out, &v->ph[1], db, 1.0f, 1);
        h1_saw(out, &v->ph[2], dc, 1.0f, 1);
    }
    if (algo == TIDE_SUN)
        h1_saw(tmp, &v->ph[3], dd, hi, 0);
    else
        h1_turns(&v->ph[3], dd);

    switch (algo) {
    case TIDE_SUN: tide_other(out, tmp, k, amp); break;
    case TIDE_STORM: tide_noise(out, &v->u[0], k, nz, amp); break;
    case TIDE_FOG:
        tide_sine(out, pd, dd, k, sub, 0, 1.0f);
        tide_noise(out, &v->u[0], 1.0f, nz, amp);
        break;
    case TIDE_ECLIPSE:
    case TIDE_COMET: tide_plain(out, k, amp); break;
    case TIDE_AURORA:
        if (shim > 0.0f)
            tide_sine(out, pd, dd, k, 0.16f * shim, 1, amp);
        else
            tide_plain(out, k, amp);
        break;
    default: tide_sine(out, pd, dd, k, sub, 0, amp); break;
    }
}

/* (h1 core/synth.c:30, TIDE's row, by h1's own algorithm numbers) */
static const f32 TIDE_GAIN[8] = {1.000f, 1.000f, 1.334f, 1.259f, 0.891f, 1.334f, 1.259f, 0.841f};
/* X2's seven: FOG (h1's 5, TIDE_FOG) left out by the owner's ear before the engine shipped (2026-11-25, the TIDE-fit round:
 * neither h1's nor ours kept); its code stays, unreached, as the gate's reference has it */
static const uint8_t TIDE_HIDX[7] = {TIDE_MOON, TIDE_SUN, TIDE_ECLIPSE, TIDE_AURORA, TIDE_STORM, TIDE_COMET,
                                     TIDE_ABYSS};

NAMES(TIDE_ALGO, 7, "moon", "sun", "eclipse", "aurora", "storm", "comet", "abyss");
const h1_inst_t h1_tide = {
    NM(tide),
    {NM(glow), NM(halo), NM(drift), NM(surge)},
    TIDE_ALGO, 0,
    7, {55, 25, 35, 30}, TIDE_HIDX,
    0.3f, TIDE_GAIN,
    sizeof(tide_par_t), 0, 1, -1,                /* GLOW the track's cutoff, HALO its resonance */
    7.3f,                                        /* (GLOW's span: its own filter's octaves) */
    0, 0, 0,
    tide_block, tide_note, tide_render,
};
