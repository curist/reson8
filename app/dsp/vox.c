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
                                          * E_GLIDE's VOX entry is 0: VOX glides VOWEL, BODY and EFFORT here. */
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
        z->vel = (uint8_t)vel;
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
        z->t = 0.0f;
        z->jit = z->wan = z->shim = z->vdr = z->ddr = 0.0f;
        z->fw[0] = z->fw[1] = z->fw[2] = 0.0f;
        z->dhead = 0;
        z->dphase = 0;
        z->dlive = 0;
        z->dnext = 0;
        z->toned = 0;
        z->relt = 0.0f;
        z->rel = 0;
    }
    z->vel = (uint8_t)vel;
    z->crng = seed * 2654435761u + 1u;
    z->nrng = seed * 40503u + 7777u;
    z->vdl = 0.25f + 0.15f * vx_uni(&z->crng);     /* the vibrato's onset 250-400 ms, its fade-in 300-500 ms */
    z->vfd = 0.30f + 0.20f * vx_uni(&z->crng);
    z->vph = vx_uni(&z->crng);
    z->sc = 30.0f + 50.0f * vx_uni(&z->crng);      /* the scoop: 30-80 cents over 50-100 ms */
    z->sd = 0.05f + 0.05f * vx_uni(&z->crng);
}

/* what the glided knobs and the velocity alone set, made when one of them moves (vox_chunk: a held voice's rest): BODY's,
 * EFFORT's and the velocity's part, then VOWEL's, which takes BODY's too (an LFO on VOWEL moves that one alone) */
static __attribute__((noinline)) void vox_tone(vox_t *z)
{
    float eff, x;
    /* the tilt: BODY's corner, 4.5 kHz .. 2 kHz, EFFORT +-1 octave around it; velocity lifts EFFORT */
    eff = z->ee + (VOX_VEL_EFFORT * ((float)z->vel - 64.0f) / 63.0f) / 127.0f;
    x = qm_exp2(VOX_LOG2_4500 + z->eb * VOX_LOG2_TILT_SPAN + 2.0f * (eff - 0.5f));
    z->tc = qm_coef(6.28318531f * (x < 9000.0f ? x : 9000.0f) / VOX_SR);
    z->scale = 0.82f + 0.36f * z->eb;        /* (the formants' scale, the bandwidths by its root) */
    z->sqs = qm_sqrt(z->scale);
}
/* the formants: the vowel morphed in log frequency between its neighbours (u o a e i at 0 32 64 96 127) */
static __attribute__((noinline)) void vox_vowel(vox_t *z)
{
    const float sqs = z->sqs;
    const float *p, *q;
    float v, w;
    int vi, k;
    v = z->ev * 127.0f;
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
        z->fl0[k] = p[k] + w * (q[k] - p[k]);
        z->bw0[k] = (p[3 + k] + w * (q[3 + k] - p[3 + k])) * sqs;
        z->lv[k] = p[6 + k] + w * (q[6 + k] - p[6 + k]);
    }
    z->lv[1] = -z->lv[1];                    /* (the parallel form's signs, + - +) */
}

/* the three resonators' coefficients at this chunk's pitch: the formants' wander (+-1.2 %, hw its depth), the F1 rule, the
 * widening by f0, then drumline's reso_set form with the unit peak gain. Not static: tools/size_fns.py builds a static
 * function that only vox_chunk calls for size, and this one is 15 calls to the qm_* then */
void vox_poles(vox_t *z, float f0, float hw)
{
    float low = 1.1f * f0;                   /* the least this formant may be */
    int k;
#pragma clang loop unroll(disable)
    for (k = 0; k < 3; k++) {
        const float r = qm_decay(3.14159265f * (z->bw0[k] + 0.10f * f0) / VOX_SR);
        float f = vx_smax(qm_exp2(z->fl0[k] + hw * z->fw[k]) * z->scale, low), cs;
        low = k == 0 ? 1.4f * f : f + 450.0f;
        f = f < 9900.0f ? f : 9900.0f;       /* (the top: under 0.45 x 22,050 Hz, after the F1 rule lifts it) */
        cs = qm_res_cos(f / VOX_SR);
        z->c1[k] = 2.0f * r * cs;
        z->c2[k] = -r * r;
        z->g[k] = z->lv[k] * (1.0f - r) * qm_sqrt(1.0f - 2.0f * r * (2.0f * cs * cs - 1.0f) + r * r);
    }
}

void vox_chunk(vox_t *z, const int16_t *glot, const float *kn, float freq)
{
    /* HUMAN: 64 the spike's amounts. The noises are one-poles at the chunk rate on a uniform draw (rms 0.577): each
     * scale below turns its output's rms into the spike's figure (tools/gen_vox.py's coefficients, sqrt(a / (2 - a))) */
    const float h = kn[VOX_HUMAN_K] * (1.0f / 64.0f), vib = kn[VOX_VIB_K];
    const float ev = kn[VOX_VOWEL_K] * (1.0f / 127.0f), eb = kn[VOX_BODY_K] * (1.0f / 127.0f);
    const float ee = kn[VOX_EFFORT_K] * (1.0f / 127.0f);
    float cents, lf0, f0, oct, x, gain, dv;
    uint32_t rng;
    int lvl, vowel = 0;
    /* the glided knobs (VOWEL, BODY, EFFORT; snapped at the note's first chunk), the stepped ones read raw */
    if (!z->kinit) {
        z->ev = ev;
        z->eb = eb;
        z->ee = ee;
        z->kinit = 1;
    } else {
        vowel = z->ev != ev;
        if (vowel)
            z->ev = vx_glide(z->ev, ev);
        if (z->eb != eb || z->ee != ee) {
            z->eb = vx_glide(z->eb, eb);
            z->ee = vx_glide(z->ee, ee);
            z->toned = 0;
        }
    }
    if (!z->toned) {
        vox_tone(z);
        z->toned = 1;
        vowel = 1;
    }
    if (vowel)
        vox_vowel(z);
    rng = z->crng;
    z->jit += VOX_K_JIT * (vx_bip(&rng) - z->jit);
    z->wan += VOX_K_WAN * (vx_bip(&rng) - z->wan);
    z->shim += VOX_K_SHIM * (vx_bip(&rng) - z->shim);
    z->vdr += VOX_K_DRIFT * (vx_bip(&rng) - z->vdr);
    z->ddr += VOX_K_DRIFT * (vx_bip(&rng) - z->ddr);
    z->fw[0] += VOX_K_FWAN * (vx_bip(&rng) - z->fw[0]);
    z->fw[1] += VOX_K_FWAN * (vx_bip(&rng) - z->fw[1]);
    z->fw[2] += VOX_K_FWAN * (vx_bip(&rng) - z->fw[2]);
    z->crng = rng;

    /* the pitch: the vibrato (5.5 Hz, its rate +-5 % and depth +-15 %, delayed and faded in, dipped by half at
     * each legato change over 0.9 s), jitter (4 cents rms, clipped at 15), the 5-cent wander, the scoop into the
     * note, the release droop (15 cents over 0.10 s from rel) */
    z->vph += 5.5f * (1.0f + 1.66f * z->vdr) * VOX_DT;
    z->vph -= (float)(int)z->vph;
    if (z->dnext)
        vox_dip_step(z, VOX_DIP_STEPS);
    x = z->t - z->vdl;
    cents = 0.0f;
    if (x > 0.0f && vib > 0.0f) {            /* (before its onset, and at 0, there is none to make) */
        dv = 1.0f;
        if (z->dlive) {                      /* the legato changes' dip product at this chunk's phase */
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
        cents = (vib * (1.0f / 127.0f)) * 63.5f * (1.0f + 4.97f * z->ddr) *
                ((x < z->vfd ? vx_ss(x / z->vfd) : 1.0f) * dv) * qm_sin_turns(z->vph);
    }
    x = 20.6f * z->jit;
    x = (x > 15.0f ? 15.0f : x < -15.0f ? -15.0f : x) + 128.0f * z->wan;
    if (z->t < z->sd)
        x -= z->sc * (1.0f - vx_ss(z->t / z->sd));
    if (z->rel) {
        x += -VOX_DROOP_CENTS * vx_ss(z->relt * (1.0f / VOX_DROOP_TIME));
        z->relt += VOX_DT;
    } else {
        z->relt = 0.0f;
    }
    cents += h * x;
    lf0 = qm_log2(freq > 20.0f ? freq : 20.0f) + cents * (1.0f / 1200.0f);
    f0 = qm_exp2(lf0);
    f0 = f0 < 8000.0f ? f0 : 8000.0f;
    z->inc = (uint32_t)(int32_t)(f0 * (4294967296.0f / VOX_SR));

    /* the source's two levels: the octave below the pitch and the one above, crossfaded by where it sits */
    oct = lf0 - VOX_LOG2_32;
    oct = oct < 0.0f ? 0.0f : oct;
    lvl = (int)oct;
    x = oct - (float)lvl;
    if (lvl >= VOX_NLEVEL - 1) {
        lvl = VOX_NLEVEL - 2;
        x = 1.0f;
    }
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
    z->xw = (int32_t)(x * 32768.0f);

    /* the level: the low notes' lift (220 / f0)^0.35, shimmer (0.35 dB), the swell (1.5 dB from the start) */
    gain = VOX_GLOT_GAIN * VOX_OUT * qm_exp2(0.35f * (VOX_LOG2_220 - lf0)) * (1.0f + 0.249f * h * z->shim);
    if (z->t < VOX_SWELL_RISE)               /* (risen: exactly 1) */
        gain *= qm_exp2((VOX_SWELL_DB * vx_ss(z->t * (1.0f / VOX_SWELL_RISE)) - VOX_SWELL_DB) * VOX_SWELL_LOG2);
    z->gsrc = gain;

    vox_poles(z, f0, 0.70f * h);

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
        z->burst = fm_minf(z->t * (1.0f / 0.012f), 1.0f) * qm_decay(z->t * (1.0f / 0.075f));
        z->bgain = 8.0f / 2147483648.0f * (kn[VOX_AIR_K] * (1.0f / 127.0f)) *
                   (0.077f * qm_sqrt(z->trk > 0.0f ? z->trk : 0.0f) + 0.02f * z->burst);
        d = 0.6f * fm_minf(fm_maxf((500.0f - f0) * (1.0f / 250.0f), 0.0f), 1.0f);
        z->gate0 = 1.0f - d;
        z->gated = d;
    }
    z->t += VOX_DT;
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

static inline void vox_src(vox_t *z, float *restrict x, int n)
{
    const int16_t *ta = z->ta, *tb = z->tb;
    const unsigned fa = z->sa - 15u, fb = z->sb - 15u;
    const int32_t xw = z->xw;
    const uint32_t inc = z->inc;
    const float gsrc = z->gsrc, tc = z->tc;
    uint32_t ph = z->ph;
    float tz = z->tz;
    int i;
#pragma clang loop unroll(disable)                   /* (two a turn reload what one keeps) */
    for (i = 0; i < n; i++) {
        const uint32_t pa = ph >> fa, pb = ph >> fb;     /* (the place in each level, Q15) */
        const int16_t *a = ta + (pa >> 15), *b = tb + (pb >> 15);
        const int32_t va = a[0] + (((a[1] - a[0]) * (int32_t)(pa & 0x7FFFu)) >> 15);
        const int32_t vb = b[0] + (((b[1] - b[0]) * (int32_t)(pb & 0x7FFFu)) >> 15);
        tz += tc * ((float)(va + (((vb - va) * xw) >> 15)) * gsrc - tz);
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
    const float g0 = z->g[0], a0 = z->c1[0], b0 = z->c2[0], g1 = z->g[1], a1 = z->c1[1], b1 = z->c2[1];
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
    const float g = z->g[2], a = z->c1[2], b = z->c2[2];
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
