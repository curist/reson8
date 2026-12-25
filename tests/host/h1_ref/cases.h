/* SPDX-License-Identifier: MPL-2.0 */
/* The h1 gate's case rows (cases.txt), read the same way by the reference driver (h1_ref.c, h1's own code) and the
 * port's (tests/host/h1_match.c, app/dsp/h1/), so the two can only differ in the kernel they drive. */
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define H1C_MAX 640
#define H1C_FRAMES 16384                         /* (the longest case: TURBO's long rows, 0.37 s, reach
                                                  * ARCADE's octave and LEAD's vibrato, and KOI's, RAIN's drops
                                                  * and BOWL's ring, and URCHIN's at TAIL 0, and INK's long rows
                                                  * (ERHU's f2, THEREMIN's slide, FUZZ's drive); most rows are
                                                  * 4096) */
#define H1C_SR 44100.0f

enum { H1C_NONE, H1C_RETRIG, H1C_KNOBS, H1C_OFF, H1C_ALGO, H1C_LATE };
#define H1C_LATE_AT 0.97f                        /* where a 'late' row starts ORBIT's riser, whose turn takes 3.6 s or
                                                  * more: it then ends inside the row */

typedef struct {
    char name[32];
    int inst, algo, k[4], note, vel, frames, idx;
    float r1, r2;
    int ev, ev_at, ek[4];                        /* ek: a 'knobs@' row's four new bytes, or an 'algo@' row's new
                                                  * algorithm in ek[0] (that row's only extra field) */
} h1c_t;

/* the rows of path (cases.txt), or -1 with a message: a malformed row is refused, never skipped */
static inline int h1c_read(const char *path, h1c_t *c, int max)
{
    FILE *f = fopen(path, "r");
    char line[256];
    int n = 0;
    if (!f) {
        fprintf(stderr, "h1 cases: cannot open %s\n", path);
        return -1;
    }
    while (fgets(line, sizeof line, f)) {
        char ev[32];
        h1c_t *r = &c[n];
        int got;
        if (line[0] == '#' || line[0] == '\n')
            continue;
        if (n == max) {
            fprintf(stderr, "h1 cases: more than %d rows\n", max);
            fclose(f);
            return -1;
        }
        memset(r, 0, sizeof *r);
        got = sscanf(line, "%31s %d %d %d %d %d %d %d %d %d %f %f %d %31s %d %d %d %d", r->name, &r->inst, &r->algo,
                     &r->k[0], &r->k[1], &r->k[2], &r->k[3], &r->note, &r->vel, &r->frames, &r->r1, &r->r2, &r->idx, ev,
                     &r->ek[0], &r->ek[1], &r->ek[2], &r->ek[3]);
        if (got < 14 || r->frames < 32 || r->frames > H1C_FRAMES || r->frames % 32) {
            fprintf(stderr, "h1 cases: a malformed row: %s", line);
            fclose(f);
            return -1;
        }
        if (!strcmp(ev, "-"))
            r->ev = H1C_NONE;
        else if (!strcmp(ev, "late"))
            r->ev = H1C_LATE;
        else if (sscanf(ev, "retrig@%d", &r->ev_at) == 1)
            r->ev = H1C_RETRIG;
        else if (sscanf(ev, "knobs@%d", &r->ev_at) == 1)
            r->ev = H1C_KNOBS;
        else if (sscanf(ev, "algo@%d", &r->ev_at) == 1)
            r->ev = H1C_ALGO;
        else if (sscanf(ev, "off@%d", &r->ev_at) == 1)
            r->ev = H1C_OFF;
        else {
            fprintf(stderr, "h1 cases: an unknown event: %s", line);
            fclose(f);
            return -1;
        }
        if (got != (r->ev == H1C_KNOBS ? 18 : r->ev == H1C_ALGO ? 15 : 14)) {   /* knobs@ carries the four new knobs,
                                                                                 * algo@ the new algorithm; no other
                                                                                 * event any field */
            fprintf(stderr, "h1 cases: a row with the wrong number of fields for its event: %s", line);
            fclose(f);
            return -1;
        }
        if (r->ev != H1C_NONE && r->ev != H1C_LATE && (r->ev_at % 32 || r->ev_at <= 0 || r->ev_at >= r->frames)) {
            fprintf(stderr, "h1 cases: an event off the 32-frame grid: %s", line);
            fclose(f);
            return -1;
        }
        n++;
    }
    fclose(f);
    return n;
}

/* a case's samples, little-endian float32 (the host is little-endian: tests/host's other goldens assume it too) */
static inline int h1c_write(const char *dir, const h1c_t *c, const float *x)
{
    char path[512];
    FILE *f;
    snprintf(path, sizeof path, "%s/%s.f32", dir, c->name);
    f = fopen(path, "wb");
    if (!f || fwrite(x, sizeof(float), (size_t)c->frames, f) != (size_t)c->frames) {
        fprintf(stderr, "h1 cases: cannot write %s\n", path);
        if (f)
            fclose(f);
        return -1;
    }
    fclose(f);
    return 0;
}
