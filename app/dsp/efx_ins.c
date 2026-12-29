/* SPDX-License-Identifier: MPL-2.0 */
/* The residual rows' kernels (efx_ins.h): one case a row, each added with its row (landing 4's Tasks 4-9), upstream's
 * (`git -C ../fm1-loom show 6bcf91c:app/dsp/efx.c`, ins_one) line for line and in the same arithmetic order -- the
 * build's -ffp-contract=off holds the device and the host to it, and tests/host/efx_ins_match holds each row to the
 * frozen copy (tests/host/efx_ins_ref) bit for bit. A row's same-sound forms (spec §1.2: the same output for fewer
 * instructions) sit beside its upstream loop, each taken only where it is bit-exact and where the host's count shows
 * the gain (tests/host/efx_bench).
 *
 * A row's state is the slot's own (efx_ins_st_t: z its filters' and ramps' numbers, ph its LFO's phase in turns). */
#include "efx_ins.h"
#include "fastmath.h"
#include "qmath.h"                         /* the audio path's maths (tests/host/efx_ins_ref: patched alike) */

#define INS_SR 44100.0f
#define INV_SR (1.0f / INS_SR)                   /* (upstream's: efx.c's INV_SR) */
/* a sine of a phase in turns: upstream's efx_sin, out of line as upstream's (once in 16 frames: inlined it would only
 * cost flash) */
static __attribute__((noinline)) float ins_sin(float ph) { return qm_sin_turns(ph); }
/* the rest of upstream's control-rate maths, out of line as upstream's (efx.c in_exp2, efx_op_coef; its in_tan is
 * qmath.h's qm_ap_k and qm_tpt) */
static __attribute__((noinline)) float ins_exp2(float x) { return qm_exp2(x); }
static __attribute__((noinline)) float ins_op_coef(float hz)   /* a one-pole's coefficient at hz */
{
    return qm_coef(FM_TWO_PI * hz * INV_SR);
}
static __attribute__((noinline)) float ins_ap_k(float hz)   /* a first-order allpass's coefficient at hz: (tan - 1) /
                                                             * (tan + 1), upstream's ap_k */
{
    return qm_ap_k(fm_minf(hz, 0.45f * INS_SR) * INV_SR);
}
/* a mix of the dry and the wet, mx 0..1, made up by the mean of the two ways they add (upstream's mix_up) */
static __attribute__((noinline)) float ins_mix_up(float mx)
{
    return 0.5f + 0.5f * qm_rsqrt((1.0f - mx) * (1.0f - mx) + mx * mx);
}
static inline uint32_t ins_bits(float x)        /* a float's bits (a compare as bits: +0 and -0 differ) */
{
    fm_bits_t b;
    b.f = x;
    return b.u;
}
/* the mono pair once (spec §1.1): 1 when the two sides' n samples are equal as bits (an early exit at the first that
 * is not). With the two sides' states equal as bits too, a row runs the left alone and copies it and its states to the
 * right: what two runs would give, bit for bit */
static int ins_mono(const float *l, const float *r, int n)
{
    int i;
    for (i = 0; i < n; i++)
        if (ins_bits(l[i]) != ins_bits(r[i]))
            return 0;
    return 1;
}
#ifdef PLAT_HOST
/* (efx_ins.h: the host's count of the mono pair's share, spec §1.1 "counted, not assumed": a row's calls and frames,
 * once (the pair) and twice (each side); the firmware has no count) */
HOST_INSTR uint32_t efx_ins_host_sides[NEF][2][2];
#define INS_SIDES(ef, sides, n) (efx_ins_host_sides[ef][(sides) - 1][0]++, \
                                 efx_ins_host_sides[ef][(sides) - 1][1] += (uint32_t)(n))
#else
#define INS_SIDES(ef, sides, n) ((void)0)
#endif

/* tremolo (6bcf91c efx.c:1862-1883): each side's gain e0 - e1 sin(ph), the right side's sine pan / 2 of a cycle on (an
 * auto-pan at the top), the gains computed at each 16-frame edge and ramped linearly between, made up so the swing is
 * as loud as the dry on average. z[0..1] the gains it ended on, z[2] 1 once it has run. The same sound for less: at pan
 * 0 the two sines are one expression (ph + 0.0f is ph: the phase is never -0), so a call whose two gains start
 * bit-equal ramps the right as the left, one ramp for both. A call starts from its own sines unless either last gain is
 * more than 1e-4 from its sine (a depth or pan turned: then each side on from its own, upstream's restart); so after a
 * pan glides back to 0 both ramps run as upstream's while the gains lag the sines, and one ramp again from the first
 * call where neither does */
static void tremolo(efx_ins_st_t *st, const float *kn, float rate, float *bl, float *br, int n)
{
    float *z = st->z;
    const float k1 = kn[1] * (1.0f / 127.0f), k2 = kn[2] * (1.0f / 127.0f);
    const float d = k1 * 0.5f, pn = k2 * 0.5f, dph = rate * INV_SR;
    const float mu = qm_rsqrt((1.0f - d) * (1.0f - d) + 0.5f * d * d), e0 = (1.0f - d) * mu, e1 = d * mu;   /* (its
                                                  * make-up: the swing as loud as the dry on average, its power) */
    float ph = st->ph;
    float gl = e0 - e1 * ins_sin(ph), gr = pn == 0.0f ? gl : e0 - e1 * ins_sin(ph + pn);
    int j, i;
    if (z[2] != 0.0f && (fm_fabsf(gl - z[0]) > 1e-4f || fm_fabsf(gr - z[1]) > 1e-4f))
        gl = z[0], gr = z[1];                    /* (its depth or pan turned: on from where its gains were, z[0..1]) */
    if (pn == 0.0f && ins_bits(gl) == ins_bits(gr)) {   /* one ramp for both sides */
        for (j = 0; j < n; j += 16) {
            const int m = n - j < 16 ? n - j : 16;
            const float ph2 = ph + dph * (float)m, gl2 = e0 - e1 * ins_sin(ph2), sl = (gl2 - gl) / (float)m;
            for (i = j; i < j + m; i++) {
                bl[i] *= gl;
                br[i] *= gl;
                gl += sl;
            }
            ph = ph2 - fm_floorf(ph2);
        }
        gr = gl;
    } else {
        for (j = 0; j < n; j += 16) {
            const int m = n - j < 16 ? n - j : 16;
            const float ph2 = ph + dph * (float)m, gl2 = e0 - e1 * ins_sin(ph2), gr2 = e0 - e1 * ins_sin(ph2 + pn);
            const float sl = (gl2 - gl) / (float)m, sr = (gr2 - gr) / (float)m;
            for (i = j; i < j + m; i++) {
                bl[i] *= gl;
                br[i] *= gr;
                gl += sl;
                gr += sr;
            }
            ph = ph2 - fm_floorf(ph2);
        }
    }
    z[0] = gl, z[1] = gr, z[2] = 1.0f;
    st->ph = ph;
}

/* autowah (6bcf91c efx.c:1970-1995): an envelope of the pair's middle (3 ms up, 30 .. 830 ms down by the decay) opens a
 * resonant low-pass a side (a TPT state-variable filter: 180 Hz x 2^(4.3 env sense), its Q by the reso), its cutoff's
 * tan once in 16 frames. z[0..1] the left's integrators, z[2..3] the right's, z[4] the level. The same sound for less:
 * a mono pair (ins_mono, both sides' integrators equal as bits) runs the left's filter alone and copies it to the right
 * -- the envelope reads the pair's middle before either side is written, so it is upstream's either way */
static void autowah(efx_ins_st_t *st, const float *kn, float *bl, float *br, int n)
{
    float *z = st->z;
    const float k0 = kn[0] * (1.0f / 127.0f), k1 = kn[1] * (1.0f / 127.0f), k2 = kn[2] * (1.0f / 127.0f);
    const float ka = ins_op_coef(1.0f / (0.003f * FM_TWO_PI));
    const float kr = ins_op_coef(1.0f / ((0.03f + 0.8f * k2 * k2) * FM_TWO_PI));
    const float sens = 2.0f + 60.0f * k0 * k0, kq = 2.0f - 1.9f * k1;
    const int sides = ins_bits(z[0]) == ins_bits(z[2]) && ins_bits(z[1]) == ins_bits(z[3]) && ins_mono(bl, br, n)
                      ? 1 : 2;                   /* (the pair once, or each side) */
    INS_SIDES(EF_AUTOWAH, sides, n);
    float e = z[4];
    int j, i, c;
    for (j = 0; j < n; j += 16) {
        const int m = n - j < 16 ? n - j : 16;
        const float fc = 180.0f * ins_exp2(fm_minf(e * sens, 1.0f) * 4.3f);
        float a1, a2, a3;
        qm_tpt(fm_minf(fc, 0.45f * INS_SR) * INV_SR, kq, &a1, &a2, &a3);
        for (i = j; i < j + m; i++) {
            const float lvl = fm_fabsf(0.5f * (bl[i] + br[i]));
            e += (lvl - e) * (lvl > e ? ka : kr);
        }
        for (c = 0; c < sides; c++) {
            float *x = c ? br : bl, i1 = z[2 * c], i2 = z[2 * c + 1];
            for (i = j; i < j + m; i++) {
                const float v3 = x[i] - i2, v1 = a1 * i1 + a2 * v3, v2 = i2 + a2 * i1 + a3 * v3;
                i1 = 2.0f * v1 - i1;
                i2 = 2.0f * v2 - i2;
                x[i] = v2;
            }
            z[2 * c] = fm_flush(i1), z[2 * c + 1] = fm_flush(i2);
        }
    }
    if (sides == 1) {                            /* (the right: the left's output and integrators) */
        for (i = 0; i < n; i++)
            br[i] = bl[i];
        z[2] = z[0], z[3] = z[1];
    }
    z[4] = fm_flush(e);
}

/* univibe (6bcf91c efx.c:1898-1926): four first-order allpasses a side at the Uni-Vibe's staggered caps (UV_R), swept
 * by its lamp -- the LFO squared and lagged (about 12 Hz, a step each 16 frames: it hangs dark and flashes) -- from
 * 220 Hz up 3.2 octaves by the depth, the dry and the wet mixed by the vibrato (half: its chorus; all: its vibrato) and
 * made up. z[0..3] the left's stages, z[4..7] the right's, z[8] the lamp, ph the LFO's phase. The same sound for less:
 * a mono pair (ins_mono, both sides' stages equal as bits) runs the left's stages alone and copies them to the right --
 * the lamp and the coefficients are the pair's, so the right's run would be the left's */
static const float UV_R[4] = {1.0f, 0.068f, 0.032f, 3.19f};   /* the univibe's stages: its four caps' ratios */
/* one side's m samples through its four stages. A function of its own: its states, its coefficients and the mix are all
 * in registers through the loop */
static __attribute__((noinline)) void univibe_side(float *restrict x, float *restrict zs, const float *restrict a,
                                                   float wet, float mu, int m)
{
    const float a0 = a[0], a1 = a[1], a2 = a[2], a3 = a[3];
    float z0 = zs[0], z1 = zs[1], z2 = zs[2], z3 = zs[3];
    for (; m > 0; m--) {
        const float d = *x, p = a0 * d + z0, q = a1 * p + z1, u = a2 * q + z2, v = a3 * u + z3;
        z0 = d - a0 * p;
        z1 = p - a1 * q;
        z2 = q - a2 * u;
        z3 = u - a3 * v;
        *x++ = mu * (d + wet * (v - d));
    }
    zs[0] = fm_flush(z0), zs[1] = fm_flush(z1), zs[2] = fm_flush(z2), zs[3] = fm_flush(z3);
}
static void univibe(efx_ins_st_t *st, const float *kn, float rate, float *bl, float *br, int n)
{
    float *z = st->z;
    const float k1 = kn[1] * (1.0f / 127.0f), k2 = kn[2] * (1.0f / 127.0f);
    const float span = k1 * 3.2f, wet = 0.5f + 0.5f * k2, dph = rate * INV_SR, mu = ins_mix_up(wet);
    const float kl = ins_op_coef(12.0f * 16.0f);  /* (the lamp's lag: about 12 Hz, a step each 16 frames) */
    const int sides = ins_bits(z[0]) == ins_bits(z[4]) && ins_bits(z[1]) == ins_bits(z[5]) &&
                      ins_bits(z[2]) == ins_bits(z[6]) && ins_bits(z[3]) == ins_bits(z[7]) && ins_mono(bl, br, n)
                      ? 1 : 2;                   /* (the pair once, or each side) */
    INS_SIDES(EF_UNIVIBE, sides, n);
    float ph = st->ph;
    int j, i, c, s;
    for (j = 0; j < n; j += 16) {
        const int m = n - j < 16 ? n - j : 16;
        float l = 0.5f + 0.5f * ins_sin(ph), f, a[4];
        z[8] += (l * l - z[8]) * kl;
        f = 220.0f * ins_exp2(z[8] * span);
        for (s = 0; s < 4; s++)
            a[s] = ins_ap_k(f * UV_R[s]);
        for (c = 0; c < sides; c++)
            univibe_side((c ? br : bl) + j, z + 4 * c, a, wet, mu, m);
        ph += dph * (float)m;
        ph -= fm_floorf(ph);
    }
    if (sides == 1) {                            /* (the right: the left's output and stages) */
        for (i = 0; i < n; i++)
            br[i] = bl[i];
        z[4] = z[0], z[5] = z[1], z[6] = z[2], z[7] = z[3];
    }
    st->ph = ph;
}

/* juno (6bcf91c efx.c:2021-2071): the Juno-60's chorus. The pair's middle is written to its line (mem: EFX_INS_N int16
 * at 1/8192, efx_need 1) and read at two delays swept by a triangle in opposite directions (I 0.513 Hz, II 0.863 Hz:
 * 1.66 .. 5.35 ms; I+II 9.75 Hz: 3.3 .. 3.7 ms), linearly interpolated, each darkened by a pole (the bucket brigade:
 * z[1], z[2]) and mixed with the dry by its own make-up (mix_up): it mixes itself, given the mix. z[0] where it writes,
 * z[3..4] the two delays it read last (a mode turned: its reads glide there, upstream's ramp_to, not jump), ph the
 * triangle's phase; the mode is the byte modulo 3, so a stored or locked byte past 2 is still a mode. The line is read
 * and written through EFX_INS_N - 1, so no index leaves the run. A piece whose glide steps are 0 (every piece but a
 * mode's glide) runs the steady form, without the per-sample adds: exact, the delays being positive (d0 > dm), so + 0
 * moves no bit (2026-12-16, a bit-identical round: every win is taken, the 5 % a form once had to show retired). One
 * difference from upstream, stated (spec §1.2): at mix 0 the pair passes as it came (upstream's is the dry times
 * mix_up(0), 0.99999785), the line and the poles running on, so a fade ends on the dry */
static inline float ins_ramp_to(float v, float t, int m)   /* where a number gliding to t is after m frames (upstream's
                                                            * ramp_to, 6bcf91c efx.c:711-715) */
{
    float e = v + (t - v) * ((float)m / ((float)m + EFX_GLIDE_N));
    return fm_fabsf(t - e) < 1e-4f * (fm_fabsf(t) + 1.0f) ? t : e;
}
/* a piece of juno's loop, frames j .. j + m, the steps (sl_, sr_) added to the delays a sample at a time (glide 0: none,
 * the steps being 0); out 0 leaves the pair as it came (mix 0). Inlined with constant flags: each loop with only its
 * own work. The line's write is the middle at 1/8192 as (bl + br) * 4096: the same int16 as 0.5 (bl + br) * 8192, both
 * scalings exact but for a subnormal sum, which truncates to 0 either way */
static inline __attribute__((always_inline)) void juno_piece(int16_t *ln, int *wp, float *dlp, float *drp, float sl_,
                                                            float sr_, float kt, float mu, float wet, float *tlp,
                                                            float *trp, float *bl, float *br, int j, int m, int out,
                                                            int glide)
{
    float dl = *dlp, dr = *drp, tl = *tlp, tr = *trp;
    int w = *wp, i;
    for (i = j; i < j + m; i++) {
        float yl, yr;
        if (glide)
            dl += sl_, dr += sr_;
        ln[w] = (int16_t)fm_clampf((bl[i] + br[i]) * 4096.0f, -32767.0f, 32767.0f);
        {
            float pl = (float)w - dl, pr = (float)w - dr;
            int il, ir;
            float fl, fr;
            pl += pl < 0.0f ? (float)EFX_INS_N : 0.0f;
            pr += pr < 0.0f ? (float)EFX_INS_N : 0.0f;
            il = (int)pl, ir = (int)pr;
            fl = pl - (float)il, fr = pr - (float)ir;
            il &= EFX_INS_N - 1, ir &= EFX_INS_N - 1;   /* (a read at w - d + EFX_INS_N rounded up to EFX_INS_N: the
                                                         * line's first, never past the run) */
            yl = ((float)ln[il] + ((float)ln[(il + 1) & (EFX_INS_N - 1)] - (float)ln[il]) * fl) * (1.0f / 8192.0f);
            yr = ((float)ln[ir] + ((float)ln[(ir + 1) & (EFX_INS_N - 1)] - (float)ln[ir]) * fr) * (1.0f / 8192.0f);
        }
        tl += kt * (yl - tl);                    /* (the bucket brigade's darkening) */
        tr += kt * (yr - tr);
        if (out) {
            bl[i] = mu * (bl[i] + wet * (tl - bl[i]));
            br[i] = mu * (br[i] + wet * (tr - br[i]));
        }
        w = (w + 1) & (EFX_INS_N - 1);
    }
    *dlp = dl, *drp = dr, *tlp = tl, *trp = tr, *wp = w;
}
static void juno(efx_ins_st_t *st, int16_t *ln, const float *kn, int mix, float *bl, float *br, int n)
{
    static const float JR[3] = {0.513f, 0.863f, 9.75f}, JD0[3] = {3.505f, 3.505f, 3.5f}, JDM[3] = {1.845f, 1.845f, 0.2f};
    float *z = st->z;
    const float k1 = kn[1] * (1.0f / 127.0f), mx = (float)mix * (1.0f / 127.0f);
    const int jm = (int)kn[0] % 3, out = mix > 0;
    const float dph = JR[jm] * INV_SR;
    const float d0 = JD0[jm] * 0.001f * INS_SR, dm = JDM[jm] * 0.001f * INS_SR;
    const float wet = mx, kt = ins_op_coef(3000.0f + 9000.0f * k1), mu = ins_mix_up(mx);
    float tl = z[1], tr = z[2], ph = st->ph;
    int w = (int)z[0] & (EFX_INS_N - 1), j;
    if (!ln)
        return;                                  /* (no line: the pair as it came) */
    for (j = 0; j < n; j += 16) {
        const int m = n - j < 16 ? n - j : 16;
        float tri = 4.0f * fm_fabsf(ph - fm_floorf(ph + 0.5f)) - 1.0f;   /* (a triangle, -1..1, as the Juno's) */
        float dl = d0 + dm * tri, dr = d0 - dm * tri, sl_ = 0.0f, sr_ = 0.0f;
        if (z[3] != 0.0f && (fm_fabsf(dl - z[3]) > 1.0f || fm_fabsf(dr - z[4]) > 1.0f)) {
            const float el = ins_ramp_to(z[3], dl, m), er = ins_ramp_to(z[4], dr, m);   /* (its mode changed: its
                                                  * reads glide there, z[3..4], not jump) */
            sl_ = (el - z[3]) / (float)m, sr_ = (er - z[4]) / (float)m;
            dl = z[3], dr = z[4];
        }
        if (out && sl_ == 0.0f && sr_ == 0.0f)  /* (steady: the delays as they are) */
            juno_piece(ln, &w, &dl, &dr, sl_, sr_, kt, mu, wet, &tl, &tr, bl, br, j, m, 1, 0);
        else if (out)
            juno_piece(ln, &w, &dl, &dr, sl_, sr_, kt, mu, wet, &tl, &tr, bl, br, j, m, 1, 1);
        else                                     /* (mix 0: the line and the poles on, the pair untouched) */
            juno_piece(ln, &w, &dl, &dr, sl_, sr_, kt, mu, wet, &tl, &tr, bl, br, j, m, 0, 1);
        z[3] = dl, z[4] = dr;
        ph += dph * (float)m;
        ph -= fm_floorf(ph);
    }
    z[0] = (float)w, z[1] = fm_flush(tl), z[2] = fm_flush(tr);
    st->ph = ph;
}

/* rat (6bcf91c efx.c:1927-1969): after the RAT pedal, a side: a 300 Hz high-pass (the input's low taken out of the
 * op-amp's gain), an op-amp of gain up to 2000 whose bandwidth narrows as it rises (a pole at 1 MHz / gain), a soft clip
 * u / (1 + u^4)^(1/4) at twice the rate (the step between, then the sample), the filter (a pole darker turned up), and a
 * make-up from the input's and the output's powers (each smoothed, RAT_SMOOTH: at level 80 as loud as the track dry,
 * at most +18 dB), ramped across the call -- so its sound depends on the call's length, and the runner keeps upstream's
 * call rule (once a stretch at mix 127, 32-frame pieces below). z[0..3] the left's high-pass low, op-amp, last input
 * and filter, z[4..7] the right's, z[8..9] the smoothed powers in and out, z[10] the gain it ended on. The same sound
 * for less: a mono pair (ins_mono, both sides' poles equal as bits) runs the left alone and copies it to the right, the
 * powers summed over the left's samples twice in upstream's order (the left's n, then the same n as the right's), so
 * the make-up is upstream's number */
#define RAT_LV0 80.0f                            /* its level at unity (its default): (level / 80)^2 */
#define RAT_SMOOTH 1323.0f                       /* its make-up's smoothing: 30 ms */
#define RAT_MAX 8.0f                             /* (at the most +18 dB) */
static void rat(efx_ins_st_t *st, const float *kn, float *bl, float *br, int n)
{
    float *z = st->z;
    const float k0 = kn[0] * (1.0f / 127.0f), k1 = kn[1] * (1.0f / 127.0f);
    const float g = 1.0f + 2000.0f * k0 * k0 * k0, chp = ins_op_coef(300.0f);
    const float cg = ins_op_coef(fm_minf(1.0e6f / g, 18000.0f));
    const float ct = ins_op_coef(20000.0f * ins_exp2(-5.3f * k1)), lv = kn[2] * kn[2] * (1.0f / (RAT_LV0 * RAT_LV0));
    const int sides = ins_bits(z[0]) == ins_bits(z[4]) && ins_bits(z[1]) == ins_bits(z[5]) &&
                      ins_bits(z[2]) == ins_bits(z[6]) && ins_bits(z[3]) == ins_bits(z[7]) && ins_mono(bl, br, n)
                      ? 1 : 2;                   /* (the pair once, or each side) */
    INS_SIDES(EF_RAT, sides, n);
    float ei = 0.0f, eo = 0.0f, g0, g1, gs;
    int i, c;
    for (c = 0; c < sides; c++) {
        float *x = c ? br : bl, *zs = z + 4 * c, lo = zs[0], op = zs[1], pv = zs[2], tn = zs[3];
        for (i = 0; i < n; i++) {
            float u0, u1, y;
            ei += x[i] * x[i];
            lo += chp * (x[i] - lo);
            op += cg * (x[i] + g * (x[i] - lo) - op);
            u0 = 0.5f * (pv + op);               /* (twice the rate: the step between, then the sample) */
            u1 = op;
            pv = op;
            {
                float a2 = u0 * u0, s0 = qm_rsqrt(1.0f + a2 * a2), b2 = u1 * u1, s1 = qm_rsqrt(1.0f + b2 * b2);
                y = 0.5f * (u0 * s0 * qm_rsqrt(s0) + u1 * s1 * qm_rsqrt(s1));   /* (the curve within 0.1 %: -60.3 dB) */
            }
            tn += ct * (y - tn);
            eo += tn * tn;
            x[i] = tn;
        }
        zs[0] = fm_flush(lo), zs[1] = fm_flush(op), zs[2] = fm_flush(pv), zs[3] = fm_flush(tn);
    }
    if (sides == 1) {                            /* (the right: the left's input's and output's powers again, in
                                                  * upstream's order -- br still holds the input, equal to the left's
                                                  * as bits -- then the left's output and poles) */
        for (i = 0; i < n; i++) {
            ei += br[i] * br[i];
            eo += bl[i] * bl[i];
        }
        z[4] = z[0], z[5] = z[1], z[6] = z[2], z[7] = z[3];
    }
    {                                            /* its make-up: the input's power over the clipped output's, ramped
                                                  * across the call */
        const float a = (float)n / ((float)n + RAT_SMOOTH);
        z[8] = fm_flush(z[8] + (ei - z[8]) * a);
        z[9] = fm_flush(z[9] + (eo - z[9]) * a);
        g1 = lv * fm_minf(qm_sqrt((z[8] + 1e-12f) / (z[9] + 1e-12f)), RAT_MAX);
        g0 = z[10] > 0.0f ? z[10] : g1;
        gs = (g1 - g0) / (float)n;
        if (sides == 1)
            for (i = 0; i < n; i++) {
                g0 += gs;
                bl[i] *= g0;
                br[i] = bl[i];
            }
        else
            for (i = 0; i < n; i++) {
                g0 += gs;
                bl[i] *= g0;
                br[i] *= g0;
            }
        z[10] = g1 > 0.0f ? g1 : 1e-9f;
    }
}

/* rumble (6bcf91c efx.c:2072-2178): the track's reverb as a low instrument (the producers' chain: no sub into the
 * reverb, no modulation, a steep low-pass after, light saturation tamed by a low-pass, a sidechain). Its input -- the
 * pair's middle, or on a kit the kicks alone (in: efx_slot_run_in's, landing 8's hook) -- high-passed twice at 120 Hz,
 * low-passed twice at 300 Hz and summed over 32 frames into a tick (1.38 kHz), which runs two diffusers and a Hadamard
 * network of four lines (213 .. 365 ms, -60 dB in ins_rumble_secs by the decay) over the input's own peak; out through
 * four poles at the tone, a light odd saturation over the track's peak, a pole at three times the tone; ducked on each
 * hit (its level rising past half its peak, armed again under a fifth), back by an eighth (RB_BACK beats); below decay
 * 55 a gate after the duck shortens it. The dry passes whole, its tail added at the mix's level (x1.5 at full): it mixes
 * itself. z[0] the tick's sum, z[1] its count + 32 armed + the gate's glide (its fraction), z[2..3] the first
 * high-pass's low and the high-passed peak, z[4..5] the low-pass in, z[6..7] the last two ticks, z[8..11] the four
 * poles, z[12] the tame pole, z[13] the level, z[14] its peak, z[15] the second high-pass; ph the beats since the hit;
 * its places, diffusers and lines its run (mem, EFX_RB_N int16 at 1/8192).
 *
 * Its quiet (spec §4), counted in the tick's own code, so the frame loop pays nothing for it, each count kept as what is
 * left of its hold (so a zeroed state -- a new start -- is quiet: nothing heard, nothing to ring out): the low 16 bits
 * of `quiet` RB_IN_HOLD less the frames since the tick's input (|sum| / 32) was at 1e-5 or more, down to 0 -- the
 * network's longest path, (89 + 137 + 503) ticks and one more: what went in has come out of every line by then; the high
 * 16 RB_NET_HOLD less the ticks since the four line reads (|v0| + .. + |v3|, before the peak scales them) were at 1e-3
 * (-60 dB of the lines' full scale) or more, down to 0 -- the longest line: a whole line has passed the heads under it.
 * It rings while either is above 0 (efx_ins_rings). The gate does not end it: the gate falls only after the duck and
 * opens again on the next hit, which would play the lines a stopped track had frozen.
 *
 * The same sound for less: past the duck's end (ph > RB_BACK: its smoothstep is exactly 1 for every float there) with
 * no gate (decay 55 up: gtt 0) and none gliding out (!own, so gs is exactly 1), a stretch runs a loop with neither the
 * duck nor the gate (wet * 1 * 1 * tm is wet * tm exactly), left at a hit inside the stretch (that frame and the rest
 * run the whole loop): bit-exact, and efx_bench 131.2 -> 116.1 host instructions a frame (-11.5 %). And below the floor
 * (rounding, efx_ins_match's -120 dBFS; -144.5 at most): upstream's RB_GAIN * pr / RB_DRIVE taken as pr * (RB_GAIN /
 * RB_DRIVE), one divide fewer a frame. At mix 0 it keeps upstream's arithmetic, the dry plus wet x 0: every dry sample
 * as it came but a -0, which comes out +0 (juno's mix-0 guard is the landing's one stated difference; rumble has none) */
#define RB_DRIVE 1.5f                            /* its saturation: rb_sat's gain on the low-passed reverb over the
                                                  * track's peak (light: its 2nd and 3rd harmonics) */
#define RB_WET 1.5f                              /* its level at full mix (the dry whole: on a kick its hit as dry,
                                                  * between the hits its tail; on a held sound +4 dB) */
#define RB_GAIN 4.0f                             /* its make-up: the reverb's tail, low-passed, near the track's level */
#define RB_P 0                                   /* its places, the run's first six int16 (then two spare) */
static const int16_t RB_AA[2] = {8, 8 + 89}, RB_AL[2] = {89, 137};
static const int16_t RB_LEN[4] = {293, 359, 431, 503}, RB_L[4] = {234, 234 + 293, 234 + 652, 234 + 1083};
_Static_assert(234 + 1083 + 503 == EFX_RB_N, "rumble's run is its places, diffusers and lines (efx_ins.h EFX_RB_N)");
#define RB_GATE_K 55                             /* the decay from which it has no gate */
#define RB_BACK (0.03f + 1.0f / 2.4f)            /* the duck's end, beats after the hit */
#define RB_IN_HOLD 23360u                        /* (89 + 137 + 503) x 32 + 32 frames: the input's hold */
#define RB_NET_HOLD 503u                         /* ticks, the longest line: the network's hold */
static __attribute__((noinline)) float ins_rumble_secs(float k)   /* its RT60, 0.6 .. 8 s (upstream's efx_rumble_secs) */
{
    return 0.6f * qm_exp2(k * (3.7f / 127.0f));
}
/* below its default (55) the decay also gates its output once the duck has let it back: to -60 dB in 0.15 s at 0 ..
 * 6 s at 54; 0 from 55 up (no gate: the network's own decay). Upstream's rb_gate */
static __attribute__((noinline)) float rb_gate(float k)
{
    return k < (float)RB_GATE_K ? 0.15f * qm_exp2(k * (5.32f / (float)RB_GATE_K)) : 0.0f;
}
static inline float rb_sat(float x)              /* a soft saturation (tanh-like, cubic): flat at +-1 from |x| = 1.5
                                                  * (synth.c's sat_c, upstream's) */
{
    x = fm_minf(fm_maxf(x, -1.5f), 1.5f);
    return x - x * x * x * (4.0f / 27.0f);
}
typedef struct {                                 /* a stretch's numbers, as upstream's loop holds them */
    float sum, h1, h2, a, b, y0, y1, o1, o2, o3, o4, tm, env, pk, hb, ph, gt, gs;
    int cnt, armed, own;
    uint32_t qi, qn;                             /* the two quiet counts: what is left of each hold */
} rb_t;
typedef struct {                                 /* and its coefficients */
    float g[4], ko, kt, kh, ka, wet, rel, prel, dbt, gd;
} rb_k_t;
/* a tick, once in 32 frames: the network's step, out of line, so the frames' loops hold none of its numbers. sum the
 * input's 32 frames, h2 its peak, pk the track's; the last two ticks and the quiet counts are v's own */
static __attribute__((noinline)) void rb_tick(rb_t *v, const rb_k_t *k, int16_t *m, float sum, float h2, float pk)
{
    const float *g = k->g, pr = fm_maxf(pk, 1e-4f);   /* (the lines hold the high-passed track over its own peak: full
                                                  * scale at any level; out again at the track's) */
    float w = sum * (1.0f / 32.0f) / fm_maxf(h2, 1e-4f), r[4], q0, q1, q2, q3;
    int q;
    v->qi = fm_fabsf(sum) * (1.0f / 32.0f) >= 1e-5f ? RB_IN_HOLD : v->qi > 32u ? v->qi - 32u : 0u;   /* (the
                                                  * input's hold: from the top while heard, then down a tick at a time) */
    for (q = 0; q < 2; q++) {                    /* the diffusers */
        int16_t *ap = m + RB_AA[q];
        const int pq = m[RB_P + q];
        const float vv = (float)ap[pq] * (1.0f / 8192.0f), yy = vv - 0.6f * w;
        ap[pq] = (int16_t)fm_clampf((w + 0.6f * yy) * 8192.0f, -32767.0f, 32767.0f);
        m[RB_P + q] = (int16_t)(pq + 1 < RB_AL[q] ? pq + 1 : 0);
        w = yy;
    }
    for (q = 0; q < 4; q++)
        r[q] = (float)m[RB_L[q] + m[RB_P + 2 + q]] * (1.0f / 8192.0f);
    v->qn = fm_fabsf(r[0]) + fm_fabsf(r[1]) + fm_fabsf(r[2]) + fm_fabsf(r[3]) >= 1e-3f ? RB_NET_HOLD
            : v->qn > 0u ? v->qn - 1u : 0u;      /* (the network's hold) */
    q0 = r[0] + r[1], q1 = r[0] - r[1], q2 = r[2] + r[3], q3 = r[2] - r[3];
    {
        const float hv[4] = {0.5f * (q0 + q2), 0.5f * (q1 + q3), 0.5f * (q0 - q2), 0.5f * (q1 - q3)};
        for (q = 0; q < 4; q++) {
            const int pq = m[RB_P + 2 + q];
            m[RB_L[q] + pq] = (int16_t)fm_clampf((w + g[q] * hv[q]) * 8192.0f, -32767.0f, 32767.0f);
            m[RB_P + 2 + q] = (int16_t)(pq + 1 < RB_LEN[q] ? pq + 1 : 0);
        }
    }
    v->y0 = v->y1;
    v->y1 = (r[0] + r[1] + r[2] + r[3]) * pr;
}
/* frames i .. n of upstream's loop, its numbers held in locals for the piece. fast (a constant: two loops, each with
 * only its own work): the duck and the gate left out, until a hit -- that frame runs whole and the piece ends after it
 * (the stretch's rest is the whole loop's). Returns the frame it reached */
static inline __attribute__((always_inline)) int rb_piece(rb_t *v, const rb_k_t *k, int16_t *m, const float *in,
                                                         float *bl, float *br, int i, int n, int fast)
{
    float sum = v->sum, h1 = v->h1, h2 = v->h2, a = v->a, b = v->b, y0 = v->y0, y1 = v->y1;
    float o1 = v->o1, o2 = v->o2, o3 = v->o3, o4 = v->o4, tm = v->tm, env = v->env, pk = v->pk, hb = v->hb;
    float ph = v->ph, gt = v->gt, gs = v->gs;
    int cnt = v->cnt, armed = v->armed, own = v->own;
    const float ko = k->ko, kt = k->kt, kh = k->kh, ka = k->ka, wet = k->wet, rel = k->rel, prel = k->prel;
    const float dbt = k->dbt, gd = k->gd;
    for (; i < n; i++) {
        const float x = in ? in[i] : 0.5f * (bl[i] + br[i]), ax = fm_fabsf(x);
        float u, y;
        int hit = 0;
        env = ax > env ? env + 0.3f * (ax - env) : env * rel;
        pk = fm_maxf(env, pk * prel);
        if (armed && env > 0.5f * pk && env > 1e-4f)
            ph = 0.0f, armed = 0, gt = gs = 1.0f, own = 0, hit = 1;   /* a hit: the duck from its top, the gate open */
        else if (env < 0.2f * pk)
            armed = 1;
        ph = fm_minf(ph + dbt, 64.0f);           /* (64: the gate's place, up to 8 s at any tempo) */
        if (!fast || hit) {
            if (ph > RB_BACK)
                gt *= gd;
            if (!own)
                gs = gt;
            else if (fm_fabsf(gt - (gs += (gt - gs) * 0.0023f)) < 1e-5f)
                gs = gt, own = 0;
        }
        h1 += kh * (x - h1);                     /* (the kick's sub out, 12 dB an octave: in the reverb it holds the
                                                  * kick's note, a drone) */
        u = x - h1;
        hb += kh * (u - hb);
        u -= hb;
        h2 = fm_maxf(fm_fabsf(u), h2 * prel);    /* (and its peak: the reverb's input over it) */
        a += ka * (u - a);
        b += ka * (a - b);
        sum += b;
        if (++cnt == 32) {
            rb_tick(v, k, m, sum, h2, pk);
            y0 = v->y0, y1 = v->y1;
            sum = 0.0f, cnt = 0;
        }
        y = y0 + (y1 - y0) * (float)cnt * (1.0f / 32.0f);
        o1 += ko * (y - o1);                     /* (four poles: 24 dB an octave above the tone) */
        o2 += ko * (o1 - o2);
        o3 += ko * (o2 - o3);
        o4 += ko * (o3 - o4);
        {                                        /* light saturation (odd: no tone of its own), as hard at any level */
            const float pr = fm_maxf(pk, 1e-4f), sv = o4 * (RB_DRIVE / pr);
            tm += kt * (rb_sat(sv) * (pr * (RB_GAIN / RB_DRIVE)) - tm);   /* (then its make-up: upstream's
                                                  * RB_GAIN * pr / RB_DRIVE, its constant folded) */
        }
        if (fast && !hit) {                      /* (the duck and the gate both exactly 1) */
            bl[i] += wet * tm;
            br[i] += wet * tm;
        } else {
            float du = fm_clampf((ph - 0.03f) * 2.4f, 0.0f, 1.0f);   /* (0 on the hit, back by an eighth or so) */
            du = du * du * (3.0f - 2.0f * du);
            bl[i] += wet * du * gs * tm;
            br[i] += wet * du * gs * tm;
        }
        if (fast && hit) {
            i++;
            break;
        }
    }
    v->sum = sum, v->h1 = h1, v->h2 = h2, v->a = a, v->b = b;
    v->o1 = o1, v->o2 = o2, v->o3 = o3, v->o4 = o4, v->tm = tm, v->env = env, v->pk = pk, v->hb = hb;
    v->ph = ph, v->gt = gt, v->gs = gs;
    v->cnt = cnt, v->armed = armed, v->own = own;
    return i;
}
static void rumble(efx_ins_st_t *st, int16_t *m, const float *kn, int mix, float bpm, const float *in, float *bl,
                   float *br, int n)
{
    float *z = st->z;
    const float k1 = kn[1] * (1.0f / 127.0f), mx = (float)mix * (1.0f / 127.0f);
    const float rt = ins_rumble_secs(kn[0]), fc = 80.0f * ins_exp2(k1 * 2.0f);
    const float gtt = rb_gate(kn[0]);            /* the gate: its -60 dB time (0: none), its fall a frame, where it is
                                                  * (from ph: no state of its own) */
    rb_k_t k;
    rb_t v;
    int i = 0, q;
    k.ko = ins_op_coef(fc), k.kt = ins_op_coef(3.0f * fc);
    k.kh = ins_op_coef(120.0f), k.ka = ins_op_coef(300.0f), k.wet = mx * RB_WET;
    k.rel = 1.0f - ins_op_coef(1.0f / 0.03f), k.prel = 1.0f - ins_op_coef(1.0f / 3.0f);
    k.dbt = INV_SR * fm_maxf(bpm, 20.0f) * (1.0f / 60.0f);
    v.sum = z[0], v.h1 = z[2], v.h2 = z[3], v.a = z[4], v.b = z[5], v.y0 = z[6], v.y1 = z[7];
    v.o1 = z[8], v.o2 = z[9], v.o3 = z[10], v.o4 = z[11], v.tm = z[12], v.env = z[13], v.pk = z[14], v.hb = z[15];
    v.cnt = (int)z[1] & 31, v.armed = (int)z[1] >> 5;
    v.ph = st->ph;
    k.gd = gtt > 0.0f ? ins_exp2(-9.966f * INV_SR / gtt) : 1.0f;
    v.gt = gtt > 0.0f && v.ph > RB_BACK ? ins_exp2(-9.966f * (v.ph - RB_BACK) * 60.0f / (fm_maxf(bpm, 20.0f) * gtt))
                                        : 1.0f;
    v.gs = 1.0f - 2.0f * (z[1] - fm_floorf(z[1]));   /* (the gate as it sounds: z[1]'s fraction, 1 - gs halved; its
                                                  * decay turned, its gate somewhere else: it glides there, ~10 ms) */
    v.own = fm_fabsf(v.gt - v.gs) > 1e-3f;
    if (!v.own)
        v.gs = v.gt;
    if (!m)
        return;                                  /* (no run: the pair as it came) */
    v.qi = st->quiet & 0xFFFFu, v.qn = st->quiet >> 16;
    for (q = 0; q < 4; q++)                      /* (-60 dB in rt: 10^(-3 len / (sr/32 rt))) */
        k.g[q] = ins_exp2(-9.966f * (float)RB_LEN[q] / (INS_SR * (1.0f / 32.0f) * rt));
    if (gtt == 0.0f && !v.own && v.ph > RB_BACK) /* (past the duck, no gate: the loop without them, to a hit) */
        i = rb_piece(&v, &k, m, in, bl, br, 0, n, 1);
    rb_piece(&v, &k, m, in, bl, br, i, n, 0);
    z[0] = v.sum, z[1] = (float)(v.cnt + 32 * v.armed) + 0.5f * (1.0f - v.gs), z[2] = fm_flush(v.h1);
    z[3] = fm_flush(v.h2), z[4] = fm_flush(v.a), z[5] = fm_flush(v.b), z[6] = fm_flush(v.y0), z[7] = fm_flush(v.y1);
    z[8] = fm_flush(v.o1), z[9] = fm_flush(v.o2), z[10] = fm_flush(v.o3), z[11] = fm_flush(v.o4);
    z[12] = fm_flush(v.tm), z[13] = fm_flush(v.env), z[14] = fm_flush(v.pk), z[15] = fm_flush(v.hb);
    st->ph = v.ph;
    st->quiet = v.qi | v.qn << 16;
}

/* the gate (800b5ee7 efx.c:2015-2053, 2527-2564; LOOM d3c06339): after Open-XY's Trance Gate, MIT (LICENSING.md) -- 24
 * patterns of 16 steps, each a level, locked to the song's place. Two steps a byte, the first low: GT_LV's numbers */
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
NAMES(EFX_GATE_N, EFX_NGATE, "all", "trance", "chord", "hard", "offbeat", "odd 16s", "2 on 2", "3-3-2",
                                           "3-3-3-4", "dotted", "half", "quarter", "gallop", "gallop 2", "stutter",
                                           "build", "ghosts", "accent", "sync", "pump", "back", "skip", "ramp", "fall");
/* vary: the open steps give way in an order of the pattern's own, the downbeat last, each to half and then to nothing.
 * A pattern past the list is pattern 0 (efx_list_name names it so) */
void efx_gate_levels(int pat, int vary, uint8_t lv[16])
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
/* the kernel: upstream's ins_one EF_GATE line for line. z[0] its gain, z[1] the song's place it advanced to, z[2] 1
 * running, z[3] what the levels in z[8..11] are of (efx_ins.h: bytes, never floats), z[5] the glide's coefficient and
 * z[4] what it is of (ours: upstream works it out each call, the same number). The one adaptation: z[1] is the
 * call's own place (six: the runner's, its first frame's), where upstream's efx_slot_run writes efx_song into it once a
 * stretch (spec §1.4). DL_DIV is fx.c's table (fx_div_len: the delay's divisions, the same eleven), the one-pole's
 * coefficient ins_op_coef (upstream's efx_op_coef, the reference patched alike). Its frames' loop runs on two pointers
 * and one count (the same sums: on the device 10 instructions a frame to 12), and a step's count that wrapped to 0 ends
 * the call where upstream's never ends (a step of 2^32 frames: no tempo gives one) */
static void gate(efx_ins_st_t *s, const float *kn, const uint8_t *xt, float bpm, float six, float *bl, float *br,
                 int nn)
{
    float *z = s->z;
    const uint32_t n = (uint32_t)nn;
    const float k2 = kn[2] * (1.0f / 127.0f);
    uint8_t *lv = (uint8_t *)&z[EFX_INS_GATE_LV];
    const float key = (float)((int)kn[0] << 7 | xt[0]) + 1.0f, div = fx_div_len(fx_delay_div((int)kn[1]));
    const float inc = bpm * (INV_SR / 15.0f) / div;   /* (steps a frame) */
    const float even = 1.0f + (float)xt[2] * (0.5f / 127.0f), open = k2;   /* (swing: the even steps longer, the odd
                                                  * ones as much shorter) */
    const float ck = (float)xt[1] + 1.0f;       /* (what z[5]'s coefficient is of: SMOOTH, + 1 so a zeroed z[4] is none) */
    float p, g, c;
    int st;
    if (z[4] != ck) {                            /* (the glide's coefficient once a SMOOTH, not once a call) */
        const float sm = (float)xt[1] * (1.0f / 127.0f);
        z[4] = ck, z[5] = ins_op_coef(1.0f / (FM_TWO_PI * (0.0004f + 0.03f * sm * sm)));
    }
    c = z[5];
    z[1] = six;                                  /* (the call's place: the one adaptation) */
    p = z[1] / div, g = z[2] != 0.0f ? z[0] : 1.0f;
    if (z[3] != key)
        efx_gate_levels((int)kn[0], xt[0], lv);
    z[2] = 1.0f, z[3] = key;
    z[1] += inc * div * (float)n;
    p -= 16.0f * fm_floorf(p * (1.0f / 16.0f));
    st = (int)p & 14;
    p -= (float)st;                              /* (its place in the pair of steps: 0..2) */
    for (uint32_t i = 0; i < n; ) {              /* a step's open part, or its shut part, at a time */
        const int odd = p >= even;
        const float from = odd ? even : 0.0f, len = odd ? 2.0f - even : even, shut = from + len * open;
        const int on = p < shut;
        const float to = on ? (float)lv[st + odd] * (1.0f / 255.0f) : 0.0f, end = on ? shut : from + len;
        uint32_t k = (uint32_t)((end - p) / inc) + 1u;
        float *l = bl + i, *r = br + i;           /* (the run's frames through two pointers, one count) */
        k = k > n - i ? n - i : k;
        if (!k)                                  /* (wrapped: above. k is 1 at least below, as i < n) */
            break;
        p += (float)k * inc;
        i += k;
        do {
            g += c * (to - g);
            *l++ *= g;
            *r++ *= g;
        } while (--k);
        if (p >= 2.0f) {
            p -= 2.0f;
            st = (st + 2) & 15;
        }
    }
    z[0] = fm_flush(g);
}

/* the phaser's jet and deep styles (LOOM 4734f38f; the kernel as 2d9b824a's, frozen at 800b5ee7 efx.c:729-734,
 * 1296-1395): not allpasses but one short line read at two taps that swing against each other on a triangle, crossed
 * into the two sides (L = P - r N, R = N - r P), a negative loop from the second tap: the sweeping whoosh of 90s
 * jungle's phasing. The pair's middle goes in; the wet is added to the pair (the runner mixes it). Its numbers: the
 * taps' centres and swing (ms), the wet's gain, high-pass and low-pass (poles; -1 none), the line's input high-pass,
 * the loop's gain and low-pass, how much sooner the deep loop reads (samples), r, the triangle's period (s) */
typedef struct { float cp, cn, a, wg, whp, wlp, ihp, lam, llp, adv, r, t; } jet_type_t;
static const jet_type_t JET_TYPE[2] = {
    {9.801f, 9.813f, 7.2564f, 0.987f, 0.949574f, -0.361955f, 0.992619f, -0.685f, 0.217401f, 0.0f, 0.704f, 11.8876f},
    {0.1439f, 0.1556f, 0.1133f, 0.99f, -1.0f, -0.370033f, 0.992619f, -0.931f, 0.058839f, 0.86f, 0.704f, 11.8876f},
};
#define JET_IN 0.25f                                 /* (the line holds a quarter: int16 at 2^14 to 1, so +-8) */
#define JET_S (1.0f / (16384.0f * JET_IN))           /* (a line's int16 as the signal: s16f's 2^-14 and 1 / JET_IN) */
/* upstream's f16(x * JET_IN): JET_IN and f16's 16384 as one product (both powers of two: the same number) */
static inline int16_t jet_f16(float x)
{
    float v = x * (16384.0f * JET_IN);
    return (int16_t)(v > 32767.0f ? 32767.0f : v < -32767.0f ? -32767.0f : v);
}
/* the line read between two of its slots, b and the one before it (f toward it), as the signal: s16f's 2^-14 and
 * 1 / JET_IN taken once, on the blend of the two int16 (a power of two moves through the difference, the product and
 * the sum exactly, so it is upstream's (s16f(a) + f (s16f(c) - s16f(a))) / JET_IN, the same number) */
static inline float jet_rd(const int16_t *ln, int32_t msk, int32_t b, float f)
{
    const float a = (float)ln[b & msk];
    return (a + f * ((float)ln[(b - 1) & msk] - a)) * JET_S;
}
static inline float jet_tap(const int16_t *ln, int32_t msk, int32_t newest, float d)   /* d samples before newest,
                                                  * linear (cubic: 3 points of load more, the top a dB brighter) */
{
    const int32_t i = (int32_t)d;
    return jet_rd(ln, msk, newest - i, d - (float)i);
}
/* the taps' centres and swing at a freq's scale sc and a depth dep, within the line: upstream's arithmetic (efx_jet's
 * head), in one place so a call's start (the last call's numbers) and its end (this call's) are the same sums */
static inline void jet_taps(const jet_type_t *ty, float sc, float dep, float *pcp, float *pcn, float *pa)
{
    const float ms = 0.001f * INS_SR, lim = (float)(EFX_INS_N - 4);
    float cp = fm_minf(ty->cp * ms * sc, lim), cn = fm_minf(ty->cn * ms * sc, lim), a = ty->a * ms * sc * dep;
    a = fm_minf(a, fm_minf(cp, cn));                  /* (no tap past the newest) */
    if (cp + a > lim)
        cp = lim - a;
    if (cn + a > lim)
        cn = lim - a;
    *pcp = cp, *pcn = cn, *pa = a;
}
/* jet's samples (jet, below), JET_N frames at a time through b, a loop for each part of the work, so that each holds its
 * numbers in registers: one loop of it all kept eighteen to forty-five of them on the stack. First the sweep
 * (jet_sweep): the two taps' places and the pair's middle, b's three. Then the line (jet_line): its loop, its write and
 * the taps, crossed into the two sides, b's first two. Then a side's filters (jet_side), onto the side. The line stays
 * one loop: a tap may read what the last sample wrote, or a slot the next one writes. JET_N is the stack's: b is 384
 * bytes, and twice that puts CPU1's stack past its margin */
#define JET_N 32
typedef struct {                                 /* the taps' centres and swing, the loop's gain, and what each moves by */
    float cp, cn, a, lam, dcp, dcn, da, dl;      /* a frame: 0 but in a ramp (jet, below) */
    int ramp;
} jet_at_t;
/* ramp a constant at both calls: at rest no step is added to the places */
static inline __attribute__((always_inline)) uint32_t jet_sweep(const int ramp, float (*restrict b)[3],
                                                                jet_at_t *restrict v, uint32_t ph, uint32_t inc,
                                                                const float *restrict bl, const float *restrict br,
                                                                int m)
{
    const float dcp = v->dcp, dcn = v->dcn, da = v->da;
    float cp = v->cp, cn = v->cn, a = v->a;
    for (; m > 0; m--, b++) {
        const float p = (float)ph * (1.0f / 4294967296.0f);
        const float tri = p < 0.25f ? 4.0f * p : p < 0.75f ? 2.0f - 4.0f * p : 4.0f * p - 4.0f;
        if (ramp)
            cp += dcp, cn += dcn, a += da;
        (*b)[0] = cp + a * tri, (*b)[1] = cn - a * tri;
        (*b)[2] = 0.5f * (*bl++ + *br++);
        ph += inc;
    }
    v->cp = cp, v->cn = cn, v->a = a;
    return ph;
}
static __attribute__((noinline)) uint32_t jet_places(float (*b)[3], jet_at_t *v, uint32_t ph, uint32_t inc,
                                                     const float *bl, const float *br, int m)
{
    return v->ramp ? jet_sweep(1, b, v, ph, inc, bl, br, m) : jet_sweep(0, b, v, ph, inc, bl, br, m);
}
/* dp (deep) a constant at both calls: a style's own loop, the type's numbers in the code and no style test a sample. The
 * gain's step is added at rest too, a 0 */
static inline __attribute__((always_inline)) void jet_line(const int dp, float *restrict z, int16_t *ln,
                                                           float (*restrict b)[3], jet_at_t *restrict v, int m)
{
    const jet_type_t *ty = &JET_TYPE[dp];
    const int32_t msk = EFX_INS_N - 1;
    const float rr = ty->r, adv = ty->adv, la = ty->llp, lb = 0.5f * (1.0f - la), ia = ty->ihp, ib = 0.5f * (1.0f + ia);
    const float dl = v->dl;
    float lam = v->lam, fe = z[2], ix = z[3], iy = z[4], lx = z[5], ly = z[6];
    int32_t w = (int32_t)z[0] & msk;                  /* (in the line: the write's index needs no mask of its own) */
    for (; m > 0; m--, b++) {
        const float P = (*b)[0], N = (*b)[1];
        float fb, u, vp, vn, t;
        if (dp)
            fb = fe;                                  /* (deep: read sooner, after the last write) */
        else {
            const float d = N - 1.0f;
            const int32_t k = (int32_t)d;
            fb = jet_rd(ln, msk, w - 1 - k, d - (float)k);
        }
        t = lb * (fb + lx) + la * ly, lx = fb, ly = t;   /* (the loop's low-pass) */
        lam += dl;
        t = (*b)[2] + t * lam;
        u = ib * (t - ix) + ia * iy, ix = t, iy = u;  /* (the line's input high-pass) */
        ln[w] = jet_f16(u);
        if (dp) {
            const float d = fm_maxf(N - 1.0f - adv, 0.0f);
            const int32_t k = (int32_t)d;
            fe = jet_rd(ln, msk, w - k, d - (float)k);
        }
        if (!dp && N >= 1.0f)                         /* (jet's N tap is its loop's, read again: N - 1 is exact from 1 up,
                                                       * so the same two slots -- neither the one just written, as N is
                                                       * within the line -- and the same fraction. lx holds it) */
            vn = lx;
        else
            vn = jet_tap(ln, msk, w, N);
        vp = jet_tap(ln, msk, w, P);
        w = (w + 1) & msk;
        (*b)[0] = vp - rr * vn, (*b)[1] = vn - rr * vp;
    }
    v->lam = lam;
    z[0] = (float)w, z[2] = fe, z[3] = ix, z[4] = iy, z[5] = lx, z[6] = ly;
}
static __attribute__((noinline)) void jet_line1(float *z, int16_t *ln, float (*b)[3], jet_at_t *v, int m)
{
    jet_line(0, z, ln, b, v, m);
}
static __attribute__((noinline)) void jet_line2(float *z, int16_t *ln, float (*b)[3], jet_at_t *v, int m)
{
    jet_line(1, z, ln, b, v, m);
}
/* one side's wet, a place of b's three, through its high-pass (jet's; deep has none) and its low-pass, onto the side.
 * zh, zl: the two filters' last in and out */
static __attribute__((noinline)) void jet_side(const jet_type_t *ty, float *restrict zh, float *restrict zl,
                                               const float *restrict y, float *restrict x, int m)
{
    const float ha = ty->whp, hb = 0.5f * (1.0f + ha), wa = ty->wlp, wb = 0.5f * (1.0f - wa), g = ty->wg;
    float hx = zh[0], hy = zh[1], lx = zl[0], ly = zl[1];
    if (ha > -1.0f)
        for (; m > 0; m--, y += 3) {
            const float in = *y;
            hy = hb * (in - hx) + ha * hy, hx = in;
            ly = wb * (hy + lx) + wa * ly, lx = hy;
            *x++ += g * ly;
        }
    else
        for (; m > 0; m--, y += 3) {
            const float in = *y;
            ly = wb * (in + lx) + wa * ly, lx = in;
            *x++ += g * ly;
        }
    zh[0] = hx, zh[1] = hy, zl[0] = lx, zl[1] = ly;
}
static void jet_run(int dp, efx_ins_st_t *st, int16_t *ln, uint32_t ph, uint32_t inc, jet_at_t *v, float *bl,
                    float *br, int n)
{
    const jet_type_t *ty = &JET_TYPE[dp];
    float *z = st->z, b[JET_N][3];
    for (int m; n > 0; n -= m, bl += m, br += m) {
        m = n < JET_N ? n : JET_N;
        ph = jet_places(b, v, ph, inc, bl, br, m);
        (dp ? jet_line2 : jet_line1)(z, ln, b, v, m);
        jet_side(ty, z + 7, z + 11, &b[0][0], bl, m);
        jet_side(ty, z + 9, z + 13, &b[0][1], br, m);
    }
    for (int i = 2; i < 15; i++)
        z[i] = fm_flush(z[i]);
    st->quiet = ph;
}
/* style 1 jet, 2 deep, on the pair (bl, br: n frames, the wet added) with its line (ln: EFX_INS_N int16, the run's one
 * block) and its states (z[0] the write index, z[2..14] the filters; the sweep's phase in quiet, efx_ins.h; z[1], z[15]
 * and ph the last call's freq scale, depth and loop gain). kn: freq (the taps' centre: at 50 the type's, an octave each
 * 40 down or up), depth (at 90 the type's swing), rate (Hz, the phaser's); fbk the feedback extra (at 80 the type's
 * loop); sync 0 free, else the bars a sweep takes, its place the call's (six: the song's place at its first frame, spec
 * §1.4). noinline, as upstream's (the RAM build places it by its name).
 *
 * Upstream's efx_jet line for line -- its two exp2s upstream's precise one (lint_qm waivers: the cheap one's error is
 * amplified, cheap-maths spec 5.2. Measured by tests/host/efx_ins_drift.sh at freq 20 and 100 with the reference
 * patched alike, 2026-12-18: degree 3 on the taps' scale moved the comb's ringing on the hits input 1.2 dB of band, on
 * the sweep's rate its sweep -- a phase error times a swing of hundreds of samples -- 0.34 dB of band and a residual
 * 15 dB under the signal; degree 4 on both still 0.5 dB of band; the budget 0.1) -- but where it differs, each for
 * its reason:
 *  - its phase a uint32_t of its own (quiet), where upstream keeps it as a float's bits over z[1] (efx_ins.h: each word
 *    its own);
 *  - no tag (another style's states at rest): the runner's slot_start zeroes the union at every start, a style change
 *    and a SYNC change included;
 *  - efx_song as six (the call's own place, spec §1.4);
 *  - the taps' centres and swing, and the loop's gain, ramp linearly across the call from the last call's to this
 *    one's (jet's knob clicks are a bug). Upstream sets them at each call, so a freq or depth
 *    gliding through the runner's 32-frame pieces stepped the taps' read by up to ~160 samples a piece, and a
 *    FEEDBACK byte (an extra: never glided) stepped the loop's gain: +20.3 dB on slew_test's freq row, +11.3 depth,
 *    +5.2 feedback (+23.6, +14.0, +7.9 on a send). At rest (the same numbers as the last call's) no ramp runs: the
 *    samples are upstream's, bit for bit (efx_ins_match's EXACT), jet_sweep's ramp 0. A fresh start
 *    (z[1] 0: the union zeroed; sc is never 0) starts at its numbers. SYNC's jump is the runner's: a SYNC change is a
 *    mode change (efx.c phaser_mode), faded */
static __attribute__((noinline)) void jet(int style, efx_ins_st_t *st, int16_t *ln, const float *kn, int fbk, int sync,
                                          float bpm, float six, float *bl, float *br, int n)
{
    float *z = st->z;
    const int dp = style == 2;
    const jet_type_t *ty = &JET_TYPE[dp];
    const float sc = fm_exp2f((50.0f - kn[0]) * (1.0f / 40.0f));   /* lint_qm: a comb's taps in its loop (5.2) */
    const float dep = kn[1] * (1.0f / 90.0f);
    jet_at_t v = {0};
    const float lam1 = fm_clampf(ty->lam * (float)fbk * (1.0f / 80.0f), -0.97f, 0.97f);
    const int ramp = z[1] != 0.0f && (z[1] != sc || z[15] != dep || st->ph != lam1) && n > 0;
    const float hz = sync ? 0.0f : 0.03f * fm_exp2f(kn[2] * (8.06f / 127.0f));   /* lint_qm: a phasor's set-up (5.2) */
    uint32_t inc = (uint32_t)(hz * (4294967296.0f * INV_SR)), ph;   /* (synced, the bars set it below: the Hz unread,
                                                       * so not worked out) */
    jet_taps(ty, sc, dep, &v.cp, &v.cn, &v.a);
    v.lam = lam1;
    ph = st->quiet;                                   /* (the sweep's place: 2^32 a turn) */
    if (sync) {                                       /* (bars a sweep: the song's place, sixteenths) */
        const float bars = (float)(1 << (sync - 1)) * 16.0f;
        float f = six / bars + 0.25f;
        f -= fm_floorf(f);
        ph = (uint32_t)(f * 4294967040.0f);
        inc = (uint32_t)(bpm * (INV_SR / 15.0f) / bars * 4294967296.0f);
    }
    if (ramp) {                                       /* (from the last call's numbers to this one's, a frame at a time;
                                                       * every point on the way is within the line: the bounds are linear,
                                                       * and both ends meet them) */
        const float cp = v.cp, cn = v.cn, a = v.a, r = 1.0f / (float)n;
        jet_taps(ty, z[1], z[15], &v.cp, &v.cn, &v.a);
        v.lam = st->ph;
        v.dcp = (cp - v.cp) * r, v.dcn = (cn - v.cn) * r, v.da = (a - v.a) * r, v.dl = (lam1 - v.lam) * r, v.ramp = 1;
    }
    z[1] = sc, z[15] = dep, st->ph = lam1;            /* (this call's: the next call's start) */
    jet_run(dp, st, ln, ph, inc, &v, bl, br, n);
}

void efx_ins_run(int ef, int mode, efx_ins_st_t *st, int16_t *mem, int nb, const float kn[3], const uint8_t xt[4],
                 int mix, float bpm, float six, float sinc, const float *in, float *l, float *r, int n)
{
    (void)nb;
    switch (ef) {
    case EF_TREMOLO: tremolo(st, kn, efx_lfo_hz((int)kn[0], bpm), l, r, n); break;   /* (wet: the runner mixes it) */
    case EF_AUTOWAH: autowah(st, kn, l, r, n); break;
    case EF_UNIVIBE: univibe(st, kn, efx_lfo_hz((int)kn[0], bpm), l, r, n); break;
    case EF_JUNO: juno(st, mem, kn, mix, l, r, n); break;   /* (it mixes itself: given the mix) */
    case EF_RAT: rat(st, kn, l, r, n); break;
    case EF_RUMBLE: rumble(st, mem, kn, mix, bpm, in, l, r, n); break;   /* (it mixes itself; in: a kit's kicks, 0
                                                                      * the pair's middle) */
    case EF_GATE: gate(st, kn, xt, sinc * (15.0f * 44100.0f), six, l, r, n); break;   /* (wet. Its rate the feed's own,
                                                  * not efx_bpm: the kernel's bpm / (15 * 44100) a frame is then the
                                                  * place's increment, so within a stretch it moves as the place does,
                                                  * and a tempo change only from the sixteenth that takes it -- spec
                                                  * Options, "the kernels' rate") */
    case EF_PHASER:                          /* (jet, deep: the running mode -- run_mm, so a fade runs the old style and
                                              * the old SYNC: efx.h efx_ph_style, efx_ph_sync -- wet; its rate the
                                              * feed's, as the gate's. No memory: dry, upstream's. SYNC is clamped at 4
                                              * by efx.c phaser_mode, and again here, so 1 << (sync - 1) never shifts by
                                              * 32 or more whatever mode a caller hands in: a byte up to 127 comes from
                                              * a store, a lock made before the effect was the phaser, or the master's
                                              * MS_CX3 -- spec §3) */
        if (mem)
            jet(efx_ph_style(mode), st, mem, kn, xt[0], efx_ph_sync(mode) > 4 ? 4 : efx_ph_sync(mode),
                sinc * (15.0f * 44100.0f), six, l, r, n);
        break;
    default: break;                          /* (not a row: the pair passes as it came) */
    }
}
int efx_ins_awake(int ef, const efx_ins_st_t *st)
{
    (void)st;
    switch (ef) {
    case EF_TREMOLO:
    case EF_AUTOWAH:
    case EF_UNIVIBE:
    case EF_RAT:
    case EF_RUMBLE:
    case EF_GATE:
    case EF_PHASER:                          /* (jet and deep: the row's; the allpass phaser is fx.c's, fx_awake) */
    case EF_JUNO: return 1;                  /* (it works every block it runs -- juno at mix 0 too, on purpose: it
                                              * still writes its line and runs its poles there, so a mix rising
                                              * from 0 reads a full line, not silence, and its cost is the runner's
                                              * all the same; a slot that should cost nothing is the runner's to stop,
                                              * as the guard's shed does) */
    default: return 0;
    }
}
int efx_ins_rings(int ef, const efx_ins_st_t *st)
{
    switch (ef) {
    case EF_RUMBLE:                          /* (while the input was heard within the network's longest path, or its
                                              * reads were at -60 dB within a line's length: it stops at the first tick
                                              * where both have passed, spec §4) */
        return st->quiet != 0u;              /* (either hold not yet run out; 0 from a fresh start) */
    default: return 0;                       /* (tremolo, autowah, univibe, juno, rat and the gate have no tail:
                                              * upstream's rows, tail 0 -- juno's line is 5.4 ms at most, within the
                                              * 0.1 s hold. Jet and deep do ring, ~2 s at their loop's top, and a
                                              * track's bus cuts it at the hold, as upstream's: spec §3) */
    }
}
