/* SPDX-License-Identifier: MPL-2.0 */
/* The master filters' frozen reference: upstream LOOM's mf_* at fa088b9 (app/dsp/fx.c:727-913), renamed with a ref_
 * prefix and driven by explicit knob values (v[0] drums, v[1] melodic, v[2] mix, v[3] resonance) instead of the
 * master's pot[]. fx_test runs ours beside it on the same inputs, bit for bit (mfilt_identity). Never edited to
 * follow ours: a difference is ours to explain. */
#ifndef MFILT_REF_H
#define MFILT_REF_H
#include <stdint.h>
#define REF_FILT_OFF 64
enum { REF_MF_DRUMS, REF_MF_MEL, REF_MF_MIX, REF_NMF };
enum { REF_MFM_OFF, REF_MFM_LP, REF_MFM_HP };
typedef struct { float a1, a2, a3, cx, c1, c2; } ref_mfc_t;
typedef struct { float ic[4], lc, kc, w; ref_mfc_t c, dc; uint16_t left; uint8_t mv; } ref_mfilt_t;
typedef struct {
    uint8_t mfm[REF_NMF];
    ref_mfilt_t mf[REF_NMF];
    float sc[2][4];
} ref_mf_t;
void ref_mf_init(ref_mf_t *r);                                        /* everything at rest (a master_init) */
float ref_master_filter_hz(int v);
int ref_group_on(const ref_mf_t *r, const uint8_t v[4], int k);
void ref_filters_block(ref_mf_t *r, const uint8_t v[4], uint32_t n);
void ref_group_filter(ref_mf_t *r, const uint8_t v[4], int k, float *l, float *rr, float *s1, float *s2, uint32_t n);
void ref_mix_stage(ref_mf_t *r, const uint8_t v[4], float *l, float *rr, uint32_t n);   /* mf_stage, no clock */
#endif
