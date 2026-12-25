/* SPDX-License-Identifier: MPL-2.0 */
/* A phrase as the sequencer plays it, rendered: one track's steps through the real sequencer (seq.c) into the real voice
 * path (synth.c), so a step's length, its glide and bend tricks and its velocity reach the voice the way the firmware
 * computes them. tools/render_par.c plays timed events straight into the voice and has no tricks; this is its
 * sequencer-side sibling, made for the bass articulation spike (a tie is a step reaching the next with a legato sound).
 * The track's dry voice output is written as mono float32 at 44.1 kHz, unclipped, 1.5 s past the last pass, sends 0.
 *
 *   render_seq OUT.f32 [--preset NAME] [--set key=val ...] [--bpm N] [--steps N] [--passes N] STEP...
 *   STEP    step:note:vel:len[:trick=val[:trick=val]]
 *           step 0..63, note 0..127, vel 1..127, len in quarter steps (4 = one step, 5 = a step and a quarter: a tie)
 *           trick glide=0..7 (10..80 % of the step) or bend=0..7 (down-up, up-down, bump-down, bump-up, spring-out,
 *           spring-in, fade-down, fade-up), as the step's ARP page sets them
 *
 * What it leaves out of the device's path: the engine's look-ahead queue, the punch effects and their vibrato, the
 * groove (none), the conductor (no brain: notes as written). A bend reaches the voice the way engine.c's perf_tick puts
 * it there (the track's perf pitch, cents), here at once rather than once a stretch. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "synth.h"
#include "fixq.h"                             /* fq_flag_take: a render that flags the track bus */
#include "seq.h"
#include "res_fixture.h"                       /* plat_res over the region's payload (build/gen/instr_res.bin) */
#include "res_base.h"                           /* res_base(): the frames wavetables, from the region */
#include "hybrid.h"                           /* hyb_bank_hook_set: the instruments' finder, as the firmware sets it */
#include "instruments.h"

#define N 256                                  /* engine.c's STRETCH_MAX */
#define TRK 1                                  /* track 2, as render_par's */

static const struct {
    const char *name;
    int tp;
} KEY[] = {
    {"e1", TP_E1}, {"e2", TP_E2}, {"e3", TP_E3}, {"e4", TP_E4},
    {"x1", TP_X1}, {"x2", TP_X2}, {"x3", TP_X3}, {"x4", TP_X4},
    {"vmode", TP_VMODE}, {"porta", TP_PORTA}, {"bend", TP_BEND}, {"volume", TP_VOLUME},
    {"a", TP_A}, {"d", TP_D}, {"s", TP_S}, {"r", TP_R},
    {"fa", TP_FA}, {"fd", TP_FD}, {"fs", TP_FS}, {"fr", TP_FR},
    {"cut", TP_CUT}, {"res", TP_RES}, {"fenv", TP_FENV}, {"ktrk", TP_KTRK}, {"ftype", TP_FTYPE},
    {"ltype", TP_LTYPE}, {"lspeed", TP_LSPEED}, {"lamt", TP_LAMT}, {"ldest", TP_LDEST}, {"lx", TP_LX},
    {"lx2", TP_LX2},
    {"ctype", TP_CTYPE}, {"camt", TP_CAMT}, {"ctone", TP_CTONE}, {"cmix", TP_CMIX},
    {"oct", TP_OCT}
};
#define NKEY ((int)(sizeof KEY / sizeof KEY[0]))

static uint8_t par[NALLTRK][NTP];
static patterns_t P;
static seq_t Q;
static _Alignas(16) uint8_t mem[SYNTH_BYTES];
static synth_t *S = (synth_t *)mem;
static float L[N], R[N], S1[N], S2[N];
static float *out;
static long out_n, out_cap;

static void die(int code, const char *msg, const char *arg)
{
    fprintf(stderr, "render_seq: %s%s%s\n", msg, arg ? ": " : "", arg ? arg : "");
    exit(code);
}

/* the sink: the instrument track's calls to the voice, the rest dropped */
static void k_on(void *x, int trk, int note, int vel, int glide, uint32_t tag)
{
    (void)x;
    synth_note_on(S, trk, note, vel, glide, tag);
}
static void k_off(void *x, int trk, uint32_t tag)
{
    (void)x;
    synth_note_off(S, trk, tag);
}
static void k_lock(void *x, int trk, int param, int val)
{
    (void)x;
    synth_lock(S, trk, param, val);
}
static void k_bend(void *x, int trk, int cents)
{
    (void)x;
    if (trk >= 0 && trk < NTRK)
        synth_perf(S, trk)->pitch_c = (int16_t)cents;
}
static const seq_sink_t SINK = {.note_on = k_on, .note_off = k_off, .lock = k_lock, .bend = k_bend, .ctx = 0};

static void render(uint32_t n)                 /* n samples, at most N, into out */
{
    uint32_t i;
    memset(L, 0, sizeof L);
    memset(R, 0, sizeof R);
    memset(S1, 0, sizeof S1);
    memset(S2, 0, sizeof S2);
    synth_prepare(S, (int)n);
    synth_render(S, 0, NVOICE, L, R, S1, S2, (int)n);
    if (out_n + (long)n > out_cap)
        die(1, "the output outgrew its buffer", 0);
    for (i = 0; i < n; i++)
        out[out_n++] = (L[i] + R[i]) * 0.5f;
}

/* as engine_render: each stretch to the sequencer's next event (at most N) rendered, then the sequencer moved on */
static void run(uint32_t n, int playing)
{
    while (n) {
        uint32_t k = playing ? seq_until_event(&Q, n) : n;
        if (k > n)
            k = n;
        if (k > N)
            k = N;
        if (!k)
            k = 1;
        render(k);
        if (playing)
            seq_advance(&Q, k, &SINK);
        n -= k;
    }
}

static int trick(const char *w)                /* "glide=3" -> its component and value, in the step */
{
    if (!strncmp(w, "glide=", 6))
        return SC_PORTAMENTO << 8 | (atoi(w + 6) & 7);
    if (!strncmp(w, "bend=", 5))
        return SC_BEND << 8 | (atoi(w + 5) & 7);
    die(2, "a trick is glide=0..7 or bend=0..7", w);
    return 0;
}

int main(int argc, char **argv)
{
    res_base();                                /* the frames tables, as app_init sets them (tests/host/res_base.h) */
    static struct { int tp, val; } set[NKEY];
    const char *preset = 0, *path = 0;
    int nset = 0, nsteps = 16, passes = 1, i;
    float bpm = 120.0f;
    double pass_s;
    long tail;

    patterns_init(&P);
    for (i = 1; i < argc; i++) {
        const char *w = argv[i];
        if (!strcmp(w, "--preset") && i + 1 < argc)
            preset = argv[++i];
        else if (!strcmp(w, "--bpm") && i + 1 < argc)
            bpm = (float)atof(argv[++i]);
        else if (!strcmp(w, "--steps") && i + 1 < argc)
            nsteps = atoi(argv[++i]);
        else if (!strcmp(w, "--passes") && i + 1 < argc)
            passes = atoi(argv[++i]);
        else if (!strcmp(w, "--set") && i + 1 < argc) {
            char key[16];
            const char *kv = argv[++i], *eq = strchr(kv, '=');
            int k, v, found = 0;
            if (!eq || (size_t)(eq - kv) >= sizeof key)
                die(2, "--set wants key=val", kv);
            memcpy(key, kv, (size_t)(eq - kv));
            key[eq - kv] = 0;
            v = atoi(eq + 1);
            for (k = 0; k < NKEY; k++)
                if (!strcmp(key, KEY[k].name)) {
                    set[nset].tp = KEY[k].tp;
                    set[nset].val = v < 0 ? 0 : v > 127 ? 127 : v;
                    nset++;
                    found = 1;
                }
            if (!found)
                die(2, "unknown --set name", key);
        } else if (!path && w[0] != '-')
            path = w;
        else {                                 /* one argument may hold the whole phrase, space-separated */
            char buf[1024], *q, *save = 0;
            if (strlen(w) >= sizeof buf)
                die(2, "a phrase argument is too long", 0);
            strcpy(buf, w);
            for (q = strtok_r(buf, " \t", &save); q; q = strtok_r(0, " \t", &save)) {
                int stp, note, vel, len, used = 0, nt = 0;
                step_t *st;
                if (sscanf(q, "%d:%d:%d:%d%n", &stp, &note, &vel, &len, &used) != 4 || stp < 0 || stp >= NSTEP)
                    die(2, "a step is step:note:vel:len[:trick=val...]", q);
                st = &P.pat[TRK][0].st[stp];
                st->note[0] = (uint8_t)note;
                st->vel = (uint8_t)(vel < 1 ? 1 : vel > 127 ? 127 : vel);
                st->len = (uint8_t)step_len_code(len);
                q += used;
                while (*q == ':') {
                    int c = trick(++q);
                    if (nt == 0)
                        st->comp = (uint8_t)(c >> 8), st->cval = (uint8_t)(c & 0xFF);
                    else if (nt == 1)
                        st->comp2 = (uint8_t)(c >> 8), st->cval2 = (uint8_t)(c & 0xFF);
                    else
                        die(2, "a step holds two tricks", q);
                    nt++;
                    while (*q && *q != ':')
                        q++;
                }
            }
        }
    }
    if (!path)
        die(2, "no output file", 0);
    if (nsteps < 1 || nsteps > NSTEP || passes < 1 || passes > 64)
        die(2, "--steps 1..64, --passes 1..64", 0);

    for (i = 0; i < NTRK; i++)
        sound_default(par[i], EG_HYBRID);
    if (preset) {
        int k, found = -1;
        for (k = 0; k < NPRESETS; k++)
            if (!strcmp(PRESETS[k].name, preset))
                found = k;
        if (found < 0)
            die(2, "unknown --preset", preset);
        memcpy(par[TRK], PRESETS[found].par, NTP_SOUND);
    }
    for (i = 0; i < nset; i++)
        par[TRK][set[i].tp] = (uint8_t)set[i].val;
    par[TRK][TP_SEND1] = par[TRK][TP_SEND2] = 0;
    P.pat[TRK][0].len = (uint8_t)nsteps;

    pass_s = (double)nsteps * 15.0 / (double)bpm;
    tail = (long)(1.5 * 44100.0);
    out_cap = (long)(pass_s * passes * 44100.0) + tail + 4 * N;
    out = (float *)malloc((size_t)out_cap * sizeof(float));
    if (!out)
        die(1, "out of memory", 0);

    hyb_bank_hook_set(instr_find);
    hyb_resolve_all();                         /* (as app_init: the render parses no set) */
    synth_init(S, par);
    synth_tempo(S, bpm);
    seq_init(&Q, &P, par);
    Q.clock = SEQ_CLK_INTERNAL;
    Q.bpm = bpm;
    seq_start(&Q, 1);
    seq_advance(&Q, 0, &SINK);
    run((uint32_t)(pass_s * passes * 44100.0), 1);
    seq_stop(&Q);
    seq_advance(&Q, 0, &SINK);                 /* (the stop's offs) */
    run((uint32_t)tail, 0);
    if (fq_flag_take())                         /* (on the FM-1 a flagged block is silenced and healed) */
        fprintf(stderr, "render_seq: %s: an integer sink's flag was set -- a contribution past its limit\n", path);

    {
        FILE *f = fopen(path, "wb");
        if (!f)
            die(1, "cannot write", path);
        if (fwrite(out, sizeof(float), (size_t)out_n, f) != (size_t)out_n)
            die(1, "short write", path);
        if (fclose(f))
            die(1, "cannot close", path);
    }
    printf("%s: %ld samples (%.3f s) at 44100 Hz, %d steps x %d at %.0f bpm\n", path, out_n, (double)out_n / 44100.0,
           nsteps, passes, (double)bpm);
    free(out);
    return 0;
}
