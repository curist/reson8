/* SPDX-License-Identifier: MPL-2.0 */
/* The frames engine's kernel (app/dsp/frames.h) against our LOOM fork's frozen copy (tests/host/frames_ref, the fork
 * at 83f206e): cases.txt's rows, both sides given the same knobs, the same chunk and the same call sizes, byte for
 * byte; and the roster the engine joins.
 *
 * Each side derives the Sub page's coefficients (ex[10..14]) with its own copy of the fork's voice_chunk branch —
 * this tree's is wt_sub — so neither is hand-fed them: a hand-fed pair would only prove the two tests agree with
 * whoever wrote the numbers.
 *
 * Two linkages make this possible, and both are the point of how the kernel was cut:
 *   - the wavetables: this tree's WT is a static definition (build/gen/wavetables_data.h, included here: the firmware reads
 *     the region's copy) and the reference's is `static` in frames_ref.c's own translation unit, so one program holds both;
 *   - the note rules: wt_sync and synth_host_ahead_is_meng live in synth.c, which this test does not link (the
 *     kernel's interface is all it needs, exactly as lofi.h's is), so the lifetime cases and the ahead assertion are
 *     tests/host/synth_test.c's.
 *   tests/host/frames_match.sh */
/* hybrid-region: none -- the frames kernel only, no hybrid voice (tools/lint_hybrid_region.py) */
/* region-base: none -- no synth voice: the kernel is given the table's base, &WT[0][0][0] from the data header (tools/lint_hybrid_region.py) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wavetables_data.h"                    /* WT: the firmware reads the region's copy; this test its source */
#include "frames.h"                              /* the port: wt_prep / wt_chunk / wt_run / wt_sub, and the roster */
#include "frames_ref.h"                          /* the fork: frames_ref_render, its own table (static, in its TU) */

#define MAXROW 64
#define MAXCALL 8
#define MAXN (1 << 16)
#define PORT_SUB 16                              /* (synth.c's SUB: the sub-block the voice path walks) */

typedef struct {
    char name[32];
    uint8_t knobs[8];
    float hz;
    int note, chunk, n;
    int calls[MAXCALL], ncalls;
} case_row_t;

static case_row_t g_row[MAXROW];
static int g_nrow;
static int g_bad;

static void ck(const char *what, int ok)
{
    printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    g_bad += !ok;
}

static int finite_all(const float *x, int n)
{
    int i;
    for (i = 0; i < n; i++)
        if (!(x[i] == x[i] && x[i] < 1e30f && x[i] > -1e30f))
            return 0;
    return 1;
}

/* one render call, as the voice path renders it: the call at once (voice_samples' AHEAD path — a call inside a chunk,
 * no steal fading: what port_render hands it is clipped to the chunk), and the sub-blocks walked so the voice's place
 * in the chunk is the caller's, as synth.c's loop does it */
static void port_call(wt_t *z, const float *ex, float *out, int m, int *pos)
{
    int i = 0, ahead = 0;
    while (i < m) {
        int k = PORT_SUB - (*pos & (PORT_SUB - 1));
        if (k > m - i)
            k = m - i;
        if (!ahead) {
            ahead = 1;
            wt_run(z, ex, out, m);
        }
        *pos = (*pos + k) & (SY_CHUNK - 1);
        i += k;
    }
}

/* a case row through this tree's kernel: one fresh voice (the cold case's block, its four sentinels and its scan
 * envelope from 0 — what wt_sync applies to a note on a silent slot), the row's knobs read once, then each chunk the
 * Sub page's bytes, wt_prep and wt_chunk, and wt_run a call at a time. The fork's own test drives wt_prep / wt_chunk /
 * wt_run this way (83f206e tests/host/wt_test.c:87-113) and frames_ref.c's case path is the same cadence */
static void port_render(const uint8_t knobs[8], float hz, int chunk, const int *calls, int ncalls, float *out, int n)
{
    wt_t z;
    float ex[23];                                /* (the firmware's cfg_t.ex is 23 floats; the kernel reads 0..14) */
    float e[4], ek[4];
    int i, at, ci = 0, pos = 0;

    for (i = 0; i < (int)(sizeof z.o / sizeof z.o[0]); i++)
        z.o[i] = 0.0f;
    for (i = 0; i < (int)(sizeof ex / sizeof ex[0]); i++)
        ex[i] = 0.0f;
    z.o[6] = z.o[11] = -1.0f;                    /* no level and no scan position yet: wt_chunk is there at once */
    ex[13] = ex[14] = -1.0f;                     /* the Sub page's times unmade: made at the first chunk */
    z.o[7] = 0.0f;
    z.o[8] = 1.0f;                               /* its scan envelope from 0, rising */
    /* the knobs, as a fresh voice reads them (no glide). A row's eight bytes never move, so the glided values stay
     * where the first chunk put them; ek[] is what wt_prep reads for the table */
    for (i = 0; i < 4; i++) {
        ek[i] = (float)knobs[i];
        e[i] = ek[i] * (1.0f / 127.0f);
    }
    for (at = 0; at < n; at += chunk) {
        float x[4];
        int m = n - at < chunk ? n - at : chunk, k = 0;
        for (i = 0; i < 4; i++)
            x[i] = (float)knobs[4 + i];
        wt_sub(ex, x);                           /* (its guards compare against ex[13] / ex[14]) */
        wt_prep(&z, &WT[0][0][0], e, ek, ex, hz);
        wt_chunk(&z, e, ex);
        while (k < m) {
            int want = calls[ci++ % ncalls];
            if (want > m - k)
                want = m - k;
            port_call(&z, ex, out + at + k, want, &pos);
            k += want;
        }
    }
}

/* "7,37,64" -> the sizes (cases.txt's own column) */
static int parse_calls(const char *s, int *calls, int line)
{
    char buf[64];
    int n = 0;
    if (strlen(s) >= sizeof buf) {
        fprintf(stderr, "frames_match: cases.txt:%d: the call sizes are 1..the chunk, comma separated\n", line);
        return -1;
    }
    strcpy(buf, s);
    for (char *p = strtok(buf, ","); p; p = strtok(NULL, ",")) {
        int v;
        if (n == MAXCALL || (v = atoi(p)) < 1 || v > SY_CHUNK) {
            fprintf(stderr, "frames_match: cases.txt:%d: the call sizes are 1..the chunk, comma separated\n", line);
            return -1;
        }
        calls[n++] = v;
    }
    return n ? n : -1;                           /* (no size at all is no row) */
}

static int load_cases(const char *path)
{
    char line[512], calls[64], name[32];
    FILE *f;
    int ln = 0;

    f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "frames_match: %s: cannot open\n", path);
        return 0;
    }
    while (fgets(line, sizeof line, f)) {
        case_row_t *c = &g_row[g_nrow];
        int got, ev[4], xv[4], k;
        ln++;
        if (line[0] == '#' || line[0] == '\n')
            continue;
        if (g_nrow == MAXROW) {
            fprintf(stderr, "frames_match: %s:%d: too many rows\n", path, ln);
            fclose(f);
            return 0;
        }
        got = sscanf(line, "%31s %d %d %d %d %d %d %d %d %f %d %d %63s %d", name, &ev[0], &ev[1], &ev[2], &ev[3],
                     &xv[0], &xv[1], &xv[2], &xv[3], &c->hz, &c->note, &c->chunk, calls, &c->n);
        if (got != 14) {
            fprintf(stderr, "frames_match: %s:%d: name E1 E2 E3 E4 X1 X2 X3 X4 hz note chunk calls n\n", path, ln);
            fclose(f);
            return 0;
        }
        snprintf(c->name, sizeof c->name, "%s", name);
        for (k = 0; k < 4; k++) {
            if (ev[k] < 0 || ev[k] > 127 || xv[k] < 0 || xv[k] > 127) {
                fprintf(stderr, "frames_match: %s:%d: a knob byte is 0..127\n", path, ln);
                fclose(f);
                return 0;
            }
            c->knobs[k] = (uint8_t)ev[k];
            c->knobs[4 + k] = (uint8_t)xv[k];
        }
        if (c->chunk != SY_CHUNK || c->n < c->chunk || c->n % c->chunk || c->n > MAXN) {
            fprintf(stderr, "frames_match: %s:%d: the chunk is SY_CHUNK and n a whole number of them\n", path, ln);
            fclose(f);
            return 0;
        }
        c->ncalls = parse_calls(calls, c->calls, ln);
        if (c->ncalls < 1) {
            fclose(f);
            return 0;
        }
        g_nrow++;
    }
    fclose(f);
    if (!g_nrow) {
        fprintf(stderr, "frames_match: %s: no rows\n", path);
        return 0;
    }
    return 1;
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "tests/host/frames_ref/cases.txt";
    static float ref_out[MAXN], port_out[MAXN];
    int i, nbad = 0;

    if (!load_cases(path))
        return 1;
    for (i = 0; i < g_nrow; i++) {
        const case_row_t *c = &g_row[i];
        size_t bytes = (size_t)c->n * sizeof port_out[0];
        frames_ref_render(c->knobs, c->hz, c->note, c->chunk, c->calls, c->ncalls, ref_out, c->n);
        port_render(c->knobs, c->hz, c->chunk, c->calls, c->ncalls, port_out, c->n);
        if (!finite_all(ref_out, c->n)) {
            printf("FAIL %s: the fork's sample is not finite\n", c->name);
            nbad++;
            continue;
        }
        if (!finite_all(port_out, c->n)) {
            printf("FAIL %s: this tree's sample is not finite\n", c->name);
            nbad++;
            continue;
        }
        if (memcmp(ref_out, port_out, bytes)) {
            const char *a = (const char *)(const void *)ref_out, *b = (const char *)(const void *)port_out;
            int at = 0;
            while (at < (int)bytes && a[at] == b[at])
                at++;
            printf("FAIL %s: differs at sample %d (the fork %g, this tree %g)\n", c->name, at / 4,
                   (double)ref_out[at / 4], (double)port_out[at / 4]);
            nbad++;
        }
    }
    if (nbad) {
        printf("%d of %d cases differ\n", nbad, g_nrow);
        return 1;
    }
    printf("%d cases: byte-equal\n", g_nrow);
    /* the roster this engine joins, as two booleans each (a == b == 1 parses, and tests (a == b) against 1) */
    ck("the roster: EG_FRAMES is 7 and NENGINE 9 (h1 after it)", EG_FRAMES == 7 && NENGINE == 9);
    ck("the roster: EG_OFFERED offers frames", ((EG_OFFERED >> EG_FRAMES) & 1u) == 1u);
    ck("the roster: eg_synth(EG_FRAMES) is 1", eg_synth(EG_FRAMES) == 1);
    ck("the roster: eg_meng(EG_FRAMES) is 1", eg_meng(EG_FRAMES) == 1);
    return g_bad ? 1 : 0;
}
