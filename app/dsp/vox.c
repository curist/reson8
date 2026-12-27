/* SPDX-License-Identifier: MPL-2.0 */
/* VOX's source-filter voice (vox.h). No libm and no FMA: every exp, log,
 * root and cosine is a qm_* form, once a chunk; the run is multiplies, adds and table reads. */
#include "vox.h"
#include "qmath.h"
#include "vox_tab.h"                     /* build/gen: tools/gen_vox.py */

#define VOX_SR 22050.0f
#define VOX_DT ((float)VOX_CHUNK / 44100.0f)   /* a chunk's seconds */
#define VOX_OUT 0.75f                    /* the output's gain: a mid "a" held at 110-440 Hz peaks near 0.5 (not yet
                                          * levelled: tools/level_presets.py sets an engine's gain once presets exist) */
#define VOX_LOG2_220 7.78135971f
#define VOX_LOG2_32 5.0f                 /* the first level's base pitch (tools/gen_vox.py LEVELS) */
#define VOX_LOG2_4500 12.1357092f        /* the tilt's corner at BODY 0, and its fall to 2 kHz at BODY 1 */
#define VOX_LOG2_TILT_SPAN (-1.169925f)
#define VOX_BRIGHT_SLEW 0.10f            /* one-pole glide, ~14 ms time constant at 64 frames per chunk.
                                          * E_GLIDE's VOX entry is 0: VOX glides VOWEL, BODY, EFFORT, SOFT and CLOSE here. */
#define VOX_SLEW_SNAP 0.002f
#define VOX_VEL_EFFORT 8.0f              /* EFFORT knob units (of 127) either side of velocity 64: +8 at 127, -8 at 1 */
#define VOX_DROOP_TIME 0.10f             /* the release droop's rise (seconds) */
#define VOX_DROOP_CENTS 15.0f
#define VOX_DIP_HALF 0.45f               /* the legato vibrato dip's half-width (seconds) */
#define VOX_SWELL_RISE 1.0f              /* the swell's fixed rise from the note's start (seconds) */
#define VOX_SWELL_DB 1.5f                /* its depth at the start (dB) */
#define VOX_SWELL_LOG2 0.1660964047f     /* log2(10) / 20: dB to log2 gain */
#define VOX_DIP_STEP (VOX_DT / (2.0f * VOX_DIP_HALF))   /* a chunk of age in the dip cosine's turns */
/* the cubic Lagrange weights through the dip trajectory's grid points 0..3 at x = the chunk's phase / stride */
static const float VOX_DIP_W[3][4] = {
    {0.6015625f, 0.6015625f, -0.2578125f, 0.0546875f},
    {0.3125f, 0.9375f, -0.3125f, 0.0625f},
    {0.1171875f, 1.0546875f, -0.2109375f, 0.0390625f}
};

/* the draws: an LCG, uniform; bipolar in [-1, 1) and unipolar in [0, 1) */
static inline __attribute__((always_inline)) float vx_bip(uint32_t *r)
{
    *r = *r * 1664525u + 1013904223u;
    return (float)(int32_t)*r * (1.0f / 2147483648.0f);
}
static inline float vx_uni(uint32_t *r) { return 0.5f + 0.5f * vx_bip(r); }
static inline float vx_ss(float x)       /* smoothstep, clamped */
{
    x = x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x;
    return x * x * (3.0f - 2.0f * x);
}
static inline float vx_smax(float a, float b)   /* the cheap smooth maximum (the twin's: 0.5 (a + b + |a - b|)) */
{
    return 0.5f * (a + b + fm_fabsf(a - b));
}
static inline float vx_glide(float from, float to)   /* VOX's knob glide: VOX_BRIGHT_SLEW, snapping under VOX_SLEW_SNAP */
{
    const float d = to - from;
    return d < VOX_SLEW_SNAP && d > -VOX_SLEW_SNAP ? to : from + d * VOX_BRIGHT_SLEW;
}

/* up to n more points of the last legato change into the dips' grid, each the product of the changes before it. Its slots
 * are the 155 after the anchor it came at; the anchor's own is 1 */
static void vox_dip_step(vox_t *z, int n)
{
    unsigned j = z->dnext;
    for (; n > 0 && j < VOX_DIP_N; n--, j++) {
        const float age = (float)(VOX_DIP_STRIDE * (int)j - (int)z->dage);
        const float c = 0.75f + 0.25f * qm_res_cos(age * VOX_DIP_STEP);
        unsigned at = (unsigned)z->dfrom + j;
        if (at >= VOX_DIP_N)
            at -= VOX_DIP_N;
        z->dip[at] = z->dfirst ? c : z->dip[at] * c;
    }
    z->dnext = (uint8_t)(j < VOX_DIP_N ? j : 0u);
}

void vox_note(vox_t *z, uint32_t seed, int kind, int vel)
{
    vel = vel < 1 ? 1 : vel > 127 ? 127 : vel;
    if (kind == VOX_LEGATO) {               /* (the state, the draws and the vibrato run on; the vibrato dips) */
        z->f.vel = (uint8_t)vel;
        z->toned = 0;
        if (z->dnext)                       /* (the change before, whole first: a point's factors keep their order) */
            vox_dip_step(z, VOX_DIP_N);
        z->dfirst = (uint8_t)(z->dlive == 0);
        if (z->dfirst)
            z->dip[z->dhead] = 1.0f;
        z->dnext = 1;
        z->dfrom = z->dhead;
        z->dage = z->dphase;
        z->dlive = VOX_DIP_N * VOX_DIP_STRIDE;   /* (every slot it touches is behind the anchor by then) */
        return;
    }
    if (kind == VOX_FRESH) {
        uint32_t *w = (uint32_t *)z, *const dip = (uint32_t *)z->dip;
        while (w < dip)                     /* (no memset: the device's toolchain has no <string.h>) */
            *w++ = 0u;
        z->ta = z->tb = 0;                         /* no table until vox_chunk takes its base (silence meanwhile) */
        z->sa = z->sb = (uint8_t)(32 - VOX_LVL_BITS[0]);
    } else {                                /* VOX_RESTRIKE: keep the audio, filter, phase, table and knob-glide state */
        z->m.t = 0.0f;
        z->m.jit = z->m.wan = z->m.shim = z->m.vdr = z->m.ddr = 0.0f;
        z->m.fw[0] = z->m.fw[1] = z->m.fw[2] = 0.0f;
        z->dhead = 0;
        z->dphase = 0;
        z->dlive = 0;
        z->dnext = 0;
        z->toned = 0;
        z->m.relt = 0.0f;
        z->rel = 0;
    }
    z->f.vel = (uint8_t)vel;
    z->m.crng = seed * 2654435761u + 1u;
    z->nrng = seed * 40503u + 7777u;
    z->m.vdl = 0.25f + 0.15f * vx_uni(&z->m.crng);     /* the vibrato's onset 250-400 ms, its fade-in 300-500 ms */
    z->m.vfd = 0.30f + 0.20f * vx_uni(&z->m.crng);
    z->m.vph = vx_uni(&z->m.crng);
    z->sc = 30.0f + 50.0f * vx_uni(&z->m.crng);      /* the scoop: 30-80 cents over 50-100 ms */
    z->sd = 0.05f + 0.05f * vx_uni(&z->m.crng);
}

/* what the glided knobs and the velocity alone set, made when one of them moves (vox_chunk: a held voice's rest): BODY's,
 * EFFORT's and the velocity's part, then VOWEL's, which takes BODY's too (an LFO on VOWEL moves that one alone) */
static __attribute__((noinline)) void vox_tone(vox_form_t *f)
{
    float eff, x;
    /* the tilt: BODY's corner, 4.5 kHz .. 2 kHz, EFFORT +-1 octave around it; velocity lifts EFFORT */
    eff = f->ee + (VOX_VEL_EFFORT * ((float)f->vel - 64.0f) / 63.0f) / 127.0f;
    x = VOX_LOG2_4500 + fm_minf(f->eb, 1.0f) * VOX_LOG2_TILT_SPAN + 2.0f * (eff - 0.5f);
    if (f->es > 0.0f)                        /* SOFT: down to 2.25 octaves lower, the first two formants wider (vox_vowel) */
        x -= 2.25f * f->es;
    x = qm_exp2(x);
    f->tc = qm_coef(6.28318531f * (x < 9000.0f ? x : 9000.0f) / VOX_SR);
    f->scale = 0.82f + 0.36f * f->eb;        /* (the formants' scale, the bandwidths by its root) */
    f->sqs = qm_sqrt(f->scale);
}
/* the formants: the vowel morphed in log frequency between its neighbours (u o a e i at 0 32 64 96 127) */
static __attribute__((noinline)) void vox_vowel(vox_form_t *f)
{
    const float sqs = f->sqs;
    const float *p, *q;
    float v, w;
    int vi, k;
    v = f->ev * 127.0f;
    v = v < 0.0f ? 0.0f : v > 127.0f ? 127.0f : v;
    if (v <= 32.0f) {
        vi = 0;
        w = v * (1.0f / 32.0f);
    } else if (v <= 64.0f) {
        vi = 1;
        w = (v - 32.0f) * (1.0f / 32.0f);
    } else if (v <= 96.0f) {
        vi = 2;
        w = (v - 64.0f) * (1.0f / 32.0f);
    } else {
        vi = 3;
        w = (v - 96.0f) * (1.0f / 31.0f);
    }
    p = VOX_VOWEL[vi];
    q = VOX_VOWEL[vi + 1];
    for (k = 0; k < 3; k++) {
        f->fl0[k] = p[k] + w * (q[k] - p[k]);
        f->bw0[k] = (p[3 + k] + w * (q[3 + k] - p[3 + k])) * sqs;
        f->lv[k] = p[6 + k] + w * (q[6 + k] - p[6 + k]);
    }
    /* BODY past 127, a smaller singer: eased in to 177, where the levels stop; the scale goes on to 200 */
    if (f->eb > 1.0f) {
        const float a = vx_ss((f->eb - 1.0f) * 2.54f);
        f->fl0[0] += 0.052f * a;
        f->lv[1] *= 1.0f + 0.95f * a;
        f->bw0[1] *= 1.0f - 0.36f * a;
        f->fl0[2] += 0.058f * a;
        f->bw0[2] += 110.0f * a;
        f->lv[2] *= 1.0f + 3.5f * a;
    }
    if (f->es > 0.0f) {
        f->bw0[0] *= 1.0f + 0.50f * f->es;
        f->bw0[1] *= 1.0f + 0.35f * f->es;
    }
    if (f->ec > 0.0f) {                      /* CLOSE: toward closed lips (264, 1000, 2250 Hz; levels .72 .16 .16) */
        static const float nf[3] = {8.0444f, 9.9658f, 11.1357f};
        static const float nb[3] = {80.0f, 220.0f, 280.0f};
        static const float nl[3] = {-0.473931342f, -2.643852f, -2.643852f};   /* (qm_log2 of them) */
        for (k = 0; k < 3; k++) {
            const float lg = qm_log2(f->lv[k]);
            f->fl0[k] += f->ec * (nf[k] - f->fl0[k]);
            f->bw0[k] += f->ec * (nb[k] - f->bw0[k]);
            f->lv[k] = qm_exp2(lg + f->ec * (nl[k] - lg));
        }
    }
    f->lv[1] = -f->lv[1];                    /* (the parallel form's signs, + - +) */
}

/* the three resonators' coefficients at the pitch f0 and the rate sr: the formants' wander fw (+-1.2 %, hw its depth), the F1
 * rule, the widening by f0, then drumline's reso_set form with the unit peak gain. Not static: tools/size_fns.py builds a
 * static function that only cold ones call for size, and this one is 15 calls to the qm_* then */
void vox_poles(vox_pole_t *o, const vox_form_t *z, const float *fw, float f0, float hw, float sr)
{
    float low = 1.1f * f0;                   /* the least this formant may be */
    int k;
    for (k = 0; k < 3; k++) {
        const float r = qm_decay(3.14159265f * (z->bw0[k] + 0.10f * f0) / sr);
        float f = vx_smax(qm_exp2(z->fl0[k] + hw * fw[k]) * z->scale, low), cs;
        low = k == 0 ? 1.4f * f : f + 450.0f;
        f = fm_minf(f < 9900.0f ? f : 9900.0f, 0.48f * sr);   /* (the top: under 0.45 x 22,050 Hz, after the F1 rule lifts it) */
        cs = qm_res_cos(f / sr);
        o->c1[k] = 2.0f * r * cs;
        o->c2[k] = -r * r;
        o->g[k] = z->lv[k] * (1.0f - r) * qm_sqrt(1.0f - 2.0f * r * (2.0f * cs * cs - 1.0f) + r * r);
    }
    /* (a small singer's high note: its fourth harmonic reaches F3 and would ring, so that one's level eases off) */
    if (z->eb > 1.0f && f0 > 530.0f)
        o->g[2] *= 1.0f - 0.64f * vx_ss((z->eb - 1.0f) * 2.54f) * vx_ss((f0 - 530.0f) / 300.0f);
}

/* a chunk of the gestures: the draws, the vibrato's turn, and the cents they add to the pitch. The vibrato (vib its knob,
 * 5.5 Hz, its rate +-5 % and depth +-15 %, delayed and faded in, dv its dip), jitter (4 cents rms, clipped at 15), the
 * 5-cent wander, scoop the cents it lacks still, and with rel the release droop (15 cents over 0.10 s); h: HUMAN over 64, the
 * spike's amounts. The noises are one-poles at the chunk rate on a uniform draw (rms 0.577): each scale turns its output's
 * rms into the spike's figure (tools/gen_vox.py's coefficients, sqrt(a / (2 - a))) */
static __attribute__((noinline)) float vox_gest(vox_gest_t *m, float vib, float h, float dv, float scoop, int rel)
{
    float x, cents = 0.0f;
    uint32_t rng = m->crng;
    m->jit += VOX_K_JIT * (vx_bip(&rng) - m->jit);
    m->wan += VOX_K_WAN * (vx_bip(&rng) - m->wan);
    m->shim += VOX_K_SHIM * (vx_bip(&rng) - m->shim);
    m->vdr += VOX_K_DRIFT * (vx_bip(&rng) - m->vdr);
    m->ddr += VOX_K_DRIFT * (vx_bip(&rng) - m->ddr);
    m->fw[0] += VOX_K_FWAN * (vx_bip(&rng) - m->fw[0]);
    m->fw[1] += VOX_K_FWAN * (vx_bip(&rng) - m->fw[1]);
    m->fw[2] += VOX_K_FWAN * (vx_bip(&rng) - m->fw[2]);
    m->crng = rng;
    m->vph += 5.5f * (1.0f + 1.66f * m->vdr) * VOX_DT;
    m->vph -= (float)(int)m->vph;
    x = m->t - m->vdl;
    if (x > 0.0f && vib > 0.0f)              /* (before its onset, and at 0, there is none to make) */
        cents = (vib * (1.0f / 127.0f)) * 63.5f * (1.0f + 4.97f * m->ddr) *
                ((x < m->vfd ? vx_ss(x / m->vfd) : 1.0f) * dv) * qm_sin_turns(m->vph);
    x = 20.6f * m->jit;
    x = (x > 15.0f ? 15.0f : x < -15.0f ? -15.0f : x) + 128.0f * m->wan - scoop;
    if (rel) {
        x += -VOX_DROOP_CENTS * vx_ss(m->relt * (1.0f / VOX_DROOP_TIME));
        m->relt += VOX_DT;
    } else {
        m->relt = 0.0f;
    }
    return cents + h * x;
}
/* the level: the low notes' lift (220 / f0)^0.35, shimmer (0.35 dB), the swell (1.5 dB from the start) */
static __attribute__((noinline)) float vox_level(const vox_gest_t *m, float lf0, float h)
{
    float gain = VOX_GLOT_GAIN * VOX_OUT * qm_exp2(0.35f * (VOX_LOG2_220 - lf0)) * (1.0f + 0.249f * h * m->shim);
    if (m->t < VOX_SWELL_RISE)               /* (risen: exactly 1) */
        gain *= qm_exp2((VOX_SWELL_DB * vx_ss(m->t * (1.0f / VOX_SWELL_RISE)) - VOX_SWELL_DB) * VOX_SWELL_LOG2);
    return gain;
}
/* the source's two levels, the octave below the pitch (log2 Hz) and the one above, crossfaded by where it sits: the lower
 * one, *xw the way to the other, Q15 */
static int vox_oct(float lf0, int32_t *xw)
{
    float oct = lf0 - VOX_LOG2_32, x;
    int lvl;
    oct = oct < 0.0f ? 0.0f : oct;
    lvl = (int)oct;
    x = oct - (float)lvl;
    if (lvl >= VOX_NLEVEL - 1) {
        lvl = VOX_NLEVEL - 2;
        x = 1.0f;
    }
    *xw = (int32_t)(x * 32768.0f);
    return lvl;
}

void vox_chunk(vox_t *z, const int16_t *glot, const float *kn, float freq)
{
    const float h = kn[VOX_HUMAN_K] * (1.0f / 64.0f), vib = kn[VOX_VIB_K];
    const float ev = kn[VOX_VOWEL_K] * (1.0f / 127.0f), eb = kn[VOX_BODY_K] * (1.0f / 127.0f);
    const float ee = kn[VOX_EFFORT_K] * (1.0f / 127.0f);
    const float es = kn[VOX_SOFT_K] * (1.0f / 127.0f), ec = kn[VOX_CLOSE_K] * (1.0f / 127.0f);
    float lf0, f0, dv = 1.0f, scoop = 0.0f;
    int lvl, vowel = 0;
    /* the glided knobs (VOWEL, BODY, EFFORT, SOFT, CLOSE; snapped at the note's first chunk), the stepped ones read raw */
    if (!z->kinit) {
        z->f.ev = ev;
        z->f.eb = eb;
        z->f.ee = ee;
        z->f.es = es;
        z->f.ec = ec;
        z->kinit = 1;
    } else {
        vowel = z->f.ev != ev;
        if (vowel)
            z->f.ev = vx_glide(z->f.ev, ev);
        if (z->f.ec != ec) {
            z->f.ec = vx_glide(z->f.ec, ec);
            vowel = 1;
        }
        if (z->f.es != es) {
            z->f.es = vx_glide(z->f.es, es);
            z->toned = 0;
        }
        if (z->f.eb != eb || z->f.ee != ee) {
            z->f.eb = vx_glide(z->f.eb, eb);
            z->f.ee = vx_glide(z->f.ee, ee);
            z->toned = 0;
        }
    }
    if (!z->toned) {
        vox_tone(&z->f);
        z->toned = 1;
        vowel = 1;
    }
    if (vowel)
        vox_vowel(&z->f);

    if (z->dnext)
        vox_dip_step(z, VOX_DIP_STEPS);
    if (z->dlive && z->m.t > z->m.vdl && vib > 0.0f) {   /* the legato changes' dip product at this chunk's phase */
        const unsigned p = z->dphase;
        if (p == 0) {
            dv = z->dip[z->dhead];
        } else {
            float g[4];
            unsigned j;
            for (j = 0; j < 4; j++) {
                unsigned at = (unsigned)z->dhead + j;
                if (at >= VOX_DIP_N)
                    at -= VOX_DIP_N;
                g[j] = z->dip[at];
            }
            dv = VOX_DIP_W[p - 1][0] * g[0] + VOX_DIP_W[p - 1][1] * g[1] + VOX_DIP_W[p - 1][2] * g[2] +
                 VOX_DIP_W[p - 1][3] * g[3];
            dv = dv < 0.0f ? 0.0f : dv > 1.0f ? 1.0f : dv;
        }
    }
    if (z->m.t < z->sd)                      /* the scoop into the note */
        scoop = z->sc * (1.0f - vx_ss(z->m.t / z->sd));
    lf0 = qm_log2(freq > 20.0f ? freq : 20.0f) + vox_gest(&z->m, vib, h, dv, scoop, z->rel) * (1.0f / 1200.0f);
    f0 = qm_exp2(lf0);
    f0 = f0 < 8000.0f ? f0 : 8000.0f;
    z->inc = (uint32_t)(int32_t)(f0 * (4294967296.0f / VOX_SR));

    lvl = vox_oct(lf0, &z->xw);
    if (glot) {                                  /* (the region's table: 0 renders the chunk silent, vox_run's test) */
        z->ta = glot + VOX_LVL_AT[lvl];
        z->tb = glot + VOX_LVL_AT[lvl + 1];
    } else {
        z->ta = z->tb = 0;
        z->last = 0.0f;                         /* (no owed frame carried out of silence) */
        z->half = 0;
    }
    z->sa = (uint8_t)(32 - VOX_LVL_BITS[lvl]);
    z->sb = (uint8_t)(32 - VOX_LVL_BITS[lvl + 1]);

    z->gsrc = vox_level(&z->m, lf0, h);
    vox_poles(&z->p, &z->f, z->m.fw, f0, 0.70f * h, VOX_SR);

    /* the breath's level tracker (60 ms on the voice's mean square: it runs at the chunk rate whether or not AIR is
     * on, so the breath starts at the voice's level); AIR > 0 alone adds the onset burst (12 ms up, 75 ms down) and
     * the gating faded out from 250 to 500 Hz. AIR scales the burst and sustained breath together. */
    if (z->nacc) {
        z->trk += VOX_K_TRACK * (z->acc / (float)z->nacc - z->trk);
        z->acc = 0.0f;
        z->nacc = 0;
    }
    z->air = (uint8_t)(kn[VOX_AIR_K] > 0.0f);
    if (z->air) {
        float d;
        z->burst = fm_minf(z->m.t * (1.0f / 0.012f), 1.0f) * qm_decay(z->m.t * (1.0f / 0.075f));
        z->bgain = 8.0f / 2147483648.0f * (kn[VOX_AIR_K] * (1.0f / 127.0f)) *
                   (0.077f * qm_sqrt(z->trk > 0.0f ? z->trk : 0.0f) + 0.02f * z->burst);
        d = 0.6f * fm_minf(fm_maxf((500.0f - f0) * (1.0f / 250.0f), 0.0f), 1.0f);
        z->gate0 = 1.0f - d;
        z->gated = d;
    }
    z->m.t += VOX_DT;
    if (z->dlive)
        z->dlive--;
    if (++z->dphase == VOX_DIP_STRIDE) {     /* next chunk's anchor: drop the passed slot and start the new far one */
        const unsigned at = z->dhead;
        z->dphase = 0;
        z->dhead = (uint8_t)(at + 1u < VOX_DIP_N ? at + 1u : 0u);
        z->dip[at] = 1.0f;
    }
}

/* The run in passes over a call's half-rate samples (n at most VX_HALF), so that each keeps its values in registers and has
 * two chains at least to fill the float unit's latency: the source with its tilt, the breath's noise, its gating, the
 * first two resonators, then the third with the sum, the tracker and the x2. The only feedback is each stage's own. */
#define VX_HALF (VOX_CHUNK / 2)

/* the two levels read at the phase ph, crossfaded: Q15. fa, fb: 17 less their lengths' log2 */
static inline __attribute__((always_inline)) int32_t vox_glot(const int16_t *ta, const int16_t *tb, unsigned fa, unsigned fb,
                                                              int32_t xw, uint32_t ph)
{
    const uint32_t pa = ph >> fa, pb = ph >> fb;     /* (the place in each level, Q15) */
    const int16_t *a = ta + (pa >> 15), *b = tb + (pb >> 15);
    const int32_t va = a[0] + (((a[1] - a[0]) * (int32_t)(pa & 0x7FFFu)) >> 15);
    const int32_t vb = b[0] + (((b[1] - b[0]) * (int32_t)(pb & 0x7FFFu)) >> 15);
    return va + (((vb - va) * xw) >> 15);
}
static inline void vox_src(vox_t *z, float *restrict x, int n)
{
    const int16_t *ta = z->ta, *tb = z->tb;
    const unsigned fa = z->sa - 15u, fb = z->sb - 15u;
    const int32_t xw = z->xw;
    const uint32_t inc = z->inc;
    const float gsrc = z->gsrc, tc = z->f.tc;
    uint32_t ph = z->ph;
    float tz = z->tz;
    int i;
#pragma clang loop unroll(disable)                   /* (two a turn reload what one keeps) */
    for (i = 0; i < n; i++) {
        tz += tc * ((float)vox_glot(ta, tb, fa, fb, xw, ph) * gsrc - tz);
        *x++ = tz;
        ph += inc;
    }
    z->tz = tz;
}

/* the breath added to x; s: room for the noise. ph is the source's at the call's start */
static inline void vox_air(vox_t *z, float *restrict x, float *restrict s, int n)
{
    const float *noise = s;
    int i;
    {
        uint32_t nr = z->nrng;
        float hx = z->hx, hy = z->hy, l1 = z->l1, l2 = z->l2;
#pragma clang loop unroll_count(2)
        for (i = 0; i < n; i++) {
            float nz, l;
            nr = nr * 1664525u + 1013904223u;
            nz = (float)(int32_t)nr;
            hy = VOX_HP_A * (hy + nz - hx);
            hx = nz;
            l = VOX_LP_G * hy + VOX_LP_K1 * l1 + VOX_LP_K2 * l2;
            l2 = l1;
            l1 = l;
            *s++ = l;
        }
        z->nrng = nr;
        z->hx = hx;
        z->hy = hy;
        z->l1 = l1;
        z->l2 = l2;
    }
    {
        const float bg = z->bgain, gt0 = z->gate0, gtd = z->gated;
        const uint32_t inc = z->inc;
        uint32_t ph = z->ph;
#pragma clang loop unroll_count(2)
        for (i = 0; i < n; i++) {
            *x++ += *noise++ * bg * (gt0 + gtd * VOX_FLOW[ph >> 26]);
            ph += inc;
        }
    }
}

/* the first two resonators' sum over x into s */
static inline void vox_res2(vox_t *z, const float *restrict x, float *restrict s, int n)
{
    const float g0 = z->p.g[0], a0 = z->p.c1[0], b0 = z->p.c2[0], g1 = z->p.g[1], a1 = z->p.c1[1], b1 = z->p.c2[1];
    float p0 = z->y1[0], q0 = z->y2[0], p1 = z->y1[1], q1 = z->y2[1];
    int i;
#pragma clang loop unroll_count(2)
    for (i = 0; i < n; i++) {
        const float in = *x++;
        const float y0 = g0 * in + a0 * p0 + b0 * q0;
        const float y1 = g1 * in + a1 * p1 + b1 * q1;
        q0 = p0;
        q1 = p1;
        p0 = y0;
        p1 = y1;
        *s++ = y0 + y1;
    }
    z->y1[0] = p0;
    z->y2[0] = q0;
    z->y1[1] = p1;
    z->y2[1] = q1;
}

/* the third resonator over x, the sum with s, the tracker's squares (whether or not the breath is on) and the x2: two
 * output frames a sample */
static __attribute__((noinline)) void vox_out(vox_t *z, const float *restrict x, const float *restrict s,
                                              float *restrict out, int n)
{
    const float g = z->p.g[2], a = z->p.c1[2], b = z->p.c2[2];
    float p = z->y1[2], q = z->y2[2], acc = z->acc, last = z->last;
    int i;
#pragma clang loop unroll_count(2)
    for (i = 0; i < n; i++) {
        const float y = g * *x++ + a * p + b * q, v = *s++ + y;
        q = p;
        p = y;
        acc += v * v;
        *out++ = 0.5f * (last + v);
        *out++ = v;
        last = v;
    }
    z->y1[2] = p;
    z->y2[2] = q;
    z->acc = acc;
    z->last = last;
}

void vox_run(vox_t *z, float *out, int m)
{
    float x[VX_HALF], s[VX_HALF];
    if (!z->ta || !z->tb) {                  /* no glottal table latched (no region): silence for the call */
        int i;
        for (i = 0; i < m; i++)
            out[i] = 0.0f;
        return;
    }
    while (m > 0) {
        const int mm = m < VOX_CHUNK ? m : VOX_CHUNK;
        int left = mm, n;
        if (z->half) {                        /* (the frame the last call owes: the half-rate sample itself) */
            *out++ = z->last;
            left--;
        }
        n = (left + 1) >> 1;
        vox_src(z, x, n);
        if (z->air)
            vox_air(z, x, s, n);
        z->ph += z->inc * (uint32_t)n;
        vox_res2(z, x, s, n);
        vox_out(z, x, s, out, left >> 1);
        out += left & ~1;
        z->half = (uint8_t)(left & 1);
        if (z->half) {                        /* (an odd end: the half-way frame now, the sample itself owed) */
            float end[2];
            vox_out(z, x + n - 1, s + n - 1, end, 1);
            *out++ = end[0];
        }
        z->nacc += n;
        m -= mm;
    }
}

/* ---- a released note in the tail pool (vox.h vox_slot_t) ---- */
#define VOX_OFF_K 0.9f                       /* (a new cycle's first difference gone in a millisecond or two) */
_Static_assert(!__builtin_offsetof(vox_form_t, ev) && __builtin_offsetof(vox_form_t, ec) == 4 * sizeof(float),
               "vox_form_t: the five glided knobs first, in VOX_FORM_K's order");
static const uint8_t VOX_FORM_K[5] = {VOX_VOWEL_K, VOX_BODY_K, VOX_EFFORT_K, VOX_SOFT_K, VOX_CLOSE_K};   /* the vowel's knobs */
static float vox_slot_at(const vox_slot_t *o, uint32_t ph)   /* the cycle at a phase */
{
    const uint32_t p = ph >> o->sh;
    const int16_t *a = o->tab + (p >> 15);
    return (float)(a[0] + (((a[1] - a[0]) * (int32_t)(p & 0x7FFFu)) >> 15));
}
_Static_assert(sizeof(vox_new_t) <= 2 * (VOX_TAB_N + 1), "vox_slot_t: n under sh and wait");
/* the cycle, at the rate its samples make at the pitch lf (log2 Hz): one turn of the source, then the tilt and each
 * resonator settled. A stage from rest over the turn ends in a state; the state s that repeats is the one a turn brings back
 * to itself, s = M s + that one, M the stage's own turn from its state alone; a turn from it is the settled sound */
static void vox_slot_make(vox_slot_t *o, const int16_t *glot, const vox_form_t *f, float lf)
{
    float y[VOX_TAB_N];
    vox_pole_t p;
    const float was = o->g == 0.0f ? 0.0f : vox_slot_at(o, o->ph) * o->g, f0 = qm_exp2(lf);
    float sr, tc, s = 0.0f, d, last, first, peak = 1e-9f;
    int32_t xw;
    int i, k, n = VOX_TAB_N, lvl;
    unsigned fa, fb;
    if ((float)(n / 2) * f0 > 0.5f * VOX_SR)   /* (from F3 up half the samples do: little is heard over 5.5 kHz) */
        n /= 2;
    sr = f0 * (float)n;
    o->sh = (uint8_t)(n == VOX_TAB_N ? 10 : 11);
    lvl = vox_oct(lf, &xw);
    fa = 17u - VOX_LVL_BITS[lvl];
    fb = 17u - VOX_LVL_BITS[lvl + 1];
    tc = 1.0f - qm_pow(1.0f - f->tc, VOX_SR / sr);
    for (i = 0; i < n; i++) {
        const int32_t x = vox_glot(glot + VOX_LVL_AT[lvl], glot + VOX_LVL_AT[lvl + 1], fa, fb, xw,
                                   (uint32_t)i << (o->sh + 15));
        o->tab[i] = (int16_t)x;
        s += tc * ((float)x - s);
        y[i] = 0.0f;
    }
    for (d = 1.0f - tc, i = n; i > 1; i >>= 1)
        d *= d;
    s /= 1.0f - d;
    for (i = 0; i < n; i++) {
        s += tc * ((float)o->tab[i] - s);
        o->tab[i] = (int16_t)(int)s;
    }
    vox_poles(&p, f, o->m.fw, f0, 0.70f / 64.0f * (float)o->k[VOX_HUMAN_K], sr);
    for (k = 0; k < 3; k++) {
        const float g = p.g[k], a = p.c1[k], b = p.c2[k];
        float u = 0.0f, v = 0.0f, m0 = a, m1 = b, m2 = 1.0f, m3 = 0.0f, x;
        for (i = 0; i < n; i++) {
            x = g * (float)o->tab[i] + a * u + b * v;
            v = u;
            u = x;
        }
        for (i = n; i > 1; i >>= 1) {        /* (M squared) */
            const float t = m1 * m2, w = m0 + m3;
            m0 = m0 * m0 + t;
            m3 = m3 * m3 + t;
            m1 *= w;
            m2 *= w;
        }
        d = 1.0f / ((1.0f - m0) * (1.0f - m3) - m1 * m2);
        x = ((1.0f - m3) * u + m1 * v) * d;
        v = (m2 * u + (1.0f - m0) * v) * d;
        u = x;
        for (i = 0; i < n; i++) {
            x = g * (float)o->tab[i] + a * u + b * v;
            v = u;
            u = x;
            y[i] += x;
        }
    }
    /* the straight line between two samples, as the cycle is read, is short of highs: put back here */
    for (i = 0; i < n; i++)
        peak = fm_maxf(peak, fm_fabsf(y[i]));
    d = 32767.0f / (peak * (4.0f / 3.0f));
    last = y[n - 1];
    first = y[0];
    for (i = 0; i < n; i++) {
        const float x = y[i];
        o->tab[i] = (int16_t)(int)(d * (x * (7.0f / 6.0f) - (last + (i + 1 < n ? y[i + 1] : first)) * (1.0f / 12.0f)));
        last = x;
    }
    o->tab[n] = o->tab[0];
    d = 1.0f / d;
    o->g *= d / fm_maxf(o->scale, 1e-20f);
    o->scale = d;
    o->off += was - vox_slot_at(o, o->ph) * o->g;
    o->lf = lf;
    o->wait = 7;
}
#define VOX_LF(semis) (((semis) - 69.0f) * (1.0f / 12.0f) + 8.78135971f)   /* log2 Hz */
int vox_slot_take(vox_slot_t *o, const vox_t *z, float semis, int vib, int human, float amp, int left, float end)
{
    const float *const glided = (const float *)(const void *)&z->f;   /* (VOX_FORM_K's five) */
    int k;
    if (!z->ta || !z->kinit || z->air || z->m.t < z->sd || z->dlive || z->dnext ||
        qm_exp2(z->f.fl0[2]) * z->f.scale > 0.4f * VOX_TAB_N * qm_exp2(VOX_LF(semis)))
        return 0;
    o->k[VOX_VIB_K] = (uint8_t)vib;
    o->k[VOX_HUMAN_K] = (uint8_t)human;
    o->k[VOX_AIR_K] = z->f.vel;
    for (k = 0; k < 5; k++)
        o->k[VOX_FORM_K[k]] = (uint8_t)(int)(glided[k] * 127.0f + 0.5f);
    o->m = z->m;
    o->inc = z->inc;
    o->ph = z->ph;
    o->lf = VOX_LF(semis);
    o->lvl = end;
    o->sh = 0;
    o->n.f = z->f;
    o->n.g = z->gsrc * amp;
    o->n.to = z->gsrc * end;
    o->n.last = z->last * amp;
    o->n.left = left;
    return 1;
}
void vox_slot_start(vox_slot_t *o, const int16_t *glot)
{
    const vox_new_t n = o->n;
    o->g = o->scale = o->off = 0.0f;
    vox_slot_make(o, glot, &n.f, o->lf);
    o->g = o->scale * n.g;
    o->off = (n.last - vox_slot_at(o, o->ph - o->inc) * o->g) * VOX_OFF_K;   /* (from the voice's last sample on) */
    o->gs = n.left < VOX_CHUNK ? (o->scale * n.to - o->g) / (float)(((n.left + 1) >> 1) + 1) : 0.0f;
}
void vox_slot_move(vox_slot_t *o, const int16_t *glot, float semis, const uint8_t *kb, float fall)
{
    const float lf = fm_maxf(VOX_LF(semis), 4.33f);   /* (20 Hz) */
    float h, lf0, f0;
    int k, moved = fm_fabsf(lf - o->lf) > 1.0f / 48.0f;   /* (a quarter tone) */
    if (kb) {
        o->k[VOX_VIB_K] = kb[VOX_VIB_K];
        o->k[VOX_HUMAN_K] = kb[VOX_HUMAN_K];
        for (k = 0; k < 5; k++)
            moved |= o->k[VOX_FORM_K[k]] != kb[VOX_FORM_K[k]];
    }
    if (o->wait && (o->wait > 5 || fm_fabsf(lf - o->lf) < 1.0f / 12.0f))   /* (a semitone on, the third chunk may: a fast bend
                                                      * takes a block, four, and its end is not left waiting) */
        o->wait--;
    else if (moved && glot) {
        vox_form_t f;
        for (k = 0; k < 5; k++) {            /* (as far as a voice's gets in eight chunks of VOX_BRIGHT_SLEW) */
            uint8_t *q = &o->k[VOX_FORM_K[k]];
            const int d = kb ? kb[VOX_FORM_K[k]] - *q : 0, n = (4 * (d < 0 ? -d : d) + 6) / 7;
            *q = (uint8_t)(*q + (d < 0 ? -n : n));
            ((float *)(void *)&f)[k] = (float)*q * (1.0f / 127.0f);
        }
        f.vel = o->k[VOX_AIR_K];
        vox_tone(&f);
        vox_vowel(&f);
        vox_slot_make(o, glot, &f, lf);
    }
    h = (float)o->k[VOX_HUMAN_K] * (1.0f / 64.0f);
    lf0 = lf + vox_gest(&o->m, (float)o->k[VOX_VIB_K], h, 1.0f, 0.0f, 1) * (1.0f / 1200.0f);
    f0 = qm_exp2(lf0);
    o->inc = (uint32_t)(int32_t)((f0 < 8000.0f ? f0 : 8000.0f) * (4294967296.0f / VOX_SR));
    o->lvl *= fall;
    o->gs = (o->lvl * o->scale * vox_level(&o->m, lf0, h) - o->g) * (2.0f / (float)VOX_CHUNK);
    o->m.t += VOX_DT;
}
void vox_slot_run(vox_slot_t *o, float *t, int m)
{
    const int16_t *const tab = o->tab;
    const unsigned sh = o->sh, at = sh + 15u;
    const uint32_t inc = o->inc;
    const float gs = o->gs;
    uint32_t ph = o->ph;
    float g = o->g, off = o->off;
    int i = (m + 1) >> 1;
#define READ(i) do { \
        const int16_t *const a = tab + (ph >> at); \
        const int32_t a0 = a[0], d = a[1] - a0; \
        t[i] = (float)(a0 + ((d * (int32_t)(ph >> sh & 0x7FFFu)) >> 15)) * g; \
        g += gs; \
        ph += inc; \
    } while (0)
    if (m & 1) {                                     /* (two samples a turn: an odd one is the first turn's second) */
        t--;
        goto odd;
    }
    if (i)
        do {
            READ(0);
odd:
            READ(1);
            t += 2;
        } while (--i);
#undef READ
    o->ph = ph;
    o->g = g;
    if (off == 0.0f)
        return;
    for (t -= m; m > 0; m--, t++) {
        *t += off;
        off *= VOX_OFF_K;
    }
    o->off = fm_fabsf(off) < 1e-6f ? 0.0f : off;
}
