/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8's hardware profiler's kernels: see bench.h. Each kernel is the per-sample code of one building block, written
 * as synth.c and fx.c write theirs (the TPT state-variable filter, the PolyBLEP, soft3, int16 delay lines in the
 * pool), so its cost is what that block costs in a voice or an effect. The reverb is a Dattorro plate (Dattorro,
 * "Effect Design, Part 1", JAES 1997) with its delays scaled down to fit the bench's line: a delay's cost does not
 * depend on its length. */
#include "bench.h"
#if XY_BENCH
#include "fastmath.h"
#include "qsin.h"                        /* (the maths rows: qsin, qsin4) */
#include "qmath.h"                       /* (the cheap rows: each qm_ form beside its precise one) */
#include "lofi.h"                         /* (the lofi engine's own kernel: the rows below run it, not a rung) */
#include "vox.h"                          /* (VOX's cost-spike kernel: its rows below, mode 5's and mode 1's) */
#include "h1/h1_eng.h"                    /* (the h1 engine's adapter state and steps: its two rows below) */
#include "synth.h"                       /* (synth_bench_frames: the wavetable engine's row, whose only definition
                                           * is synth.c's; the tables it reads are synth_wt's: a bench program calls res_base()) */
#include "spike/pm.h"
#include "spike/pulse.h"
#ifdef PLAT_HOST
#define BENCH_POOL
#define BENCH_RAM_CODE
#else
#include "plat.h"
#define BENCH_POOL PLAT_POOL
#define BENCH_RAM_CODE __attribute__((section(".c1_text.bench"), noinline))
#endif

#define DL_LEN 4096                     /* the delay lines' pool, int16 (8 KB), as the FX keep theirs */
#define DL_MASK (DL_LEN - 1)
#define BIG_TAB 4096                    /* a wavetable bigger than any cache: 16 KB of flash */
#define BENCH_BIG 0                     /* (0: "wt big" and its table left out, so the image fits the slot) */
#define SMALL_TAB 256

static int16_t dl[DL_LEN] BENCH_POOL;
static float *b_in, *b_out;             /* the lent RAM: in, out (BENCH_N each) */
static float st[24];                    /* the kernel's state */
static uint32_t rng = 22222u, dl_base, code_at;
static int cur = -1;

/* the tables: SMALL_TAB and BIG_TAB points, const (in the flash), and a RAM copy of the small one */
static float tab_small_ram[SMALL_TAB];
extern const float bench_tab_small[SMALL_TAB], bench_tab_big[BIG_TAB];

static inline float blep(float t, float dt, float idt)
{
    if (t < dt) {
        t *= idt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) * idt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}
static inline float soft3(float x)
{
    x = fm_minf(fm_maxf(x, -1.5f), 1.5f);
    return x - x * x * x * (4.0f / 27.0f);
}
static inline uint32_t xs(uint32_t *r)
{
    uint32_t x = *r;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *r = x;
}
/* the delay lines: one int16 ring whose base moves a sample a tick (as the SPU reverb's work area); a line at offset a
 * written now is read back len samples later at a + len */
static inline float rd(uint32_t a) { return (float)dl[(dl_base + a) & DL_MASK] * (1.0f / 32768.0f); }
static inline float rdf(float a)                  /* a fractional read, linearly interpolated */
{
    uint32_t i = (uint32_t)a;
    float f = a - (float)i, x0 = rd(i), x1 = rd(i + 1u);
    return x0 + f * (x1 - x0);
}
static inline void wr(uint32_t a, float x)
{
    float y = fm_clampf(x * 32768.0f, -32768.0f, 32767.0f);
    dl[(dl_base + a) & DL_MASK] = (int16_t)y;
}

/* ------------------------------------------------------------------ kernels --- */
static float k_copy(void)
{
    float g = st[0], s = 0.0f;
    for (int j = 0; j < BENCH_N; j++)
        b_out[j] = b_in[j] * g;
    s = b_out[BENCH_N - 1];
    return s;
}
static float k_saw(void)                          /* a PolyBLEP saw */
{
    float p = st[0], d = st[1], id = st[2];
    for (int j = 0; j < BENCH_N; j++) {
        p += d;
        if (p >= 1.0f)
            p -= 1.0f;
        b_out[j] = 2.0f * p - 1.0f - blep(p, d, id);
    }
    st[0] = p;
    return b_out[7];
}
static float k_pulse(void)                        /* a PolyBLEP pulse (two residuals) */
{
    float p = st[0], d = st[1], id = st[2], pw = 0.37f;
    for (int j = 0; j < BENCH_N; j++) {
        float q;
        p += d;
        if (p >= 1.0f)
            p -= 1.0f;
        q = p + (1.0f - pw);
        if (q >= 1.0f)
            q -= 1.0f;
        b_out[j] = (p < pw ? 1.0f : -1.0f) + blep(p, d, id) - blep(q, d, id);
    }
    st[0] = p;
    return b_out[7];
}
static float k_saw2(void)                         /* two detuned PolyBLEP saws (a stack voice's pair) */
{
    float p = st[0], q = st[3], d = st[1], e = st[1] * 1.003f, id = st[2], ie = 1.0f / e;
    for (int j = 0; j < BENCH_N; j++) {
        p += d;
        if (p >= 1.0f)
            p -= 1.0f;
        q += e;
        if (q >= 1.0f)
            q -= 1.0f;
        b_out[j] = 2.0f * (p + q) - 2.0f - blep(p, d, id) - blep(q, e, ie);
    }
    st[0] = p;
    st[3] = q;
    return b_out[7];
}
static float k_sine(void)
{
    float p = st[0], d = st[1];
    for (int j = 0; j < BENCH_N; j++) {
        p += d;
        if (p >= 1.0f)
            p -= 1.0f;
        b_out[j] = fm_sin_turns(p);
    }
    st[0] = p;
    return b_out[7];
}
static float k_noise(void)
{
    for (int j = 0; j < BENCH_N; j++)
        b_out[j] = (float)(int32_t)xs(&rng) * (1.0f / 2147483648.0f);
    return b_out[7];
}
static float wt_read(const float *t, uint32_t len)   /* a table read, linear, at a non-integer step */
{
    float p = st[0], d = st[1] * (float)len, fl = (float)len;
    for (int j = 0; j < BENCH_N; j++) {
        uint32_t i;
        float f;
        p += d;
        if (p >= fl)
            p -= fl;
        i = (uint32_t)p;
        f = p - (float)i;
        b_out[j] = t[i] + f * (t[(i + 1u) & (len - 1u)] - t[i]);
    }
    st[0] = p;
    return b_out[7];
}
static float k_wt_flash(void) { return wt_read(bench_tab_small, SMALL_TAB); }
static float k_wt_ram(void) { return wt_read(tab_small_ram, SMALL_TAB); }
#if BENCH_BIG
static float k_wt_big(void) { return wt_read(bench_tab_big, BIG_TAB); }
#endif
static float k_onepole(void)
{
    float z = st[4], a = st[5];
    for (int j = 0; j < BENCH_N; j++) {
        z += a * (b_in[j] - z);
        b_out[j] = z;
    }
    st[4] = z;
    return z;
}
static float k_svf12(void)                        /* synth.c's TPT state-variable low-pass, 12 dB */
{
    float a1 = st[5], a2 = st[6], a3 = st[7], f0 = st[8], f1 = st[9];
    for (int j = 0; j < BENCH_N; j++) {
        float t3 = b_in[j] - f1, t1 = a1 * f0 + a2 * t3, t2 = f1 + a2 * f0 + a3 * t3;
        f0 = 2.0f * t1 - f0;
        f1 = 2.0f * t2 - f1;
        b_out[j] = t2;
    }
    st[8] = fm_flush(f0);
    st[9] = fm_flush(f1);
    return b_out[7];
}
static float k_svf24(void)                        /* two stages: lp24 */
{
    float a1 = st[5], a2 = st[6], a3 = st[7], b1 = st[12], b2 = st[13], b3 = st[14];
    float f0 = st[8], f1 = st[9], f2 = st[10], f3 = st[11];
    for (int j = 0; j < BENCH_N; j++) {
        float t3 = b_in[j] - f1, t1 = a1 * f0 + a2 * t3, t2 = f1 + a2 * f0 + a3 * t3, w3, w1, w2;
        f0 = 2.0f * t1 - f0;
        f1 = 2.0f * t2 - f1;
        w3 = t2 - f3;
        w1 = b1 * f2 + b2 * w3;
        w2 = f3 + b2 * f2 + b3 * w3;
        f2 = 2.0f * w1 - f2;
        f3 = 2.0f * w2 - f3;
        b_out[j] = w2;
    }
    st[8] = fm_flush(f0);
    st[9] = fm_flush(f1);
    st[10] = fm_flush(f2);
    st[11] = fm_flush(f3);
    return b_out[7];
}
static float k_ladder(void)                       /* four one-poles, the feedback through soft3 */
{
    float b1 = st[5], k = st[6], f0 = st[8], f1 = st[9], f2 = st[10], f3 = st[11];
    for (int j = 0; j < BENCH_N; j++) {
        float x = b_in[j] - k * soft3(f3);
        f0 += b1 * (x - f0);
        f1 += b1 * (f0 - f1);
        f2 += b1 * (f1 - f2);
        f3 += b1 * (f2 - f3);
        b_out[j] = f3;
    }
    st[8] = fm_flush(f0);
    st[9] = fm_flush(f1);
    st[10] = fm_flush(f2);
    st[11] = fm_flush(f3);
    return b_out[7];
}
static float k_soft3(void)
{
    float g = st[0];
    for (int j = 0; j < BENCH_N; j++)
        b_out[j] = soft3(b_in[j] * g);
    return b_out[7];
}
static float k_tanh(void)
{
    float g = st[0];
    for (int j = 0; j < BENCH_N; j++)
        b_out[j] = fm_tanhf(b_in[j] * g);
    return b_out[7];
}
static float k_exp2(void)                         /* an exp2 a sample (a pitch or cutoff moved per sample) */
{
    for (int j = 0; j < BENCH_N; j++)
        b_out[j] = fm_exp2f(b_in[j]);
    return b_out[7];
}
#if XY_BENCH != 3 && XY_BENCH != 5   /* (mode 3 measures the flash cache by code size: no maths row there; mode 5
                                       * is VOX's spike alone, which the slot holds only without them) */
/* the maths rows (docs/superpowers/specs/2026-12-17-cheap-maths-design.md §6.2): one call a sample over the row's
 * range (KM_IN, filled in bench_prep, untimed), so a call's cost is the row's ticks less copy's */
#define KM(name, expr) \
    static float name(void) \
    { \
        for (int j = 0; j < BENCH_N; j++) { \
            float x = b_in[j]; \
            b_out[j] = (expr); \
        } \
        return b_out[7]; \
    }
#if XY_BENCH != 6                     /* (mode 6, the sine alone: the census rows left out, for the slot) */
KM(km_exp2, fm_exp2f(x))
KM(km_exp, fm_expf(x))
KM(km_log2, fm_log2f(x))
KM(km_pow, fm_powf(x, 0.7f))
KM(km_db2lin, fm_db2lin(x))
KM(km_tanh, fm_tanhf(x))
KM(km_sin, fm_sinf(x))
KM(km_cos, fm_cosf(x))
KM(km_sin_turns, fm_sin_turns(x))
KM(km_qsin, qsin(x))
KM(km_qsin4, qsin4(x))
#endif
/* the quick sine's two forms side by side, whatever qsin.h takes on the device (qsin_par_*: the parabola; qsin_cx:
 * copex). x, x4: a phase already reduced; any: the turns reduced first; raw: copex on the phase as it comes (measured
 * within a period of 0 only, its value not read here). fm2: one call's result in the next one's phase, within a sample;
 * fb: in the next sample's, the loop's recurrence, where a call's latency cannot overlap */
#ifdef __PI32V2__
#define CX_X(x) qsin_cx(x)
#else
#define CX_X(x) qsin_par_x(x)                       /* (the host has no copex: its row counts the loop only) */
#endif
static inline float bench_red(float p) { return p - fm_floorf(p + 0.5f); }
#define KMFB(name, expr) \
    static float name(void) \
    { \
        float y = 0.0f; \
        for (int j = 0; j < BENCH_N; j++) { \
            float x = b_in[j] + 0.3f * y; \
            y = (expr); \
            b_out[j] = y; \
        } \
        return b_out[7]; \
    }
KM(ks_par_x, qsin_par_x(x))
KM(ks_par_x4, qsin_par_x4(x))
KM(ks_cx_x, CX_X(x))
KM(ks_par_any, qsin_par_x(bench_red(x)))
KM(ks_par_any4, qsin_par_x4(bench_red(x)))
KM(ks_cx_any, CX_X(bench_red(x)))
KM(ks_cx_raw, CX_X(x))
KM(ks_par_fm2, qsin_par_x4(bench_red(x + 0.5f * qsin_par_x4(bench_red(x)))))
KM(ks_cx_fm2, CX_X(bench_red(x + 0.5f * CX_X(bench_red(x)))))
KMFB(ks_par_fb, qsin_par_x4(bench_red(x)))
KMFB(ks_cx_fb, CX_X(bench_red(x)))
KMFB(ks_cx_fbraw, CX_X(x))
KM(km_tan, fm_tanf(x))
KM(km_sqrt, fm_sqrtf(x))
KM(km_rsqrt, fm_rsqrtf(x))
KM(km_div, 1.0f / x)
/* the cheap forms (qmath.h), each beside the precise row it replaces; f decay, f coef and f renorm are the precise
 * spellings the deviation forms and qm_renorm replaced (fm_expf(-x), 1 - fm_expf(-x), 1 / fm_sqrtf(x)) */
KM(kq_exp2, qm_exp2(x))
KM(kq_exp2_fine, qm_exp2_fine(x))
KM(kq_exp, qm_exp(x))
KM(kq_log2, qm_log2(x))
KM(kq_pow, qm_pow(x, 0.7f))
KM(kq_db2lin, qm_db2lin(x))
KM(kq_tanh, qm_tanh(x))
KM(kq_sin_turns, qm_sin_turns(x))
KM(kq_res_cos, qm_res_cos(x))
KM(kq_tan_pi, qm_tan_pi(x))
KM(kq_sqrt, qm_sqrt(x))
KM(kq_sqrt_fine, qm_sqrt_fine(x))
KM(kq_rsqrt, qm_rsqrt(x))
KM(kq_decay, qm_decay(x))
KM(kf_decay, fm_expf(-x))
KM(kq_coef, qm_coef(x))
KM(kf_coef, 1.0f - fm_expf(-x))
KM(kq_renorm, qm_renorm(x))
KM(kf_renorm, 1.0f / fm_sqrtf(x))
static const struct { float (*fn)(void); float lo, hi; uint8_t lg; } KM_IN[] = {   /* lg: log-spaced */
    
#if XY_BENCH != 6
    {km_exp2, -8.0f, 8.0f, 0}, {km_exp, -8.0f, 0.0f, 0}, {km_log2, 1e-3f, 1e3f, 1}, {km_pow, 0.1f, 10.0f, 1},
    {km_db2lin, -60.0f, 12.0f, 0}, {km_tanh, -4.0f, 4.0f, 0}, {km_sin, -FM_PI, FM_PI, 0}, {km_cos, -FM_PI, FM_PI, 0},
    {km_sin_turns, 0.0f, 1.0f, 0}, {km_qsin, 0.0f, 1.0f, 0}, {km_qsin4, 0.0f, 1.0f, 0},
    {km_tan, 1e-3f, 0.42f * FM_PI, 0}, {km_sqrt, 1e-3f, 1e3f, 1}, {km_rsqrt, 1e-3f, 1e3f, 1}, {km_div, 0.5f, 2.0f, 0},
    {kq_exp2, -8.0f, 8.0f, 0}, {kq_exp2_fine, -8.0f, 8.0f, 0}, {kq_exp, -8.0f, 0.0f, 0}, {kq_log2, 1e-3f, 1e3f, 1},
    {kq_pow, 0.1f, 10.0f, 1}, {kq_db2lin, -60.0f, 12.0f, 0}, {kq_tanh, -4.0f, 4.0f, 0}, {kq_sin_turns, 0.0f, 1.0f, 0},
    {kq_res_cos, 0.0f, 0.5f, 0}, {kq_tan_pi, 3e-4f, 0.42f, 0}, {kq_sqrt, 1e-3f, 1e3f, 1}, {kq_sqrt_fine, 1e-3f, 1e3f, 1},
    {kq_rsqrt, 1e-3f, 1e3f, 1}, {kq_decay, 1e-6f, 1.0f, 1}, {kf_decay, 1e-6f, 1.0f, 1}, {kq_coef, 1e-6f, 1.0f, 1},
    {kf_coef, 1e-6f, 1.0f, 1}, {kq_renorm, 0.999f, 1.001f, 0}, {kf_renorm, 0.999f, 1.001f, 0},
#endif
    {ks_par_x, -0.5f, 0.5f, 0}, {ks_par_x4, -0.5f, 0.5f, 0}, {ks_cx_x, -0.5f, 0.5f, 0}, {ks_par_any, -4.0f, 4.0f, 0},
    {ks_par_any4, -4.0f, 4.0f, 0}, {ks_cx_any, -4.0f, 4.0f, 0}, {ks_cx_raw, -1.0f, 1.0f, 0},
    {ks_par_fm2, 0.0f, 1.0f, 0}, {ks_cx_fm2, 0.0f, 1.0f, 0}, {ks_par_fb, 0.0f, 0.6f, 0}, {ks_cx_fb, 0.0f, 0.6f, 0},
    {ks_cx_fbraw, 0.0f, 0.6f, 0}};
#define NKM_IN ((int)(sizeof KM_IN / sizeof KM_IN[0]))
#endif
static float k_out(void)                          /* a voice's outputs: stereo gains ramped, two sends */
{
    float gl = st[4], gr = st[5], s = 0.0f, t = 0.0f, u = 0.0f, v = 0.0f, e = st[6], es = 1e-5f;
    for (int j = 0; j < BENCH_N; j++) {
        float y = b_in[j] * e, l = y * gl, r = y * gr, m = (l + r) * 0.5f;
        e += es;
        s += l;
        t += r;
        u += m * 0.3f;
        v += m * 0.2f;
        b_out[j] = l;
    }
    return s + t + u + v;
}
static float k_delay(void)                        /* an int16 line: a write and a fractional read */
{
    float t = 1500.5f;
    for (int j = 0; j < BENCH_N; j++) {
        float y = rdf(t);
        wr(0u, b_in[j] + 0.4f * y);
        b_out[j] = y;
        dl_base--;
    }
    return b_out[7];
}
static float k_chorus(void)                       /* two taps moved by a triangle LFO, a stereo pair */
{
    float ph = st[0], d = 0.33f / 44100.0f, l = 0.0f, r = 0.0f;
    for (int j = 0; j < BENCH_N; j++) {
        float tri, a, b;
        ph += d;
        if (ph >= 1.0f)
            ph -= 1.0f;
        tri = 4.0f * fm_fabsf(ph - 0.5f) - 1.0f;
        a = rdf(400.0f + 240.0f * tri);
        b = rdf(400.0f - 240.0f * tri);
        wr(0u, b_in[j] + 0.2f * a);
        l += a;
        r += b;
        b_out[j] = a;
        dl_base--;
    }
    st[0] = ph;
    return l + r;
}
static float k_allpass(void)                      /* one Schroeder allpass on the line */
{
    for (int j = 0; j < BENCH_N; j++) {
        float d = rd(557u), w = b_in[j] - 0.6f * d;
        wr(0u, w);
        b_out[j] = d + 0.6f * w;
        dl_base--;
    }
    return b_out[7];
}

/* the Dattorro plate, a sample in (mono) and two out; its lines at offsets in dl (lengths: Dattorro's at 29761 Hz
 * divided by 6, plus room for the modulation) */
enum { DA_A1 = 0, DA_A2 = 30, DA_A3 = 52, DA_A4 = 118, DA_M1 = 168, DA_D1 = 300, DA_P1 = 1050, DA_D2 = 1360,
       DA_M2 = 1990, DA_D3 = 2150, DA_P2 = 2860, DA_D4 = 3310, DA_END = 3850 };
#define DA_AP(off, len, g, x) do { float d_ = rd((off) + (len)), w_ = (x) - (g) * d_; wr((off), w_); (x) = d_ + (g) * w_; } while (0)
static float plate_tick(float x, float *l, float *r)
{
    float bw = st[4], dmp1 = st[5], dmp2 = st[6], lfo = st[7], fb, a, b, m;
    bw += 0.9995f * (x - bw);
    x = bw;
    DA_AP(DA_A1, 24u, 0.75f, x);
    DA_AP(DA_A2, 18u, 0.75f, x);
    DA_AP(DA_A3, 63u, 0.625f, x);
    DA_AP(DA_A4, 46u, 0.625f, x);
    lfo += 1.0f / 44100.0f;
    if (lfo >= 1.0f)
        lfo -= 1.0f;
    m = 4.0f * fm_fabsf(lfo - 0.5f) - 1.0f;           /* (a triangle: the excursion) */
    fb = rd(DA_D4 + 527u);                          /* the other half's end */
    a = x + 0.5f * fb;
    {   /* half 1: a modulated allpass, a delay, the damping, an allpass, a delay */
        float d = rdf((float)DA_M1 + 112.0f + 8.0f * m), w = a + 0.7f * d;
        wr(DA_M1, w);
        a = d - 0.7f * w;
    }
    wr(DA_D1, a);
    a = rd(DA_D1 + 742u);
    dmp1 += 0.3f * (a - dmp1);
    a = dmp1 * 0.5f;
    DA_AP(DA_P1, 300u, 0.5f, a);
    wr(DA_D2, a);
    b = x + 0.5f * rd(DA_D2 + 620u);
    {
        float d = rdf((float)DA_M2 + 151.0f - 8.0f * m), w = b + 0.7f * d;
        wr(DA_M2, w);
        b = d - 0.7f * w;
    }
    wr(DA_D3, b);
    b = rd(DA_D3 + 703u);
    dmp2 += 0.3f * (b - dmp2);
    b = dmp2 * 0.5f;
    DA_AP(DA_P2, 443u, 0.5f, b);
    wr(DA_D4, b);
    /* the output taps: seven a side */
    *l = rd(DA_D1 + 44u) + rd(DA_D1 + 495u) - rd(DA_P1 + 318u) + rd(DA_D2 + 332u) - rd(DA_D3 + 343u)
         - rd(DA_P2 + 31u) - rd(DA_D4 + 178u);
    *r = rd(DA_D3 + 58u) + rd(DA_D3 + 600u) - rd(DA_P2 + 205u) + rd(DA_D4 + 496u) - rd(DA_D1 + 371u)
         - rd(DA_P1 + 46u) - rd(DA_D2 + 25u);
    st[4] = bw;
    st[5] = dmp1;
    st[6] = dmp2;
    st[7] = lfo;
    dl_base--;
    return x;
}
static float k_plate(void)                        /* at the full rate: a tick a sample */
{
    float s = 0.0f;
    for (int j = 0; j < BENCH_N; j++) {
        float l, r;
        plate_tick(b_in[j], &l, &r);
        b_out[j] = l;
        s += r;
    }
    return s;
}
static float k_plate_half(void)                   /* at half the rate: a tick every other sample, averaged in, held
                                                   * and linearly interpolated out */
{
    float s = 0.0f, pl = st[15], pr = st[16];
    for (int j = 0; j < BENCH_N; j += 2) {
        float l, r;
        plate_tick(0.5f * (b_in[j] + b_in[j + 1]), &l, &r);
        b_out[j] = 0.5f * (pl + l);
        b_out[j + 1] = l;
        s += 0.5f * (pr + r) + r;
        pl = l;
        pr = r;
    }
    st[15] = pl;
    st[16] = pr;
    return s;
}
static float k_voice(void)                        /* a subtractive voice's sample path: two saws, lp24, amp, outputs */
{
    float p = st[0], q = st[3], d = st[1], e = st[1] * 1.003f, id = st[2], ie = 1.0f / e;
    float a1 = st[5], a2 = st[6], a3 = st[7], f0 = st[8], f1 = st[9], f2 = st[10], f3 = st[11];
    float env = st[17], es = 1e-5f, l = 0.0f, r = 0.0f, s1 = 0.0f;
    for (int j = 0; j < BENCH_N; j++) {
        float x, t3, t1, t2, w3, w1, w2, y;
        p += d;
        if (p >= 1.0f)
            p -= 1.0f;
        q += e;
        if (q >= 1.0f)
            q -= 1.0f;
        x = p + q - 1.0f - 0.5f * (blep(p, d, id) + blep(q, e, ie));
        t3 = x - f1, t1 = a1 * f0 + a2 * t3, t2 = f1 + a2 * f0 + a3 * t3;
        f0 = 2.0f * t1 - f0;
        f1 = 2.0f * t2 - f1;
        w3 = t2 - f3, w1 = a1 * f2 + a2 * w3, w2 = f3 + a2 * f2 + a3 * w3;
        f2 = 2.0f * w1 - f2;
        f3 = 2.0f * w2 - f3;
        env += es;
        y = w2 * env;
        b_out[j] += y * 0.7f;
        l += y * 0.7f;
        r += y * 0.6f;
        s1 += y * 0.2f;
    }
    st[0] = p;
    st[3] = q;
    st[8] = fm_flush(f0);
    st[9] = fm_flush(f1);
    st[10] = fm_flush(f2);
    st[11] = fm_flush(f3);
    return l + r + s1;
}

/* a synth voice's filter, ramps and outputs in one per-sample loop, mono, as synth.c ran them before each had its own
 * pass (flt_pass, out_mono; docs/superpowers/plans/2026-11-18-shared-voice-
 * path.md): the filter (lp24: two TPT stages, lp12: one), then the ramps (amp, steal, the two gains), the outputs, the
 * two sends, in sub-blocks of 16 as voice_samples calls it. settled: the same without the ramps' adds and the sends
 * (spec §6.1's loop; the steal gain's multiply stays). meter: the per-sample peak the loop kept until the meter moved to
 * the track bus (synth_bus_out, 2026-12-02), for the same binary's before and after. The outputs past l into a
 * sub-block's worth of RAM, reused */
static float lp_r[16], lp_s1[16], lp_s2[16];
static inline float k_loop(const int two, const int settled, const int meter)
{
    const float a1 = st[5], a2 = st[6], a3 = st[7], b1 = st[12], b2 = st[13], b3 = st[14];
    const float g1 = st[17] * 0.6f, g2 = st[17] * 0.4f, wide = 1.0f;
    const int sends = g1 > 0.0f || g2 > 0.0f;
    float f0 = st[8], f1 = st[9], f2 = st[10], f3 = st[11], pk = 0.0f;
    float e = st[17], sg = 1.0f - st[17] * 1e-6f, glc = st[17] * 1.4f, grc = st[17] * 1.3f;
    for (int i = 0; i < BENCH_N; i += 16) {
        const float es = 1e-6f, sgs = settled ? 0.0f : 1e-7f, gls = settled ? 0.0f : 1e-7f, grs = settled ? 0.0f : -1e-7f;
        float *l = b_out + i;
        for (int j = 0; j < 16; j++) {
            float x = b_in[i + j], yl, ol, or_, a;
            float t3 = x - f1, t1 = a1 * f0 + a2 * t3, t2 = f1 + a2 * f0 + a3 * t3;
            f0 = 2.0f * t1 - f0;
            f1 = 2.0f * t2 - f1;
            yl = t2;
            if (two) {
                float w3 = yl - f3, w1 = b1 * f2 + b2 * w3, w2 = f3 + b2 * f2 + b3 * w3;
                f2 = 2.0f * w1 - f2;
                f3 = 2.0f * w2 - f3;
                yl = w2;
            }
            e += es;
            if (settled) {
                a = e * sg * wide;               /* (the steal gain steady: its multiply stays) */
            } else {
                sg += sgs;
                glc += gls;
                grc += grs;
                a = e * sg * wide;
            }
            ol = yl * a * glc;
            or_ = yl * a * grc;
            l[j] += ol;
            lp_r[j] += or_;
            if (!settled && sends) {
                float mono = (ol + or_) * 0.5f;
                lp_s1[j] += mono * g1;
                lp_s2[j] += mono * g2;
            }
            if (meter) {
                yl = fm_fabsf(yl);
                if (yl > pk)
                    pk = yl;
            }
        }
    }
    st[8] = fm_flush(f0);
    st[9] = fm_flush(f1);
    st[10] = fm_flush(f2);
    st[11] = fm_flush(f3);
    return pk + lp_r[3] + lp_s1[5] + lp_s2[7];
}
static float k_loop24(void) { return k_loop(1, 0, 0); }
static float k_loop24s(void) { return k_loop(1, 1, 0); }
static float k_loop12(void) { return k_loop(0, 0, 0); }
static float k_loop12s(void) { return k_loop(0, 1, 0); }
static float k_loop24m(void) { return k_loop(1, 0, 1); }
static float k_loop24sm(void) { return k_loop(1, 1, 1); }
static float k_loop12m(void) { return k_loop(0, 0, 1); }
static float k_loop12sm(void) { return k_loop(0, 1, 1); }

/* the hybrid engine's tail: HY_K decaying phasors,
 * (re, im) turned by (a, b) = r (cos w, sin w) a sample (4 mul, 2 add) and summed into the block (1 add), one partial a
 * pass as the engine would write it; "hyb 24+6" adds a per-sample gain, ramped, on the first six (the beating). The
 * design runs the tail at 22.05 kHz: a voice costs half of what these cost at 44.1 kHz. */
#define HY_K 24
static float hy[HY_K * 4 + 12];                 /* re, im, a, b a partial; then (gain, step) for the six */
static float hyb(int k, int am)
{
    for (int i = 0; i < k; i++) {
        float *q = hy + 4 * i, re = q[0], im = q[1], a = q[2], b = q[3];
        if (i < am) {
            float g = hy[4 * HY_K + 2 * i], dg = hy[4 * HY_K + 2 * i + 1];
            for (int j = 0; j < BENCH_N; j++) {
                float t = a * re - b * im;
                im = a * im + b * re;
                re = t;
                b_out[j] += re * g;
                g += dg;
            }
            dg = -dg;                           /* (a triangle: the gain stays bounded) */
            hy[4 * HY_K + 2 * i] = g;
            hy[4 * HY_K + 2 * i + 1] = dg;
        } else {
            for (int j = 0; j < BENCH_N; j++) {
                float t = a * re - b * im;
                im = a * im + b * re;
                re = t;
                b_out[j] += re;
            }
        }
        q[0] = fm_flush(re);
        q[1] = fm_flush(im);
    }
    return b_out[7];
}
static float k_hyb24p(void)                      /* the same 24, two partials a pass (half the block's loads/stores,
                                                   * two independent chains) */
{
    for (int i = 0; i < 24; i += 2) {
        float *q = hy + 4 * i, re = q[0], im = q[1], a = q[2], b = q[3];
        float re2 = q[4], im2 = q[5], a2 = q[6], b2 = q[7];
        for (int j = 0; j < BENCH_N; j++) {
            float t = a * re - b * im, t2 = a2 * re2 - b2 * im2;
            im = a * im + b * re;
            im2 = a2 * im2 + b2 * re2;
            re = t;
            re2 = t2;
            b_out[j] += re + re2;
        }
        q[0] = fm_flush(re);
        q[1] = fm_flush(im);
        q[4] = fm_flush(re2);
        q[5] = fm_flush(im2);
    }
    return b_out[7];
}
static float k_hyb24p4(void)                     /* the same 24, four partials a pass (four independent chains) */
{
    for (int i = 0; i < 24; i += 4) {
        float *q = hy + 4 * i;
        float re = q[0], im = q[1], a = q[2], b = q[3], re2 = q[4], im2 = q[5], a2 = q[6], b2 = q[7];
        float re3 = q[8], im3 = q[9], a3 = q[10], b3 = q[11], re4 = q[12], im4 = q[13], a4 = q[14], b4 = q[15];
        for (int j = 0; j < BENCH_N; j++) {
            float t = a * re - b * im, t2 = a2 * re2 - b2 * im2, t3 = a3 * re3 - b3 * im3, t4 = a4 * re4 - b4 * im4;
            im = a * im + b * re;
            im2 = a2 * im2 + b2 * re2;
            im3 = a3 * im3 + b3 * re3;
            im4 = a4 * im4 + b4 * re4;
            re = t, re2 = t2, re3 = t3, re4 = t4;
            b_out[j] += ((re + re2) + re3) + re4;
        }
        q[0] = fm_flush(re), q[1] = fm_flush(im), q[4] = fm_flush(re2), q[5] = fm_flush(im2);
        q[8] = fm_flush(re3), q[9] = fm_flush(im3), q[12] = fm_flush(re4), q[13] = fm_flush(im4);
    }
    return b_out[7];
}
/* the same 24 as two-pole real recurrences, y[n+1] = k1 y[n] - k2 y[n-1] (k1 = 2 r cos w, k2 = r^2: 2 mul, 1 add),
 * two or four a pass; (re, im) hold y[n], y[n-1] here */
static float k_pole24p2(void)
{
    for (int i = 0; i < 24; i += 2) {
        float *q = hy + 4 * i, y = q[0], yp = q[1], k1 = q[2], k2 = q[3], y2 = q[4], yp2 = q[5], j1 = q[6], j2 = q[7];
        for (int j = 0; j < BENCH_N; j++) {
            float n1 = k1 * y - k2 * yp, n2 = j1 * y2 - j2 * yp2;
            b_out[j] += y + y2;
            yp = y, y = n1, yp2 = y2, y2 = n2;
        }
        q[0] = fm_flush(y), q[1] = fm_flush(yp), q[4] = fm_flush(y2), q[5] = fm_flush(yp2);
    }
    return b_out[7];
}
static float k_pole24p4(void)
{
    for (int i = 0; i < 24; i += 4) {
        float *q = hy + 4 * i, y = q[0], yp = q[1], k1 = q[2], k2 = q[3], y2 = q[4], yp2 = q[5], j1 = q[6], j2 = q[7];
        float y3 = q[8], yp3 = q[9], l1 = q[10], l2 = q[11], y4 = q[12], yp4 = q[13], m1 = q[14], m2 = q[15];
        for (int j = 0; j < BENCH_N; j++) {
            float n1 = k1 * y - k2 * yp, n2 = j1 * y2 - j2 * yp2, n3 = l1 * y3 - l2 * yp3, n4 = m1 * y4 - m2 * yp4;
            b_out[j] += ((y + y2) + y3) + y4;
            yp = y, y = n1, yp2 = y2, y2 = n2, yp3 = y3, y3 = n3, yp4 = y4, y4 = n4;
        }
        q[0] = fm_flush(y), q[1] = fm_flush(yp), q[4] = fm_flush(y2), q[5] = fm_flush(yp2);
        q[8] = fm_flush(y3), q[9] = fm_flush(yp3), q[12] = fm_flush(y4), q[13] = fm_flush(yp4);
    }
    return b_out[7];
}
static float k_hyb24(void) { return hyb(24, 0); }
static float k_hyb24am(void) { return hyb(24, 6); }
static float k_hyb16(void) { return hyb(16, 0); }

/* the code-size kernels: CK_N distinct copies of one function (each about a kilobyte: 64 multiply-adds over four
 * chains, their constants all different), called a block of 32 samples at a time, cycling through the first N of
 * them; "code ram" is the same function in RAM */
#if XY_BENCH == 3
#define CK_N 64
#else
#define CK_N 8                          /* (mode 1: eight copies, so the image fits the slot; mode 3 has all 64) */
#endif
#define CK_OP(y) y = y * (0.9990f - (float)(__COUNTER__ & 1023) * 1.0e-7f) + x[j] * (1.0e-3f + (float)(__COUNTER__ & 1023) * 1.0e-8f);
#define CK_G CK_OP(y0) CK_OP(y1) CK_OP(y2) CK_OP(y3)
#define CK_R4(x) x x x x
#define CK_BODY \
    float y0 = x[0], y1 = x[1], y2 = x[2], y3 = x[3]; \
    for (int j = 0; j < n; j++) { \
        CK_R4(CK_R4(CK_G)) \
        x[j] = y0 + y1 + y2 + y3; \
    }
#define CK_DEF(i) static void __attribute__((noinline)) ck_##i(float *x, int n) { CK_BODY }
CK_DEF(0) CK_DEF(1) CK_DEF(2) CK_DEF(3) CK_DEF(4) CK_DEF(5) CK_DEF(6) CK_DEF(7)
#if CK_N == 64
CK_DEF(8) CK_DEF(9) CK_DEF(10) CK_DEF(11) CK_DEF(12) CK_DEF(13) CK_DEF(14) CK_DEF(15)
CK_DEF(16) CK_DEF(17) CK_DEF(18) CK_DEF(19) CK_DEF(20) CK_DEF(21) CK_DEF(22) CK_DEF(23)
CK_DEF(24) CK_DEF(25) CK_DEF(26) CK_DEF(27) CK_DEF(28) CK_DEF(29) CK_DEF(30) CK_DEF(31)
CK_DEF(32) CK_DEF(33) CK_DEF(34) CK_DEF(35) CK_DEF(36) CK_DEF(37) CK_DEF(38) CK_DEF(39)
CK_DEF(40) CK_DEF(41) CK_DEF(42) CK_DEF(43) CK_DEF(44) CK_DEF(45) CK_DEF(46) CK_DEF(47)
CK_DEF(48) CK_DEF(49) CK_DEF(50) CK_DEF(51) CK_DEF(52) CK_DEF(53) CK_DEF(54) CK_DEF(55)
CK_DEF(56) CK_DEF(57) CK_DEF(58) CK_DEF(59) CK_DEF(60) CK_DEF(61) CK_DEF(62) CK_DEF(63)
#endif
typedef void (*ck_fn)(float *, int);
static ck_fn const ck_tab[CK_N] = {
    ck_0, ck_1, ck_2, ck_3, ck_4, ck_5, ck_6, ck_7,
#if CK_N == 64
    ck_8, ck_9, ck_10, ck_11, ck_12, ck_13, ck_14, ck_15,
    ck_16, ck_17, ck_18, ck_19, ck_20, ck_21, ck_22, ck_23, ck_24, ck_25, ck_26, ck_27, ck_28, ck_29, ck_30, ck_31,
    ck_32, ck_33, ck_34, ck_35, ck_36, ck_37, ck_38, ck_39, ck_40, ck_41, ck_42, ck_43, ck_44, ck_45, ck_46, ck_47,
    ck_48, ck_49, ck_50, ck_51, ck_52, ck_53, ck_54, ck_55, ck_56, ck_57, ck_58, ck_59, ck_60, ck_61, ck_62, ck_63
#endif
};
static void BENCH_RAM_CODE ck_ram(float *x, int n) { CK_BODY }
static float k_code(int copies)
{
    for (int b = 0; b < BENCH_N; b += 32) {
        ck_fn volatile f = ck_tab[code_at];      /* (volatile: always an indirect call) */
        f(b_out + b, 32);
        if (++code_at >= (uint32_t)copies)
            code_at = 0;
    }
    return b_out[7];
}
static float k_code_ram(void)
{
    ck_fn volatile f = ck_ram;                    /* (RAM is out of a direct call's reach: a pointer) */
    for (int b = 0; b < BENCH_N; b += 32)
        f(b_out + b, 32);
    return b_out[7];
}



/* ------------------------------------------------------------ the spikes --- */
/* The engine spikes' kernels (dsp/spike/, the bake-off's): a chunk of control at each 64-sample boundary and the
 * samples after it, exactly as a voice drives them, so their cost includes the control rate. bench_prep makes each
 * spike's block (a note, then the chunk that turns the knobs into increments) - a kernel whose index decays over the
 * measurement would compare two different sounds, so the fall is 0 and the index is held. e[] is the hook's four knobs;
 * x[] its four raw bytes (a knob's byte / 127 does not round-trip, so a discrete value rides the raw page). */
static float kb_e[4] = {0.6f, 0.15f, 0.4f, 0.0f};      /* PM: bright, ratio (e2), edge, fall (held) */
static float kb_pe[4] = {0.4f, 0.0f, 0.0f, 0.0f};      /* the pulse: its width, the rest unused */
static float kb_x[4] = {127.0f, 0.0f, 0.0f, 0.0f};     /* X1 floor none, X2 keyscale off */

static void kb_run(const spike_t *sp, void *z, float *out, int n, const float *e, const float *x)
{
    int i = 0;
    while (i < n) {
        int m = n - i < 64 ? n - i : 64;
        sp->chunk(z, e, x, 440.0f, 64);
        sp->run(z, out + i, m);
        i += m;
    }
}
static float k_pm_ref(void) { kb_run(&PM_RUNGS[PM_REF], st, b_out, BENCH_N, kb_e, kb_x); return b_out[7]; }
static float k_pm_int(void) { kb_run(&PM_RUNGS[PM_INT], st, b_out, BENCH_N, kb_e, kb_x); return b_out[7]; }
static float k_pm_intq(void) { kb_run(&PM_RUNGS[PM_INT_Q], st, b_out, BENCH_N, kb_e, kb_x); return b_out[7]; }
static float k_pm_nofb(void) { kb_run(&PM_RUNGS[PM_INT_NOFB], st, b_out, BENCH_N, kb_e, kb_x); return b_out[7]; }
static float k_pm_ramp(void) { kb_run(&PM_RUNGS[PM_INT_RAMP], st, b_out, BENCH_N, kb_e, kb_x); return b_out[7]; }
/* pm/int without its DC blocker: "pm int" less this is the blocker's cost (the landing's spec §6) */
static float k_pm_nodc(void) { kb_run(&PM_RUNGS[PM_INT_NODC], st, b_out, BENCH_N, kb_e, kb_x); return b_out[7]; }
static float k_pl_ref(void) { kb_run(&PULSE_RUNGS[PULSE_REF], st, b_out, BENCH_N, kb_pe, kb_x); return b_out[7]; }
static float k_pl_int(void) { kb_run(&PULSE_RUNGS[PULSE_INT], st, b_out, BENCH_N, kb_pe, kb_x); return b_out[7]; }
static float k_pl_naive(void) { kb_run(&PULSE_RUNGS[PULSE_NAIVE], st, b_out, BENCH_N, kb_pe, kb_x); return b_out[7]; }
/* the pulse pad (docs/superpowers/plans/2026-11-18-pulse-pad.md): the engine's own control and run, as meng_run calls
 * them, a chunk of 64 at a time (as kb_run): n voices at E2 0.4, mono (the voice is mono: E4 is a pan) */
static pulse_pad_t kb_pad;
static inline float k_pad(int n, const int x)   /* x 1: osc 2 +7, osc 3 +12, ring 0.5; 2: and saw 0.5; 3: osc 3 noise */
{
    float e[4] = {0.4f, 0.4f, 0.0f, 0.0f}, ex[8] = {51.0f, 51.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    int i = 0;
    ex[2] = (float)(n - 1);
    if (x) {
        ex[4] = 32.0f;
        ex[5] = x == 3 ? 50.0f : 37.0f;
        ex[6] = 64.0f;
        ex[7] = x == 2 ? 64.0f : 0.0f;
    }
    while (i < BENCH_N) {
        int m = BENCH_N - i < 64 ? BENCH_N - i : 64;
        pulse_pad_ctl(&kb_pad, e, ex, 440.0f);
        pulse_pad_run(&kb_pad, b_out + i, m);
        i += m;
    }
    return b_out[7];
}
static float k_pad1(void) { return k_pad(1, 0); }
static float k_pad3(void) { return k_pad(3, 0); }
static float k_pad5(void) { return k_pad(5, 0); }
static float k_pad7(void) { return k_pad(7, 0); }
static float k_pad9(void) { return k_pad(7, 1); }
static float k_padmax(void) { return k_pad(7, 2); }   /* (pad max's engine: the fullest pad) */
static float k_padnoise(void) { return k_pad(7, 3); }
/* the placement dimension: pm/int's own loop, in RAM, so "pm int" against "pm int ram" is the placement and nothing
 * else (the chunk is an indirect call - RAM cannot call flash directly, and the tree's "code ram" kernel does the
 * same - so the control stays priced where it lives) */
typedef void (*kb_chunk_fn)(void *, const float *, const float *, float, int);
static float BENCH_RAM_CODE k_pm_ram(void)
{
    static kb_chunk_fn volatile ch = pm_int__chunk;
    pm_t *z = (pm_t *)st;
    int i = 0;
    while (i < BENCH_N) {
        int m = BENCH_N - i < 64 ? BENCH_N - i : 64, s;
        ch(z, kb_e, kb_x, 440.0f, 64);
        for (s = 0; s < m; s++) {
            uint32_t fb_bits = (uint32_t)(int32_t)((z->fb * z->m1) * PM_TURNS_31) << 1;
            float mo = qsin_x4(pm_turns(z->ph.i.im + fb_bits));
            float t = z->I * mo;
            z->m1 = mo;
            t -= (float)(int)t;
            b_out[i + s] = pm_dcblock(z, qsin_x4(pm_turns(z->ph.i.ic + pm_bits(t))));
            z->ph.i.ic += z->ic_i;
            z->ph.i.im += z->im_i;
        }
        i += m;
    }
    return b_out[7];
}
/* The lofi engine (app/dsp/lofi.h, engine 5) as a voice drives it: lofi_chunk at each 64-sample boundary - the panel's
 * bytes and E4's tone hoisted once there, as synth.c's eng_chunk hoists them - and then lofi_run over the samples after
 * it, so a row's figure is the engine's sample loop and its control rate together, as the spike rows above are. Three
 * rows, at the settings the chip spike measured the spike's rungs at, so the figure here and the spike's are the same
 * sound and the same arithmetic (the kernel the spike measured is this one; the landing added the engine's value
 * plumbing around it):
 *   "lofi p1"    E1 0 (the 4-bit quantiser), X1 0: a reload every sample, the dearest per-sample setting. This row
 *                answers the chip spike's "lofi/float period 1", 5.03 ticks a sample on unit 1, and the landing's pass line
 *                is within 0.4 of it.
 *   "lofi p8"    the same at X1 56: the crush's hold, a reload every eighth sample - the chip spike's "period 8", 2.07.
 *   "lofi step"  E1 4 (their STEP), X3 8 (d7): the 240 Hz frame clock, its divider and the staircase's volume a
 *                sample. The chip spike has no kernel row for it (it never took STEP), so it is the engine's own.
 * E2 0 (PLS), E3 1 (25 % duty) and E4 1.0 (their TONE 127, transparent) are all three rows': one wave, one duty and one
 * tone, so the three differ in the section alone. The bench's earlier chip rungs (chip/lofi, chip/pad-4, lofi/flt) went
 * with the landing, and tests/host/hw_bench.c runs these three on the host (it includes this file), so a row's figure
 * here and there is the same kernel; the device's is the one the landing is passed on. x[] is the panel's bytes as
 * synth.c fills cfg_t's ex[] - E1..E4, then X1..X4 - of which the engine reads E1..E3, X1..X3 and E4 from e[3]. */
static const float kb_le[4] = {0.0f, 0.0f, 0.0f, 1.0f};            /* (E4 1.0: their TONE 127, transparent) */
static const float kb_lx_p1[8] = {0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};    /* 4 bits, PLS 25 %, crush 0 */
static const float kb_lx_p8[8] = {0.0f, 0.0f, 1.0f, 0.0f, 56.0f, 0.0f, 0.0f, 0.0f};   /* the same, crush 56: hold 8 */
static const float kb_lx_step[8] = {4.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 8.0f, 0.0f};  /* STEP, step 8 (d7) */

static lofi_t kb_lfi;                              /* (the engine's block: its state, set by bench_prep) */
static int kb_lfi_end;                             /* (the one-shot's end landed in the last block) */

static float kb_lfi_run(const float *e, const float *x)
{
    int i = 0;
    if (kb_lfi_end) {                              /* (a one-shot that reached vol 0 ends the voice, and lofi_run ends
                                                    * there: the bench notes again, as a player would, so the row goes
                                                    * on measuring the loop - one note in the ~86 blocks of d7's 0.5 s.
                                                    * The host's figure is a floor for it: one prep feeds 1,921 runs
                                                    * there, so the end lands 22 times, and the block that ends sounds
                                                    * 34 of its 256 samples while hw_bench.c still divides by all of
                                                    * them. The unit's figure is exact: its bench caps at 65 blocks
                                                    * (64 reps and the warm-up, frame ~90) and d7's staircase ends at
                                                    * 120 frames, so the end never lands there) */
        lofi_note(&kb_lfi);
        kb_lfi_end = 0;
    }
    while (i < BENCH_N) {
        const int m = BENCH_N - i < 64 ? BENCH_N - i : 64;
        lofi_chunk(&kb_lfi, e, x, 440.0f);
        if (lofi_run(&kb_lfi, b_out + i, m) < m)
            kb_lfi_end = 1;
        i += m;
    }
    return b_out[7];
}
static float k_lofi_p1(void) { return kb_lfi_run(kb_le, kb_lx_p1); }
static float k_lofi_p8(void) { return kb_lfi_run(kb_le, kb_lx_p8); }
static float k_lofi_step(void) { return kb_lfi_run(kb_le, kb_lx_step); }
/* The wavetable engine (app/dsp/frames.h, engine 7) through synth.c's synth_bench_frames: the kernel's own loop, never a
 * copy of it (the header is not included here: its wrapper is the row). Two rows on the fork's
 * manifest-base sound at 440 Hz:
 *   "frames still"                          the scan where the knob puts it, no ripple: the one-level branch.
 *   "frames scan+ripple at the note's rate"  the scan envelope rising, so the frames move a sample at a time, and the
 *                                            ripple at E4 111, the note's own frequency. The envelope is reset at the end
 *                                            of every run, so every run of the batch is this branch (a comment in
 *                                            synth.c's wrapper says why a reset once a batch would not do).
 * The two rows' kind of figure is the lofi rows': a chunk of control (wt_prep and wt_chunk) at each 64-sample boundary
 * and the samples after it, as eng_chunk and eng_run drive the engine. */
static float k_frames_still(void) { return synth_bench_frames(0); }
static float k_frames_move(void) { return synth_bench_frames(1); }
/* The h1 engine (app/dsp/h1/, engine 8) as synth.c's h1_run drives it: block() and render() of 32 frames into the
 * voice's buffer, served out with h1's gain, at the instrument's default knobs and note 69. Each row starts its own
 * voice, including the two LAVA algorithms MOLTEN and HOOVER. The voice is started once per row (a note: seed,
 * block, note, render) and then runs on, as a held note does */
static h1_vstate_t kb_h1;
static int kb_h1_row = -1;
static float kb_h1_run(int inst, int algo)
{
    const h1_inst_t *in = H1_INST[inst];
    float e[4], g = in->gain * in->algo_gain[algo] * H1_TRIM;
    h1_blk_t b;
    int i, k;
    for (k = 0; k < 4; k++)
        e[k] = (float)((in->knob0[k] * 127 + 50) / 100) * (1.0f / 127.0f);
    int row = inst * H1_NALGO + algo;
    if (kb_h1_row != row) {                   /* (a cold voice for this row: the other row's state must not carry) */
        static const f32 clk0[H1_NCLK];
        h1_init();                              /* (PIP's wave RAM: synth_init fills it on the unit, not hw_bench.c) */
        h1_zero(&kb_h1);
        kb_h1.inst = (uint8_t)inst;
        kb_h1.hv.pitch = kb_h1.hv.target = 69.0f;
        kb_h1.hv.r1 = 0.25f;
        kb_h1.hv.r2 = 0.75f;
        kb_h1.hv.vel = 127;
        if (in->seed)
            in->seed(kb_h1.par.b, clk0, in->last_init ? in->last_init[0] : 0.0f);
        h1_blk(&b, e, algo, 120.0f, H1_MOVED_ALL);
        in->block(kb_h1.par.b, &b);
        in->note(&kb_h1.hv, kb_h1.par.b, &b);
        h1_render_block(&kb_h1, in, &b);
        kb_h1_row = row;
    }
    for (i = 0; i < BENCH_N; i++) {
        if (kb_h1.half >= H1_CTRL) {
            h1_blk(&b, e, algo, 120.0f, 0);
            in->block(kb_h1.par.b, &b);
            h1_render_block(&kb_h1, in, &b);
        }
        b_out[i] = kb_h1.buf[kb_h1.half++] * g;
    }
    return b_out[BENCH_N - 1];
}
static float k_h1_tide(void) { return kb_h1_run(H1_TIDE, 0); }
static float k_h1_knot(void) { return kb_h1_run(H1_KNOT, 0); }
static float k_h1_pip(void) { return kb_h1_run(H1_PIP, 0); }
static float k_h1_lava_molten(void) { return kb_h1_run(H1_LAVA, 0); }
static float k_h1_lava_hoover(void) { return kb_h1_run(H1_LAVA, 8); }
static float k_h1_turbo_cruise(void) { return kb_h1_run(H1_TURBO, 0); }
static float k_h1_turbo_keys(void) { return kb_h1_run(H1_TURBO, 1); }
static float k_h1_koi_pan(void) { return kb_h1_run(H1_KOI, 0); }
static float k_h1_koi_bowl(void) { return kb_h1_run(H1_KOI, 6); }
#if XY_BENCH != 4 && XY_BENCH != 6                     /* (mode 4: no engine rows) */
/* VOX's cost spike (spec docs/superpowers/specs/2026-12-20-vox-source-filter-design.md §8 step 1): its kernel as a voice
 * would drive it, vox_chunk at each 64-sample boundary and vox_run over the samples after it (lofi's rows' kind of
 * figure: the sample loop, the x2 and the chunk's qm_* together), a held "a" at mid BODY, EFFORT, VIBRATO and HUMAN, at
 * 110, 440 and 1,000 Hz, AIR 0 (the breath's loop never runs) and AIR 64. The voice is noted at bench_prep and runs on,
 * as a held note does. The glottal table is the region's (synth_vox, which res_base() sets: the host's bench programs
 * call it, and the app at boot) */
static vox_t kb_vox;
static const float kb_vox_kn[2][VOX_NK] = {{64.0f, 64.0f, 64.0f, 64.0f, 0.0f, 64.0f},
                                           {64.0f, 64.0f, 64.0f, 64.0f, 64.0f, 64.0f}};   /* (the bytes, 0..127) */
static float kb_vox_run(float hz, int air)
{
    int i = 0;
    while (i < BENCH_N) {
        const int m = BENCH_N - i < 64 ? BENCH_N - i : 64;
        vox_chunk(&kb_vox, synth_vox, kb_vox_kn[air], hz);
        vox_run(&kb_vox, b_out + i, m);
        i += m;
    }
    return b_out[7];
}
static float k_vox_110(void) { return kb_vox_run(110.0f, 0); }
static float k_vox_440(void) { return kb_vox_run(440.0f, 0); }
static float k_vox_1000(void) { return kb_vox_run(1000.0f, 0); }
static float k_vox_air_110(void) { return kb_vox_run(110.0f, 1); }
static float k_vox_air_440(void) { return kb_vox_run(440.0f, 1); }
static float k_vox_air_1000(void) { return kb_vox_run(1000.0f, 1); }
static const struct { float (*fn)(void); float hz; int air; } KB_VOX[] = {
    {k_vox_110, 110.0f, 0}, {k_vox_440, 440.0f, 0}, {k_vox_1000, 1000.0f, 0},
    {k_vox_air_110, 110.0f, 1}, {k_vox_air_440, 440.0f, 1}, {k_vox_air_1000, 1000.0f, 1}};
#define NKB_VOX ((int)(sizeof KB_VOX / sizeof KB_VOX[0]))
#if XY_BENCH != 5                     /* (mode 5, VOX's spike: no spike rungs, so the image fits the slot) */
/* which spike a kernel is and the block it runs in, so bench_prep makes that spike's own block */
static const struct {
    float (*fn)(void);
    const spike_t *sp;
    const float *e;
    const float *x;
    void *z;
} KB_MAP[] = {
    {k_pm_ref, &PM_RUNGS[PM_REF], kb_e, kb_x, st},   {k_pm_int, &PM_RUNGS[PM_INT], kb_e, kb_x, st},
    {k_pm_intq, &PM_RUNGS[PM_INT_Q], kb_e, kb_x, st}, {k_pm_nofb, &PM_RUNGS[PM_INT_NOFB], kb_e, kb_x, st},
    {k_pm_ramp, &PM_RUNGS[PM_INT_RAMP], kb_e, kb_x, st}, {k_pm_ram, &PM_RUNGS[PM_INT], kb_e, kb_x, st},
    {k_pm_nodc, &PM_RUNGS[PM_INT_NODC], kb_e, kb_x, st},
    {k_pl_ref, &PULSE_RUNGS[PULSE_REF], kb_pe, kb_x, st}, {k_pl_int, &PULSE_RUNGS[PULSE_INT], kb_pe, kb_x, st},
    {k_pl_naive, &PULSE_RUNGS[PULSE_NAIVE], kb_pe, kb_x, st}};
#define NKB ((int)(sizeof KB_MAP / sizeof KB_MAP[0]))

/* which engine row a kernel is, so bench_prep makes that row's block: its chunk's knobs and the panel's bytes */
static const struct {
    float (*fn)(void);
    const float *e;
    const float *x;
} KB_LFI[] = {
    {k_lofi_p1, kb_le, kb_lx_p1}, {k_lofi_p8, kb_le, kb_lx_p8}, {k_lofi_step, kb_le, kb_lx_step}};
#define NKB_LFI ((int)(sizeof KB_LFI / sizeof KB_LFI[0]))
#endif
#endif

/* --------------------------------------------------------------- the list --- */
typedef struct { const char *name; float (*fn)(void); } kern_t;
#if XY_BENCH == 4                     /* the maths rows alone (the cheap-maths census: the whole bench outgrew the slot) */
static const uint8_t CODE_N[1] = {1};
#define NCODE 0
static const kern_t KERN[] = {
    {"copy", k_copy}, {"m exp2", km_exp2}, {"m exp", km_exp}, {"m log2", km_log2}, {"m pow", km_pow},
    {"m db2lin", km_db2lin}, {"m tanh", km_tanh}, {"m sin", km_sin}, {"m cos", km_cos}, {"m sin_turns", km_sin_turns},
    {"m qsin", km_qsin}, {"m qsin4", km_qsin4}, {"m tan", km_tan}, {"m sqrt", km_sqrt}, {"m rsqrt", km_rsqrt},
    {"m div", km_div},
    {"q exp2", kq_exp2}, {"q exp2_fine", kq_exp2_fine}, {"q exp", kq_exp}, {"q log2", kq_log2}, {"q pow", kq_pow},
    {"q db2lin", kq_db2lin}, {"q tanh", kq_tanh}, {"q sin_turns", kq_sin_turns}, {"q res_cos", kq_res_cos},
    {"q tan_pi", kq_tan_pi}, {"q sqrt", kq_sqrt}, {"q sqrt_fine", kq_sqrt_fine}, {"q rsqrt", kq_rsqrt},
    {"q decay", kq_decay}, {"f decay", kf_decay}, {"q coef", kq_coef}, {"f coef", kf_coef}, {"q renorm", kq_renorm},
    {"f renorm", kf_renorm},
    {"s par x", ks_par_x}, {"s par x4", ks_par_x4}, {"s cx x", ks_cx_x}, {"s par any", ks_par_any},
    {"s par any4", ks_par_any4}, {"s cx any", ks_cx_any}, {"s cx raw", ks_cx_raw}, {"s par fm2", ks_par_fm2},
    {"s cx fm2", ks_cx_fm2}, {"s par fb", ks_par_fb}, {"s cx fb", ks_cx_fb}, {"s cx fbraw", ks_cx_fbraw}};
static const char *const CODE_NAME[1] = {""};
#elif XY_BENCH == 6                   /* the quick sine's rows (2026-12-24): copex against the parabola, copy the floor */
static const uint8_t CODE_N[1] = {1};
#define NCODE 0
static const kern_t KERN[] = {
    {"copy", k_copy},
    {"s par x", ks_par_x}, {"s par x4", ks_par_x4}, {"s cx x", ks_cx_x}, {"s par any", ks_par_any},
    {"s par any4", ks_par_any4}, {"s cx any", ks_cx_any}, {"s cx raw", ks_cx_raw}, {"s par fm2", ks_par_fm2},
    {"s cx fm2", ks_cx_fm2}, {"s par fb", ks_par_fb}, {"s cx fb", ks_cx_fb}, {"s cx fbraw", ks_cx_fbraw}};
static const char *const CODE_NAME[1] = {""};
#elif XY_BENCH == 5                   /* VOX's cost spike: its rows beside copy, the floor (the slot holds no more: the
                                       * other engine rows are mode 1's, their unit figures in their records) */
static const uint8_t CODE_N[1] = {1};
#define NCODE 0
static const kern_t KERN[] = {
    {"copy", k_copy},
    {"vox 110", k_vox_110}, {"vox 440", k_vox_440}, {"vox 1000", k_vox_1000},
    {"vox air 110", k_vox_air_110}, {"vox air 440", k_vox_air_440}, {"vox air 1000", k_vox_air_1000}};
static const char *const CODE_NAME[1] = {""};
#elif XY_BENCH == 3                   /* the code kernels alone: the flash cache's size and cost */
static const uint8_t CODE_N[] = {1, 2, 4, 8, 12, 16, 24, 32, 48, 64};
#define NCODE (int)(sizeof CODE_N / sizeof CODE_N[0])
static const kern_t KERN[] = {{"copy", k_copy}, {"code ram", k_code_ram}};
static const char *const CODE_NAME[NCODE] = {"code 1", "code 2", "code 4", "code 8", "code 12", "code 16",
                                             "code 24", "code 32", "code 48", "code 64"};
#else
static const uint8_t CODE_N[] = {1, 2, 4, 8};
#define NCODE (int)(sizeof CODE_N / sizeof CODE_N[0])
static const kern_t KERN[] = {
    {"copy", k_copy}, {"saw", k_saw}, {"pulse", k_pulse}, {"saw x2", k_saw2}, {"sine", k_sine},
    {"noise", k_noise}, {"wt flash", k_wt_flash}, {"wt ram", k_wt_ram},
#if BENCH_BIG
    {"wt big", k_wt_big},
#endif
   
    {"onepole", k_onepole}, {"svf12", k_svf12}, {"svf24", k_svf24}, {"ladder", k_ladder}, {"soft3", k_soft3},
    {"tanh", k_tanh}, {"exp2", k_exp2}, {"out", k_out}, {"delay", k_delay}, {"chorus", k_chorus},
    {"allpass", k_allpass}, {"plate", k_plate}, {"plate half", k_plate_half}, {"voice", k_voice},
    {"loop24", k_loop24}, {"loop24 quiet", k_loop24s}, {"loop12", k_loop12}, {"loop12 quiet", k_loop12s},
    {"loop24 +meter", k_loop24m}, {"loop24 quiet +meter", k_loop24sm}, {"loop12 +meter", k_loop12m},
    {"loop12 quiet +meter", k_loop12sm},
    {"pm ref", k_pm_ref}, {"pm int", k_pm_int}, {"pm int-q", k_pm_intq}, {"pm int-nofb", k_pm_nofb},
    {"pm int-ramp", k_pm_ramp}, {"pm int ram", k_pm_ram}, {"pm int-nodc", k_pm_nodc},
    {"pulse ref", k_pl_ref}, {"pulse int", k_pl_int}, {"pulse naive", k_pl_naive},
    {"pad 1", k_pad1}, {"pad 3", k_pad3}, {"pad 5", k_pad5}, {"pad 7", k_pad7}, {"pad 9", k_pad9},
    {"pad max", k_padmax}, {"pad noise", k_padnoise},
    {"hyb 16", k_hyb16}, {"hyb 24", k_hyb24}, {"hyb 24+6", k_hyb24am}, {"hyb 24 x2", k_hyb24p}, {"hyb 24 x4", k_hyb24p4}, {"pole 24 x2", k_pole24p2}, {"pole 24 x4", k_pole24p4},
    {"code ram", k_code_ram},
    {"lofi p1", k_lofi_p1}, {"lofi p8", k_lofi_p8}, {"lofi step", k_lofi_step},
    {"frames still", k_frames_still}, {"frames scan+ripple at the note's rate", k_frames_move},
    {"h1 tide moon", k_h1_tide}, {"h1 knot pure", k_h1_knot}, {"h1 pip pulse", k_h1_pip},
    {"h1 lava molten", k_h1_lava_molten}, {"h1 lava hoover", k_h1_lava_hoover},
    {"h1 turbo cruise", k_h1_turbo_cruise}, {"h1 turbo keys", k_h1_turbo_keys},
    {"h1 koi pan", k_h1_koi_pan}, {"h1 koi bowl", k_h1_koi_bowl},
    {"vox 110", k_vox_110}, {"vox 440", k_vox_440}, {"vox 1000", k_vox_1000},
    {"vox air 110", k_vox_air_110}, {"vox air 440", k_vox_air_440}, {"vox air 1000", k_vox_air_1000},
    {"s par x", ks_par_x}, {"s par x4", ks_par_x4}, {"s cx x", ks_cx_x}, {"s par any", ks_par_any},
    {"s par any4", ks_par_any4}, {"s cx any", ks_cx_any}, {"s cx raw", ks_cx_raw}, {"s par fm2", ks_par_fm2},
    {"s cx fm2", ks_cx_fm2}, {"s par fb", ks_par_fb}, {"s cx fb", ks_cx_fb}, {"s cx fbraw", ks_cx_fbraw},
    {"m exp2", km_exp2}, {"m exp", km_exp}, {"m log2", km_log2}, {"m pow", km_pow}, {"m db2lin", km_db2lin},
    {"m tanh", km_tanh}, {"m sin", km_sin}, {"m cos", km_cos}, {"m sin_turns", km_sin_turns}, {"m qsin", km_qsin},
    {"m qsin4", km_qsin4}, {"m tan", km_tan}, {"m sqrt", km_sqrt}, {"m rsqrt", km_rsqrt}, {"m div", km_div}};
static const char *const CODE_NAME[NCODE] = {"code 1", "code 2", "code 4", "code 8"};
#endif
#define NKERN (int)(sizeof KERN / sizeof KERN[0])

int bench_count(void) { return NKERN + NCODE; }
const char *bench_name(int k)
{
    return k < 0 || k >= NKERN + NCODE ? "" : k < NKERN ? KERN[k].name : CODE_NAME[k - NKERN];
}
void bench_prep(int k, void *ram)
{
    float f = 440.0f / 44100.0f, g, w;
    int i, j;
    (void)j;                                      /* (mode 5 has none of the rows that use it) */
    b_in = (float *)ram;
    b_out = b_in + BENCH_N;
    for (i = 0; i < BENCH_N; i++) {               /* a quiet saw-ish input */
        b_in[i] = 0.5f * ((float)((i * 7) % 64) * (1.0f / 32.0f) - 1.0f);
        b_out[i] = 0.0f;
    }
#if XY_BENCH == 1
    for (i = 0; i < SMALL_TAB; i++)
        tab_small_ram[i] = bench_tab_small[i];
#endif
    for (i = 0; i < 24; i++)
        st[i] = 0.0f;
    st[0] = 0.8f;                                 /* a phase, or a gain */
    st[1] = f;
    st[2] = 1.0f / f;
    g = fm_tanf(FM_PI * 1200.0f / 44100.0f);      /* the TPT coefficients at 1.2 kHz, Q 2 */
    w = 1.0f / (1.0f + g * (g + 0.5f));
    st[5] = w;
    st[6] = g * w;
    st[7] = g * st[6];
    st[12] = st[5];
    st[13] = st[6];
    st[14] = st[7];
#if XY_BENCH != 4 && XY_BENCH != 6                             /* (mode 4: the maths rows only, none of these are linked) */
#if XY_BENCH != 5
    for (i = 0; k < NKERN && i < NKB; i++)
        if (KERN[k].fn == KB_MAP[i].fn) {        /* (a spike's own block: a note, and the chunk that makes it play) */
            for (j = 0; j < 24; j++)             /* (no libc here: the block zeroed by hand) */
                st[j] = 0.0f;
            KB_MAP[i].sp->note(KB_MAP[i].z, 0.6f);
            KB_MAP[i].sp->chunk(KB_MAP[i].z, KB_MAP[i].e, KB_MAP[i].x, 440.0f, 64);
        }
    for (i = 0; k < NKERN && i < NKB_LFI; i++)
        if (KERN[k].fn == KB_LFI[i].fn) {        /* (an engine row's block: its state zeroed, a note, the panel) */
            unsigned char *b = (unsigned char *)&kb_lfi;
            for (j = 0; j < (int)sizeof kb_lfi; j++)     /* (no libc here: the block zeroed by hand) */
                b[j] = 0;
            kb_lfi_end = 0;
            lofi_note(&kb_lfi);
            lofi_chunk(&kb_lfi, KB_LFI[i].e, KB_LFI[i].x, 440.0f);
        }
#endif
    for (i = 0; k < NKERN && i < NKB_VOX; i++)
        if (KERN[k].fn == KB_VOX[i].fn) {        /* (VOX's row: a note, and its first chunk) */
            vox_note(&kb_vox, 1u, VOX_FRESH, 100);
            vox_chunk(&kb_vox, synth_vox, kb_vox_kn[KB_VOX[i].air], KB_VOX[i].hz);
        }
    if (k < NKERN && KERN[k].fn == k_ladder) {    /* (the ladder: its one-pole and its feedback) */
        st[5] = 0.15f;
        st[6] = 2.5f;
    }
#endif
#if XY_BENCH != 3 && XY_BENCH != 5
    for (i = 0; k < NKERN && i < NKM_IN; i++)
        if (KERN[k].fn == KM_IN[i].fn)           /* (a maths row: its range, lin or log, in place of the saw) */
            for (j = 0; j < BENCH_N; j++) {
                float t = (float)j * (1.0f / BENCH_N);
                b_in[j] = KM_IN[i].lg ? KM_IN[i].lo * fm_exp2f(t * fm_log2f(KM_IN[i].hi / KM_IN[i].lo))
                                      : KM_IN[i].lo + t * (KM_IN[i].hi - KM_IN[i].lo);
            }
#endif
    if (k < NKERN && KERN[k].fn == k_onepole)
        st[5] = 0.05f;
    st[17] = 0.5f;
#if XY_BENCH != 4 && XY_BENCH != 6
    for (i = 0; i < HY_K; i++) {                 /* partials of 110 Hz, r for T60s of ~5-20 s at 44.1 kHz */
        float wt = 110.0f * (float)(i + 1) / 44100.0f, r = 1.0f - 1.6e-5f * (1.0f + 0.15f * (float)i);
        hy[4 * i] = 0.02f;
        hy[4 * i + 1] = 0.0f;
        hy[4 * i + 2] = r * fm_cosf(2.0f * FM_PI * wt);
        hy[4 * i + 3] = r * fm_sinf(2.0f * FM_PI * wt);
    }
    for (i = 0; i < 6; i++) {
        hy[4 * HY_K + 2 * i] = 1.0f;
        hy[4 * HY_K + 2 * i + 1] = 1e-4f;
    }
    for (i = 0; i < DL_LEN; i++)
        dl[i] = 0;
#endif
    dl_base = 0;
    code_at = 0;
    cur = k;
}
float bench_run(int k)
{
    if (k != cur || !b_in)
        return 0.0f;
    if (k < NKERN)
        return KERN[k].fn();
    if (k < NKERN + NCODE)
        return k_code(CODE_N[k - NKERN]);
    return 0.0f;
}

/* the flash tables, filled at build time (any values: only the reads are timed), const data in the flash */
#define TS(i) (0.5f - 0.5f * (float)(((i) * 37) % 101) * (1.0f / 101.0f))
#define TS4(i) TS(i), TS(i + 1), TS(i + 2), TS(i + 3)
#define TS16(i) TS4(i), TS4(i + 4), TS4(i + 8), TS4(i + 12)
#define TS64(i) TS16(i), TS16(i + 16), TS16(i + 32), TS16(i + 48)
#define TS256(i) TS64(i), TS64(i + 64), TS64(i + 128), TS64(i + 192)
#define TS1K(i) TS256(i), TS256(i + 256), TS256(i + 512), TS256(i + 768)
#if XY_BENCH == 1
const float bench_tab_small[SMALL_TAB] = {TS256(0)};
#if BENCH_BIG
const float bench_tab_big[BIG_TAB] = {TS1K(0), TS1K(1024), TS1K(2048), TS1K(3072)};
#endif
#endif
#endif
