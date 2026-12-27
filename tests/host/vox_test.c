/* SPDX-License-Identifier: MPL-2.0 */
/* VOX's kernel (app/dsp/vox.c) on the host: the twin's steady cases (tests/fixtures/vox_ref.json, from
 * tools/vox_fixtures.py: u o a e i x MIDI 45 57 69 81 x BODY 0 64 127, VIBRATO and HUMAN 0, AIR 0 and air 64 on "a",
 * velocity 100, the swell and velocity's EFFORT lift on), each case's first twenty harmonics down to -40 dBc within
 * 0.5 dB and its 0.5 s RMS within 0.2 dB; the causal gestures against the twin's chunk_trace traces: the pitch and
 * formants a chunk (test_causal), a re-strike's pitch trace and click-free continued audio (test_restrike), the release
 * droop (test_droop), the swell (test_swell), velocity's EFFORT lift (test_velocity), the knobs' glide (VOWEL, BODY,
 * EFFORT) and their fast-motion click ratios with locks, LFO and a 30 ms mod envelope (test_glide_knobs), the dense
 * overlapping legato dips (test_legato_dense), and AIR switched on and off mid-note with the always-running level
 * tracker (test_air_toggle);
 * the ends (MIDI 0 and 127 with a +12 bend, and a glide from 20 Hz to 4 kHz) finite, under +6 dBFS, every formant
 * under 9,922 Hz and the table's read inside its bytes; the note kinds (a legato note keeps the state and the draws;
 * a re-strike keeps the audio, filter, phase, table and knob-glide state while restarting the draws and gestures);
 * a held note at 110, 440 and 1,000 Hz, AIR off and on, finite,
 * sounding and inside its bound; a call split anywhere (odd m included, the x2's owed frame carried) giving the same
 * samples bit for bit as whole chunks; AIR 0 running no breath (the noise loop's state untouched while the tracker
 * runs); the glottal table is the generated region's, read through instr_vox() over tests/host/res_fixture.h's payload
 * (build/gen/instr_res.bin, build/gen/fm1_res.h), its bytes equal the compiled reference (build/gen/vox_glot_ref.h),
 * both render the same samples, and a null base renders silence. With arguments it renders a held note instead, as
 * 44.1 kHz float32 frames (the images' measurement):
 *   build/host/vox_test HZ AIRBYTE SECONDS OUT.f32 [steady]     (steady: VIBRATO and HUMAN 0) */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "vox.h"
#include "vox_tab.h"                     /* build/gen: VOX_GLOT_BYTES, the level index and the tables the kernel reads */
#include "vox_glot_ref.h"                /* build/gen: the glottal table compiled, host-only (gen_vox.py --c-table) */
#include "instruments.h"                 /* instr_vox: the region's glottal entry, in place */
#include "res_fixture.h"                 /* plat_res over the region's payload (build/gen/instr_res.bin) */
#include "vox_ref.h"                     /* build/host: the twin's steady cases (tests/host/vox_ref_c.py) */

#define CH VOX_CHUNK
#define VOX_SR 22050.0
static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

static void knobs(float *kn, float air)          /* the bytes, 0..127 */
{
    kn[VOX_VOWEL_K] = 64.0f;
    kn[VOX_BODY_K] = 64.0f;
    kn[VOX_EFFORT_K] = 64.0f;
    kn[VOX_VIB_K] = 64.0f;
    kn[VOX_AIR_K] = air;
    kn[VOX_HUMAN_K] = 64.0f;
    kn[VOX_SOFT_K] = kn[VOX_CLOSE_K] = 0.0f;
}

/* n frames, a chunk at every 64-frame boundary, each chunk's frames in calls of the lengths cut[] cycles through */
static void render_kn(float *out, int n, float hz, const float *kn, const int16_t *glot, const int *cut, int ncut)
{
    vox_t z;
    int i = 0, c = 0;
    vox_note(&z, VOX_REF_SEED, VOX_FRESH, VOX_REF_VEL);
    while (i < n) {
        int left = n - i < CH ? n - i : CH;
        vox_chunk(&z, glot, kn, hz);
        while (left > 0) {
            int m = cut ? cut[c++ % ncut] : left;
            m = m < left ? m : left;
            vox_run(&z, out + i, m);
            i += m;
            left -= m;
        }
    }
}
static int steady;                      /* (a render's VIBRATO and HUMAN at 0: one pitch, for the images' measurement) */
static void render(float *out, int n, float hz, float air, const int16_t *glot, const int *cut, int ncut)
{
    float kn[VOX_NK];
    knobs(kn, air);
    if (steady)
        kn[VOX_VIB_K] = kn[VOX_HUMAN_K] = 0.0f;
    render_kn(out, n, hz, kn, glot, cut, ncut);
}

/* one resonator's formant from its coefficients (vox.c: c1 = 2 r cos 2 pi f / SR, c2 = -r^2): -1 if not finite
 * and in range */
static float formant_hz(float c1, float c2)
{
    double r2 = -(double)c2, r, cs, turns;
    if (!(r2 > 0.0) || r2 >= 1.0)
        return -1.0f;
    r = sqrt(r2);
    cs = (double)c1 / (2.0 * r);
    if (!(cs >= -1.0 && cs <= 1.0))
        return -1.0f;
    turns = acos(cs) / (2.0 * 3.141592653589793);
    return (float)(turns * VOX_SR);
}

/* the twin's steady cases: harmonics 1..20 (dB relative to the strongest, those down to -40 dBc within 0.5 dB) and
 * the 0.5 s RMS (within 0.2 dB) */
static void steady_cases(const int16_t *glot)
{
    enum { NF = (int)(VOX_REF_SECS * 44100.0f) };
    static float y[NF + CH];
    static double w[NF];
    const int a0 = (int)(VOX_REF_T0 * 44100.0f), b0 = (int)(VOX_REF_T1 * 44100.0f), wn = b0 - a0;
    double worst_h = 0.0, worst_r = 0.0;
    int c, k, i, bad_h = 0, bad_r = 0;
    float kn[VOX_NK];
    for (i = 0; i < wn; i++)
        w[i] = 0.5 - 0.5 * cos(2.0 * 3.141592653589793 * (double)i / (double)(wn - 1));
    for (c = 0; c < VOX_REF_N; c++) {
        const vox_ref_case_t *cs = &VOX_REF[c];
        double ss = 0.0, rms_db, top = 0.0, amp[VOX_REF_NHARM], db[VOX_REF_NHARM], wsum = 0.0;
        double hz = 440.0 * pow(2.0, ((double)cs->midi - 69.0) / 12.0);
        int fin = 1;
        knobs(kn, (float)cs->air);
        kn[VOX_VOWEL_K] = (float)cs->vowel;
        kn[VOX_BODY_K] = (float)cs->body;
        kn[VOX_SOFT_K] = (float)cs->soft;
        kn[VOX_CLOSE_K] = (float)cs->close;
        kn[VOX_VIB_K] = 0.0f;
        kn[VOX_HUMAN_K] = 0.0f;
        render_kn(y, NF, (float)hz, kn, glot, 0, 0);
        for (i = 0; i < NF; i++)
            fin &= (y[i] == y[i] && fabsf(y[i]) < 4.0f);
        for (i = a0; i < b0; i++)
            ss += (double)y[i] * (double)y[i];
        rms_db = 10.0 * log10(ss / (double)wn + 1e-30);
        if (fabs(rms_db - (double)cs->rms_db) > 0.2)
            bad_r++;
        if (fabs(rms_db - (double)cs->rms_db) > worst_r)
            worst_r = fabs(rms_db - (double)cs->rms_db);
        for (i = 0; i < wn; i++)
            wsum += w[i];
        for (k = 1; k <= VOX_REF_NHARM; k++) {
            const double d = 2.0 * 3.141592653589793 * (double)k * (double)cs->f0 / 44100.0;
            const double cd = cos(d), sd = sin(d);
            double ph0 = 2.0 * 3.141592653589793 * (double)k * (double)cs->f0 * ((double)a0 / 44100.0);
            double cc = cos(ph0), sc = sin(ph0), re = 0.0, im = 0.0;
            for (i = 0; i < wn; i++) {
                const double v = w[i] * (double)y[a0 + i];
                double nc;
                re += v * cc;
                im -= v * sc;
                nc = cc * cd - sc * sd;
                sc = sc * cd + cc * sd;
                cc = nc;
            }
            amp[k - 1] = 2.0 * sqrt(re * re + im * im) / wsum;
            if (amp[k - 1] > top)
                top = amp[k - 1];
        }
        for (k = 0; k < VOX_REF_NHARM; k++) {
            db[k] = 20.0 * log10(amp[k] / (top > 0.0 ? top : 1e-30) + 1e-30);
            if ((double)cs->harm_db[k] >= (double)VOX_REF_FLOOR) {
                const double e = fabs(db[k] - (double)cs->harm_db[k]);
                if (e > worst_h)
                    worst_h = e;
                if (e > 0.5)
                    bad_h++;
            }
        }
        CHECK(fin, "steady case %d (vowel %d body %d air %d soft %d close %d midi %d): non-finite or past the bound",
              c, cs->vowel, cs->body, cs->air, cs->soft, cs->close, cs->midi);
    }
    printf("vox_ref: %d steady cases: %d harmonic(s) past 0.5 dB (worst %.3f dB); %d RMS past 0.2 dB (worst %.3f dB)\n",
           VOX_REF_N, bad_h, worst_h, bad_r, worst_r);
    CHECK(bad_h == 0, "vox_ref: %d of %d steady cases' harmonics are past 0.5 dB (worst %.3f dB)", bad_h, VOX_REF_N,
          worst_h);
    CHECK(bad_r == 0, "vox_ref: %d of %d steady cases' RMS is past 0.2 dB (worst %.3f dB)", bad_r, VOX_REF_N, worst_r);
}

/* the table's read is inside its bytes: the level's last sample plus its interpolation guard read (vox.c reads
 * ta[ia + 1], ia <= na - 1, so the guard is at offset oa + na) strictly inside the table */
static int table_ok(const vox_t *z, const int16_t *glot)
{
    const long half = (long)(VOX_GLOT_BYTES / 2u);
    const long na = 1l << (32 - (int)z->sa), nb = 1l << (32 - (int)z->sb);
    const long oa = (long)(z->ta - glot), ob = (long)(z->tb - glot);
    return z->ta >= glot && z->tb >= glot && oa >= 0 && ob >= 0 && oa + na < half && ob + nb < half &&
           z->xw >= 0 && z->xw <= 32768;
}
static int formants_ok(const vox_t *z)
{
    int k, ok = 1;
    for (k = 0; k < 3; k++) {
        const float f = formant_hz(z->p.c1[k], z->p.c2[k]);
        ok &= f >= 0.0f && f < 9922.0f && z->p.g[k] == z->p.g[k];
    }
    return ok;
}

/* Review focus 1: MIDI 0 and 127, with and without a +12 bin, and a glide from 20 Hz to 4,000 Hz: finite, under
 * +6 dBFS, every formant under 9,922 Hz, and the level index clamped and inside the table */
static void extremes(const int16_t *glot)
{
    static float out[22080];
    static const struct { const char *name; double midi; } C[4] = {
        {"MIDI 0", 0.0}, {"MIDI 0 +12", 12.0}, {"MIDI 127", 127.0}, {"MIDI 127 +12", 139.0}};
    float kn[VOX_NK];
    int c, ci, i;
    knobs(kn, 0.0f);
    for (c = 0; c < 4; c++) {
        vox_t z;
        const double hz = 440.0 * pow(2.0, (C[c].midi - 69.0) / 12.0);
        const int nch = (int)((22050 + CH - 1) / CH);
        int ok = 1, tbl = 1, frm = 1;
        float pk = 0.0f;
        vox_note(&z, 77u, VOX_FRESH, 100);
        for (ci = 0; ci < nch; ci++) {
            const int m = 22050 - ci * CH < CH ? 22050 - ci * CH : CH;
            vox_chunk(&z, glot, kn, (float)hz);
            tbl &= table_ok(&z, glot);
            frm &= formants_ok(&z);
            vox_run(&z, out + ci * CH, m);
            for (i = 0; i < m; i++) {
                const float v = fabsf(out[ci * CH + i]);
                ok &= v == v && v < 1.995f;                 /* under +6 dBFS */
                if (v > pk)
                    pk = v;
            }
        }
        CHECK(ok && tbl && frm, "%s (%.2f Hz): finite %d, peak %.3f (under +6 dBFS), table %d, formants < 9,922 Hz %d",
              C[c].name, hz, ok, (double)pk, tbl, frm);
        if (c == 0)                                     /* (8.2 Hz, under the clamp: level 0, crossfade 0) */
            CHECK(z.xw == 0, "MIDI 0: xw %d at the low clamp", (int)z.xw);
        if (c == 3)                                     /* (25 kHz: the 8 kHz clamp, the top level, xw 32768) */
            CHECK(z.xw == 32768, "MIDI 127 +12: xw %d at the high clamp", (int)z.xw);
    }
    {   /* the glide: 20 Hz to 4 kHz over 1 s, chunk by chunk */
        vox_t z;
        int nch = (22050 + CH - 1) / CH, ok = 1, tbl = 1, frm = 1;
        float pk = 0.0f;
        vox_note(&z, 78u, VOX_FRESH, 100);
        for (ci = 0; ci < nch; ci++) {
            const double hz = 20.0 * pow(200.0, (double)ci / (double)(nch - 1));
            vox_chunk(&z, glot, kn, (float)hz);
            tbl &= table_ok(&z, glot);
            frm &= formants_ok(&z);
            vox_run(&z, out + ci * CH, CH);
            for (i = 0; i < CH; i++) {
                const float v = fabsf(out[ci * CH + i]);
                ok &= v == v && v < 1.995f;
                if (v > pk)
                    pk = v;
            }
        }
        CHECK(ok && tbl && frm, "glide 20 Hz .. 4 kHz: finite %d, peak %.3f (under +6 dBFS), table %d, formants < 9,922 "
              "Hz %d", ok, (double)pk, tbl, frm);
    }
}

/* the note kinds at the kernel: a legato note keeps the state, the draws and the vibrato; a re-strike keeps the audio,
 * filter, phase, table and knob-glide state while restarting the draws and gestures */
static void kinds(const int16_t *glot)
{
    vox_t a, b, c;
    float kn[VOX_NK], out[CH];
    int i, dip_ok, kept = 1;
    knobs(kn, 64.0f);
    kn[VOX_VIB_K] = 64.0f;
    kn[VOX_HUMAN_K] = 64.0f;
    vox_note(&a, 99u, VOX_FRESH, 100);
    for (i = 0; i < 4; i++) {
        vox_chunk(&a, glot, kn, 330.0f);
        vox_run(&a, out, CH);
    }
    b = a;
    vox_note(&a, 7u, VOX_LEGATO, 77);
    CHECK(a.m.crng == b.m.crng && a.nrng == b.nrng && a.m.t == b.m.t && a.m.vph == b.m.vph && a.m.vdl == b.m.vdl && a.m.vfd == b.m.vfd &&
          a.m.vdr == b.m.vdr && a.m.ddr == b.m.ddr && a.m.jit == b.m.jit && a.m.wan == b.m.wan && a.m.shim == b.m.shim &&
          a.y1[0] == b.y1[0] && a.tz == b.tz && a.last == b.last && a.half == b.half && a.f.vel == 77,
          "a legato note reseeded or restarted the state (crng %u->%u, t %g->%g, vel %u)", b.m.crng, a.m.crng, (double)b.m.t,
          (double)a.m.t, (unsigned)a.f.vel);
    /* dirty the gesture fields so the re-strike's reset is proved, then compare the kept state against b */
    a.rel = 1;
    a.m.relt = 0.5f;
    a.m.jit = a.m.wan = a.m.shim = a.m.vdr = a.m.ddr = 0.5f;
    a.m.fw[0] = a.m.fw[1] = a.m.fw[2] = 0.5f;
    vox_note(&a, 7u, VOX_RESTRIKE, 88);
    vox_note(&c, 7u, VOX_FRESH, 100);
    dip_ok = a.dlive == 0 && a.dnext == 0;               /* (no change active: the grid is not read) */
    CHECK(a.m.crng == c.m.crng && a.nrng == c.nrng && a.m.t == 0.0f && a.m.vph == c.m.vph && a.m.vdl == c.m.vdl && a.m.vfd == c.m.vfd &&
          a.sc == c.sc && a.sd == c.sd && a.f.vel == 88,
          "a re-strike did not reseed the draws and restart the gestures as a fresh note does (crng %u vs %u)", a.m.crng,
          c.m.crng);
    CHECK(a.m.jit == 0.0f && a.m.wan == 0.0f && a.m.shim == 0.0f && a.m.vdr == 0.0f && a.m.ddr == 0.0f && a.m.fw[0] == 0.0f &&
              a.m.fw[1] == 0.0f && a.m.fw[2] == 0.0f && a.m.relt == 0.0f && a.rel == 0 && a.dhead == 0 && a.dphase == 0 &&
              dip_ok,
          "a re-strike kept a gesture or dip state (rel %u relt %g jit %g dhead %u dphase %u dip %d)",
          (unsigned)a.rel, (double)a.m.relt, (double)a.m.jit, (unsigned)a.dhead, (unsigned)a.dphase, dip_ok);
    kept = a.ph == b.ph && a.inc == b.inc && a.ta == b.ta && a.tb == b.tb && a.sa == b.sa && a.sb == b.sb &&
           a.xw == b.xw && a.gsrc == b.gsrc && a.f.tc == b.f.tc && a.tz == b.tz && a.last == b.last && a.half == b.half &&
           a.trk == b.trk && a.acc == b.acc && a.nacc == b.nacc && a.hx == b.hx && a.hy == b.hy && a.l1 == b.l1 &&
           a.l2 == b.l2 && a.f.ev == b.f.ev && a.f.eb == b.f.eb && a.f.ee == b.f.ee && a.kinit == 1 && a.kinit == b.kinit;
    for (i = 0; i < 3; i++)
        kept = kept && a.p.g[i] == b.p.g[i] && a.p.c1[i] == b.p.c1[i] && a.p.c2[i] == b.p.c2[i] && a.y1[i] == b.y1[i] &&
               a.y2[i] == b.y2[i];
    CHECK(kept, "a re-strike did not keep the audio, filter, phase, table and knob-glide state");
}


/* a MIDI note's frequency as the twin's control pass makes it (the C passes the float to vox_chunk) */
static double midi_hz(int midi) { return 440.0 * pow(2.0, ((double)midi - 69.0) / 12.0); }

/* the pitch a vox_t's phase increment makes, in MIDI cents (A4 = 6900; the twin's chunk_trace cents) */
static double pitch_cents(uint32_t inc)
{
    const double f0 = (double)inc * VOX_SR / 4294967296.0;
    return 1200.0 * log2(f0) + 6900.0 - 1200.0 * log2(440.0);
}

/* the Hann-windowed amplitude of a sinusoid at f over [t0, t1) (tools/vox_fixtures.py's sine_amp) */
static double hann_amp(const float *y, double f, double t0, double t1)
{
    const int a = (int)(t0 * 44100.0), b = (int)(t1 * 44100.0);
    const double pi = 3.14159265358979323846;
    double re = 0.0, im = 0.0, ws = 0.0;
    int i;
    for (i = a; i < b; i++) {
        const double w = 0.5 - 0.5 * cos(2.0 * pi * (double)(i - a) / (double)(b - a - 1));
        const double ph = 2.0 * pi * f * ((double)i / 44100.0);
        ws += w;
        re += w * (double)y[i] * cos(ph);
        im -= w * (double)y[i] * sin(ph);
    }
    return 2.0 * sqrt(re * re + im * im) / ws;
}

/* nframes of a fresh note at 44,100 Hz, one vox_chunk at every 64-frame boundary (the last partial) */
static void render_full(float *out, int nframes, float hz, const float *kn, const int16_t *glot, uint32_t seed, int vel)
{
    vox_t z;
    int i = 0;
    vox_note(&z, seed, VOX_FRESH, vel);
    while (i < nframes) {
        const int m = nframes - i < CH ? nframes - i : CH;
        vox_chunk(&z, glot, kn, hz);
        vox_run(&z, out + i, m);
        i += m;
    }
}

/* the largest second difference against its local RMS over parity's exact 23.22 ms window (1,024 output frames at
 * 44,100 Hz, derived from the sample rate): both sums are divided by the full window and only frames whose
 * second-difference and sounding windows have full support are evaluated (a hard-ended render's incomplete edge
 * windows are excluded rather than truncating the denominator); -1 if a sample is not finite, the input is silent,
 * shorter than one full window or has no sounding frame, so an unmeasurable input never passes the bound */
static double click_ratio(const float *x, int n)
{
    const int W = (int)round(0.02322 * 44100.0), m = n - 2;
    static double d2[24000], xx[24000];
    const int i0 = W / 2, i1 = m - 1 - (W - 1) / 2;
    double mx = 0.0, ratio = 0.0;
    int i, j, sounding = 0;
    if (n <= 2 || n > (int)(sizeof xx / sizeof xx[0]) || i0 > i1)
        return -1.0;
    for (i = 0; i < n; i++) {
        if (!(x[i] == x[i]) || !(x[i] > -1e30f && x[i] < 1e30f))
            return -1.0;
        xx[i] = (double)x[i] * (double)x[i];
        if (xx[i] > mx)
            mx = xx[i];
    }
    if (!(mx > 0.0))
        return -1.0;
    for (i = 0; i < m; i++) {
        const double d = (double)x[i + 2] - 2.0 * (double)x[i + 1] + (double)x[i];
        d2[i] = d * d;
    }
    for (i = i0; i <= i1; i++) {
        double loc = 0.0, snd = 0.0;
        for (j = i - W / 2; j <= i + (W - 1) / 2; j++)
            loc += d2[j];
        loc = sqrt(loc / (double)W) + 1e-9;
        for (j = i + 1 - W / 2; j <= i + 1 + (W - 1) / 2; j++)
            snd += xx[j];
        snd /= (double)W;
        if (snd > 1e-4 * mx) {
            const double r = fabs((double)x[i + 2] - 2.0 * (double)x[i + 1] + (double)x[i]) / loc;
            sounding++;
            if (!(r == r))
                return -1.0;
            if (r > ratio)
                ratio = r;
        }
    }
    if (sounding == 0)
        return -1.0;
    return ratio;
}

static int double_cmp(const void *a, const void *b)
{
    const double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

/* the twin's causal trace of a fresh note with vibrato and HUMAN on: the pitch in cents and F1..F3 a chunk */
static void test_causal(const int16_t *glot)
{
    vox_t z;
    float kn[VOX_NK], buf[CH];
    double worst_c = 0.0, worst_f = 0.0;
    int c, k, bad_c = 0, bad_f = 0;
    memcpy(kn, VOX_CAUSAL_KNOBS, sizeof kn);
    vox_note(&z, VOX_CAUSAL_SEED, VOX_FRESH, VOX_CAUSAL_VEL);
    for (c = 0; c < VOX_CAUSAL_N; c++) {
        const float *wf[3] = {VOX_CAUSAL_F1, VOX_CAUSAL_F2, VOX_CAUSAL_F3};
        double e;
        vox_chunk(&z, glot, kn, (float)midi_hz(VOX_CAUSAL_MIDI));
        vox_run(&z, buf, CH);
        e = fabs(pitch_cents(z.inc) - (double)VOX_CAUSAL_CENTS[c]);
        if (e > worst_c)
            worst_c = e;
        if (!(e <= 0.5))
            bad_c++;
        for (k = 0; k < 3; k++) {
            const double ef = fabs((double)formant_hz(z.p.c1[k], z.p.c2[k]) - (double)wf[k][c]);
            if (ef > worst_f)
                worst_f = ef;
            if (!(ef <= 0.2))
                bad_f++;
        }
    }
    printf("vox_causal: %d chunks: pitch worst %.3f cents, F1..F3 worst %.3f Hz\n", VOX_CAUSAL_N, worst_c,
           worst_f);
    CHECK(bad_c == 0, "vox_causal: %d pitch chunks past 0.5 cents (worst %.3f)", bad_c, worst_c);
    CHECK(bad_f == 0, "vox_causal: %d formant chunks past 0.2 Hz (worst %.3f)", bad_f, worst_f);
}

/* a dense legato run (a change every 43 chunks, 20 notes, VIBRATO at full): every overlapping dip contributes as
 * the twin's trace says (15 active at once at the densest point) */
static void test_legato_dense(const int16_t *glot)
{
    vox_t z;
    float kn[VOX_NK], buf[CH];
    double worst = 0.0;
    int c, bad = 0, midi = VOX_LEGATO_DENSE_MIDI0;
    memcpy(kn, VOX_LEGATO_DENSE_KNOBS, sizeof kn);
    vox_note(&z, VOX_LEGATO_DENSE_SEED, VOX_FRESH, VOX_LEGATO_DENSE_VEL);
    for (c = 0; c < VOX_LEGATO_DENSE_N; c++) {
        if (c > 0 && c % VOX_LEGATO_DENSE_STEP == 0) {
            const int k = c / VOX_LEGATO_DENSE_STEP;
            if (k < VOX_LEGATO_DENSE_NLEG) {
                midi = (k & 1) ? VOX_LEGATO_DENSE_MIDI1 : VOX_LEGATO_DENSE_MIDI0;
                vox_note(&z, 0u, VOX_LEGATO, VOX_LEGATO_DENSE_VEL);
            }
        }
        vox_chunk(&z, glot, kn, (float)midi_hz(midi));
        vox_run(&z, buf, CH);
        {
            const double e = fabs(pitch_cents(z.inc) - (double)VOX_LEGATO_DENSE_CENTS[c]);
            if (e > worst)
                worst = e;
            if (!(e <= 0.5))
                bad++;
        }
    }
    printf("vox_legato_dense: %d chunks, %d legato changes: pitch worst %.3f cents\n", VOX_LEGATO_DENSE_N,
           VOX_LEGATO_DENSE_NLEG - 1, worst);
    CHECK(bad == 0, "vox_legato_dense: %d pitch chunks past 0.5 cents (worst %.3f)", bad, worst);
}

/* a re-strike at chunk 300: its pitch trace is the twin's and matches a fresh voice of the re-strike's seed, while its
 * audio continues the old note's filter and phase state without a click */
static void test_restrike(const int16_t *glot)
{
    enum { N = VOX_RESTRIKE_N };
    static float y1[N * CH], y2[VOX_RESTRIKE_N * CH];
    vox_t z, zf;
    float kn[VOX_NK];
    const float f0 = (float)midi_hz(VOX_RESTRIKE_MIDI0), f1 = (float)midi_hz(VOX_RESTRIKE_MIDI1);
    double worst = 0.0, steady = 0.0, event = 0.0, ratio;
    int c, i, bad = 0, pitch_same = 1, same;
    memcpy(kn, VOX_RESTRIKE_KNOBS, sizeof kn);
    vox_note(&z, VOX_RESTRIKE_SEED, VOX_FRESH, VOX_RESTRIKE_VEL);
    vox_note(&zf, VOX_RESTRIKE_SEED1, VOX_FRESH, VOX_RESTRIKE_VEL);
    for (c = 0; c < N; c++) {
        double e;
        if (c == VOX_RESTRIKE_CHUNK)
            vox_note(&z, VOX_RESTRIKE_SEED1, VOX_RESTRIKE, VOX_RESTRIKE_VEL);
        vox_chunk(&z, glot, kn, c < VOX_RESTRIKE_CHUNK ? f0 : f1);
        vox_run(&z, y1 + c * CH, CH);
        e = fabs(pitch_cents(z.inc) - (double)VOX_RESTRIKE_CENTS[c]);
        if (e > worst)
            worst = e;
        if (!(e <= 0.5))
            bad++;
        if (c >= VOX_RESTRIKE_CHUNK) {
            const int j = c - VOX_RESTRIKE_CHUNK;
            vox_chunk(&zf, glot, kn, f1);
            vox_run(&zf, y2 + j * CH, CH);
            if (z.inc != zf.inc)
                pitch_same = 0;
        }
    }
    same = !memcmp(y1 + VOX_RESTRIKE_CHUNK * CH, y2, (size_t)(N - VOX_RESTRIKE_CHUNK) * CH * sizeof(float));
    for (i = (VOX_RESTRIKE_CHUNK - 50) * CH; i < VOX_RESTRIKE_CHUNK * CH; i++) {
        const double d = fabs((double)y1[i] - (double)y1[i - 1]);
        if (d > steady)
            steady = d;
    }
    for (i = VOX_RESTRIKE_CHUNK * CH - 1; i < (VOX_RESTRIKE_CHUNK + 4) * CH; i++) {
        const double d = fabs((double)y1[i] - (double)y1[i - 1]);
        if (d > event)
            event = d;
    }
    ratio = event / steady;
    printf("vox_restrike: pitch worst %.3f cents; post-restrike pitch == fresh voice %d; audio == fresh %d; step "
           "ratio %.3f (event %.4f, steady %.4f)\n", worst, pitch_same, same, ratio, event, steady);
    CHECK(bad == 0, "vox_restrike: %d pitch chunks past 0.5 cents (worst %.3f)", bad, worst);
    CHECK(pitch_same, "vox_restrike: the post-restrike pitch trace differs from a fresh voice with the same seed");
    CHECK(ratio <= 1.5, "vox_restrike: the re-strike steps %.4f across the event, %.3f times the steady %.4f", event,
          ratio, steady);
}

/* the release droop: released at chunk 500 against the held note, 15 cents at HUMAN 64 */
static void test_droop(const int16_t *glot)
{
    vox_t zr, zh;
    float kn[VOX_NK], b1[CH], b2[CH];
    double worst_r = 0.0, worst_h = 0.0, worst_d = 0.0, sum = 0.0;
    int c, bad = 0, nd = 0;
    memcpy(kn, VOX_DROOP_KNOBS, sizeof kn);
    vox_note(&zr, VOX_DROOP_SEED, VOX_FRESH, VOX_DROOP_VEL);
    vox_note(&zh, VOX_DROOP_SEED, VOX_FRESH, VOX_DROOP_VEL);
    for (c = 0; c < VOX_DROOP_N; c++) {
        double cr, ch, er, eh, ed;
        if (c == VOX_DROOP_CHUNK)
            zr.rel = 1;
        vox_chunk(&zr, glot, kn, (float)midi_hz(VOX_DROOP_MIDI));
        vox_chunk(&zh, glot, kn, (float)midi_hz(VOX_DROOP_MIDI));
        vox_run(&zr, b1, CH);
        vox_run(&zh, b2, CH);
        cr = pitch_cents(zr.inc);
        ch = pitch_cents(zh.inc);
        er = fabs(cr - (double)VOX_DROOP_CENTS[c]);
        eh = fabs(ch - (double)VOX_DROOP_HELD_CENTS[c]);
        ed = fabs((cr - ch) - ((double)VOX_DROOP_CENTS[c] - (double)VOX_DROOP_HELD_CENTS[c]));
        if (er > worst_r)
            worst_r = er;
        if (eh > worst_h)
            worst_h = eh;
        if (ed > worst_d)
            worst_d = ed;
        if (!(er <= 0.5) || !(eh <= 0.5) || !(ed <= 0.5))
            bad++;
        if (c > VOX_DROOP_CHUNK + 70) {
            sum += cr - ch;
            nd++;
        }
    }
    {
        const double mean = nd ? sum / (double)nd : 0.0;
        printf("vox_droop: released worst %.3f cents, held worst %.3f, difference worst %.3f; settled %.2f cents\n",
               worst_r, worst_h, worst_d, mean);
        CHECK(bad == 0, "vox_droop: %d chunks past 0.5 cents (released %.3f, held %.3f, droop %.3f)", bad, worst_r,
              worst_h, worst_d);
        CHECK(fabs(mean + 15.0) < 0.5, "vox_droop: settled at %.3f cents, expected -15", mean);
    }
}

/* the swell: a held note's gsrc rises 1.5 dB from the start along the twin's SWELL_RISE curve */
static void test_swell(const int16_t *glot)
{
    static double gs[VOX_SWELL_N];
    vox_t z;
    float kn[VOX_NK], buf[CH];
    double worst = 0.0, rise;
    int c, bad = 0;
    memcpy(kn, VOX_SWELL_KNOBS, sizeof kn);
    vox_note(&z, VOX_SWELL_SEED, VOX_FRESH, VOX_SWELL_VEL);
    for (c = 0; c < VOX_SWELL_N; c++) {
        vox_chunk(&z, glot, kn, (float)midi_hz(VOX_SWELL_MIDI));
        vox_run(&z, buf, CH);
        gs[c] = (double)z.gsrc;
    }
    for (c = 0; c < VOX_SWELL_N; c++) {
        double got, want, e;
        if (!(gs[c] > 0.0 && gs[c] < 1e30) || !(gs[VOX_SWELL_N - 1] > 0.0 && gs[VOX_SWELL_N - 1] < 1e30)) {
            bad++;
            continue;
        }
        got = 20.0 * log10(gs[c] / gs[VOX_SWELL_N - 1]);
        want = 20.0 * log10((double)VOX_SWELL_GAIN[c] / (double)VOX_SWELL_GAIN[VOX_SWELL_N - 1]);
        if (!(got == got) || !(want == want) || !(fabs(got) < 1e30 && fabs(want) < 1e30)) {
            bad++;
            continue;
        }
        e = fabs(got - want);
        if (e > worst)
            worst = e;
        if (!(e <= 0.05))
            bad++;
    }
    if (!(gs[0] > 0.0 && gs[0] < 1e30) || !(gs[VOX_SWELL_N - 1] > 0.0 && gs[VOX_SWELL_N - 1] < 1e30))
        rise = (double)NAN;
    else
        rise = 20.0 * log10(gs[VOX_SWELL_N - 1] / gs[0]);
    printf("vox_swell: swell worst %.4f dB, rise %.3f dB\n", worst, rise);
    CHECK(bad == 0, "vox_swell: %d chunks non-finite/non-positive or past 0.05 dB (worst %.4f)", bad, worst);
    CHECK(rise == rise && fabs(rise - 1.5) < 0.05,
          "vox_swell: the start is %.3f dB under the settled gain, expected 1.5", rise);
}

/* velocity 127 against 64 lifts EFFORT by VOX_VEL_EFFORT (8 of 127): the 16th harmonic through the moved tilt */
static void test_velocity(const int16_t *glot)
{
    enum { NF = 44100 };
    static float y127[NF], y64[NF];
    float kn[VOX_NK];
    double a127, a64, ratio, e127, e64, eratio;
    memcpy(kn, VOX_VELOCITY_KNOBS, sizeof kn);
    render_full(y127, NF, (float)midi_hz(VOX_VELOCITY_MIDI), kn, glot, VOX_VELOCITY_SEED, 127);
    render_full(y64, NF, (float)midi_hz(VOX_VELOCITY_MIDI), kn, glot, VOX_VELOCITY_SEED, 64);
    a127 = hann_amp(y127, VOX_VELOCITY_FREQ, VOX_VELOCITY_T0, VOX_VELOCITY_T1);
    a64 = hann_amp(y64, VOX_VELOCITY_FREQ, VOX_VELOCITY_T0, VOX_VELOCITY_T1);
    ratio = 20.0 * log10(a127 / a64);
    e127 = 20.0 * log10(a127 / VOX_VELOCITY_AMP_127);
    e64 = 20.0 * log10(a64 / VOX_VELOCITY_AMP_64);
    eratio = fabs(ratio - VOX_VELOCITY_RATIO_DB);
    printf("vox_velocity: harmonic %d: 127 %.4f dB, 64 %.4f dB, ratio %.4f dB (twin %.4f)\n", VOX_VELOCITY_HARM, e127,
           e64, ratio, VOX_VELOCITY_RATIO_DB);
    CHECK(fabs(e127) < 0.2 && fabs(e64) < 0.2,
          "vox_velocity: harmonic %d is off the twin (127 %.4f dB, 64 %.4f dB)", VOX_VELOCITY_HARM, e127, e64);
    CHECK(eratio < 0.05, "vox_velocity: velocity's tilt lift is %.4f dB, the twin's %.4f", ratio, VOX_VELOCITY_RATIO_DB);
}

/* one click-ratio run: an otherwise constant voice with one knob following app[0..n-1]; -1 if invalid */
static double glide_click_run(const int16_t *glot, const float *base, int key, const float *app, int n, uint32_t seed,
                              float *y)
{
    vox_t z;
    float kn[VOX_NK];
    int c;
    memcpy(kn, base, sizeof kn);
    vox_note(&z, seed, VOX_FRESH, 100);
    for (c = 0; c < n; c++) {
        kn[key] = app[c];
        vox_chunk(&z, glot, kn, (float)midi_hz(57));
        vox_run(&z, y + c * CH, CH);
    }
    return click_ratio(y, n * CH);
}

/* VOWEL, BODY and EFFORT stepped after chunk 5 move over the chunk-rate glide (the twin's F traces for VOWEL and
 * BODY, the rendered RMS window and tc hold/glide for EFFORT); fast motion - an LFO at full depth on each, a lock
 * every chunk on VOWEL alone, a lock at a 32nd-note rate on VOWEL, BODY and EFFORT, and a 30 ms mod envelope on
 * VOWEL - keeps the second-difference ratio within the plan's 5.7 under parity's exact 23.22 ms metric. */
static void test_glide_knobs(const int16_t *glot)
{
    static double f2[VOX_GLIDE_N], tc[VOX_GLIDE_EFFORT_N];
    static float y[VOX_GLIDE_N * CH], app[VOX_GLIDE_N];
    vox_t z;
    float kn[VOX_NK], buf[CH];
    const float hz = (float)midi_hz(VOX_GLIDE_MIDI);
    double worst = 0.0, worst_b = 0.0, worst_clk = 0.0, rms_db, settled_db;
    int c, k, bad = 0, bad_b = 0, same5 = 1, same5_b = 1;
    memcpy(kn, VOX_GLIDE_KNOBS, sizeof kn);
    vox_note(&z, VOX_GLIDE_SEED, VOX_FRESH, VOX_GLIDE_VEL);
    for (c = 0; c < VOX_GLIDE_N; c++) {
        const float *wf[3] = {VOX_GLIDE_F1, VOX_GLIDE_F2, VOX_GLIDE_F3};
        kn[VOX_VOWEL_K] = c < VOX_GLIDE_STEP ? 0.0f : 127.0f;
        vox_chunk(&z, glot, kn, hz);
        vox_run(&z, buf, CH);
        for (k = 0; k < 3; k++) {
            const double ef = fabs((double)formant_hz(z.p.c1[k], z.p.c2[k]) - (double)wf[k][c]);
            if (ef > worst)
                worst = ef;
            if (!(ef <= 0.2))
                bad++;
        }
        f2[c] = (double)formant_hz(z.p.c1[1], z.p.c2[1]);
    }
    for (c = 1; c < VOX_GLIDE_STEP; c++)
        if (fabs(f2[c] - f2[0]) > 1e-3)
            same5 = 0;
    CHECK(bad == 0, "vox_glide: %d VOWEL formant chunks past 0.2 Hz (worst %.3f)", bad, worst);
    CHECK(same5 && f2[VOX_GLIDE_STEP] > f2[0] + 1.0 && f2[VOX_GLIDE_STEP] < 0.5 * (f2[0] + f2[VOX_GLIDE_N - 1]) &&
              f2[VOX_GLIDE_N - 1] > 1500.0,
          "vox_glide: VOWEL's F2 did not hold then glide (%.1f, %.1f, %.1f)", f2[0], f2[VOX_GLIDE_STEP],
          f2[VOX_GLIDE_N - 1]);
    /* BODY stepped the same way: its formant scale glides, never jumping to the target */
    memcpy(kn, VOX_GLIDE_BODY_KNOBS, sizeof kn);
    vox_note(&z, VOX_GLIDE_BODY_SEED, VOX_FRESH, VOX_GLIDE_BODY_VEL);
    for (c = 0; c < VOX_GLIDE_BODY_N; c++) {
        const float *wf[3] = {VOX_GLIDE_BODY_F1, VOX_GLIDE_BODY_F2, VOX_GLIDE_BODY_F3};
        kn[VOX_BODY_K] = c < VOX_GLIDE_BODY_STEP ? 0.0f : 127.0f;
        vox_chunk(&z, glot, kn, (float)midi_hz(VOX_GLIDE_BODY_MIDI));
        vox_run(&z, buf, CH);
        for (k = 0; k < 3; k++) {
            const double ef = fabs((double)formant_hz(z.p.c1[k], z.p.c2[k]) - (double)wf[k][c]);
            if (ef > worst_b)
                worst_b = ef;
            if (!(ef <= 0.2))
                bad_b++;
        }
        f2[c] = (double)formant_hz(z.p.c1[1], z.p.c2[1]);
    }
    for (c = 1; c < VOX_GLIDE_BODY_STEP; c++)
        if (fabs(f2[c] - f2[0]) > 1e-3)
            same5_b = 0;
    CHECK(bad_b == 0, "vox_glide: %d BODY formant chunks past 0.2 Hz (worst %.3f)", bad_b, worst_b);
    CHECK(same5_b && f2[VOX_GLIDE_BODY_STEP] > f2[0] + 1.0 &&
              f2[VOX_GLIDE_BODY_STEP] < 0.5 * (f2[0] + f2[VOX_GLIDE_BODY_N - 1]) &&
              f2[VOX_GLIDE_BODY_N - 1] > f2[0] + 10.0,
          "vox_glide: BODY's F2 did not hold then glide (%.1f, %.1f, %.1f)", f2[0], f2[VOX_GLIDE_BODY_STEP],
          f2[VOX_GLIDE_BODY_N - 1]);
    /* EFFORT stepped the same way: the tilt coefficient holds then glides monotonically, and the rendered RMS
     * during the glide and after it match the twin's */
    memcpy(kn, VOX_GLIDE_EFFORT_KNOBS, sizeof kn);
    vox_note(&z, VOX_GLIDE_EFFORT_SEED, VOX_FRESH, VOX_GLIDE_EFFORT_VEL);
    for (c = 0; c < VOX_GLIDE_EFFORT_N; c++) {
        kn[VOX_EFFORT_K] = c < VOX_GLIDE_EFFORT_STEP ? 0.0f : 127.0f;
        vox_chunk(&z, glot, kn, (float)midi_hz(VOX_GLIDE_EFFORT_MIDI));
        tc[c] = (double)z.f.tc;
        vox_run(&z, y + c * CH, CH);
    }
    {
        int same_e = 1, mono = 1;
        double r;
        for (c = 1; c < VOX_GLIDE_EFFORT_STEP; c++)
            if (fabs(tc[c] - tc[0]) > 1e-12)
                same_e = 0;
        for (c = VOX_GLIDE_EFFORT_STEP + 1; c < VOX_GLIDE_EFFORT_N; c++)
            if (!(tc[c] >= tc[c - 1] - 1e-9 && tc[c] <= tc[VOX_GLIDE_EFFORT_N - 1] + 1e-9))
                mono = 0;
        CHECK(same_e && tc[VOX_GLIDE_EFFORT_STEP] > tc[0] &&
                  tc[VOX_GLIDE_EFFORT_STEP] < 0.5 * (tc[0] + tc[VOX_GLIDE_EFFORT_N - 1]) &&
                  tc[VOX_GLIDE_EFFORT_N - 1] > tc[0] + 1e-4,
              "vox_glide: EFFORT's tilt did not hold then glide (%.6f, %.6f, %.6f)", tc[0],
              tc[VOX_GLIDE_EFFORT_STEP], tc[VOX_GLIDE_EFFORT_N - 1]);
        CHECK(mono, "vox_glide: EFFORT's tilt did not settle monotonically");
        r = 0.0;
        for (c = VOX_GLIDE_EFFORT_T0 * CH; c < VOX_GLIDE_EFFORT_T1 * CH; c++)
            r += (double)y[c] * (double)y[c];
        rms_db = 20.0 * log10(sqrt(r / (double)((VOX_GLIDE_EFFORT_T1 - VOX_GLIDE_EFFORT_T0) * CH)));
        r = 0.0;
        for (c = VOX_GLIDE_EFFORT_SETTLED_T0 * CH; c < VOX_GLIDE_EFFORT_SETTLED_T1 * CH; c++)
            r += (double)y[c] * (double)y[c];
        settled_db = 20.0 * log10(sqrt(r / (double)((VOX_GLIDE_EFFORT_SETTLED_T1 - VOX_GLIDE_EFFORT_SETTLED_T0) * CH)));
        CHECK(rms_db == rms_db && fabs(rms_db - VOX_GLIDE_EFFORT_RMS_DB) < 0.05,
              "vox_glide: EFFORT's glide RMS %.4f dB, the twin's %.4f", rms_db, VOX_GLIDE_EFFORT_RMS_DB);
        CHECK(settled_db == settled_db && fabs(settled_db - VOX_GLIDE_EFFORT_SETTLED_DB) < 0.05,
              "vox_glide: EFFORT's settled RMS %.4f dB, the twin's %.4f", settled_db, VOX_GLIDE_EFFORT_SETTLED_DB);
    }
    /* fast motion: the LFO at full depth on each knob, a lock every chunk on VOWEL alone, a lock each 32nd note
     * (43 chunks) on VOWEL, BODY and EFFORT, and a 30 ms mod envelope on VOWEL, all within 5.7 at parity's exact
     * metric (full-window denominators, full-support frames) with VOX's own knob glide */
    memcpy(kn, VOX_GLIDE_KNOBS, sizeof kn);
    kn[VOX_BODY_K] = 63.5f;
    kn[VOX_EFFORT_K] = 63.5f;
    kn[VOX_HUMAN_K] = 64.0f;
    kn[VOX_VIB_K] = 64.0f;
    kn[VOX_AIR_K] = 0.0f;
    {
        static const int KEY[8] = {VOX_VOWEL_K, VOX_VOWEL_K, VOX_VOWEL_K, VOX_BODY_K, VOX_EFFORT_K,
                                   VOX_BODY_K, VOX_EFFORT_K, VOX_VOWEL_K};
        static const char *const NAME[8] = {"vowel lfo", "vowel lock/chunk", "vowel lock/43", "body lfo",
                                            "effort lfo", "body lock/43", "effort lock/43", "vowel mod-env 30 ms"};
        static const int PAT[8] = {0, 1, 2, 0, 0, 2, 2, 3};
        static float env30[VOX_GLIDE_N];
        const double sr = 44100.0, sec = 0.030;
        const double ar = 1.0 - exp(-(double)CH / (sec * sr));
        const double dc = exp(-6.9 * (double)CH / (sec * sr));
        double lvl = 0.0, emin = 1e9, emax = -1e9;
        int stage = 0, w;
        /* synth's mod envelope at the chunk rate: a 30 ms attack then a 30 ms decay to sustain 0, VOWEL's base 0
         * and full amount (me_prepare's two coefficients) */
        for (c = 0; c < VOX_GLIDE_N; c++) {
            if (stage == 0) {
                lvl += ar;
                if (lvl >= 1.0) {
                    lvl = 1.0;
                    stage = 1;
                }
            } else if (stage == 1) {
                lvl *= dc;
                if (lvl <= 1e-4) {
                    lvl = 0.0;
                    stage = 2;
                }
            }
            env30[c] = (float)(int)(lvl * 127.0 + 0.5);
            if ((double)env30[c] < emin)
                emin = (double)env30[c];
            if ((double)env30[c] > emax)
                emax = (double)env30[c];
        }
        CHECK(emin == 0.0 && emax == 127.0, "vox_glide: the 30 ms mod envelope spans %.0f..%.0f, expected 0..127",
              emin, emax);
        for (w = 0; w < 8; w++) {
            double r;
            for (c = 0; c < VOX_GLIDE_N; c++) {
                const double t = (double)c * ((double)CH / 44100.0);
                if (PAT[w] == 0)
                    app[c] = (float)(63.5 + 63.5 * sin(2.0 * 3.141592653589793 * 5.0 * t));
                else if (PAT[w] == 1)
                    app[c] = (c % 2 == 0) ? 0.0f : 127.0f;
                else if (PAT[w] == 2)
                    app[c] = ((c / 43) % 2 == 0) ? 0.0f : 127.0f;
                else
                    app[c] = env30[c];
            }
            r = glide_click_run(glot, kn, KEY[w], app, VOX_GLIDE_N, 33u, y);
            if (r > worst_clk)
                worst_clk = r;
            CHECK(r > 0.0 && r <= 5.7, "vox_glide: %s click ratio %.3f past 5.7", NAME[w], r);
        }
    }
    printf("vox_glide: F worst %.3f Hz (vowel), %.3f Hz (body); EFFORT RMS %.4f / %.4f dB; click ratio worst %.3f\n",
           worst, worst_b, rms_db, settled_db, worst_clk);
}

/* SOFT, CLOSE and BODY past 127: the formant table's own numbers at the ends (the twin's steady cases hold the sound), the
 * way through 127 unbroken, every extreme finite and bounded, and a fast LFO or a lock no more than a fifth over the click
 * ratio of the same voice standing still (a hum reads 6.1 held: its pulse is sharp against the little around it) */
static void test_new_knobs(const int16_t *glot)
{
    static const float LIPS[3] = {264.0f, 1000.0f, 2250.0f}, BW[3] = {80.0f, 220.0f, 280.0f}, LV[3] = {0.72f, -0.16f, 0.16f};
    static float y[VOX_GLIDE_N * CH], app[VOX_GLIDE_N];
    vox_t z;
    float kn[VOX_NK], pk = 0.0f, last = 0.0f, jump = 0.0f;
    double worst = 0.0;
    int k, b, c, i, w, fin = 1, ok = 1;
    knobs(kn, 0.0f);
    kn[VOX_CLOSE_K] = 127.0f;
    vox_note(&z, 5u, VOX_FRESH, 100);
    vox_chunk(&z, glot, kn, 110.0f);
    for (k = 0; k < 3; k++)
        ok &= fabs(pow(2.0, (double)z.f.fl0[k]) - (double)LIPS[k]) < 0.005 * (double)LIPS[k] && fabsf(z.f.bw0[k] - BW[k]) < 0.5f &&
              fabsf(z.f.lv[k] - LV[k]) < 0.005f;
    CHECK(ok, "vox_close: CLOSE 127 is not 264, 1000, 2250 Hz at .72 .16 .16");
    for (b = 120; b <= 200; b++) {                   /* a step of BODY moves the scale by its slope and no level by more than 0.6 dB */
        knobs(kn, 0.0f);
        kn[VOX_BODY_K] = (float)b;
        vox_note(&z, 5u, VOX_FRESH, 100);
        vox_chunk(&z, glot, kn, 220.0f);
        CHECK(fabsf(z.f.scale - (0.82f + 0.36f * (float)b / 127.0f)) < 1e-5f, "vox_body: the scale at %d is %.4f", b, (double)z.f.scale);
        if (b > 120 && fabsf(20.0f * (float)log10((double)(z.f.lv[2] / last))) > jump)
            jump = fabsf(20.0f * (float)log10((double)(z.f.lv[2] / last)));
        last = z.f.lv[2];
    }
    CHECK(jump < 0.6f, "vox_body: a step past 127 moves F3's level %.2f dB", (double)jump);
    for (b = 0; b < 3 * 3 * 3 * 5 * 12; b++) {       /* BODY 127 163 200, SOFT and CLOSE 0 64 127, five vowels, 110 Hz..1 kHz */
        static const float B3[3] = {127.0f, 163.0f, 200.0f}, S3[3] = {0.0f, 64.0f, 127.0f};
        knobs(kn, 0.0f);
        kn[VOX_BODY_K] = B3[b % 3];
        kn[VOX_SOFT_K] = S3[b / 3 % 3];
        kn[VOX_CLOSE_K] = S3[b / 9 % 3];
        kn[VOX_VOWEL_K] = (float)(b / 27 % 5) * 31.75f;
        kn[VOX_EFFORT_K] = 127.0f;
        vox_note(&z, 9u + (unsigned)b, VOX_FRESH, 127);
        for (c = 0; c < 60; c++) {
            vox_chunk(&z, glot, kn, 110.0f * (float)pow(2.0, (double)(b / 135) * 3.18 / 11.0));
            vox_run(&z, y, CH);
            for (i = 0; i < CH; i++) {
                const float v = fabsf(y[i]);
                fin &= v == v;
                pk = v > pk ? v : pk;
            }
        }
    }
    CHECK(fin && pk < 1.1f, "vox_new: the extremes peak at %.3f (finite %d)", (double)pk, fin);
    for (w = 0; w < 9; w++) {                        /* a 5 Hz LFO, a lock every 43 chunks and one a chunk, on each */
        static const int KEY[3] = {VOX_SOFT_K, VOX_CLOSE_K, VOX_BODY_K};
        const int key = KEY[w % 3];
        const float lo = key == VOX_BODY_K ? 73.0f : 0.0f;   /* (BODY: a 127-step move through 127, to 200) */
        double r, still = 0.0;
        knobs(kn, 0.0f);
        for (i = 0; i < 3; i++) {
            for (c = 0; c < VOX_GLIDE_N; c++)
                app[c] = lo + 63.5f * (float)i;
            r = glide_click_run(glot, kn, key, app, VOX_GLIDE_N, 33u, y);
            still = r > still ? r : still;
        }
        for (c = 0; c < VOX_GLIDE_N; c++)
            app[c] = lo + (w < 3 ? 63.5f + 63.5f * (float)sin(2.0 * 3.141592653589793 * 5.0 * c * CH / 44100.0)
                                 : (w < 6 ? c / 43 : c) % 2 ? 127.0f : 0.0f);
        r = glide_click_run(glot, kn, key, app, VOX_GLIDE_N, 33u, y);
        worst = r / still > worst ? r / still : worst;
        CHECK(r > 0.0 && still > 0.0 && r <= 1.2 * still, "vox_new: knob %d pattern %d click ratio %.3f, %.3f standing still",
              key, w / 3, r, still);
    }
    printf("vox_new: extremes peak %.3f, F3's largest step %.2f dB, click ratio worst %.2f of the still voice's\n", (double)pk, (double)jump, worst);
}

/* AIR 0 -> 64 -> 0 mid-note: the switches are click-free and the always-running tracker has the breath's level at
 * its first chunk */
static void test_air_toggle(const int16_t *glot)
{
    enum { NF = 44100 };
    static float y0[NF], y1[NF];
    static double diff[NF], med[64], y0sq[NF];
    const float hz = (float)midi_hz(VOX_AIR_MIDI);
    const int on = VOX_AIR_ON * CH, off = VOX_AIR_OFF * CH;
    double max_before = 0.0, max_tail = 0.0, fin = 1.0, step_on, step_off, step_on_db, step_off_db;
    double first, later, ld_on, ld_off;
    int which, i, c, nm = 0;
    for (which = 0; which < 2; which++) {
        vox_t z;
        float kn[VOX_NK];
        float *out = which ? y1 : y0;
        int n = 0;
        memcpy(kn, VOX_AIR_KNOBS, sizeof kn);
        vox_note(&z, VOX_AIR_SEED, VOX_FRESH, VOX_AIR_VEL);
        for (c = 0; n < NF; c++) {
            const int m = NF - n < CH ? NF - n : CH;
            kn[VOX_AIR_K] = (which && c >= VOX_AIR_ON && c < VOX_AIR_OFF) ? 64.0f : 0.0f;
            vox_chunk(&z, glot, kn, hz);
            vox_run(&z, out + n, m);
            n += m;
        }
    }
    for (i = 0; i < NF; i++) {
        diff[i] = (double)y1[i] - (double)y0[i];
        y0sq[i] = (double)y0[i] * (double)y0[i];
        fin *= (y1[i] == y1[i] && y1[i] < 4.0f && y1[i] > -4.0f) ? 1.0 : 0.0;
    }
    for (i = 0; i < on; i++)
        if (fabs(diff[i]) > max_before)
            max_before = fabs(diff[i]);
    for (i = (VOX_AIR_OFF + 80) * CH; i < NF; i++)
        if (fabs(diff[i]) > max_tail)
            max_tail = fabs(diff[i]);
    step_on = fabs(diff[on] - diff[on - 1]);
    step_off = fabs(diff[off] - diff[off - 1]);
    ld_on = ld_off = 0.0;
    for (i = on - CH; i < on + CH; i++)
        ld_on += y0sq[i];
    for (i = off - CH; i < off + CH; i++)
        ld_off += y0sq[i];
    ld_on = sqrt(ld_on / (2.0 * CH));
    ld_off = sqrt(ld_off / (2.0 * CH));
    step_on_db = 20.0 * log10(step_on / ld_on);
    step_off_db = 20.0 * log10(step_off / ld_off);
    first = 0.0;
    for (i = on; i < on + CH; i++)
        first += diff[i] * diff[i];
    first = sqrt(first / (double)CH);
    for (c = VOX_AIR_ON + 60; c < VOX_AIR_OFF - 20; c += 8) {
        double s = 0.0;
        for (i = c * CH; i < (c + 1) * CH; i++)
            s += diff[i] * diff[i];
        med[nm++] = sqrt(s / (double)CH);
    }
    qsort(med, (size_t)nm, sizeof med[0], double_cmp);
    later = nm & 1 ? med[nm / 2] : 0.5 * (med[nm / 2 - 1] + med[nm / 2]);
    printf("vox_air: steps %.2f / %.2f dB, first %.6f later %.6f, tail %.2g\n", step_on_db, step_off_db, first, later,
           max_tail);
    CHECK(fin > 0.5, "vox_air: non-finite or past the bound");
    CHECK(max_before == 0.0, "vox_air: the breath moved the dry samples before AIR on (%g)", max_before);
    CHECK(step_on_db < -40.0 && step_off_db < -40.0, "vox_air: a switch steps over -40 dB (%.2f, %.2f)", step_on_db,
          step_off_db);
    CHECK(first > 0.2 * later && first < 2.5 * later, "vox_air: the first breath chunk is %.3g of the later level (%g)",
          first / later, later);
    CHECK(max_tail < 1e-5, "vox_air: the tail after AIR off is %g", max_tail);
    CHECK(fabs(step_on_db - VOX_AIR_STEP_ON_DB) < 2.0 && fabs(step_off_db - VOX_AIR_STEP_OFF_DB) < 2.0,
          "vox_air: switch steps %.2f / %.2f dB, the twin's %.2f / %.2f", step_on_db, step_off_db,
          VOX_AIR_STEP_ON_DB, VOX_AIR_STEP_OFF_DB);
    CHECK(fabs(first - VOX_AIR_FIRST_RMS) <= 0.1 * VOX_AIR_FIRST_RMS &&
              fabs(later - VOX_AIR_LATER_RMS) <= 0.1 * VOX_AIR_LATER_RMS,
          "vox_air: breath RMS %.6f / %.6f, the twin's %.6f / %.6f", first, later, VOX_AIR_FIRST_RMS,
          VOX_AIR_LATER_RMS);
}

int main(int argc, char **argv)
{
    static const float HZ[3] = {110.0f, 440.0f, 1000.0f};
    static const int CUT[] = {1, 7, 16, 3, 33, 2, 5, 64, 11};
    enum { N = 44100 };
    static float a[N], b[N];
    const int16_t *glot = instr_vox();
    int h, air, i, j;
    if (!glot) {
        printf("FAIL: instr_vox() answers 0: the region holds no complete glottal table (run tests/host/res_gen.sh)\n");
        return 2;
    }
    CHECK(((uintptr_t)glot & 1u) == 0, "the region's glottal table is not 2-aligned");
    CHECK(sizeof VOX_GLOT_REF == VOX_GLOT_BYTES, "the compiled reference is %zu B, VOX_GLOT_BYTES is %u",
          sizeof VOX_GLOT_REF, (unsigned)VOX_GLOT_BYTES);
    CHECK(!memcmp(glot, VOX_GLOT_REF, sizeof VOX_GLOT_REF),
          "the region's glottal bytes differ from the compiled reference table");
    if (fails && (argc == 5 || argc == 6))
        return 1;                               /* (no apparently valid render from a failed reference table) */
    if (argc == 5 || argc == 6) {
        steady = argc == 6;
        int n = (int)(atof(argv[3]) * 44100.0);
        float *o = malloc(sizeof(float) * (size_t)n);
        FILE *f = fopen(argv[4], "wb");
        if (!o || !f)
            return 2;
        render(o, n, (float)atof(argv[1]), (float)atof(argv[2]), glot, 0, 0);
        fwrite(o, sizeof(float), (size_t)n, f);
        fclose(f);
        free(o);
        return 0;
    }
    steady_cases(glot);
    extremes(glot);
    kinds(glot);
    test_causal(glot);
    test_legato_dense(glot);
    test_restrike(glot);
    test_droop(glot);
    test_swell(glot);
    test_velocity(glot);
    test_glide_knobs(glot);
    test_new_knobs(glot);
    test_air_toggle(glot);
    for (air = 0; air < 2; air++)
        for (h = 0; h < 3; h++) {
            float pk = 0.0f, ms = 0.0f;
            render(a, N, HZ[h], air ? 64.0f : 0.0f, glot, 0, 0);
            render(b, N, HZ[h], air ? 64.0f : 0.0f, glot, CUT, (int)(sizeof CUT / sizeof CUT[0]));
            CHECK(!memcmp(a, b, sizeof a), "%g Hz air %d: a split call differs from whole chunks", (double)HZ[h], air);
            for (i = 0; i < N; i++) {
                float v = a[i] < 0.0f ? -a[i] : a[i];
                CHECK(v == v && v < 4.0f, "%g Hz air %d: frame %d is %g", (double)HZ[h], air, i, (double)a[i]);
                if (v != v || v >= 4.0f)
                    break;
                pk = v > pk ? v : pk;
                if (i >= N / 2)
                    ms += a[i] * a[i];
            }
            CHECK(ms / (N / 2) > 1e-4f, "%g Hz air %d: silent (mean square %g)", (double)HZ[h], air, (double)(ms / (N / 2)));
            printf("vox %6.0f Hz air %d: peak %.3f, rms %.3f\n", (double)HZ[h], air, (double)pk,
                   __builtin_sqrt((double)ms / (N / 2)));
        }
    {                                       /* the region's table and the compiled reference render the same samples */
        render(a, N, 440.0f, 0.0f, glot, 0, 0);
        render(b, N, 440.0f, 0.0f, VOX_GLOT_REF, 0, 0);
        CHECK(!memcmp(a, b, sizeof a), "the region's table and the compiled reference render differ (AIR 0)");
        render(a, N, 440.0f, 64.0f, glot, 0, 0);
        render(b, N, 440.0f, 64.0f, VOX_GLOT_REF, 0, 0);
        CHECK(!memcmp(a, b, sizeof a), "the region's table and the compiled reference render differ (AIR on)");
    }
    {                                       /* a null base: every frame zero and finite */
        vox_t z;
        float kn[VOX_NK];
        int nz = 0;
        knobs(kn, 0.0f);
        vox_note(&z, 7u, VOX_FRESH, 100);
        for (i = 0; i < 100; i++) {
            vox_chunk(&z, 0, kn, 220.0f);
            vox_run(&z, a, CH);
            for (j = 0; j < CH; j++)
                if (a[j] != 0.0f || a[j] != a[j])
                    nz++;
        }
        CHECK(nz == 0, "a null glot base wrote %d non-zero or non-finite frames", nz);
    }
    {                                       /* AIR 0: the breath's noise loop never moves, while the level tracker runs */
        vox_t z;
        float kn[VOX_NK];
        knobs(kn, 0.0f);
        vox_note(&z, 7u, VOX_FRESH, 100);
        for (i = 0; i < 100; i++) {
            vox_chunk(&z, glot, kn, 220.0f);
            vox_run(&z, a, CH);
        }
        CHECK(z.nrng == 7u * 40503u + 7777u && z.hx == 0.0f && z.hy == 0.0f && z.l1 == 0.0f && z.l2 == 0.0f,
              "AIR 0 ran the breath's filters");
        CHECK(z.trk > 0.0f && z.acc > 0.0f && z.nacc > 0,
              "AIR 0 did not run the level tracker (trk %g, acc %g, nacc %d)", (double)z.trk, (double)z.acc, z.nacc);
    }
    if (fails)
        return 1;
    printf("vox: ok\n");
    return 0;
}
