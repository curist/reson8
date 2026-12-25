/* SPDX-License-Identifier: MPL-2.0 */
/* Upstream LOOM's six residual rows' kernels, frozen: fm1-loom 6bcf91c app/dsp/efx.c, copied, not edited, but for the
 * prefix (ref_ on the functions, REF_ on the catalog's ids, ref_ins_t for efx_ins_t) and ins_one's other cases removed
 * (phaser, chorus, lofi, delay, reverb). The line ranges are SOURCES.txt's. tests/host/efx_ins_match.c holds this
 * tree's rows (app/dsp/efx_ins.c, through the slot runner) to them; nothing else reads this file.
 * Built -ffp-contract=off, as upstream's and ours are: the arithmetic's order is the sound. Its maths is this tree's
 * base/include/fastmath.h (upstream's base at 0a31f39f differs only in fm_exp2f's exponent add, made unsigned here:
 * the same bits). */
#include <stdint.h>
#include "fastmath.h"
#include "efx_ins_ref.h"

/* (6bcf91c app/dsp/efx.c:8-9, efx.h:53 and efx.h:305: the constants the copied code reads) */
#define EFX_SR 44100.0f
#define INV_SR (1.0f / EFX_SR)
#define EFX_INS_N 1024                           /* int16 a block (2 KB) */
#define EFX_GLIDE_N 441.0f                       /* the glides' time, frames (10 ms): a call of n frames goes
                                                  * n / (n + EFX_GLIDE_N) of the way */

/* ---- 6bcf91c app/dsp/efx.c:85-91 ---- */
float ref_efx_lfo_hz(int v, float bpm)
{
    static const float SB[8] = {8.0f, 4.0f, 2.0f, 1.0f, 0.5f, 0.25f, 0.125f, 0.0625f};
    if (v < 8)
        return bpm * (1.0f / 60.0f) / SB[v < 0 ? 0 : v];
    return 0.1f * fm_exp2f((float)(v - 8) * (8.22881869f / 119.0f));   /* 0.1 .. 30 Hz */
}

/* ---- 6bcf91c app/dsp/efx.c:101-105 ---- */
static inline float ref_sat_c(float x)               /* a soft saturation (tanh-like, cubic): flat at +-1 from |x| = 1.5 */
{
    x = fm_minf(fm_maxf(x, -1.5f), 1.5f);
    return x - x * x * x * (4.0f / 27.0f);
}

/* ---- 6bcf91c app/dsp/efx.c:711-715 ---- */
static inline float ref_ramp_to(float v, float t, int m)
{
    float e = v + (t - v) * ((float)m / ((float)m + EFX_GLIDE_N));
    return fm_fabsf(t - e) < 1e-4f * (fm_fabsf(t) + 1.0f) ? t : e;
}

/* ---- 6bcf91c app/dsp/efx.c:1707-1750 ---- */
static __attribute__((noinline)) float ref_in_exp2(float x) { return fm_exp2f(x); }
__attribute__((noinline)) float ref_efx_sin(float ph) { return fm_sin_turns(ph); }
static __attribute__((noinline)) float ref_in_tan(float x) { return fm_tanf(x); }
static __attribute__((noinline)) float ref_ap_k(float hz)   /* a first-order allpass's coefficient at hz: (tan - 1) / (tan + 1) */
{
    float w = ref_in_tan(FM_PI * fm_minf(hz, 0.45f * EFX_SR) * INV_SR);
    return (w - 1.0f) / (w + 1.0f);
}
/* a mix of the dry and the wet, mx 0..1: their gains (1 - mx, mx) made up by the mean of the two ways they add (in
 * phase: 1; apart: rsqrt((1 - mx)^2 + mx^2)): a chorus, a delay or a reverb half mixed as loud as dry or wet alone */
static __attribute__((noinline)) float ref_mix_up(float mx)
{
    return 0.5f + 0.5f * fm_rsqrtf((1.0f - mx) * (1.0f - mx) + mx * mx);
}
/* a one-pole's coefficient at hz */
__attribute__((noinline)) float ref_efx_op_coef(float hz) { return 1.0f - fm_expf(-FM_TWO_PI * hz * INV_SR); }
#ifndef RB_DRIVE
#define RB_DRIVE 1.5f                            /* rumble's saturation: ref_sat_c's gain on the low-passed reverb over the
                                                  * track's peak (light: its 2nd and 3rd harmonics) */
#endif
#define RAT_LV0 80.0f                            /* rat's level at unity (its default): (level / 80)^2 */
#define RAT_SMOOTH 1323.0f                       /* its make-up's smoothing: 30 ms */
#define RAT_MAX 8.0f                             /* (at the most +18 dB) */
#define RB_WET 1.5f                              /* its level at full mix (the dry whole: on a kick its hit as dry,
                                                  * between the hits its tail; on a held sound +4 dB) */
#define RB_GAIN 4.0f                             /* its make-up: the reverb's tail, low-passed, near the track's level */
/* rumble's memory (two slots, int16 at 1/8192): its places (the diffusers', the lines'), the two diffusers, the four
 * lines (mutually prime, at 1.38 kHz: 213 .. 365 ms) */
#define RB_P 0
static const int16_t RB_AA[2] = {8, 8 + 89}, RB_AL[2] = {89, 137};
static const int16_t RB_LEN[4] = {293, 359, 431, 503}, RB_L[4] = {234, 234 + 293, 234 + 652, 234 + 1083};
static const float UV_R[4] = {1.0f, 0.068f, 0.032f, 3.19f};   /* the univibe's stages: its four caps' ratios */
/* rumble's RT60: 0.6 .. 8 s */
__attribute__((noinline)) float ref_efx_rumble_secs(float k) { return 0.6f * fm_exp2f(k * (3.7f / 127.0f)); }
/* below its default (55) the decay also gates rumble's output once the duck has let it back (the producers' volume
 * shaping after the reverb: the lines alone, 213 ms and more, rang on ~0.6 s past the kick at any decay): to -60 dB in
 * 0.15 s at 0 .. 6 s at 54 (long: on top of the network's own fall, 54 and 55 sound alike); 0 from 55 up (no
 * gate: the network's own decay) */
#define RB_GATE_K 55
static __attribute__((noinline)) float ref_rb_gate(float k)
{
    return k < (float)RB_GATE_K ? 0.15f * fm_exp2f(k * (5.32f / (float)RB_GATE_K)) : 0.0f;
}
#define RB_BACK (0.03f + 1.0f / 2.4f)            /* the duck's end, beats after the hit (ref_efx_insert's du) */

/* ---- 6bcf91c app/dsp/efx.c:1853-1883 (ins_one: its head and tremolo), 1898-1995 (univibe, rat, autowah),
 * 2021-2178 (juno, rumble), 2183-2187 (its tail) ---- */
static __attribute__((noinline)) void ref_ins_one(int ef, ref_ins_t *st, float *php, int16_t *mem, int nb, const float *kn,
                                              const uint8_t *xt, int mix, float rate, float bpm, const float *in,
                                              float *bl, float *br, uint32_t n)
{
    float *z = st->z;
    const float k0 = kn[0] * (1.0f / 127.0f), k1 = kn[1] * (1.0f / 127.0f), k2 = kn[2] * (1.0f / 127.0f);
    const float mx = (float)mix * (1.0f / 127.0f);   /* (chorus, juno, lofi, rumble: their own mix) */
    float ph = *php;
    switch (ef) {
    case REF_TREMOLO: {
        const float d = k1 * 0.5f, pn = k2 * 0.5f, dph = rate * INV_SR;
        const float mu = fm_rsqrtf((1.0f - d) * (1.0f - d) + 0.5f * d * d), e0 = (1.0f - d) * mu, e1 = d * mu;   /* (its
                                                  * make-up: the swing as loud as the dry on average, its power) */
        float gl = e0 - e1 * ref_efx_sin(ph), gr = e0 - e1 * ref_efx_sin(ph + pn);
        if (z[2] != 0.0f && (fm_fabsf(gl - z[0]) > 1e-4f || fm_fabsf(gr - z[1]) > 1e-4f))
            gl = z[0], gr = z[1];                /* (its depth or pan turned: on from where its gains were, z[0..1]) */
        for (uint32_t j = 0; j < n; j += 16) {
            uint32_t m = n - j < 16u ? n - j : 16u;
            float ph2 = ph + dph * (float)m, gl2 = e0 - e1 * ref_efx_sin(ph2), gr2 = e0 - e1 * ref_efx_sin(ph2 + pn);
            float sl = (gl2 - gl) / (float)m, sr = (gr2 - gr) / (float)m;
            for (uint32_t i = j; i < j + m; i++) {
                bl[i] *= gl;
                br[i] *= gr;
                gl += sl;
                gr += sr;
            }
            ph = ph2 - fm_floorf(ph2);
        }
        z[0] = gl, z[1] = gr, z[2] = 1.0f;
        break;
    }
    case REF_UNIVIBE: {                           /* z[0..3] the left's stages, z[4..7] the right's, z[8] the lamp */
        const float span = k1 * 3.2f, wet = 0.5f + 0.5f * k2, dph = rate * INV_SR, mu = ref_mix_up(wet);
        const float kl = ref_efx_op_coef(12.0f * 16.0f);  /* (the lamp's lag: about 12 Hz, a step each 16 frames) */
        for (uint32_t j = 0; j < n; j += 16) {
            uint32_t m = n - j < 16u ? n - j : 16u;
            float l = 0.5f + 0.5f * ref_efx_sin(ph), f, a[4];
            z[8] += (l * l - z[8]) * kl;
            f = 220.0f * ref_in_exp2(z[8] * span);
            for (int st = 0; st < 4; st++)
                a[st] = ref_ap_k(f * UV_R[st]);
            for (int c = 0; c < 2; c++) {
                float *x = c ? br : bl, *zs = z + 4 * c;
                for (uint32_t i = j; i < j + m; i++) {
                    float v = x[i];
                    for (int st = 0; st < 4; st++) {
                        float y = a[st] * v + zs[st];
                        zs[st] = v - a[st] * y;
                        v = y;
                    }
                    x[i] = mu * (x[i] + wet * (v - x[i]));
                }
                for (int st = 0; st < 4; st++)
                    zs[st] = fm_flush(zs[st]);
            }
            ph += dph * (float)m;
            ph -= fm_floorf(ph);
        }
        break;
    }
    case REF_RAT: {                               /* z[4c..4c+3]: the input high-pass's low, the op-amp's, the last input
                                                  * (the 2x step), the filter */
        const float g = 1.0f + 2000.0f * k0 * k0 * k0, chp = ref_efx_op_coef(300.0f), cg = ref_efx_op_coef(fm_minf(1.0e6f / g, 18000.0f));
        const float ct = ref_efx_op_coef(20000.0f * ref_in_exp2(-5.3f * k1)), lv = kn[2] * kn[2] * (1.0f / (RAT_LV0 * RAT_LV0));
        float ei = 0.0f, eo = 0.0f, g0, g1, gs;
        for (int c = 0; c < 2; c++) {
            float *x = c ? br : bl, *zs = z + 4 * c, lo = zs[0], op = zs[1], pv = zs[2], tn = zs[3];
            for (uint32_t i = 0; i < n; i++) {
                float u0, u1, y;
                ei += x[i] * x[i];
                lo += chp * (x[i] - lo);
                op += cg * (x[i] + g * (x[i] - lo) - op);
                u0 = 0.5f * (pv + op);           /* (twice the rate: the step between, then the sample) */
                u1 = op;
                pv = op;
                {
                    float a2 = u0 * u0, s0 = fm_rsqrtf(1.0f + a2 * a2), b2 = u1 * u1, s1 = fm_rsqrtf(1.0f + b2 * b2);
                    y = 0.5f * (u0 * s0 * fm_rsqrtf(s0) + u1 * s1 * fm_rsqrtf(s1));
                }
                tn += ct * (y - tn);
                eo += tn * tn;
                x[i] = tn;
            }
            zs[0] = fm_flush(lo), zs[1] = fm_flush(op), zs[2] = fm_flush(pv), zs[3] = fm_flush(tn);
        }
        {                                        /* its make-up: the input's power over the clipped output's (each
                                                  * smoothed, RAT_SMOOTH), so at level 80 it sounds as loud as the track
                                                  * dry, at any distortion and any level in; ramped across the call */
            const float a = (float)n / ((float)n + RAT_SMOOTH);
            z[8] = fm_flush(z[8] + (ei - z[8]) * a);
            z[9] = fm_flush(z[9] + (eo - z[9]) * a);
            g1 = lv * fm_minf(fm_sqrtf((z[8] + 1e-12f) / (z[9] + 1e-12f)), RAT_MAX);
            g0 = z[10] > 0.0f ? z[10] : g1;
            gs = (g1 - g0) / (float)n;
            for (uint32_t i = 0; i < n; i++) {
                g0 += gs;
                bl[i] *= g0;
                br[i] *= g0;
            }
            z[10] = g1 > 0.0f ? g1 : 1e-9f;
        }
        break;
    }
    case REF_AUTOWAH: {                           /* z[0..1] the left's integrators, z[2..3] the right's, z[4] the level */
        const float ka = ref_efx_op_coef(1.0f / (0.003f * FM_TWO_PI)), kr = ref_efx_op_coef(1.0f / ((0.03f + 0.8f * k2 * k2) * FM_TWO_PI));
        const float sens = 2.0f + 60.0f * k0 * k0, kq = 2.0f - 1.9f * k1;
        float e = z[4];
        for (uint32_t j = 0; j < n; j += 16) {
            uint32_t m = n - j < 16u ? n - j : 16u;
            float fc = 180.0f * ref_in_exp2(fm_minf(e * sens, 1.0f) * 4.3f), g = ref_in_tan(FM_PI * fm_minf(fc, 0.45f * EFX_SR) * INV_SR);
            float a1 = 1.0f / (1.0f + g * (g + kq)), a2 = g * a1, a3 = g * a2;
            for (uint32_t i = j; i < j + m; i++) {
                float lvl = fm_fabsf(0.5f * (bl[i] + br[i]));
                e += (lvl - e) * (lvl > e ? ka : kr);
            }
            for (int c = 0; c < 2; c++) {
                float *x = c ? br : bl, i1 = z[2 * c], i2 = z[2 * c + 1];
                for (uint32_t i = j; i < j + m; i++) {
                    float v3 = x[i] - i2, v1 = a1 * i1 + a2 * v3, v2 = i2 + a2 * i1 + a3 * v3;
                    i1 = 2.0f * v1 - i1;
                    i2 = 2.0f * v2 - i2;
                    x[i] = v2;
                }
                z[2 * c] = fm_flush(i1), z[2 * c + 1] = fm_flush(i2);
            }
        }
        z[4] = fm_flush(e);
        break;
    }
    case REF_JUNO: {                              /* z[0] where it writes; the line: its 2 KB, the pair's middle at 1/8192;
                                                  * the Juno-60's modes (I 0.513 Hz, II 0.863 Hz: 1.66 .. 5.35 ms; I+II
                                                  * 9.75 Hz: 3.3 .. 3.7 ms), its wet darkened (z[1], z[2]) */
        static const float JR[3] = {0.513f, 0.863f, 9.75f}, JD0[3] = {3.505f, 3.505f, 3.5f}, JDM[3] = {1.845f, 1.845f, 0.2f};
        const int jm = (int)kn[0] % 3;
        int16_t *ln = mem;
        const float dph = JR[jm] * INV_SR;
        const float d0 = JD0[jm] * 0.001f * EFX_SR, dm = JDM[jm] * 0.001f * EFX_SR;
        const float wet = mx, kt = ref_efx_op_coef(3000.0f + 9000.0f * k1), mu = ref_mix_up(mx);
        float tl = z[1], tr = z[2];
        int w = (int)z[0];
        if (!ln)
            break;
        for (uint32_t j = 0; j < n; j += 16) {
            uint32_t m = n - j < 16u ? n - j : 16u;
            float tri = 4.0f * fm_fabsf(ph - fm_floorf(ph + 0.5f)) - 1.0f;   /* (a triangle, -1..1, as the Juno's) */
            float dl = d0 + dm * tri, dr = d0 - dm * tri, sl_ = 0.0f, sr_ = 0.0f;
            if (z[3] != 0.0f && (fm_fabsf(dl - z[3]) > 1.0f || fm_fabsf(dr - z[4]) > 1.0f)) {
                const float el = ref_ramp_to(z[3], dl, (int)m), er = ref_ramp_to(z[4], dr, (int)m);   /* (its mode changed: its
                                                  * reads glide there, z[3..4], not jump) */
                sl_ = (el - z[3]) / (float)m, sr_ = (er - z[4]) / (float)m;
                dl = z[3], dr = z[4];
            }
            for (uint32_t i = j; i < j + m; i++) {
                dl += sl_, dr += sr_;
                float xs = 0.5f * (bl[i] + br[i]), yl, yr;
                ln[w] = (int16_t)fm_clampf(xs * 8192.0f, -32767.0f, 32767.0f);
                {
                    float pl = (float)w - dl, pr = (float)w - dr;
                    int il, ir;
                    float fl, fr;
                    pl += pl < 0.0f ? (float)EFX_INS_N : 0.0f;
                    pr += pr < 0.0f ? (float)EFX_INS_N : 0.0f;
                    il = (int)pl, ir = (int)pr;
                    fl = pl - (float)il, fr = pr - (float)ir;
                    yl = ((float)ln[il] + ((float)ln[(il + 1) & (EFX_INS_N - 1)] - (float)ln[il]) * fl) * (1.0f / 8192.0f);
                    yr = ((float)ln[ir] + ((float)ln[(ir + 1) & (EFX_INS_N - 1)] - (float)ln[ir]) * fr) * (1.0f / 8192.0f);
                }
                tl += kt * (yl - tl);            /* (the bucket brigade's darkening) */
                tr += kt * (yr - tr);
                bl[i] = mu * (bl[i] + wet * (tl - bl[i]));
                br[i] = mu * (br[i] + wet * (tr - br[i]));
                w = (w + 1) & (EFX_INS_N - 1);
            }
            z[3] = dl, z[4] = dr;
            ph += dph * (float)m;
            ph -= fm_floorf(ph);
        }
        z[0] = (float)w, z[1] = fm_flush(tl), z[2] = fm_flush(tr);
        break;
    }
    case REF_RUMBLE: {                            /* the techno rumble, the track's reverb as a low instrument (the
                                                  * producers' chain: no sub into the reverb, no modulation, a steep
                                                  * low-pass after, light saturation tamed by a low-pass, a sidechain):
                                                  * the track high-passed (12 dB at 120 Hz), at a 32nd of the
                                                  * rate (1.38 kHz: twice the lines' time, their low modes twice as
                                                  * dense, a smear, not tones) into two diffusers and a Hadamard network of four
                                                  * lines (its decay), out through four poles at tone, saturated by
                                                  * the track's peak, a pole at three times tone; ducked on each hit
                                                  * (the track's level rising past half its peak), back by an eighth.
                                                  * z[0] the 32nd's sum, z[1] its count + 32 armed, z[2..3] the
                                                  * high-pass's low and its output's peak, z[4..5] the low-pass in, z[6..7] the last two
                                                  * ticks, z[8..11] the low-pass out, z[12] the tame pole, z[13] the
                                                  * level, z[14] its peak, z[15] the second high-pass; ph the beats since the hit; the places: the
                                                  * memory's first */
        int16_t *m = mem;
        const float rt = ref_efx_rumble_secs(kn[0]), fc = 80.0f * ref_in_exp2(k1 * 2.0f), ko = ref_efx_op_coef(fc), kt = ref_efx_op_coef(3.0f * fc);
        const float kh = ref_efx_op_coef(120.0f), ka = ref_efx_op_coef(300.0f), wet = mx * RB_WET;
        const float rel = 1.0f - ref_efx_op_coef(1.0f / 0.03f), prel = 1.0f - ref_efx_op_coef(1.0f / 3.0f);
        const float dbt = INV_SR * fm_maxf(bpm, 20.0f) * (1.0f / 60.0f);
        float g[4], sum = z[0], h1 = z[2], h2 = z[3], a = z[4], b = z[5], y0 = z[6], y1 = z[7];
        float o1 = z[8], o2 = z[9], o3 = z[10], o4 = z[11], tm = z[12], env = z[13], pk = z[14], hb = z[15];
        int cnt = (int)z[1] & 31, armed = (int)z[1] >> 5;
        const float gtt = ref_rb_gate(kn[0]);  /* the gate: its -60 dB time (0: none), its fall a sample, where it is
                                                  * (from ph: no state of its own) */
        const float gd = gtt > 0.0f ? ref_in_exp2(-9.966f * INV_SR / gtt) : 1.0f;
        float gt = gtt > 0.0f && ph > RB_BACK ? ref_in_exp2(-9.966f * (ph - RB_BACK) * 60.0f / (fm_maxf(bpm, 20.0f) * gtt))
                                              : 1.0f;
        float gs = 1.0f - 2.0f * (z[1] - fm_floorf(z[1]));   /* (the gate as it sounds: z[1]'s fraction, 1 - gs halved;
                                                  * its decay turned, its gate somewhere else: it glides there, ~10 ms) */
        int own = fm_fabsf(gt - gs) > 1e-3f;
        if (!own)
            gs = gt;
        if (!m)
            break;
        for (int q = 0; q < 4; q++)              /* (-60 dB in rt: 10^(-3 len / (sr/32 rt))) */
            g[q] = ref_in_exp2(-9.966f * (float)RB_LEN[q] / (EFX_SR * (1.0f / 32.0f) * rt));
        for (uint32_t i = 0; i < n; i++) {
            float x = in ? in[i] : 0.5f * (bl[i] + br[i]), ax = fm_fabsf(x), u, y, du;
            env = ax > env ? env + 0.3f * (ax - env) : env * rel;
            pk = fm_maxf(env, pk * prel);
            if (armed && env > 0.5f * pk && env > 1e-4f)
                ph = 0.0f, armed = 0, gt = gs = 1.0f, own = 0;   /* a hit: the duck from its top, the gate open */
            else if (env < 0.2f * pk)
                armed = 1;
            ph = fm_minf(ph + dbt, 64.0f);       /* (64: the gate's place, up to 8 s at any tempo) */
            if (ph > RB_BACK)
                gt *= gd;
            if (!own)
                gs = gt;
            else if (fm_fabsf(gt - (gs += (gt - gs) * 0.0023f)) < 1e-5f)
                gs = gt, own = 0;
            h1 += kh * (x - h1);                 /* (the kick's sub out, 12 dB an octave: in the reverb it holds the
                                                  * kick's note, a drone; its body and click smear) */
            u = x - h1;
            hb += kh * (u - hb);
            u -= hb;
            h2 = fm_maxf(fm_fabsf(u), h2 * prel);   /* (and its peak: the reverb's input over it) */
            a += ka * (u - a);
            b += ka * (a - b);
            sum += b;
            if (++cnt == 32) {                   /* a tick */
                const float pr = fm_maxf(pk, 1e-4f);   /* (the lines hold the high-passed track over its own peak:
                                                  * full scale at any level and any kick; out again at the track's) */
                float w = sum * (1.0f / 32.0f) / fm_maxf(h2, 1e-4f), v[4], q0, q1, q2, q3;
                for (int q = 0; q < 2; q++) {    /* the diffusers */
                    int16_t *ap = m + RB_AA[q];
                    int pq = m[RB_P + q];
                    float vv = (float)ap[pq] * (1.0f / 8192.0f), yy = vv - 0.6f * w;
                    ap[pq] = (int16_t)fm_clampf((w + 0.6f * yy) * 8192.0f, -32767.0f, 32767.0f);
                    m[RB_P + q] = (int16_t)(pq + 1 < RB_AL[q] ? pq + 1 : 0);
                    w = yy;
                }
                for (int q = 0; q < 4; q++)
                    v[q] = (float)m[RB_L[q] + m[RB_P + 2 + q]] * (1.0f / 8192.0f);
                q0 = v[0] + v[1], q1 = v[0] - v[1], q2 = v[2] + v[3], q3 = v[2] - v[3];
                {
                    const float hv[4] = {0.5f * (q0 + q2), 0.5f * (q1 + q3), 0.5f * (q0 - q2), 0.5f * (q1 - q3)};
                    for (int q = 0; q < 4; q++) {
                        int pq = m[RB_P + 2 + q];
                        m[RB_L[q] + pq] = (int16_t)fm_clampf((w + g[q] * hv[q]) * 8192.0f, -32767.0f, 32767.0f);
                        m[RB_P + 2 + q] = (int16_t)(pq + 1 < RB_LEN[q] ? pq + 1 : 0);
                    }
                }
                y0 = y1;
                y1 = (v[0] + v[1] + v[2] + v[3]) * pr;
                sum = 0.0f, cnt = 0;
            }
            y = y0 + (y1 - y0) * (float)cnt * (1.0f / 32.0f);
            o1 += ko * (y - o1);                 /* (four poles: 24 dB an octave above tone) */
            o2 += ko * (o1 - o2);
            o3 += ko * (o2 - o3);
            o4 += ko * (o3 - o4);
            {                                    /* light saturation (odd: no tone of its own), as hard at any level */
                const float pr = fm_maxf(pk, 1e-4f), sv = o4 * (RB_DRIVE / pr);
                tm += kt * (ref_sat_c(sv) * (RB_GAIN * pr / RB_DRIVE) - tm);   /* (then its make-up) */
            }
            du = fm_clampf((ph - 0.03f) * 2.4f, 0.0f, 1.0f);   /* (0 on the hit, back by an eighth or so) */
            du = du * du * (3.0f - 2.0f * du);
            bl[i] += wet * du * gs * tm;
            br[i] += wet * du * gs * tm;
        }
        z[0] = sum, z[1] = (float)(cnt + 32 * armed) + 0.5f * (1.0f - gs), z[2] = fm_flush(h1), z[3] = fm_flush(h2), z[4] = fm_flush(a);
        z[5] = fm_flush(b), z[6] = fm_flush(y0), z[7] = fm_flush(y1), z[8] = fm_flush(o1), z[9] = fm_flush(o2);
        z[10] = fm_flush(o3), z[11] = fm_flush(o4), z[12] = fm_flush(tm), z[13] = fm_flush(env), z[14] = fm_flush(pk);
        z[15] = fm_flush(hb);
        break;
    }
    default:
        break;
    }
    *php = ph;
}
/* ---- 6bcf91c app/dsp/efx.c:2188-2210 ---- */
/* the wet-only ones (tremolo, phaser, univibe, rat, autowah) mixed with the dry, 32 frames at a time; the others mix
 * in their own loops (chorus, juno, lofi, delay, reverb; rumble's mix its level, the dry whole) */
void ref_efx_insert(int ef, ref_ins_t *st, float *ph, int16_t *mem, int nb, const float *kn, const uint8_t *xt, int mix, float rate,
                float bpm, const float *in, float *bl, float *br, uint32_t n)
{
    float dl[32], dr[32];
    if (mix >= 127 || ef == REF_CHORUS || ef == REF_JUNO || ef == REF_LOFI || ef == REF_RUMBLE || ef == REF_DELAY ||
        ef == REF_REVERB) {
        ref_ins_one(ef, st, ph, mem, nb, kn, xt, mix, rate, bpm, in, bl, br, n);
        return;
    }
    for (uint32_t j = 0; j < n; j += 32) {
        const float mx = (float)mix * (1.0f / 127.0f);
        uint32_t m = n - j < 32u ? n - j : 32u, i;
        for (i = 0; i < m; i++)
            dl[i] = bl[j + i], dr[i] = br[j + i];
        ref_ins_one(ef, st, ph, mem, nb, kn, xt, 127, rate, bpm, in ? in + j : 0, bl + j, br + j, m);
        for (i = 0; i < m; i++) {
            bl[j + i] = dl[i] + mx * (bl[j + i] - dl[i]);
            br[j + i] = dr[i] + mx * (br[j + i] - dr[i]);
        }
    }
}

/* ======== 800b5ee7 (the gate, and the phaser's jet and deep): app/dsp/efx.c and efx.h at 800b5ee7, copied, not edited, but
 * for the prefix (ref_ on the functions, REF8_ on the ids), `SR` as EFX_SR (the constant above), `efx_song` as
 * ref_efx_song, and ins_one's other cases removed. The six rows above stay at 6bcf91c. Their ids are upstream's at
 * 800b5ee7 (REF8_*), which this tree's REF_* never mix with. ======== */

/* ---- 800b5ee7 app/dsp/efx.c:585 (DL_DIV), app/dsp/efx.h:156-162 (the delay's division: fx_delay_div, the same body
 * as ours, app/dsp/fx.h:82-86) ---- */
#define FX_DL_N 11
#define FX_DL_14D 122
static const float DL_DIV[FX_DL_N] = {0.5f, 2.0f / 3.0f, 0.75f, 1.0f, 4.0f / 3.0f, 1.5f, 2.0f, 8.0f / 3.0f, 3.0f, 4.0f, 6.0f};
static inline int ref_fx_delay_div(int time)
{
    time = time < 0 ? 0 : time > 127 ? 127 : time;
    return time >= FX_DL_14D ? FX_DL_N - 1 : time * 10 >> 7;
}

/* ---- 800b5ee7 app/dsp/efx.c:729-734 (s16f, f16: the jet's line, int16 at 2^14 to 1) ---- */
static inline int16_t ref_f16(float x)
{
    float v = x * 16384.0f;
    return (int16_t)(v > 32767.0f ? 32767.0f : v < -32767.0f ? -32767.0f : v);
}
static inline float ref_s16f(int16_t v) { return (float)v * (1.0f / 16384.0f); }

/* ---- 800b5ee7 app/dsp/efx.c:1296-1395 (the jet: its types, line taps and kernel) ---- */
volatile float ref_efx_song;                     /* (800b5ee7 efx.c:2032: efx_song; the harness sets it before each call) */
typedef struct { float cp, cn, a, wg, whp, wlp, ihp, lam, llp, adv, r, t; } ref_jet_type_t;
static const ref_jet_type_t JET_TYPE[2] = {
    {9.801f, 9.813f, 7.2564f, 0.987f, 0.949574f, -0.361955f, 0.992619f, -0.685f, 0.217401f, 0.0f, 0.704f, 11.8876f},
    {0.1439f, 0.1556f, 0.1133f, 0.99f, -1.0f, -0.370033f, 0.992619f, -0.931f, 0.058839f, 0.86f, 0.704f, 11.8876f},
};
#define JET_IN 0.25f                                 /* (the line holds a quarter: int16 at 2^14 to 1, so +-8) */
static inline float jet_tap(const int16_t *ln, int32_t msk, int32_t newest, float d)   /* d samples before newest,
                                                  * linear (cubic: 3 points of load more, the top a dB brighter) */
{
    const int32_t i = (int32_t)d, b = newest - i;
    const float f = d - (float)i, x1 = ref_s16f(ln[b & msk]);
    return x1 + f * (ref_s16f(ln[(b - 1) & msk]) - x1);
}
static __attribute__((noinline)) void ref_efx_jet(int style, float *z, float *tag, int16_t *ln, int32_t len, const float *kn,
                                                  int fbk, int sync, float bpm, float *bl, float *br, uint32_t n)
{
    const ref_jet_type_t *ty = &JET_TYPE[style == 2];
    const int32_t msk = len - 1;
    const float ms = 0.001f * EFX_SR, sc = fm_exp2f((50.0f - kn[0]) * (1.0f / 40.0f)), dep = kn[1] * (1.0f / 90.0f);
    const float lim = (float)(len - 4);
    float cp = fm_minf(ty->cp * ms * sc, lim), cn = fm_minf(ty->cn * ms * sc, lim), a = ty->a * ms * sc * dep;
    const float lam = fm_clampf(ty->lam * (float)fbk * (1.0f / 80.0f), -0.97f, 0.97f), g = ty->wg, rr = ty->r;
    const float adv = ty->adv, la = ty->llp, lb = 0.5f * (1.0f - la), ia = ty->ihp, ib = 0.5f * (1.0f + ia);
    const float ha = ty->whp, hb = 0.5f * (1.0f + ha), wa = ty->wlp, wb = 0.5f * (1.0f - wa);
    const int early = adv > 0.0f, hp_on = ha > -1.0f;
    union { float f; uint32_t u; } *pz = (void *)&z[1];   /* (the sweep's place: 2^32 a turn, as a float's bits) */
    uint32_t inc = (uint32_t)(0.03f * fm_exp2f(kn[2] * (8.06f / 127.0f)) * (4294967296.0f * INV_SR)), ph;
    float fe, ix, iy, lx, ly, hlx, hly, hrx, hry, llx, lly, lrx, lry;
    int32_t w;
    a = fm_minf(a, fm_minf(cp, cn));                  /* (no tap past the newest) */
    if (cp + a > lim)
        cp = lim - a;
    if (cn + a > lim)
        cn = lim - a;
    if (*tag != (float)style) {                       /* (fresh, or another style's: at rest; the line as it is) */
        for (int k = 0; k < 15; k++)
            z[k] = 0.0f;
        *tag = (float)style;
    }
    w = (int32_t)z[0];
    ph = pz->u;
    if (sync) {                                       /* (bars a sweep: the song's place, sixteenths) */
        const float bars = (float)(1 << (sync - 1)) * 16.0f;
        float f = ref_efx_song / bars + 0.25f;
        f -= fm_floorf(f);
        ph = (uint32_t)(f * 4294967040.0f);
        inc = (uint32_t)(bpm * (INV_SR / 15.0f) / bars * 4294967296.0f);
    }
    fe = z[2], ix = z[3], iy = z[4], lx = z[5], ly = z[6], hlx = z[7], hly = z[8], hrx = z[9], hry = z[10];
    llx = z[11], lly = z[12], lrx = z[13], lry = z[14];
    for (uint32_t i = 0; i < n; i++) {
        const float p = (float)ph * (1.0f / 4294967296.0f);
        const float tri = p < 0.25f ? 4.0f * p : p < 0.75f ? 2.0f - 4.0f * p : 4.0f * p - 4.0f;
        const float P = cp + a * tri, N = cn - a * tri;
        float fb, u, vp, vn, yl, yr, t;
        ph += inc;
        if (early)
            fb = fe;                                  /* (deep: read sooner, after the last write) */
        else {
            const float d = N - 1.0f;
            const int32_t k = (int32_t)d, b = w - 1 - k;
            const float f = d - (float)k, a0 = ref_s16f(ln[b & msk]);
            fb = (a0 + f * (ref_s16f(ln[(b - 1) & msk]) - a0)) * (1.0f / JET_IN);
        }
        t = lb * (fb + lx) + la * ly, lx = fb, ly = t;   /* (the loop's low-pass) */
        fb = t * lam;
        t = 0.5f * (bl[i] + br[i]) + fb;
        u = ib * (t - ix) + ia * iy, ix = t, iy = u;  /* (the line's input high-pass) */
        ln[w & msk] = ref_f16(u * JET_IN);
        if (early) {
            const float d = fm_maxf(N - 1.0f - adv, 0.0f);
            const int32_t k = (int32_t)d;
            const float f = d - (float)k, a0 = ref_s16f(ln[(w - k) & msk]);
            fe = (a0 + f * (ref_s16f(ln[(w - k - 1) & msk]) - a0)) * (1.0f / JET_IN);
        }
        vp = jet_tap(ln, msk, w, P) * (1.0f / JET_IN);
        vn = jet_tap(ln, msk, w, N) * (1.0f / JET_IN);
        w = (w + 1) & msk;
        yl = vp - rr * vn, yr = vn - rr * vp;
        if (hp_on) {
            t = hb * (yl - hlx) + ha * hly, hlx = yl, hly = t, yl = t;
            t = hb * (yr - hrx) + ha * hry, hrx = yr, hry = t, yr = t;
        }
        t = wb * (yl + llx) + wa * lly, llx = yl, lly = t, yl = t;
        t = wb * (yr + lrx) + wa * lry, lrx = yr, lry = t, yr = t;
        bl[i] += g * yl;
        br[i] += g * yr;
    }
    z[2] = fm_flush(fe), z[3] = fm_flush(ix), z[4] = fm_flush(iy), z[5] = fm_flush(lx), z[6] = fm_flush(ly);
    z[7] = fm_flush(hlx), z[8] = fm_flush(hly), z[9] = fm_flush(hrx), z[10] = fm_flush(hry);
    z[11] = fm_flush(llx), z[12] = fm_flush(lly), z[13] = fm_flush(lrx), z[14] = fm_flush(lry);
    z[0] = (float)w;
    pz->u = ph;
}

/* ---- 800b5ee7 app/dsp/efx.c:2017-2030, 2034-2053 (the gate's levels: GT_LV, GT_PAT, efx_gate_levels) ---- */
#define EFX_NGATE 24
static const uint8_t GT_LV[13] = {0, 64, 72, 84, 96, 120, 128, 153, 160, 189, 192, 204, 255};
static const uint8_t GT_PAT[EFX_NGATE][8] = {
    {0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC}, {0xCC, 0x39, 0xCC, 0x2C, 0xCC, 0x5C, 0xCC, 0x4C},
    {0x0C, 0xBB, 0xC0, 0xB0, 0x0C, 0xBB, 0xC0, 0x07}, {0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C},
    {0x00, 0x0C, 0x00, 0x0C, 0x00, 0x0C, 0x00, 0x0C}, {0xC0, 0xC0, 0xC0, 0xC0, 0xC0, 0xC0, 0xC0, 0xC0},
    {0xCC, 0x00, 0xCC, 0x00, 0xCC, 0x00, 0xCC, 0x00}, {0x0C, 0xC0, 0x00, 0x0C, 0x0C, 0xC0, 0x00, 0x0C},
    {0x0C, 0xC0, 0x00, 0x0C, 0xC0, 0x00, 0x0C, 0x00}, {0xCC, 0xC0, 0x0C, 0xCC, 0xC0, 0x0C, 0xCC, 0x00},
    {0xCC, 0xCC, 0x00, 0x00, 0xCC, 0xCC, 0x00, 0x00}, {0x0C, 0x00, 0x0C, 0x00, 0x0C, 0x00, 0x0C, 0x00},
    {0x0C, 0xCC, 0x0C, 0xCC, 0x0C, 0xCC, 0x0C, 0xCC}, {0xCC, 0xC0, 0xCC, 0xC0, 0xCC, 0xC0, 0xCC, 0xC0},
    {0x0C, 0x00, 0x0C, 0x00, 0x0C, 0x00, 0xCC, 0xCC}, {0x0C, 0x00, 0x0C, 0x0C, 0xCC, 0x0C, 0xCC, 0xCC},
    {0x4C, 0x48, 0x4C, 0x48, 0x4C, 0x48, 0x4C, 0x48}, {0x6C, 0x66, 0x6C, 0x66, 0x6C, 0x66, 0x6C, 0x66},
    {0x0C, 0xC0, 0x00, 0x0C, 0xC0, 0xC0, 0x00, 0x0C}, {0x60, 0xCC, 0x60, 0xCC, 0x60, 0xCC, 0x60, 0xCC},
    {0x00, 0x00, 0xCC, 0xCC, 0x00, 0x00, 0xCC, 0xCC}, {0x0C, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x0C, 0x00},
    {0x61, 0xCA, 0x61, 0xCA, 0x61, 0xCA, 0x61, 0xCA}, {0xAC, 0x16, 0xAC, 0x16, 0xAC, 0x16, 0xAC, 0x16}};
static void ref_efx_gate_levels(int pat, int vary, uint8_t lv[16])
{
    uint32_t key[16];
    int open = 0, k;
    pat = pat < 0 || pat >= EFX_NGATE ? 0 : pat;
    for (int i = 0; i < 16; i++) {
        uint32_t h = (uint32_t)(pat * 16 + i + 1) * 2654435761u;
        lv[i] = GT_LV[GT_PAT[pat][i >> 1] >> (i & 1) * 4 & 15];
        h = (h ^ h >> 15) * 2246822519u;
        key[i] = !lv[i] ? 0xFFFFFFFFu : !i ? 0xFFFFFFFEu : (h ^ h >> 13) & 0x7FFFFFFFu;
        open += lv[i] != 0;
    }
    for (k = vary * open * 2 / 127; k > 0; k -= 2) {
        int at = 0;
        for (int i = 1; i < 16; i++)
            at = key[i] < key[at] ? i : at;
        key[at] = 0xFFFFFFFFu;
        lv[at] = k > 1 ? 0 : lv[at] >> 1;
    }
}

/* ---- 800b5ee7 app/dsp/efx.c:2180-2188 (ins_one's head), 2211-2219 (the phaser's jet branch), 2527-2564 (the gate), 2569-2573 (its tail) ---- */
static __attribute__((noinline)) void ref_ins_one_800b5ee7(int ef, ref_ins_t *st, float *php, int16_t *mem, int nb,
                                                           const float *kn, const uint8_t *xt, int mix, float rate,
                                                           float bpm, const float *in, float *bl, float *br, uint32_t n)
{
    float *z = st->z;
    const float k0 = kn[0] * (1.0f / 127.0f), k1 = kn[1] * (1.0f / 127.0f), k2 = kn[2] * (1.0f / 127.0f);
    const float mx = (float)mix * (1.0f / 127.0f);   /* (chorus, juno, lofi, rumble: their own mix) */
    float ph = *php;
    (void)k0, (void)k1, (void)mx;                /* (the removed cases') */
    switch (ef) {
    case REF8_PHASER: {                          /* the allpass phaser (style 0 and above 2) is left out, as 6bcf91c's cases */
        if (xt[1] == 1 || xt[1] == 2) {          /* jet, deep: its line (a block), the wet on the dry; none: dry */
            if (mem)
                ref_efx_jet(xt[1], z, &ph, mem, EFX_INS_N, kn, xt[0], xt[2], bpm,
                            bl, br, n);
            break;
        }
        break;
    }
    case REF8_GATE: {                            /* z[0] its gain, z[1] the song's place (efx_slot_run), z[2] 1 running,
                                                  * z[3] what the levels in z[8..11] are of */
        uint8_t *lv = (uint8_t *)&z[8];
        const float key = (float)((int)kn[0] << 7 | xt[0]) + 1.0f, div = DL_DIV[ref_fx_delay_div((int)kn[1])];
        const float inc = bpm * (INV_SR / 15.0f) / div;   /* (steps a frame) */
        const float even = 1.0f + (float)xt[2] * (0.5f / 127.0f), open = k2;   /* (swing: the even steps longer, the odd
                                                  * ones as much shorter) */
        const float sm = (float)xt[1] * (1.0f / 127.0f), c = ref_efx_op_coef(1.0f / (FM_TWO_PI * (0.0004f + 0.03f * sm * sm)));
        float p = z[1] / div, g = z[2] != 0.0f ? z[0] : 1.0f;
        int st;
        if (z[3] != key)
            ref_efx_gate_levels((int)kn[0], xt[0], lv);
        z[2] = 1.0f, z[3] = key;
        z[1] += inc * div * (float)n;
        p -= 16.0f * fm_floorf(p * (1.0f / 16.0f));
        st = (int)p & 14;
        p -= (float)st;                          /* (its place in the pair of steps: 0..2) */
        for (uint32_t i = 0; i < n; ) {          /* a step's open part, or its shut part, at a time */
            const int odd = p >= even;
            const float from = odd ? even : 0.0f, len = odd ? 2.0f - even : even, shut = from + len * open;
            const int on = p < shut;
            const float to = on ? (float)lv[st + odd] * (1.0f / 255.0f) : 0.0f, end = on ? shut : from + len;
            uint32_t k = (uint32_t)((end - p) / inc) + 1u;
            k = k > n - i ? n - i : k;
            p += (float)k * inc;
            for (; k; k--, i++) {
                g += c * (to - g);
                bl[i] *= g;
                br[i] *= g;
            }
            if (p >= 2.0f) {
                p -= 2.0f;
                st = (st + 2) & 15;
            }
        }
        z[0] = fm_flush(g);
        break;
    }
    default:
        break;
    }
    *php = ph;
}
/* ---- 800b5ee7 app/dsp/efx.c:2576-2596 (the call rule: the same body as the six rows' above, upstream's ids) ---- */
void ref_efx_insert_800b5ee7(int ef, ref_ins_t *st, float *ph, int16_t *mem, int nb, const float *kn, const uint8_t *xt, int mix,
                             float rate, float bpm, const float *in, float *bl, float *br, uint32_t n)
{
    float dl[32], dr[32];
    if (mix >= 127) {                            /* (the other ids' rows that mix in their own loops are the removed cases') */
        ref_ins_one_800b5ee7(ef, st, ph, mem, nb, kn, xt, mix, rate, bpm, in, bl, br, n);
        return;
    }
    for (uint32_t j = 0; j < n; j += 32) {
        const float mx = (float)mix * (1.0f / 127.0f);
        uint32_t m = n - j < 32u ? n - j : 32u, i;
        for (i = 0; i < m; i++)
            dl[i] = bl[j + i], dr[i] = br[j + i];
        ref_ins_one_800b5ee7(ef, st, ph, mem, nb, kn, xt, 127, rate, bpm, in ? in + j : 0, bl + j, br + j, m);
        for (i = 0; i < m; i++) {
            bl[j + i] = dl[i] + mx * (bl[j + i] - dl[i]);
            br[j + i] = dr[i] + mx * (br[j + i] - dr[i]);
        }
    }
}
