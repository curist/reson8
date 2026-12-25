/* SPDX-License-Identifier: MPL-2.0 */
/* The frozen reference's own gate (frames_ref.c): reads cases.txt (the kernel's 24 rows) and life.txt (the five
 * lifetime sequences), renders each through the fork's kernel, and either writes or compares its golden.
 *
 *   run                       compare every row with golden/ (never writes: a test that re-emits and then compares
 *                             itself always passes)
 *   run --emit                write golden/<name>.f32 for every row: the only writer
 *   run --case <name>         only that kernel row     (with --emit: only that file)
 *   run --life <name>         only that lifetime row   (with --emit: only that file), and print what the replay did
 *   run --golden <dir>        the goldens' directory (default tests/host/frames_ref/golden)
 *   run --sched <dir>         where cases.txt and life.txt are (default tests/host/frames_ref): the negative controls
 *                             run copies of them
 *
 * The manifests are the schedule, and there is no second copy of it here. A lifetime row's slot, was, transition,
 * offset, n and call sizes are handed to the reference, which obeys them and reports what it did (the case the note
 * actually took, where it began, the pre-state it built, the fade's state); a cell that did not reach the renderer
 * shows up as a mismatch and exits 2, not as a golden that quietly compares equal.
 *
 * A golden is raw float32 in the host's own order, the row's n samples; the comparison is byte for byte (and the
 * file must be exactly n x 4 bytes: an appended byte is a failure), so -0 and +0 differ as they should. Every
 * rendered and every compared sample must be finite.
 *   tests/host/frames_ref.sh */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "frames_ref.h"

#define MAXROW 64
#define MAXCALL 8
#define NAMESZ 32
#define MAXN (1 << 16)
#define RUN_CHUNK 64                     /* the fork's SY_CHUNK (synth.h:18): the only chunk this kernel has */

typedef struct {
    char name[NAMESZ];
    uint8_t knobs[8];
    float hz;
    int note, chunk, n;
    int calls[MAXCALL], ncalls;
} case_row_t;

typedef struct {
    char name[NAMESZ];
    int slot;
    char was[16], engine[16], transition[16];
    int offset, n;
    int calls[MAXCALL], ncalls;
    int was_code, trans_code;            /* frames_ref.h's numbers, from the manifest's words */
    frames_ref_life_t ref;               /* the row as the reference takes it: its `name` points at `name` above, so
                                          * this outlives the replay (frames_ref_life_begin keeps the pointer) */
} life_row_t;

static case_row_t g_case[MAXROW];
static int g_ncase;
static life_row_t g_life[MAXROW];
static int g_nlife;
static float g_out[MAXN], g_in[MAXN];
static const char *g_sched = "tests/host/frames_ref";
static int g_trace;                      /* --life: print what the replay did (the diagnostic mode) */

static const char *const TRANS_NAME[] = {"cold", "steal", "mono"};
static const char *const PRE_NAME[] = {"fresh", "silent", "other-engine"};

static void die(const char *path, int line, const char *what)
{
    fprintf(stderr, "frames_ref: %s:%d: %s\n", path, line, what);
    exit(2);
}

static void schedpath(char *buf, size_t sz, const char *name)
{
    snprintf(buf, sz, "%s/%s", g_sched, name);
}

/* "7,37,64" -> the sizes, in the manifest's order; a call of nothing, or longer than the chunk, is an error */
static int parse_calls(const char *path, const char *s, int *calls, int line)
{
    char buf[64];
    int n = 0;
    if (strlen(s) >= sizeof buf)
        die(path, line, "the call sizes are 1..the chunk, comma separated");
    strcpy(buf, s);
    for (char *p = strtok(buf, ","); p; p = strtok(NULL, ",")) {
        int v;
        if (n == MAXCALL)
            die(path, line, "the call sizes are 1..the chunk, comma separated");
        v = atoi(p);
        if (v < 1 || v > RUN_CHUNK)
            die(path, line, "the call sizes are 1..the chunk, comma separated");
        calls[n++] = v;
    }
    if (!n)
        die(path, line, "the call sizes are 1..the chunk, comma separated");
    return n;
}

static void load_cases(void)
{
    char path[512], line[512], calls[64], name[NAMESZ];
    FILE *f;
    int ln = 0;
    schedpath(path, sizeof path, "cases.txt");
    f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "frames_ref: %s: cannot open\n", path);
        exit(2);
    }
    while (fgets(line, sizeof line, f)) {
        case_row_t *c = &g_case[g_ncase];
        int got, e[4], x[4];
        ln++;
        if (line[0] == '#' || line[0] == '\n')
            continue;
        if (g_ncase == MAXROW)
            die(path, ln, "too many rows");
        got = sscanf(line, "%31s %d %d %d %d %d %d %d %d %f %d %d %63s %d", name, &e[0], &e[1], &e[2], &e[3],
                     &x[0], &x[1], &x[2], &x[3], &c->hz, &c->note, &c->chunk, calls, &c->n);
        if (got != 14)
            die(path, ln, "name E1 E2 E3 E4 X1 X2 X3 X4 hz note chunk calls n");
        snprintf(c->name, sizeof c->name, "%s", name);
        for (int i = 0; i < 4; i++) {
            if (e[i] < 0 || e[i] > 127 || x[i] < 0 || x[i] > 127)
                die(path, ln, "a knob byte is 0..127");
            c->knobs[i] = (uint8_t)e[i];
            c->knobs[4 + i] = (uint8_t)x[i];
        }
        if (c->chunk != RUN_CHUNK)
            die(path, ln, "the chunk is the fork's SY_CHUNK (64)");
        if (c->n < c->chunk || c->n % c->chunk || c->n > MAXN)
            die(path, ln, "n is a whole number of chunks, at most the runner's buffer");
        c->ncalls = parse_calls(path, calls, c->calls, ln);
        for (int i = 0; i < g_ncase; i++)
            if (!strcmp(g_case[i].name, c->name))
                die(path, ln, "a case name twice");
        g_ncase++;
    }
    fclose(f);
    if (!g_ncase)
        die(path, 0, "no rows");
}

/* the reference's sequences, as one string: for a refusal that has to say what it does play */
static const char *life_set(void)
{
    static char buf[128];
    int n = 0;
    buf[0] = 0;
    for (int k = 0; k < frames_ref_life_count(); k++)
        n += snprintf(buf + n, sizeof buf - (size_t)n, "%s%s", k ? ", " : "", frames_ref_life_name(k));
    return buf;
}

static void load_life(void)
{
    char path[512], line[512], calls[64], name[NAMESZ];
    FILE *f;
    int ln = 0;
    schedpath(path, sizeof path, "life.txt");
    f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "frames_ref: %s: cannot open\n", path);
        exit(2);
    }
    while (fgets(line, sizeof line, f)) {
        life_row_t *l = &g_life[g_nlife];
        int got;
        ln++;
        if (line[0] == '#' || line[0] == '\n')
            continue;
        if (g_nlife == MAXROW)
            die(path, ln, "too many rows");
        got = sscanf(line, "%31s %d %15s %15s %15s %d %d %63s", name, &l->slot, l->was, l->engine, l->transition,
                     &l->offset, &l->n, calls);
        if (got != 8)
            die(path, ln, "name slot was engine transition offset n calls");
        snprintf(l->name, sizeof l->name, "%s", name);
        if (l->slot < 0 || l->slot >= FREF_NSLOT)
            die(path, ln, "the slot is a voice index (0..15)");
        if (!strcmp(l->was, "-"))
            l->was_code = FREF_WAS_FRESH;
        else if (!strcmp(l->was, "frames"))
            l->was_code = FREF_WAS_FRAMES;
        else if (!strcmp(l->was, "hybrid"))
            l->was_code = FREF_WAS_HYBRID;
        else
            die(path, ln, "was: -, frames or hybrid");
        if (strcmp(l->engine, "frames"))
            die(path, ln, "engine: frames (the only engine the reference plays)");
        if (!strcmp(l->transition, "cold"))
            l->trans_code = FREF_TRANS_COLD;
        else if (!strcmp(l->transition, "steal"))
            l->trans_code = FREF_TRANS_STEAL;
        else if (!strcmp(l->transition, "mono"))
            l->trans_code = FREF_TRANS_MONO;
        else
            die(path, ln, "transition: cold, steal or mono (the note path's three cases)");
        if (l->n < RUN_CHUNK || l->n % RUN_CHUNK || l->n > MAXN)
            die(path, ln, "n is a whole number of chunks, at most the runner's buffer");
        if (l->offset < 0 || l->offset >= l->n)
            die(path, ln, "offset is inside the render");
        l->ncalls = parse_calls(path, calls, l->calls, ln);
        l->ref.name = l->name;                   /* (built here, in the array, so the reference's pointer stays valid) */
        l->ref.slot = l->slot;
        l->ref.was = l->was_code;
        l->ref.transition = l->trans_code;
        l->ref.offset = l->offset;
        l->ref.n = l->n;
        g_nlife++;
    }
    fclose(f);
    if (!g_nlife)
        die(path, 0, "no rows");
    /* The reference plays a set of sequences; the manifest must cover exactly that set, each name once and no other,
     * and every refusal names the row it is about. The set is the adapter's (frames_ref.h), so there is no second
     * list here of names, order or transitions */
    for (int i = 0; i < g_nlife; i++) {
        int known = 0;
        char what[192];
        for (int k = 0; k < frames_ref_life_count(); k++)
            known += !strcmp(g_life[i].name, frames_ref_life_name(k));
        if (!known) {
            snprintf(what, sizeof what, "%s: not a sequence the reference plays (it plays: %s)", g_life[i].name,
                     life_set());
            die(path, 0, what);
        }
        for (int j = i + 1; j < g_nlife; j++)
            if (!strcmp(g_life[i].name, g_life[j].name)) {
                snprintf(what, sizeof what, "%s: a row twice (one row per sequence)", g_life[i].name);
                die(path, 0, what);
            }
    }
    for (int k = 0; k < frames_ref_life_count(); k++) {
        int rows = 0;
        char what[192];
        for (int i = 0; i < g_nlife; i++)
            rows += !strcmp(g_life[i].name, frames_ref_life_name(k));
        if (!rows) {
            snprintf(what, sizeof what, "%s: no row (the reference plays it)", frames_ref_life_name(k));
            die(path, 0, what);
        }
    }
}

static void gpath(char *buf, size_t sz, const char *dir, const char *name)
{
    snprintf(buf, sz, "%s/%s.f32", dir, name);
}

static int finite_all(const float *x, int n)
{
    for (int i = 0; i < n; i++)
        if (!isfinite(x[i]))
            return 0;
    return 1;
}

static void rendered_ok(const char *gname, int n)
{
    if (!finite_all(g_out, n)) {
        fprintf(stderr, "frames_ref: %s: a sample is not finite (a defect in what is being frozen)\n", gname);
        exit(1);
    }
}

static int render_case(int k, const char **gname)
{
    static char name[64];
    const case_row_t *c = &g_case[k];
    frames_ref_render(c->knobs, c->hz, c->note, c->chunk, c->calls, c->ncalls, g_out, c->n);
    snprintf(name, sizeof name, "%s", c->name);
    *gname = name;
    rendered_ok(name, c->n);
    return c->n;
}

/* a lifetime row: the manifest's schedule drives it, and what it did is checked against the row before a golden is
 * written or compared. A mismatch is a manifest error (exit 2): the row says one thing and the reference played
 * another, so there is nothing to freeze. The row's calls are the render's calls, each clipped to the chunk as the
 * fork's eng_run is, and a note taken inside a call splits it (a voice configured mid-call) */
static int render_life(int k, const char **gname)
{
    static frames_ref_life_st_t st;
    static char name[64];
    frames_ref_life_obs_t obs;
    const life_row_t *r = &g_life[k];
    int i = 0, ci = 0, got;

    if (!frames_ref_life_begin(&st, &r->ref)) {
        fprintf(stderr, "frames_ref: life.txt: %s: the reference cannot play this row (its name, slot, transition,\n"
                        "            offset and n must be a sequence it knows: frames_ref.h, LIFE_NOTES)\n", r->name);
        exit(2);
    }
    while (i < r->n) {
        int m = r->calls[ci++ % r->ncalls];
        int left = RUN_CHUNK - i % RUN_CHUNK;    /* the fork's eng_run never crosses a chunk */
        if (m > left)
            m = left;
        if (m > r->n - i)
            m = r->n - i;
        while (m > 0) {
            got = frames_ref_life_run(&st, g_out + i, m);
            if (got <= 0) {
                fprintf(stderr, "frames_ref: life.txt: %s: the replay stopped at sample %d of %d\n", r->name, i, r->n);
                exit(2);
            }
            i += got;
            m -= got;
        }
    }
    frames_ref_life_obs(&st, &obs);
    snprintf(name, sizeof name, "life_%s", r->name);
    *gname = name;
    rendered_ok(name, r->n);

    if (obs.taken != r->trans_code) {
        fprintf(stderr, "frames_ref: life.txt: %s: the row asks for a %s and the voice took %s\n", r->name,
                TRANS_NAME[r->trans_code], obs.taken < 0 ? "neither (its note never began)" : TRANS_NAME[obs.taken]);
        exit(2);
    }
    if (obs.start != r->offset) {
        fprintf(stderr, "frames_ref: life.txt: %s: %s note begins to sound at %d, the row says %d (its take is %d)\n",
                r->name, TRANS_NAME[r->trans_code], obs.start, r->offset, obs.request);
        exit(2);
    }
    /* the fade ramps back to unity and lands there: the pin's own value, 0.9999997, bounded from BOTH sides, so a
     * gain that overshoots (1.5) fails as loudly as one that never got there (0.952) */
    if (r->trans_code == FREF_TRANS_STEAL && !(obs.phase == 0 && fabsf(obs.gain - 1.0f) <= 1e-4f)) {
        fprintf(stderr, "frames_ref: life.txt: %s: the steal's fade-in did not settle on unity by the render's end "
                        "(phase %d, gain %.9g, want 1 +- 1e-4): the row's n stops it short, or the step is not the "
                        "pin's\n", r->name, obs.phase, (double)obs.gain);
        exit(2);
    }
    if (g_trace) {
        printf("%s: slot %d, pre %s, asked %s, took %s, request %d, start %d, fade phase %d gain %.9g, calls",
               r->name, obs.slot, PRE_NAME[obs.pre], TRANS_NAME[obs.asked], TRANS_NAME[obs.taken], obs.request,
               obs.start, obs.phase, (double)obs.gain);
        for (int j = 0; j < obs.ncalls && j < FREF_OBS_CALLS; j++)
            printf(" %d", obs.calls[j]);
        printf(" (the first %d of %d, as the renderer received them)\n",
               obs.ncalls < FREF_OBS_CALLS ? obs.ncalls : FREF_OBS_CALLS, obs.ncalls);
    }
    return r->n;
}

static int emit(const char *dir, const char *gname, int n)
{
    char path[512];
    FILE *f;
    gpath(path, sizeof path, dir, gname);
    f = fopen(path, "wb");
    if (!f || fwrite(g_out, sizeof g_out[0], (size_t)n, f) != (size_t)n || fclose(f)) {
        fprintf(stderr, "frames_ref: %s: cannot write\n", path);
        exit(2);
    }
    return 1;
}

/* 0: the same; 1: a difference, named. The golden must be exactly n samples: a file with a byte appended to it is a
 * failure, not a rounding */
static int compare(const char *dir, const char *gname, int n)
{
    char path[512];
    FILE *f;
    size_t want = (size_t)n * sizeof g_out[0], got;
    gpath(path, sizeof path, dir, gname);
    f = fopen(path, "rb");
    if (!f) {
        printf("FAIL %s: no golden (%s)\n", gname, path);
        return 1;
    }
    got = fread(g_in, 1, want, f);
    if (ferror(f)) {
        fclose(f);
        printf("FAIL %s: %s: a read error\n", gname, path);
        return 1;
    }
    if (got != want) {
        fclose(f);
        printf("FAIL %s: %s holds %lu bytes, the row's n is %d samples (%lu bytes)\n", gname, path,
               (unsigned long)got, n, (unsigned long)want);
        return 1;
    }
    {
        int extra = fgetc(f);
        if (extra != EOF || ferror(f)) {
            fclose(f);
            printf("FAIL %s: %s holds more than the row's n samples (%lu bytes)\n", gname, path, (unsigned long)want);
            return 1;
        }
    }
    fclose(f);
    if (!finite_all(g_in, n)) {
        printf("FAIL %s: a golden sample is not finite\n", gname);
        return 1;
    }
    if (memcmp(g_in, g_out, want)) {
        const char *a = (const char *)(const void *)g_in, *b = (const char *)(const void *)g_out;
        int at = 0, bytes = (int)want;
        while (at < bytes && a[at] == b[at])
            at++;
        printf("FAIL %s: %s differs at sample %d (byte %d)\n", gname, path, at / (int)sizeof g_out[0], at);
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *gdir = "tests/host/frames_ref/golden", *only = 0;
    int emit_mode = 0, only_life = 0, written = 0, bad = 0, nrows = 0, single = 0;
    int rows[MAXROW * 2], row_life[MAXROW * 2];

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--emit")) {
            emit_mode = 1;
        } else if (!strcmp(argv[i], "--golden") && i + 1 < argc) {
            gdir = argv[++i];
        } else if (!strcmp(argv[i], "--sched") && i + 1 < argc) {
            g_sched = argv[++i];
        } else if (!strcmp(argv[i], "--case") && i + 1 < argc) {
            only_life = 0, only = argv[++i];
        } else if (!strcmp(argv[i], "--life") && i + 1 < argc) {
            only_life = 1, only = argv[++i];
            g_trace = 1;                         /* (that mode is the diagnostic one: it says what the replay did) */
        } else {
            fprintf(stderr, "usage: frames_ref [--emit] [--golden DIR] [--sched DIR] [--case NAME | --life NAME]\n");
            return 2;
        }
    }
    load_cases();
    load_life();

    if (only) {                                  /* one row, in whichever mode */
        int k = -1;
        single = 1;
        for (int i = 0; i < (only_life ? g_nlife : g_ncase); i++)
            if (!strcmp(only_life ? g_life[i].name : g_case[i].name, only))
                k = i;
        if (k < 0) {
            fprintf(stderr, "frames_ref: %s: no such %s in the manifest\n", only, only_life ? "lifetime" : "case");
            return 2;
        }
        rows[nrows] = k;
        row_life[nrows++] = only_life;
    } else {
        for (int i = 0; i < g_ncase; i++)
            rows[nrows] = i, row_life[nrows++] = 0;
        for (int i = 0; i < g_nlife; i++)
            rows[nrows] = i, row_life[nrows++] = 1;
    }
    if (!emit_mode && !single) {                  /* a plain run never writes: it needs the goldens first */
        char first[512];
        FILE *p;
        gpath(first, sizeof first, gdir, g_case[0].name);
        p = fopen(first, "rb");
        if (!p) {
            fprintf(stderr, "frames_ref: no goldens in %s (%s is not there): run with --emit to write them\n", gdir,
                    first);
            return 1;
        }
        fclose(p);
    }
    for (int i = 0; i < nrows; i++) {
        const char *gname;
        int n = row_life[i] ? render_life(rows[i], &gname) : render_case(rows[i], &gname);
        if (emit_mode)
            written += emit(gdir, gname, n);
        else
            bad += compare(gdir, gname, n);
    }
    if (emit_mode) {
        if (single)
            printf("1 file written\n");
        else
            printf("%d files written (%d kernel cases, %d lifetime sequences)\n", written, g_ncase, g_nlife);
        return 0;
    }
    if (single) {
        if (bad)
            return 1;
        printf("byte-equal\n");
        return 0;
    }
    if (bad) {
        printf("%d of %d rows differ\n", bad, g_ncase + g_nlife);
        return 1;
    }
    printf("%d cases and %d lifetimes: the goldens regenerate byte for byte\n", g_ncase, g_nlife);
    return 0;
}
