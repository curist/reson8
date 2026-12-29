/* SPDX-License-Identifier: MPL-2.0 */
/* The engine spikes' own tests (dsp/spike/: spec docs/superpowers/specs/2026-11-17-next-engines-design.md §2.4a, §9;
 * plan docs/superpowers/plans/2026-11-17-engine-spikes.md Tasks 2-3). Every rung is run through the same harness the
 * synth drives it with - a zeroed block, one chunk of 64 samples at each boundary - and measured: the pitch it plays,
 * its DC, its bound at the top of the range and the hottest knobs, a ten-minute note, how far apart its rungs are, and
 * (tests/host/spike_alias.py, through --tone) where its aliasing falls.
 *   build/host/spike_test                     the checks
 *   build/host/spike_test --long              plus the long-note cases of every rung
 *   build/host/spike_test --tone RUNG HZ E1 E2 E3 OUT.f32 [--nocaps]   16,384 samples after one settling chunk
 * (tests/host/spike_test.sh builds it and runs the alias checks.) */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "spike/spike.h"
#include "spike/pm.h"
#include "spike/pulse.h"

static int bad;
static void check(const char *what, int ok)
{
    printf("%-74s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

#define NC 64                                   /* the control rate the synth drives a spike at (SY_CHUNK) */
#define BUF 16384

typedef struct {
    const spike_t *sp;
    unsigned char z[SPIKE_STATE];                /* the voice's block: zero is a spike's rest state */
    float e[4], x[4];
    float hz;
} inst_t;

/* a rung's instance: hz, the four E knobs and the X page (0..1 and 0..127 as the synth passes them) */
static void inst_init(inst_t *in, const spike_t *sp, float hz, float e1, float e2, float e3, float e4, float vel)
{
    memset(in, 0, sizeof *in);
    in->sp = sp;
    in->hz = hz;
    in->e[0] = e1, in->e[1] = e2, in->e[2] = e3, in->e[3] = e4;
    in->x[0] = 127.0f;                           /* X1 the index's floor: 127 = none */
    in->x[1] = 0.0f;                             /* X2 keyscale: off */
    in->x[2] = 0.0f;                             /* (unused by both spikes) */
    in->x[3] = 0.0f;
    sp->note(in->z, vel);
}

/* n samples, a chunk of control at each 64-sample boundary, as the synth does it */
static void inst_render(inst_t *in, float *out, int n)
{
    int i = 0;
    while (i < n) {
        int m = n - i < NC ? n - i : NC;
        in->sp->chunk(in->z, in->e, in->x, in->hz, NC);
        in->sp->run(in->z, out + i, m);
        i += m;
    }
}

static int finite_f(float x) { return x == x && x < 1e30f && x > -1e30f; }
static float peak_of(const float *x, int n)
{
    float p = 0.0f;
    int i;
    for (i = 0; i < n; i++)
        if (x[i] > p)
            p = x[i];
        else if (-x[i] > p)
            p = -x[i];
    return p;
}
static int all_finite(const float *x, int n)
{
    int i;
    for (i = 0; i < n; i++)
        if (!finite_f(x[i]))
            return 0;
    return 1;
}
static double rms_of(const float *x, int n)
{
    double s = 0.0;
    int i;
    for (i = 0; i < n; i++)
        s += (double)x[i] * (double)x[i];
    return n > 0 ? sqrt(s / (double)n) : 0.0;
}
static double mean_of(const float *x, int n)
{
    double s = 0.0;
    int i;
    for (i = 0; i < n; i++)
        s += (double)x[i];
    return n > 0 ? s / (double)n : 0.0;
}
/* the frequency of a run from its zero crossings' two ends, interpolated (a count of whole cycles is 0.5 % over 16,384
 * samples: half a cent at 3.5 kHz is 0.03 %) */
static double cross_hz(const float *x, int n)
{
    int i, nc = 0;
    double t0 = 0.0, t1 = 0.0;
    for (i = 1; i < n; i++) {
        if (x[i - 1] < 0.0f && x[i] >= 0.0f) {
            double t = (double)(i - 1) + (double)(-x[i - 1]) / ((double)x[i] - (double)x[i - 1]);
            if (nc == 0)
                t0 = t;
            t1 = t, nc++;
        }
    }
    return nc > 1 && t1 > t0 ? (double)(nc - 1) * 44100.0 / (t1 - t0) : 0.0;
}
/* the power at hz (a Goertzel over n samples, Hann-windowed) */
static double at_hz(const float *x, int n, double hz)
{
    double w = 2.0 * 3.14159265358979323846 * hz / 44100.0, c = 2.0 * cos(w), s1 = 0.0, s2 = 0.0, p;
    int i;
    for (i = 0; i < n; i++) {
        double win = 0.5 - 0.5 * cos(2.0 * 3.14159265358979323846 * (double)i / (double)(n - 1));
        double s = (double)x[i] * win + c * s1 - s2;
        s2 = s1;
        s1 = s;
    }
    p = s1 * s1 + s2 * s2 - c * s1 * s2;
    return p > 0.0 ? p : 0.0;
}
static double db_of(double x) { return x > 0.0 ? 20.0 * log10(x) : -200.0; }

/* ---------------------------------------------------------------- PM --- */
static const float PM_RATIO[8] = {0.5f, 1.0f, 2.0f, 3.0f, 3.5f, 4.0f, 5.0f, 7.0f};

/* the carrier of every rung is a sine at the note, as bright 0 leaves it */
static void pm_pitch(void)
{
    static const float HZ[3] = {55.0f, 440.0f, 3520.0f};
    static float buf[BUF];
    int r, k;
    char what[160];

    for (r = 0; r < PM_NRUNG; r++)
        for (k = 0; k < 3; k++) {
            inst_t in;
            double f, cents;
            inst_init(&in, &PM_RUNGS[r], HZ[k], 0.0f, 0.0f, 0.0f, 0.0f, 1.0f);
            inst_render(&in, buf, 2048);
            inst_render(&in, buf, BUF);
            f = cross_hz(buf, BUF);
            cents = f > 0.0 ? 1200.0 * log(f / (double)HZ[k]) / log(2.0) : 9999.0;
            snprintf(what, sizeof what, "pm_pitch: %s at %.0f Hz plays %.3f Hz (%.2f cent)", PM_RUNGS[r].name,
                     (double)HZ[k], f, cents);
            check(what, fabs(cents) <= 0.5);
        }
}

/* E2 is the ratio, categorically, and the oscillator obeys it: ratio 2 puts its sidebands at f +- 2f, not at 2f */
static void pm_ratio_table(void)
{
    static float buf[BUF];
    int k, ok = 1;
    char what[160];

    for (k = 0; k < 8; k++) {
        float e2 = ((float)k + 0.5f) / 8.0f;
        float got = pm_ratio_of(e2);
        if (got != PM_RATIO[k]) {
            printf("    e2 %.3f gave %.3f, wanted %.3f\n", (double)e2, (double)got, (double)PM_RATIO[k]);
            ok = 0;
        }
    }
    check("pm_ratio_table: E2 across 0..1 is exactly the eight ratios, in order", ok);

    {
        inst_t in;
        double f = 220.0, p1, p2, p3;
        inst_init(&in, &PM_RUNGS[PM_INT], 220.0f, 0.7f, pm_e2_of(2.0f), 0.0f, 0.0f, 1.0f);
        inst_render(&in, buf, 2048);
        inst_render(&in, buf, BUF);
        p1 = at_hz(buf, BUF, f), p2 = at_hz(buf, BUF, 2.0 * f), p3 = at_hz(buf, BUF, 3.0 * f);
        snprintf(what, sizeof what, "pm_ratio_table: ratio 2 at 220 Hz: f %.1f dB, 2f %.1f dB, 3f %.1f dB re its peak",
                 db_of(sqrt(p1)), db_of(sqrt(p2)), db_of(sqrt(p3)));
        check(what, p3 > 8.0 * p2 && p3 > p1 * 0.5);
    }
}

/* E4 is the fall: the index decays toward X1's floor and is stopped by it */
static void pm_fall(void)
{
    static float buf[NC * 64];
    int r;
    char what[160];

    for (r = 0; r < PM_NRUNG; r++) {
        inst_t in;
        float i0, i1, i20;
        inst_init(&in, &PM_RUNGS[r], 220.0f, 0.8f, 0.5f, 0.3f, 0.5f, 1.0f);
        in.x[0] = 0.3f * 127.0f;                 /* X1: the floor is 30 % of the index */
        inst_render(&in, buf, NC);
        i0 = PM_I(&in);
        inst_render(&in, buf, NC);
        i1 = PM_I(&in);
        inst_render(&in, buf, NC * 18);
        i20 = PM_I(&in);
        snprintf(what, sizeof what, "pm_fall: %s index %.4f -> %.4f after 1 chunk, %.4f after 20 (a fall, held above the floor)",
                 PM_RUNGS[r].name, (double)i0, (double)i1, (double)i20);
        check(what, i1 < i0 && i20 < i1 && i20 >= 0.3f * i0 * 0.9f && all_finite(buf, NC * 64));
    }
}

/* the top of the range at the hottest knobs: finite and bounded, every rung */
static void pm_bounded(void)
{
    static float buf[8192];
    static const float HZ[6] = {8.18f, 27.5f, 65.4f, 440.0f, 2093.0f, 4186.0f};
    static const float E2[3] = {0.0f, 0.5f, 1.0f};
    int r, h, k, ok = 1, finite = 1;
    float pk = 0.0f;
    char what[160];

    for (r = 0; r < PM_NRUNG; r++)
        for (h = 0; h < 6; h++)
            for (k = 0; k < 3; k++) {
                inst_t in;
                int b;
                inst_init(&in, &PM_RUNGS[r], HZ[h], 1.0f, E2[k], 1.0f, 0.0f, 1.0f);
                for (b = 0; b < 2 * 44100 / 8192; b++) {
                    float p;
                    inst_render(&in, buf, 8192);
                    finite = finite && all_finite(buf, 8192);
                    p = peak_of(buf, 8192);
                    if (p > pk)
                        pk = p;
                    if (p > 2.0f)                /* (with the DC blocker: the mean it takes off swings at 8 Hz) */
                        ok = 0;
                }
            }
    snprintf(what, sizeof what, "pm_bounded: 8.18..4186 Hz at bright 1, edge 1, ratio 0.5/3/7: finite, peak %.4f (under 2)", (double)pk);
    check(what, ok && finite);
}

/* ten minutes: the phase's own accumulation, and a peak that neither grows (a feedback escape) nor hisses */
static void pm_long_note(int rung)
{
    static float buf[4410 * 2];
    static const float HZ[2] = {27.5f, 4186.0f};
    static float last[44100];
    int h, r0 = rung < 0 ? 0 : rung, r1 = rung < 0 ? PM_NRUNG : rung + 1, r;
    float p;
    char what[160];

    for (r = r0; r < r1; r++)
        for (h = 0; h < 2; h++) {
            inst_t in;
            long n;
            int b, i, finite = 1;
            float first_pk = 0.0f, pk = 0.0f;   /* (each case its own: a peak is compared with its own start) */
            double cents;
            inst_init(&in, &PM_RUNGS[r], HZ[h], 0.5f, 0.0f, 0.5f, 0.0f, 1.0f);
            for (b = 0; b < 44100 / 8820; b++) {  /* the first second */
                inst_render(&in, buf, 8820);
                finite = finite && all_finite(buf, 8820);
                p = peak_of(buf, 8820);
                if (p > first_pk)
                    first_pk = p;
            }
            for (n = 0; n < 600L * 44100L; n += 8820) {
                inst_render(&in, buf, 8820);
                finite = finite && all_finite(buf, 8820);
                p = peak_of(buf, 8820);
                if (p > pk)
                    pk = p;
            }
            /* the last ten seconds' pitch, at bright 0: the carrier alone, where a float phase's own loss shows */
            in.e[0] = 0.0f;
            for (b = 0; b < 10 * 44100 / 8820; b++)
                inst_render(&in, buf, 8820);
            for (i = 0; i < 44100; i++)
                last[i] = 0.0f;
            for (i = 0; i < 44100;) {
                int m = 44100 - i < 512 ? 44100 - i : 512;
                inst_render(&in, buf, m);
                memcpy(last + i, buf, (size_t)m * sizeof(float));
                i += m;
            }
            cents = 1200.0 * log(cross_hz(last, 44100) / (double)HZ[h]) / log(2.0);
            snprintf(what, sizeof what, "pm_long_note: %s 10 min at %.1f Hz: peak %.3f (first second %.3f), pitch %.2f cent",
                     PM_RUNGS[r].name, (double)HZ[h], (double)pk, (double)first_pk, cents);
            check(what, finite && fabs(cents) <= 0.1 && pk <= first_pk * 1.01f);
        }
}

/* the topology's own DC: ratio 0.5 puts a sideband at 0 Hz whatever the caps do */
static void pm_dc(void)
{
    static float buf[88200];
    static const float HZ[2] = {55.0f, 110.0f};
    static const float EDGE[2] = {0.0f, 1.0f};
    int r, h, k, worst = 0;
    double worst_db = -200.0, worst_rms = 0.0;
    char what[200];

    for (r = 0; r < PM_NRUNG; r++)
        for (h = 0; h < 2 && r != PM_INT_NODC; h++)   /* (the blocker's absence is pm_dc_table's to measure; dcsel
                                                        * keeps it at ratio 0.5, the case measured here) */
            for (k = 0; k < 2; k++) {
                inst_t in;
                double m, rms;
                inst_init(&in, &PM_RUNGS[r], HZ[h], 0.6f, pm_e2_of(0.5f), EDGE[k], 0.0f, 1.0f);
                inst_render(&in, buf, 4096);     /* settle */
                inst_render(&in, buf, 88200);
                m = mean_of(buf, 88200);
                rms = rms_of(buf, 88200);
                if (rms > 1e-9 && fabs(m) / rms > worst_rms) {
                    worst = r;
                    worst_rms = fabs(m) / rms;
                    worst_db = db_of(worst_rms);
                }
            }
    snprintf(what, sizeof what, "pm_dc: the worst mean over 2 s is %.1f dB re RMS (%.4f), %s; the gate is -40 dB",
             worst_db, worst_rms, PM_RUNGS[worst].name);
    check(what, worst_db <= -40.0);
}

/* the DC blocker's need, ratio by ratio (the landing's spec §6): pm/int-nodc, pm/int without its blocker, at every ratio
 * (E2 at its slot's middle) x edge 0, 0.5, 1 x 55, 110, 440 Hz, bright 0.6, 2 s: the mean in dB re RMS, a line a case,
 * and each ratio's worst. A measure, printed; the gate is pm/int's, with the blocker: <= -40 dB in every case */
static void pm_dc_table(void)
{
    static float buf[88200];
    static const float HZ[3] = {55.0f, 110.0f, 440.0f};
    static const float EDGE[3] = {0.0f, 0.5f, 1.0f};
    int q, h, k, r;
    double gate_worst = -200.0;
    char what[200];

    printf("  pm_dc_table: the mean in dB re RMS over 2 s, bright 0.6 (pm/int-nodc; pm/int beside it)\n");
    for (q = 0; q < 8; q++) {
        double worst = -200.0;
        for (h = 0; h < 3; h++)
            for (k = 0; k < 3; k++) {
                double db[2];
                for (r = 0; r < 2; r++) {
                    inst_t in;
                    double m, rms;
                    inst_init(&in, &PM_RUNGS[r ? PM_INT : PM_INT_NODC], HZ[h], 0.6f, pm_e2_of(PM_RATIO[q]), EDGE[k],
                              0.0f, 1.0f);
                    inst_render(&in, buf, 4096);   /* settle (the blocker's own; the same for both) */
                    inst_render(&in, buf, 88200);
                    m = mean_of(buf, 88200);
                    rms = rms_of(buf, 88200);
                    db[r] = rms > 1e-9 ? db_of(fabs(m) / rms) : -200.0;
                }
                printf("    ratio %-3g edge %.1f %5.0f Hz  nodc %7.1f dB   int %7.1f dB\n", (double)PM_RATIO[q],
                       (double)EDGE[k], (double)HZ[h], db[0], db[1]);
                if (db[0] > worst)
                    worst = db[0];
                if (db[1] > gate_worst)
                    gate_worst = db[1];
            }
        printf("    ratio %-3g worst without the blocker %7.1f dB%s\n", (double)PM_RATIO[q], worst,
               worst <= -40.0 ? "  (<= -40 dB at every edge and register)" : "");
    }
    snprintf(what, sizeof what, "pm_dc_table: pm/int, with the blocker, at most %.1f dB re RMS in every case (-40)",
             gate_worst);
    check(what, gate_worst <= -40.0);
}

/* a measure, not a gate: how far the cheap rungs are from the reference one */
static void pm_rungs_agree(void)
{
    static float a[BUF], b[BUF];
    static const int PAIR[3][2] = {{0, 1}, {0, 2}, {1, 4}};
    int k;
    char what[200];

    for (k = 0; k < 3; k++) {
        inst_t ia, ib;
        double d, s;
        int i;
        inst_init(&ia, &PM_RUNGS[PAIR[k][0]], 440.0f, 0.6f, 0.15f, 0.4f, 0.0f, 1.0f);
        inst_init(&ib, &PM_RUNGS[PAIR[k][1]], 440.0f, 0.6f, 0.15f, 0.4f, 0.0f, 1.0f);
        inst_render(&ia, a, BUF);
        inst_render(&ib, b, BUF);
        for (s = 0.0, d = 0.0, i = 0; i < BUF; i++) {
            double e = (double)a[i] - (double)b[i];
            d += e * e;
            s += (double)a[i] * (double)a[i];
        }
        snprintf(what, sizeof what, "pm_rungs_agree: %s vs %s: %.1f dB RMS apart", PM_RUNGS[PAIR[k][0]].name,
                 PM_RUNGS[PAIR[k][1]].name, db_of(sqrt(d / s)));
        check(what, 1);                          /* (a measure: it goes in the record beside the costs) */
    }
}

/* a note's onset and a retrigger: the index a new note plays is the knobs' from its first sample (the ramp rung too),
 * and a note passed before the next chunk - a mono retrigger mid-block, synth.c's meng_run - keeps the index there was
 * instead of playing a stand-in */
static void pm_onset(void)
{
    static float buf[NC];
    int r;
    char what[200];

    for (r = 0; r < PM_NRUNG; r++) {
        inst_t in;
        float i0, i1;
        inst_init(&in, &PM_RUNGS[r], 440.0f, 0.5f, 0.15f, 0.3f, 0.0f, 1.0f);
        in.sp->chunk(in.z, in.e, in.x, in.hz, NC);
        i0 = PM_I(&in);
        in.sp->run(in.z, buf, 16);
        in.sp->run(in.z, buf, NC - 16);
        in.sp->note(in.z, 1.0f);                 /* (the retrigger: no chunk before the next samples) */
        in.sp->run(in.z, buf, 16);
        i1 = PM_I(&in);
        snprintf(what, sizeof what, "pm_onset: %s plays index %.4f from the first sample, %.4f across a retrigger",
                 PM_RUNGS[r].name, (double)i0, (double)i1);
        check(what, i0 > 0.05f && fabsf(i1 - i0) < 1e-6f && fabsf(i0 - 0.25f * 1.25f) < 1e-5f);
    }
}

static void pm_size(void)
{
    char what[160];
    snprintf(what, sizeof what, "pm_size: the state is %d bytes of a spike's %d", (int)sizeof(pm_t), SPIKE_STATE);
    check(what, (int)sizeof(pm_t) <= SPIKE_STATE);
}


/* ------------------------------------------------------------- PULSE --- */
static void pulse_pitch(void)
{
    static const float HZ[3] = {55.0f, 440.0f, 3520.0f};
    static float buf[BUF];
    int r, k;
    char what[160];

    check("pulse_pitch: E1 0..1 is the width 0.5 .. 0.05",
          pulse_w_of(0.0f) == 0.5f && fabs((double)pulse_w_of(1.0f) - 0.05) < 1e-6);
    for (r = 0; r < PULSE_NRUNG; r++)
        for (k = 0; k < 3; k++) {
            inst_t in;
            double f, cents;
            inst_init(&in, &PULSE_RUNGS[r], HZ[k], 0.0f, 0.0f, 0.0f, 0.0f, 1.0f);   /* (a square) */
            inst_render(&in, buf, 2048);
            inst_render(&in, buf, BUF);
            f = cross_hz(buf, BUF);
            cents = f > 0.0 ? 1200.0 * log(f / (double)HZ[k]) / log(2.0) : 9999.0;
            snprintf(what, sizeof what, "pulse_pitch: %s at %.0f Hz plays %.3f Hz (%.2f cent)", PULSE_RUNGS[r].name,
                     (double)HZ[k], f, cents);
            check(what, fabs(cents) <= 0.5);
        }
}

/* the mean is taken off analytically (2w - 1), at every width */
static void pulse_dc(void)
{
    static float buf[88200];
    static const float W[3] = {0.5f, 0.25f, 0.05f};
    int r, k, ok = 1;
    char what[200];

    for (r = 0; r < PULSE_NRUNG; r++)
        for (k = 0; k < 3; k++) {
            inst_t in;
            double m, rms, d;
            float e1 = (0.5f - W[k]) / 0.45f;
            inst_init(&in, &PULSE_RUNGS[r], 110.0f, e1, 0.0f, 0.0f, 0.0f, 1.0f);
            inst_render(&in, buf, 4096);
            inst_render(&in, buf, 88200);
            m = mean_of(buf, 88200);
            rms = rms_of(buf, 88200);
            d = rms > 1e-9 ? db_of(fabs(m) / rms) : -200.0;
            if (d > -40.0) {
                printf("    %s width %.2f: mean %.1f dB re RMS (%.4f)\n", PULSE_RUNGS[r].name, (double)W[k], d, m);
                ok = 0;
            }
        }
    snprintf(what, sizeof what, "pulse_dc: widths 0.5, 0.25, 0.05 at 110 Hz: every rung's mean at or under -40 dB re RMS");
    check(what, ok);
}

/* the width stepped every chunk, across the range: finite and under 2 */
static void pulse_bounded(void)
{
    static float buf[8192];
    static const float HZ[6] = {8.18f, 27.5f, 65.4f, 440.0f, 2093.0f, 4186.0f};
    int r, h, b, ok = 1, finite = 1;
    float pk = 0.0f;
    char what[160];

    for (r = 0; r < PULSE_NRUNG; r++)
        for (h = 0; h < 6; h++) {
            inst_t in;
            float p;
            inst_init(&in, &PULSE_RUNGS[r], HZ[h], 0.0f, 0.0f, 0.0f, 0.0f, 1.0f);
            for (b = 0; b < 2 * 44100 / 8192; b++) {
                in.e[0] = (float)(b % 10) / 9.0f;         /* 0.5 square .. 0.05 narrow, a chunk at a time */
                inst_render(&in, buf, 8192);
                finite = finite && all_finite(buf, 8192);
                p = peak_of(buf, 8192);
                if (p > pk)
                    pk = p;
                if (p > 2.0f)
                    ok = 0;
            }
        }
    snprintf(what, sizeof what, "pulse_bounded: 8.18..4186 Hz, the width stepped to 0.05 every chunk: finite, peak %.4f", (double)pk);
    check(what, ok && finite);
}

static void pulse_rungs_agree(void)
{
    static float a[BUF], b[BUF];
    int r;
    char what[200];

    inst_t ia, ib;
    double d, s;
    int i;
    inst_init(&ia, &PULSE_RUNGS[PULSE_REF], 440.0f, 0.6f, 0.0f, 0.0f, 0.0f, 1.0f);
    inst_init(&ib, &PULSE_RUNGS[PULSE_INT], 440.0f, 0.6f, 0.0f, 0.0f, 0.0f, 1.0f);
    inst_render(&ia, a, BUF);
    inst_render(&ib, b, BUF);
    for (s = 0.0, d = 0.0, i = 0; i < BUF; i++) {
        double e = (double)a[i] - (double)b[i];
        d += e * e;
        s += (double)a[i] * (double)a[i];
    }
    snprintf(what, sizeof what, "pulse_rungs_agree: pulse/ref vs pulse/int: %.1f dB RMS apart", db_of(sqrt(d / s)));
    check(what, 1);                                  /* (a measure, not a gate) */
    for (r = 0; r < PULSE_NRUNG; r++) {
        snprintf(what, sizeof what, "pulse_rungs_agree: %s's state is %d bytes of a spike's %d", PULSE_RUNGS[r].name,
                 (int)sizeof(pulse_t), SPIKE_STATE);
        check(what, (int)sizeof(pulse_t) <= SPIKE_STATE);
    }
}

/* a retrigger keeps the phase running: a reset would be an edge with no residual (a click on every mono note) */
static void pulse_retrigger(void)
{
    static float a[BUF], b[BUF];
    int r, i;
    char what[200];

    for (r = 0; r < PULSE_NRUNG; r++) {
        inst_t ia, ib;
        double d = 0.0;
        inst_init(&ia, &PULSE_RUNGS[r], 440.0f, 0.4f, 0.0f, 0.0f, 0.0f, 1.0f);
        ib = ia;
        inst_render(&ia, a, 1000);
        inst_render(&ib, b, 1000);
        ib.sp->note(ib.z, 1.0f);
        inst_render(&ia, a, BUF);
        inst_render(&ib, b, BUF);
        for (i = 0; i < BUF; i++)
            d += fabs((double)a[i] - (double)b[i]);
        snprintf(what, sizeof what, "pulse_retrigger: %s runs on through a note (difference %.3g)", PULSE_RUNGS[r].name, d);
        check(what, d == 0.0);
    }
}

/* ------------------------------------------------------------- the CLI --- */
static const spike_t *by_name(const char *name)
{
    int r;
    for (r = 0; r < PM_NRUNG; r++)
        if (!strcmp(name, PM_RUNGS[r].name))
            return &PM_RUNGS[r];
    for (r = 0; r < PULSE_NRUNG; r++)
        if (!strcmp(name, PULSE_RUNGS[r].name))
            return &PULSE_RUNGS[r];
    return 0;
}

/* a tone for the alias script: 16,384 samples after one settling chunk, E1..E3 as 0..1 */
static int tone(const char *rung, const char *hz, const char *e1, const char *e2, const char *e3, const char *out,
                int caps)
{
    static float buf[BUF];
    const spike_t *sp = by_name(rung);
    inst_t in;
    FILE *f;
    if (!sp) {
        fprintf(stderr, "spike_test: unknown rung %s\n", rung);
        return 2;
    }
    pm_caps_on(caps);
    inst_init(&in, sp, (float)atof(hz), (float)atof(e1), (float)atof(e2), (float)atof(e3), 0.0f, 1.0f);
    inst_render(&in, buf, NC);
    inst_render(&in, buf, BUF);
    printf("%s hz %.2f ratio %.3g index %.4f turns\n", sp->name, (double)in.hz,
           (double)pm_ratio_of((float)atof(e2)), (double)PM_I(&in));
    f = fopen(out, "wb");
    if (!f) {
        fprintf(stderr, "spike_test: cannot write %s\n", out);
        return 1;
    }
    fwrite(buf, sizeof(float), BUF, f);
    fclose(f);
    return 0;
}

/* the pad's stack, laid out as a climb and its jumps, against an oscillator a sample: the phases to the bit, the samples to a
 * float's rounding, with the width and the pitch moving a chunk and the runs cut anywhere. A jump a sample off would show as
 * its whole height (0.1 at least): half the cases have steps and phases that meet a turn's end or the width exactly */
static uint32_t rnd_seed = 1u;
static uint32_t rnd(uint32_t n)                 /* 0 .. n - 1 */
{
    rnd_seed = rnd_seed * 1664525u + 1013904223u;
    return (rnd_seed >> 8) % n;
}
static void pulse_stack_sums(void)
{
    static pulse_pad_t g;
    double worst = 0.0;
    int c, ch, i, j, at, m, phases = 1;
    char what[160];
    for (c = 0; c < 4000; c++) {
        float ex[8] = {0};
        const int exact = c & 1;
        float hz = 8.0f * (float)(1u << rnd(11u));
        hz *= 1.0f + (float)rnd(256u) / 256.0f;
        ex[2] = (float)rnd(7u);
        ex[4] = (float)rnd((uint32_t)PULSE_IV_N);
        ex[5] = (float)rnd((uint32_t)PULSE_IV_NOISE);
        ex[7] = c % 16 < 12 ? (float)rnd(128u) : c % 32 < 16 ? 127.0f : 0.0f;
        memset(&g, 0, sizeof g);
        for (ch = 0; ch < 8; ch++) {
            float e[4] = {0}, x[NC + 4];
            e[0] = (float)rnd(256u) / 255.0f;
            e[1] = (float)rnd(256u) / 255.0f;
            pulse_pad_ctl(&g, e, ex, hz);
            if (exact) {
                g.z.wi = (1u + rnd(7u)) << 28;
                for (i = 0; i < PULSE_NOSC; i++) {
                    if (c & 2) {                 /* (whole steps to the turn's end: a power of two's) */
                        g.inc[i] = 1u << (20u + rnd(11u));
                        g.p[i] &= ~(g.inc[i] - 1u);
                    } else {                     /* (any other's, to this turn's end or the one after it: an odd
                                                  * one, or one just past a whole part of a turn) */
                        g.inc[i] = rnd(2u) ? (1u << 26) + 128u * rnd(1u << 23) + 1u : 0xFFFFFFFFu / (3u + rnd(60u)) + 1u;
                        g.p[i] = ~(g.inc[i] * (rnd(8u) + 1u) - (rnd(2u) ? 0xFFFFFFFFu % g.inc[i] + 1u : 0u));
                    }
                }
                g.z.ph.i.p = g.p[0];
            }
            for (at = 0; at < NC; at += m) {
                uint32_t p[PULSE_NOSC];
                m = rnd(2u) ? NC - at : 1 + (int)(rnd((uint32_t)(NC - at)));
                memcpy(p, g.p, sizeof p);
                p[0] = g.z.ph.i.p;
                pulse_pad_run(&g, x, m);
                if (g.plain)
                    continue;
                for (j = 0; j < m; j++) {
                    double y = 0.0;
                    for (i = 0; i < g.k; i++) {
                        const pulse_lv_t *l = pulse_lv_of(&g, g.o[i]);
                        uint32_t *q = &p[g.o[i]];
                        y += (double)(*q < g.z.wi ? l->hi : l->lo) + (double)l->as * (double)(int32_t)(*q ^ 0x80000000u);
                        *q += g.inc[g.o[i]];
                    }
                    y = fabs(y - (double)x[j]);
                    worst = y > worst ? y : worst;
                }
                for (i = 0; i < g.k; i++)
                    phases &= p[g.o[i]] == g.p[g.o[i]];
                phases &= g.p[0] == g.z.ph.i.p;
            }
            hz *= 1.0f + (float)((int)(rnd(17u)) - 8) / 256.0f;
        }
    }
    snprintf(what, sizeof what, "pulse_stack: 1..9 oscillators, any width, saw, pitch and cut: %.2g off an oscillator a sample",
             worst);
    check(what, worst < 5e-5 && phases);
}

int main(int argc, char **argv)
{
    int i, lon = 0, caps = 1;

    if (argc > 1 && !strcmp(argv[1], "--tone")) {
        if (argc < 8) {
            fprintf(stderr, "spike_test: --tone RUNG HZ E1 E2 E3 OUT.f32 [--nocaps]\n");
            return 2;
        }
        for (i = 8; i < argc; i++)
            if (!strcmp(argv[i], "--nocaps"))
                caps = 0;
        return tone(argv[2], argv[3], argv[4], argv[5], argv[6], argv[7], caps);
    }
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--long"))
            lon = 1;
        else {
            fprintf(stderr, "spike_test: unknown argument %s\n", argv[i]);
            return 2;
        }
    }

    pm_size();
    pm_pitch();
    pm_ratio_table();
    pm_fall();
    pm_onset();
    pm_bounded();
    pm_dc();
    pm_dc_table();
    pm_rungs_agree();
    if (lon)
        pm_long_note(-1);
    else {
        pm_long_note(PM_REF);
        pm_long_note(PM_INT);
    }
    pulse_pitch();
    pulse_dc();
    pulse_bounded();
    pulse_rungs_agree();
    pulse_retrigger();
    pulse_stack_sums();

    printf("%s\n", bad ? "SPIKE TESTS FAILED" : "all spike tests passed");
    return bad != 0;
}
