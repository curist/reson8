/* SPDX-License-Identifier: MPL-2.0 */
/* Felt's renders: a fixed set of voices from
 * app/dsp/hybrid.c, 16 samples a call as eng_run gives them (SUB), the engine's own output (before the synth's gains).
 * A case renders the piano unless it names a `set`: a region identity (2..7) resolves through instr_find, the finder
 * the firmware installs at start (app.c), over the region's payload the fixture carries; -1 renders no set at all, the
 * exciter.
 *   hybrid_render hash               a hash of each case's samples (the bit-identity gate)
 *   hybrid_render pcm DIR            each case's float32 samples into DIR/<case>.f32
 *   hybrid_render null DIR           each case against DIR's: the worst 50 ms window's difference in dB under the note
 *                                    (windows where the note is above -90 dBFS), and the worst in dBFS
 *   hybrid_render wav DIR [GAIN_DB]  each case as a 16-bit WAV (for listening), GAIN_DB up (default 9: the mix's level)
 * It includes hybrid.c itself, so a variant is a -D away (tests/host/hybrid_render.sh). */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../app/dsp/hybrid.c"
#include "res_fixture.h"                       /* plat_res over the region's payload (build/gen/instr_res.bin) */
#include "instruments.h"                       /* instr_find, the region's sets: the finder the firmware installs */

#define SR 44100
static hyb_voice_t hv;
static hyb_work_t hw;
static smp_cache_t hc;

typedef struct {
    const char *name;
    int note, vel;
    float secs;
    float rel_at;                              /* the key's release (s), or < 0: held */
    float bend_at, bend_to, bend_back;         /* semitones up from bend_at, back at bend_back (s); 0: none */
    float restrike_at;                         /* a re-strike of the same key (s), or < 0 */
    hyb_par_t p;
    float knob_at;                             /* from this time (s, > 0) the decay and stretch knobs read: */
    uint8_t decay_to, stretch_to;
    float glide;                               /* the bend's glide up (s; 0: 0.5) */
    int set;                                   /* the region identity to render (0: the piano, HYB_ID_PIANO); -1: no
                                                * set, the exciter */
} hcase_t;

#define P64 {64, 64, 64, 64, 64, 0, 64}
static const hcase_t CASES[] = {
    {"z27-a0", 21, 100, 30, -1, 0, 0, 0, -1, P64, 0, 0, 0, 0, 0},
    {"z36-c2", 36, 100, 30, -1, 0, 0, 0, -1, P64, 0, 0, 0, 0, 0},
    {"z48-c3", 48, 100, 30, -1, 0, 0, 0, -1, P64, 0, 0, 0, 0, 0},
    {"z60-c4", 60, 100, 30, -1, 0, 0, 0, -1, P64, 0, 0, 0, 0, 0},
    {"z70-c5", 72, 100, 30, -1, 0, 0, 0, -1, P64, 0, 0, 0, 0, 0},
    {"z80-g#5", 80, 100, 20, -1, 0, 0, 0, -1, P64, 0, 0, 0, 0, 0},
    {"z90-f#6", 90, 100, 10, -1, 0, 0, 0, -1, P64, 0, 0, 0, 0, 0},
    {"z102-c8", 108, 100, 6, -1, 0, 0, 0, -1, P64, 0, 0, 0, 0, 0},
    {"c4-v20", 60, 20, 10, -1, 0, 0, 0, -1, P64, 0, 0, 0, 0, 0},
    {"c4-v127", 60, 127, 10, -1, 0, 0, 0, -1, P64, 0, 0, 0, 0, 0},
    {"c4-bend", 60, 100, 6, -1, 1.0f, 2.0f, 3.0f, -1, P64, 0, 0, 0, 0, 0},
    {"a0-bend", 21, 100, 6, -1, 1.0f, 2.0f, 3.0f, -1, P64, 0, 0, 0, 0, 0},
    {"c3-restrike", 48, 100, 6, -1, 0, 0, 0, 1.5f, P64, 0, 0, 0, 0, 0},
    {"c4-release", 60, 100, 3, 1.0f, 0, 0, 0, -1, P64, 0, 0, 0, 0, 0},
    {"c4-knobs", 60, 100, 10, -1, 0, 0, 0, -1, {100, 20, 64, 90, 127, 0, 100}, 0, 0, 0, 0, 0},
    /* (before the join, ~80 ms: what a note's first chunks do to its partials) */
    {"c4-early-bend", 60, 100, 4, -1, 0.02f, 1.0f, 0.06f, -1, P64, 0, 0, 0, 0, 0},
    {"c4-early-hold", 60, 100, 4, -1, 0.002f, 0.5f, 9.0f, -1, P64, 0, 0, 0, 0.004f, 0},   /* (bent in 4 ms, held) */
    {"c3-early-knobs", 48, 100, 4, -1, 0, 0, 0, -1, P64, 0.005f, 20, 90, 0, 0},
    /* (the paths the voice's state cut recomputes or overlays: a held voice held, bent and re-struck, and the exciter) */
    {"vn-hold", 60, 100, 8, 6.0f, 0, 0, 0, -1, P64, 0, 0, 0, 0, 6},
    {"vn-bend", 55, 100, 6, -1, 2.0f, 2.0f, 4.0f, -1, P64, 0, 0, 0, 0, 6},
    {"vn-restrike", 60, 100, 6, -1, 0, 0, 0, 2.5f, P64, 0, 0, 0, 0, 6},
    {"fl-c4-release", 60, 100, 4, 2.0f, 0, 0, 0, -1, P64, 0, 0, 0, 0, 4},
    {"fl-f4-release", 65, 100, 4, 2.0f, 0, 0, 0, -1, P64, 0, 0, 0, 0, 4},   /* (held, one-rate: the flute at F4) */
    {"exc-c4", 60, 100, 1, -1, 0, 0, 0, -1, P64, 0, 0, 0, 0, -1},
    /* (ep200 at its preset's knobs, either side of the tails' split: G3 the 11.025 kHz tail, F#4 the 22.05 kHz one --
     * held past the quiet cut, bent and back, then released into the damper; added 2026-12-16 before a round of
     * bit-identical work on both tails' loops) */
    {"ep-g3-rates", 55, 70, 6, 5.0f, 2.0f, 1.5f, 3.0f, -1, {64, 64, 64, 64, 64, 40, 64}, 0, 0, 0, 0.2f, 7},
    {"ep-f#4-rates", 66, 80, 6, 5.0f, 2.0f, -1.5f, 3.0f, -1, {64, 64, 64, 64, 64, 40, 64}, 0, 0, 0, 0.2f, 7},
};
#define NCASE (int)(sizeof CASES / sizeof CASES[0])

static int render(const hcase_t *c, float *out)
{
    int n = (int)(c->secs * SR);
    const hyb_set_t *set = c->set < 0 ? 0 : hyb_resolve(c->set ? c->set : HYB_ID_PIANO);

    smp_cache_reset(&hc);
    memset(&hv, 0, sizeof hv);
    hyb_start(&hv, set, c->note, c->vel, &c->p, (float)c->note, 0);
    hyb_par_t pk = c->p;
    for (int i = 0; i < n; i += 16) {
        float t = (float)i / SR, semis = (float)c->note;
        const hyb_par_t *pp = &c->p;
        if (c->knob_at > 0.0f && t >= c->knob_at) {
            pk.decay = c->decay_to, pk.stretch = c->stretch_to;
            pp = &pk;
        }
        int m = n - i < 16 ? n - i : 16;
        if (c->bend_to != 0.0f && t >= c->bend_at && t < c->bend_back)
            semis += c->bend_to * fminf((t - c->bend_at) / (c->glide > 0.0f ? c->glide : 0.5f), 1.0f);
        if (c->restrike_at >= 0.0f && i == (int)(c->restrike_at * SR) / 16 * 16)
            hyb_start(&hv, set, c->note, c->vel, pp, semis, 1);
        hyb_render(&hv, &hw, &hc, pp, semis, c->rel_at < 0.0f || t < c->rel_at, out + i, m);
    }
    return n;
}

static uint64_t fnv(const float *x, int n)
{
    uint64_t h = 1469598103934665603ull;
    const uint8_t *b = (const uint8_t *)x;
    for (size_t i = 0; i < (size_t)n * sizeof *x; i++)
        h = (h ^ b[i]) * 1099511628211ull;
    return h;
}

static double win_db(const float *x, int from, int len)
{
    double s = 0.0;
    for (int i = 0; i < len; i++)
        s += (double)x[from + i] * x[from + i];
    return 10.0 * log10(s / len + 1e-30);
}

static void put16(FILE *f, uint32_t v, int n)
{
    for (int i = 0; i < n; i++)
        fputc((int)(v >> (8 * i)) & 255, f);
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "hash", *dir = argc > 2 ? argv[2] : ".";
    static float x[30 * SR + 16], r[30 * SR + 16];
    char path[512];
    int worst_case = 0;
    double worst = -400.0;

    hyb_builtin_hook = instr_builtin;              /* (the piano, the region's identity 1, as app.c finds it) */
    hyb_bank_hook_set(instr_find);                 /* (the instruments: the region's sets, as app.c finds them) */
    hyb_resolve_all();                         /* (as app_init: the render parses no set) */
    hyb_init();
    for (int k = 0; k < NCASE; k++) {
        int n = render(&CASES[k], x);
        snprintf(path, sizeof path, "%s/%s.%s", dir, CASES[k].name, !strcmp(mode, "wav") ? "wav" : "f32");
        if (!strcmp(mode, "hash")) {
            printf("%-12s %016llx %d\n", CASES[k].name, (unsigned long long)fnv(x, n), n);
        } else if (!strcmp(mode, "pcm")) {
            FILE *f = fopen(path, "wb");
            if (!f || fwrite(x, sizeof *x, (size_t)n, f) != (size_t)n)
                return fprintf(stderr, "hybrid_render: cannot write %s\n", path), 1;
            fclose(f);
        } else if (!strcmp(mode, "null")) {
            FILE *f = fopen(path, "rb");
            double rel = -400.0, ab = -400.0;
            float at = 0.0f;
            if (!f || fread(r, sizeof *r, (size_t)n, f) != (size_t)n)
                return fprintf(stderr, "hybrid_render: cannot read %s\n", path), 1;
            fclose(f);
            for (int i = 0; i + 2205 <= n; i += 2205) {   /* 50 ms windows: r the reference, x - r the difference */
                double s2 = 0.0, lr = win_db(r, i, 2205), ld;
                for (int j = i; j < i + 2205; j++)
                    s2 += (double)(x[j] - r[j]) * (x[j] - r[j]);
                ld = 10.0 * log10(s2 / 2205 + 1e-30);
                if (ld > ab)
                    ab = ld;
                if (lr > -90.0 && ld - lr > rel)
                    rel = ld - lr, at = (float)i / SR;
            }
            printf("%-12s worst %7.1f dB under the note (at %5.2f s), worst difference %7.1f dBFS\n", CASES[k].name,
                   -rel, at, ab);
            if (rel > worst)
                worst = rel, worst_case = k;
        } else if (!strcmp(mode, "wav")) {
            float g = powf(10.0f, (float)(argc > 3 ? atof(argv[3]) : 9.0) / 20.0f);
            FILE *f = fopen(path, "wb");
            if (!f)
                return fprintf(stderr, "hybrid_render: cannot write %s\n", path), 1;
            fwrite("RIFF", 1, 4, f), put16(f, 36u + 2u * (uint32_t)n, 4), fwrite("WAVEfmt ", 1, 8, f);
            put16(f, 16, 4), put16(f, 1, 2), put16(f, 1, 2), put16(f, SR, 4), put16(f, SR * 2, 4), put16(f, 2, 2);
            put16(f, 16, 2), fwrite("data", 1, 4, f), put16(f, 2u * (uint32_t)n, 4);
            for (int i = 0; i < n; i++) {
                float v = x[i] * g * 32767.0f;
                put16(f, (uint32_t)(int16_t)(v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : (int)lrintf(v)), 2);
            }
            fclose(f);
        } else {
            return fprintf(stderr, "hybrid_render: hash | pcm DIR | null DIR | wav DIR [GAIN_DB]\n"), 2;
        }
    }
    if (!strcmp(mode, "null"))
        printf("worst: %s, %.1f dB under the note\n", CASES[worst_case].name, -worst);
    return 0;
}
