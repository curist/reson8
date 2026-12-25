/* SPDX-License-Identifier: MPL-2.0 */
/* app/dsp/qmath.h against libm (the cheap maths spec's §4.2): each function's stated error, in its own terms and in
 * the audio's (cents, dB, percent of a time constant, cents of cutoff), over a dense sweep of its whole range, and its
 * safety: finite, never denormal, a coefficient strictly inside (0, 1), the exact points the header names. Each row's
 * bound is the header's figure; `--tight` halves every bound and must fail every row (tests/host/qmath_test.sh): a
 * bound the code meets with room to spare pins nothing.
 *   qmath_test [--tight] */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "qmath.h"

static int fails, rows, tight;

/* one row: what was measured against its bound (halved under --tight) */
static void row(const char *what, double got, double bound)
{
    double b = tight ? 0.5 * bound : bound;
    int ok = got <= b && got == got;
    rows++;
    if (!ok)
        fails++;
    printf("%-4s %-52s %.3g (bound %.3g)\n", ok ? "ok" : "FAIL", what, got, b);
}
/* a safety property: not halved, never expected to fail */
static int unsafe;
static void safe(const char *what, int ok)
{
    if (!ok) {
        unsafe++;
        printf("UNSAFE %s\n", what);
    }
}
static int finite_normal(float y) { return isfinite(y) && (y == 0.0f || fabsf(y) >= 1.17549435e-38f); }

#define N 2000001

int main(int argc, char **argv)
{
    tight = argc > 1 && !strcmp(argv[1], "--tight");
    {                                               /* qm_exp2 on [-126, 126]: rel, cents, dB */
        double worst = 0.0;
        int ok = 1;
        for (int i = 0; i < N; i++) {
            float x = -126.0f + 252.0f * (float)i / (float)(N - 1);
            double r = (double)qm_exp2(x) / exp2((double)x) - 1.0;
            worst = fmax(worst, fabs(r));
            ok &= finite_normal(qm_exp2(x));
        }
        for (int i = 0; i < N; i++) {               /* and densely where the reduction's fraction runs */
            float x = -2.0f + 4.0f * (float)i / (float)(N - 1);
            worst = fmax(worst, fabs((double)qm_exp2(x) / exp2((double)x) - 1.0));
        }
        row("qm_exp2 rel", worst, 1.02e-4);
        row("qm_exp2 as pitch, cents", worst * 1200.0 / log(2.0), 0.18);
        row("qm_exp2 as gain, dB", 20.0 * log10(1.0 + worst), 0.0009);
        safe("qm_exp2 finite and normal on [-126, 126]", ok);
        safe("qm_exp2(0) == 1", qm_exp2(0.0f) == 1.0f);
        safe("qm_exp2 below -126 and NaN give 0", qm_exp2(-127.0f) == 0.0f && qm_exp2(NAN) == 0.0f);
        safe("qm_exp2 above 126 holds", qm_exp2(200.0f) == qm_exp2(126.0f) && isfinite(qm_exp2(INFINITY)));
        safe("qm_db2lin(0) == 1", qm_db2lin(0.0f) == 1.0f);
    }
    {                                               /* qm_exp2_fine: rel, cents */
        double worst = 0.0;
        for (int i = 0; i < N; i++) {
            float x = -126.0f + 252.0f * (float)i / (float)(N - 1), y = -2.0f + 4.0f * (float)i / (float)(N - 1);
            worst = fmax(worst, fabs((double)qm_exp2_fine(x) / exp2((double)x) - 1.0));
            worst = fmax(worst, fabs((double)qm_exp2_fine(y) / exp2((double)y) - 1.0));
        }
        row("qm_exp2_fine rel", worst, 2.95e-6);
        row("qm_exp2_fine as pitch, cents", worst * 1200.0 / log(2.0), 0.0052);
        safe("qm_exp2_fine(0) == 1", qm_exp2_fine(0.0f) == 1.0f);
    }
    {                                               /* qm_renorm within 1e-3 of 1, and its use: a rotation a sample */
        double worst = 0.0, drift;
        for (int i = 0; i < N; i++) {
            float n2 = 0.999f + 0.002f * (float)i / (float)(N - 1);
            worst = fmax(worst, fabs((double)qm_renorm(n2) * sqrt((double)n2) - 1.0));
        }
        row("qm_renorm rel, n2 within 1e-3 of 1", worst, 4.5e-7);
        {                                           /* a qm_res_cos / qm_sin_turns rotation, renormalised once by
                                                     * qm_renorm, run for a minute at 22,050 Hz: its level, the worst
                                                     * of 30 Hz .. 3 kHz. The floor is a float's rounding of the pair:
                                                     * libm's cos and sin rounded to floats drift 0.34 dB, the cheap pair 0.20; fastmath's
                                                     * fm_cosf, fm_sinf and 1 / fm_sqrtf, the parent's, 1.29 */
            static const float HZ[5] = {30.0f, 110.0f, 440.0f, 1000.0f, 3000.0f};
            drift = 0.0;
            for (int h = 0; h < 5; h++) {
                float t = HZ[h] / 22050.0f, c = qm_res_cos(t), s = qm_sin_turns(t), u = qm_renorm(c * c + s * s);
                float re = 1.0f, im = 0.0f, rc = c * u, rs = s * u;
                for (int n = 0; n < 22050 * 60; n++) {
                    float r = re * rc - im * rs;
                    im = re * rs + im * rc, re = r;
                }
                drift = fmax(drift, fabs(20.0 * log10(sqrt((double)re * re + (double)im * im))));
            }
            row("a renormalised rotation's level after a minute, dB", drift, 0.21);
        }
    }
    {                                               /* qm_exp, qm_db2lin over the audio's ranges */
        double we = 0.0, wd = 0.0;
        for (int i = 0; i < N; i++) {
            float x = -80.0f + 160.0f * (float)i / (float)(N - 1);
            we = fmax(we, fabs((double)qm_exp(x) / exp((double)x) - 1.0));
            float db = -150.0f + 200.0f * (float)i / (float)(N - 1);
            wd = fmax(wd, fabs(20.0 * log10((double)qm_db2lin(db)) - (double)db));
        }
        row("qm_exp rel on [-80, 80]", we, 1.06e-4);
        row("qm_db2lin on [-150, 50], dB", wd, 0.0009);
    }
    {                                               /* qm_log2 on [2^-30, 2^30]: abs, cents */
        double worst = 0.0;
        for (int i = 0; i < N; i++) {
            float x = exp2f(-30.0f + 60.0f * (float)i / (float)(N - 1));
            worst = fmax(worst, fabs((double)qm_log2(x) - log2((double)x)));
        }
        for (int i = 0; i < N; i++) {
            float x = 0.5f + 2.0f * (float)i / (float)(N - 1);
            worst = fmax(worst, fabs((double)qm_log2(x) - log2((double)x)));
        }
        row("qm_log2 abs", worst, 6.0e-6);
        row("qm_log2 as pitch, cents", worst * 1200.0, 0.0072);
        safe("qm_log2(1) == 0, exact at powers of two", qm_log2(1.0f) == 0.0f && qm_log2(8.0f) == 3.0f &&
             qm_log2(0.25f) == -2.0f);
        safe("qm_log2 of 0 and negatives -127", qm_log2(0.0f) == -127.0f && qm_log2(-1.0f) == -127.0f);
    }
    {                                               /* qm_pow over the audio's uses: |y log2 x| <= 10 */
        double worst = 0.0;
        for (int i = 0; i < 2001; i++)
            for (int j = 0; j < 201; j++) {
                float x = exp2f(-5.0f + 10.0f * (float)i / 2000.0f), y = -2.0f + 4.0f * (float)j / 200.0f;
                worst = fmax(worst, fabs((double)qm_pow(x, y) / pow((double)x, (double)y) - 1.0));
            }
        row("qm_pow rel, |y log2 x| <= 10", worst, 1.6e-4);
        safe("qm_pow(0, y) == 0", qm_pow(0.0f, 2.0f) == 0.0f);
    }
    {                                               /* qm_sin_turns: abs and rel on any phase, harmonics */
        double wa = 0.0, wr = 0.0;
        for (int i = 0; i < N; i++) {
            float t = -3.0f + 6.0f * (float)i / (float)(N - 1);
            double e = sin(2.0 * M_PI * (double)t), d = fabs((double)qm_sin_turns(t) - e);
            wa = fmax(wa, d);
        }
        for (int i = 1; i < N; i++) {               /* relative, toward 0: a resonator's sine */
            float t = 0.25f * (float)i / (float)(N - 1);
            wr = fmax(wr, fabs((double)qm_sin_turns(t) / sin(2.0 * M_PI * (double)t) - 1.0));
        }
        row("qm_sin_turns abs", wa, 4.8e-7);
        row("qm_sin_turns rel on (0, 1/4]", wr, 5.4e-7);
        {                                           /* the harmonics of a whole cycle, by DFT */
            enum { M = 4096 };
            double h = 0.0;
            for (int k = 2; k <= 9; k++) {
                double re = 0.0, im = 0.0;
                for (int n = 0; n < M; n++) {
                    double y = qm_sin_turns((float)n / (float)M);
                    re += y * cos(2.0 * M_PI * k * n / M), im += y * sin(2.0 * M_PI * k * n / M);
                }
                h = fmax(h, 2.0 * sqrt(re * re + im * im) / M);
            }
            row("qm_sin_turns harmonics 2..9, of the fundamental", h, 1.7e-7);   /* (-135 dB) */
        }
        safe("qm_sin_turns exact 0 at whole and half turns", qm_sin_turns(0.0f) == 0.0f &&
             qm_sin_turns(0.5f) == 0.0f && qm_sin_turns(-3.0f) == 0.0f);
        safe("qm_sin_turns exactly +-1 at the quarters, never past", qm_sin_turns(0.25f) == 1.0f && qm_sin_turns(-0.25f) == -1.0f &&
             qm_cos_turns(0.0f) == 1.0f);
    }
    {                                               /* qm_res_cos: the deviation from 1, relative; as cents */
        double wr = 0.0, wa = 0.0;
        for (int i = 1; i < N; i++) {
            float t = 0.5f * (float)i / (float)(N - 1);
            double c = cos(2.0 * M_PI * (double)t), dev = 1.0 - c;
            wr = fmax(wr, fmax(fabs((double)qm_res_cos(t) - c) - 5.96e-8, 0.0) / dev);   /* (past float's rounding
                                                                                               * of a value near 1) */
            wa = fmax(wa, fabs((double)qm_res_cos(t) - c));
        }
        row("qm_res_cos rel of 1 - cos on (0, 1/2], past rounding", wr, 1.1e-6);
        row("qm_res_cos abs", wa, 1.8e-6);
        {                                           /* a rotation (qm_res_cos, qm_sin_turns), normalised: its angle */
            double wc = 0.0;
            for (int i = 1; i < 20001; i++) {
                float t = 0.45f * exp2f(-16.0f + 16.0f * (float)i / 20000.0f);
                double c = qm_res_cos(t), s = qm_sin_turns(t), a = atan2(s, c) / (2.0 * M_PI);
                wc = fmax(wc, fabs(1200.0 * log2(a / (double)t)));
            }
            row("rotation by qm_res_cos and qm_sin_turns, cents", wc, 0.0012);
        }
        safe("qm_res_cos(0) == 1", qm_res_cos(0.0f) == 1.0f);
    }
    {                                               /* qm_cos_turns: abs */
        double wa = 0.0;
        for (int i = 0; i < N; i++) {
            float t = -2.0f + 4.0f * (float)i / (float)(N - 1);
            wa = fmax(wa, fabs((double)qm_cos_turns(t) - cos(2.0 * M_PI * (double)t)));
        }
        row("qm_cos_turns abs", wa, 4.8e-7);
    }
    {                                               /* qm_tan_pi: cents of cutoff on [0, 0.47] */
        double wc = 0.0;
        int ok = 1;
        float was = 0.0f;
        for (int i = 1; i < N; i++) {
            float r = 0.47f * (float)i / (float)(N - 1), g = qm_tan_pi(r);
            double fr = atan((double)g) / M_PI;
            wc = fmax(wc, fabs(1200.0 * log2(fr / (double)r)));
            ok &= isfinite(g) && g > was;
            was = g;
        }
        row("qm_tan_pi as cutoff, cents, r <= 0.47", wc, 0.008);
        safe("qm_tan_pi finite and increasing on (0, 0.47]", ok);
        safe("qm_tan_pi(0) == 0", qm_tan_pi(0.0f) == 0.0f);
    }
    {                                               /* qm_rsqrt, qm_sqrt, qm_sqrt_fine: rel on [2^-40, 2^40] */
        double wr = 0.0, ws = 0.0, wf = 0.0;
        for (int i = 0; i < N; i++) {
            float x = exp2f(-40.0f + 80.0f * (float)i / (float)(N - 1));
            double e = sqrt((double)x);
            wr = fmax(wr, fabs((double)qm_rsqrt(x) * e - 1.0));
            ws = fmax(ws, fabs((double)qm_sqrt(x) / e - 1.0));
            wf = fmax(wf, fabs((double)qm_sqrt_fine(x) / e - 1.0));
        }
        row("qm_rsqrt rel", wr, 6.6e-4);
        row("qm_sqrt rel", ws, 6.6e-4);
        row("qm_sqrt as gain, dB", 20.0 * log10(1.0 + ws), 0.0058);
        row("qm_sqrt_fine rel", wf, 7.8e-7);
        row("qm_sqrt_fine as pitch, cents", wf * 1200.0 / log(2.0), 0.0014);
        safe("qm_sqrt(0) == 0, qm_rsqrt(0) finite", qm_sqrt(0.0f) == 0.0f && isfinite(qm_rsqrt(0.0f)));
    }
    {                                               /* qm_tanh: abs, under the signal */
        double wa = 0.0;
        int ok = 1;
        for (int i = 0; i < N; i++) {
            float x = -20.0f + 40.0f * (float)i / (float)(N - 1), y = qm_tanh(x);
            wa = fmax(wa, fabs((double)y - tanh((double)x)));
            ok &= y >= -1.0f && y <= 1.0f && y == -qm_tanh(-x);
        }
        row("qm_tanh abs", wa, 5.1e-5);
        safe("qm_tanh odd, within [-1, 1]", ok);
    }
    {                                               /* the deviation forms: rel of the deviation at every size */
        double wm = 0.0, wc = 0.0, wd = 0.0;
        int ok = 1;
        for (int i = 0; i < N; i++) {
            float a = exp2f(-30.0f + 34.0f * (float)i / (float)(N - 1));   /* 2^-30 .. 16 */
            double em = expm1(-(double)a), ep = expm1((double)a);
            wm = fmax(wm, fmax(fabs((double)qm_expm1(-a) / em - 1.0), a < 10.0f ? fabs((double)qm_expm1(a) / ep - 1.0)
                                                                            : 0.0));
            float k = qm_coef(a);
            wc = fmax(wc, fabs((double)k / -em - 1.0));
            if (a < 1.0f)                           /* a decay's multiplier: its 1 - k against 1 - e^-a */
                wd = fmax(wd, fabs((1.0 - (double)qm_decay(a)) / -em - 1.0) - 0.5 * 5.96e-8 / -em);
            ok &= a >= 16.0f || (k > 0.0f && k < 1.0f);
        }
        row("qm_expm1 rel of itself", wm, 4.7e-4);
        row("qm_coef rel (percent of the time constant / 100)", wc, 4.7e-4);
        row("qm_decay rel of 1 - k, past float's rounding of k", wd, 4.7e-4);
        safe("qm_coef strictly inside (0, 1) for 2^-30 <= a < 16", ok);
        safe("qm_expm1(0) == 0", qm_expm1(0.0f) == 0.0f);
        safe("qm_coef_time: 1 s at 44.1 kHz", fabs((double)qm_coef_time(1.0f, 44100.0f) / -expm1(-1.0 / 44100.0) - 1.0) < 1e-6);
    }
    printf("qmath: %d rows, %d failed, %d unsafe%s\n", rows, fails, unsafe, tight ? " (--tight: every row must fail)" : "");
    if (unsafe)
        return 1;
    if (tight)
        return fails == rows ? 0 : 1;               /* (a row that passes at half its bound has slack: tighten it) */
    return fails ? 1 : 0;
}
