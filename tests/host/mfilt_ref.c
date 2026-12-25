/* SPDX-License-Identifier: MPL-2.0 */
/* The master filters' frozen reference: upstream LOOM (fm1-loom) fa088b9, app/dsp/fx.c:727-913 (the mode and cutoff
 * maps, mf_k, mf_tan, mf_coefs, mf_plan, mf_pair_k, mf_pair, mf_quiet, mf_run, master_group_filter,
 * master_filters_block, mf_stage), the arithmetic untouched; renamed with a ref_ prefix, the knobs passed in. See
 * mfilt_ref.h. Built with -ffp-contract=off beside fx.c. One line is ours (2026-12-17, the cheap-maths sweep, the spec's
 * 8.3 route a): ref_mf_coefs's exp2 and sqrt are qmath.h's qm_exp2 and qm_sqrt, as fx.c's mf_coefs, so the identity
 * still proves the port; the cutoff's error is 0.18 cents and the make-up's 0.006 dB (fx_test's drift is dsp_hash's). */
#include <stdint.h>
#include "fastmath.h"
#include "qmath.h"
#include "mfilt_ref.h"
#define SR 44100.0f
#define REF_MF_LP_TOP 14.2877123f                 /* log2 20000: the low-pass's open end (61) */
#define REF_MF_LP_OCT (8.38082178f / 61.0f)       /* down to 60 Hz at 0 */
#define REF_MFM_HP_BOT 4.32192809f                 /* log2 20: the high-pass's open end (67) */
#define REF_MFM_HP_OCT (8.64385619f / 60.0f)       /* up to 8 kHz at 127 */
static int ref_mf_mode(int v) { return v < REF_FILT_OFF - 2 ? REF_MFM_LP : v > REF_FILT_OFF + 2 ? REF_MFM_HP : REF_MFM_OFF; }
static float ref_mf_log2hz(int v)
{
    return v < REF_FILT_OFF ? REF_MF_LP_TOP - (float)(REF_FILT_OFF - 3 - v) * REF_MF_LP_OCT
                           : REF_MFM_HP_BOT + (float)(v - (REF_FILT_OFF + 3)) * REF_MFM_HP_OCT;
}
static float ref_mf_k(int r) { return 1.41421356f * (1.0f - 0.9f * (1.0f / 127.0f) * (float)r); }   /* 1/Q: 0.71 .. 7.1 */
float ref_master_filter_hz(int v)
{
    const int md = ref_mf_mode(v);
    return md == REF_MFM_OFF ? 0.0f : (md == REF_MFM_HP ? -1.0f : 1.0f) * fm_exp2f(ref_mf_log2hz(v));
}
/* tan(x) on [0, 1.43] (the cutoffs up to 20 kHz): Pade's [5/4], within 0.01 % up to 8 kHz, 0.1 % at 20 kHz (the
 * low-pass's open end); one division (fm_tanf's two sines and a division, at each plan of a moving filter) */
static inline float ref_mf_tan(float x)
{
    const float x2 = x * x;
    return x * (945.0f + x2 * (-105.0f + x2)) / (945.0f + x2 * (-420.0f + x2 * 15.0f));
}
/* the coefficients (Cytomic's SVF: a1..a3) and the output's mix of the input and the two states, from the cutoff, the
 * damping and the wet: low-pass v2, high-pass x - k v1 - v2; the wet's level made up for the resonance (sqrt(k /
 * sqrt 2): unity at none, -10 dB at the most, its peak then +7 dB) */
static void ref_mf_coefs(ref_mfc_t *c, const ref_mfilt_t *f, int mode)
{
    const float g = ref_mf_tan(FM_PI * (1.0f / SR) * qm_exp2(f->lc)), wc = f->w * qm_sqrt(f->kc * 0.70710678f);
    c->a1 = 1.0f / (1.0f + g * (g + f->kc));
    c->a2 = g * c->a1;
    c->a3 = g * c->a2;
    if (mode == REF_MFM_HP) {
        c->cx = 1.0f - f->w + wc;
        c->c1 = -wc * f->kc;
        c->c2 = -wc;
    } else {
        c->cx = 1.0f - f->w;
        c->c1 = 0.0f;
        c->c2 = wc;
    }
}
/* a filter's plan over the next n frames (a block: master_filters_block; or a stretch the plan did not cover): its
 * cutoff and damping glide as the master's levels do (~10 ms), its wet in 10 ms straight, the coefficients from where
 * they are to there, a step a frame (ref_mf_pair). Another mode (or off) while it sounds: it fades out first, then the new
 * one fades in from its open end, its states at rest */
static void ref_mf_plan(ref_mfilt_t *f, uint8_t *mode, int v, int r, float *sc, uint32_t n)
{
    const int want = ref_mf_mode(v);
    float lt = ref_mf_log2hz(v), kt = ref_mf_k(r), wt = 1.0f;
    const float a = fm_minf((float)n * 0.0022651f, 1.0f), wa = (float)n * (1.0f / 441.0f);
    if (want != *mode && f->w == 0.0f) {         /* (faded out, or never in: the one wanted, from its open end) */
        *mode = (uint8_t)want;
        f->ic[0] = f->ic[1] = f->ic[2] = f->ic[3] = 0.0f;
        if (sc)
            sc[0] = sc[1] = sc[2] = sc[3] = 0.0f;
        f->lc = want == REF_MFM_HP ? REF_MFM_HP_BOT : REF_MF_LP_TOP;
        f->kc = kt;
        f->c.a1 = 0.0f;
    }
    f->left = (uint16_t)n;
    f->mv = 0;
    if (*mode == REF_MFM_OFF)
        return;
    if (want != *mode) {                         /* (fading out where it is) */
        lt = f->lc;
        kt = f->kc;
        wt = 0.0f;
    }
    if (f->c.a1 == 0.0f)                         /* (fresh: from here) */
        ref_mf_coefs(&f->c, f, *mode);
    if (f->lc != lt || f->kc != kt || f->w != wt) {
        const float dl = lt - f->lc, dk = kt - f->kc, inv = 1.0f / (float)n;
        ref_mfc_t e;
        f->lc = fm_fabsf(dl) < 0.002f ? lt : f->lc + dl * a;
        f->kc = fm_fabsf(dk) < 0.0005f ? kt : f->kc + dk * a;
        f->w = f->w < wt ? fm_minf(f->w + wa, wt) : fm_maxf(f->w - wa, wt);
        ref_mf_coefs(&e, f, *mode);
        f->dc = (ref_mfc_t){(e.a1 - f->c.a1) * inv, (e.a2 - f->c.a2) * inv, (e.a3 - f->c.a3) * inv,
                        (e.cx - f->c.cx) * inv, (e.c1 - f->c.c1) * inv, (e.c2 - f->c.c2) * inv};
        f->mv = 1;
    }
}
/* one filter's coefficients over n frames on two signals in place (the pair, or a group's two sends, mono each: their
 * states s[4]): moving, they step every 16 frames (each piece at its middle's values; 0.36 ms), every 4 while the
 * output's mix moves too (the resonance's make-up, a fade: in 16-frame steps a resonance turned clicked, slew_test
 * +4.6 dB; in 4, -0.4, as a ramp a frame), else the one set. lp: a low-pass's (c1 0: the band-pass state not in the
 * output; a register fewer, the loop's coefficients stay in them) */
static inline __attribute__((always_inline)) void ref_mf_pair_k(const ref_mfilt_t *f, float *X, float *Y, float *s,
                                                             uint32_t n, const int lp)
{
    float l1 = s[0], l2 = s[1], r1 = s[2], r2 = s[3];
    const uint32_t pc = f->dc.cx != 0.0f || f->dc.c1 != 0.0f || f->dc.c2 != 0.0f ? 4u : 16u;
    uint32_t i = 0;
    while (i < n) {
        const uint32_t e = f->mv && n - i > pc ? i + pc : n;
        const float t = f->mv ? (float)i + 0.5f * (float)(e - i) : 0.0f;
        const float a1 = f->c.a1 + f->dc.a1 * t, a2 = f->c.a2 + f->dc.a2 * t, a3 = f->c.a3 + f->dc.a3 * t;
        const float cx = f->c.cx + f->dc.cx * t, c1 = f->c.c1 + f->dc.c1 * t, c2 = f->c.c2 + f->dc.c2 * t;
        for (; i < e; i++) {
            const float xl = X[i], xr = Y[i];
            const float v3 = xl - l2, w3 = xr - r2;
            const float v1 = a1 * l1 + a2 * v3, w1 = a1 * r1 + a2 * w3;
            const float v2 = l2 + a2 * l1 + a3 * v3, w2 = r2 + a2 * r1 + a3 * w3;
            l1 = 2.0f * v1 - l1;
            l2 = 2.0f * v2 - l2;
            r1 = 2.0f * w1 - r1;
            r2 = 2.0f * w2 - r2;
            X[i] = lp ? cx * xl + c2 * v2 : cx * xl + c1 * v1 + c2 * v2;
            Y[i] = lp ? cx * xr + c2 * w2 : cx * xr + c1 * w1 + c2 * w2;
        }
    }
    s[0] = fm_flush(l1);
    s[1] = fm_flush(l2);
    s[2] = fm_flush(r1);
    s[3] = fm_flush(r2);
}
static void ref_mf_pair(const ref_mfilt_t *f, float *X, float *Y, float *s, uint32_t n)
{
    if (f->c.c1 == 0.0f && (!f->mv || f->dc.c1 == 0.0f))
        ref_mf_pair_k(f, X, Y, s, n, 1);
    else
        ref_mf_pair_k(f, X, Y, s, n, 0);
}
/* two signals silent over n frames and their states at rest (a group's sends: nothing to filter) */
static int ref_mf_quiet(const float *a, const float *b, const float *s, uint32_t n)
{
    if (s[0] != 0.0f || s[1] != 0.0f || s[2] != 0.0f || s[3] != 0.0f)
        return 0;
    for (uint32_t i = 0; i < n; i++)
        if (a[i] != 0.0f || b[i] != 0.0f)
            return 0;
    return 1;
}
/* one filter over a stretch (in place, both sides; L may be R; S1, S2 the sends, mono, sc their states: 0 none): v its
 * knob, r its resonance (MS_*). Runs from the flash (only while it is on or fading), on the block's plan (else one of
 * its own: a filter turned on within a block, a stretch past the plan); the sends on the pair's coefficients */
static void ref_mf_run(ref_mfilt_t *f, uint8_t *mode, int v, int r, float *L, float *R, float *S1, float *S2, float *sc,
                   uint32_t n)
{
    if (*mode == REF_MFM_OFF || f->left < n)
        ref_mf_plan(f, mode, v, r, sc, n);
    if (*mode == REF_MFM_OFF)
        return;
    if (S1 && !ref_mf_quiet(S1, S2, sc, n))
        ref_mf_pair(f, S1, S2, sc, n);
    ref_mf_pair(f, L, R, f->ic, n);
    f->left = (uint16_t)(f->left - n);
    if (f->mv) {
        const float k = (float)n;
        f->c.a1 += f->dc.a1 * k;
        f->c.a2 += f->dc.a2 * k;
        f->c.a3 += f->dc.a3 * k;
        f->c.cx += f->dc.cx * k;
        f->c.c1 += f->dc.c1 * k;
        f->c.c2 += f->dc.c2 * k;
    }
}
/* (upstream's glue, the knobs from v[]: master_group_on, master_filters_block, master_group_filter, mf_stage) */
static const uint8_t REF_MF_KNOB[REF_NMF] = {0, 1, 2};
static inline int ref_mf_on(const ref_mf_t *r, const uint8_t v[4], int k)
{
    return r->mfm[k] != REF_MFM_OFF || (unsigned)(v[REF_MF_KNOB[k]] - (REF_FILT_OFF - 2)) > 4u;
}
void ref_mf_init(ref_mf_t *r)
{
    uint8_t *z = (uint8_t *)r;
    for (unsigned i = 0; i < sizeof *r; i++)
        z[i] = 0;
}
int ref_group_on(const ref_mf_t *r, const uint8_t v[4], int k)
{
    return k >= 0 && k < REF_MF_MIX && ref_mf_on(r, v, k);
}
void ref_filters_block(ref_mf_t *r, const uint8_t v[4], uint32_t n)
{
    for (int k = 0; k < REF_NMF; k++)
        if (ref_mf_on(r, v, k))
            ref_mf_plan(&r->mf[k], &r->mfm[k], v[REF_MF_KNOB[k]], v[3], k < REF_MF_MIX ? r->sc[k] : 0, n);
}
void ref_group_filter(ref_mf_t *r, const uint8_t v[4], int k, float *l, float *rr, float *s1, float *s2, uint32_t n)
{
    if (ref_group_on(r, v, k))
        ref_mf_run(&r->mf[k], &r->mfm[k], v[REF_MF_KNOB[k]], v[3], l, rr, s1, s2, s1 ? r->sc[k] : 0, n);
}
void ref_mix_stage(ref_mf_t *r, const uint8_t v[4], float *l, float *rr, uint32_t n)
{
    if (ref_mf_on(r, v, REF_MF_MIX))
        ref_mf_run(&r->mf[REF_MF_MIX], &r->mfm[REF_MF_MIX], v[2], v[3], l, rr, 0, 0, 0, n);
}
