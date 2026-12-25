/* SPDX-License-Identifier: MPL-2.0 */
/* app/dsp/qmath.h in double precision (host only, -DQMATH_EXACT): every qm_ through libm, so a dsp_hash build with it
 * shows what a cheap-maths change's sites give with exact maths. A moved case is then read twice by tools/drift.py,
 * the parent against this and the change against this, which tells the change's error from the parent's (the cheap
 * maths spec's §7.3). The same names and the same ranges as qmath.h; the clamps qmath.h's callers rely on are kept */
#pragma once
#include <math.h>

#define QM_LOG2E 1.44269504f
#define QM_LN2 0.693147181f

static inline float qm_exp2_r(float x) { return (float)exp2((double)x); }
static inline float qm_exp2(float x)
{
    if (!(x >= -126.0f))
        return 0.0f;
    return (float)exp2((double)(x < 126.0f ? x : 126.0f));
}
static inline float qm_exp2_fine(float x) { return qm_exp2(x); }
static inline float qm_renorm(float n2) { return (float)(1.0 / sqrt((double)n2)); }
static inline float qm_exp(float x) { return x < -87.3f ? 0.0f : (float)exp((double)fminf(x, 87.3f)); }
static inline float qm_db2lin(float db) { return (float)pow(10.0, (double)db / 20.0); }
static inline float qm_log2(float x) { return x > 0.0f ? (float)log2((double)x) : -127.0f; }
static inline float qm_pow(float x, float y) { return x > 0.0f ? (float)pow((double)x, (double)y) : 0.0f; }
static inline float qm_sin_turns(float t) { return (float)sin(6.283185307179586 * ((double)t - floor((double)t))); }
static inline float qm_cos_turns(float t) { return (float)cos(6.283185307179586 * ((double)t - floor((double)t))); }
static inline float qm_res_cos(float t) { return (float)cos(6.283185307179586 * ((double)t - floor((double)t))); }
static inline void qm_sincos_turns(float t, float *s, float *c) { *s = qm_sin_turns(t); *c = qm_cos_turns(t); }
static inline void qm_sin_res_cos(float t, float *s, float *c) { *s = qm_sin_turns(t); *c = qm_res_cos(t); }
static inline float qm_tan_pi(float r) { return (float)tan(3.141592653589793 * (double)r); }
static inline void qm_tpt(float r, float k, float *a1, float *a2, float *a3)
{
    double g = tan(3.141592653589793 * (double)r), a = 1.0 / (1.0 + g * (g + (double)k));
    *a1 = (float)a;
    *a2 = (float)(g * a);
    *a3 = (float)(g * g * a);
}
static inline float qm_ap_k(float r) { return (float)tan(3.141592653589793 * ((double)r - 0.25)); }
static inline void qm_sin_quarters(float t, float s[4])
{
    int i;
    for (i = 0; i < 4; i++)
        s[i] = qm_sin_turns(t + 0.25f * (float)i);
}
static inline float qm_rsqrt(float x) { return (float)(1.0 / sqrt((double)x)); }
static inline float qm_sqrt(float x) { return (float)sqrt((double)x); }
static inline float qm_sqrt_fine(float x) { return (float)sqrt((double)x); }
static inline float qm_tanh(float x) { return (float)tanh((double)x); }
static inline float qm_expm1(float x) { return (float)expm1((double)x); }
static inline float qm_coef(float a) { return (float)-expm1(-(double)a); }
static inline float qm_coef_time(float secs, float rate) { return (float)-expm1(-1.0 / ((double)secs * (double)rate)); }
static inline float qm_decay(float a) { return (float)exp(-(double)a); }
