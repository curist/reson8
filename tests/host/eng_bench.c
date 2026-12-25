/* SPDX-License-Identifier: MPL-2.0 */
/* An engine's cost on the host: for each preset of the engines named (or the hybrid), a chord of four
 * held through synth_render (the full voice path: engine, filter, character, outputs), and the engine's run
 * alone (eng_run on a copy of a sounding voice, its chunk configuration fixed). Instructions a voice-sample
 * (macOS: proc_pid_rusage) and nanoseconds. It includes synth.c to reach the static engine functions.
 * Nothing here plays audio.
 *   tests/host/eng_bench.sh [engine ...]
 *   tests/host/eng_bench.sh --spike NAME ...  (an engine spike's rung alone: its chunk configured once, its run on a
 *                                             held note, in the engine-alone columns; spike_find.h names it)
 *   BENCH_FLAGS='-DSYNTH_C="/path/synth.c"' tests/host/eng_bench.sh    (another synth.c: before / after)
 *   BENCH_MONO=1 tests/host/eng_bench.sh     (the hybrid's width at 0: its voice centred) */
#ifndef SYNTH_C
#define SYNTH_C "../../app/dsp/synth.c"
#endif
#include SYNTH_C
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include "instr_count.h"                       /* instr_now, ns_now */
#include "res_fixture.h"                       /* plat_res over the region's payload (build/gen/instr_res.bin) */
#include "res_base.h"                           /* res_base(): the frames wavetables, from the region */
#include "instruments.h"                       /* instr_find: the hybrid presets' sets, as the firmware finds them */
#include "spike/spike_find.h"                  /* (the one name-to-rung table: the pm and pulse rungs) */

#define NB 256
#define NV 4
static uint8_t par[NTRK + 1][NTP];          /* (+ the conductor's row: the shared LFO, off) */
static _Alignas(16) uint8_t smem[SYNTH_BYTES];
static synth_t *S = (synth_t *)smem;
static float L[NB], R[NB], S1[NB], S2[NB];
static volatile float sink;

static void alone(double *ins, double *ns);
static double early_i, early_n, eng_ei, eng_en;
/* the full path: instructions and ns a voice-sample, over 200 blocks and over the first 20 (the attack); the
 * engine alone at the third block (early_*) */
static void full(int k, double *ins, double *ns)
{
    int t, b;
    uint64_t i0, n0, ti = 0, tn = 0;
    for (t = 0; t < NTRK; t++)
        sound_default(par[t], EG_HYBRID);
    memcpy(par[0], PRESETS[k].par, NTP_SOUND);
    par[0][TP_VMODE] = VM_POLY;                  /* (a chord of four even for the mono presets) */
    if (getenv("BENCH_MONO") && PRESETS[k].par[TP_ENGINE] == EG_HYBRID)
        par[0][TP_X3] = 0;                       /* (BENCH_MONO: the hybrid's width 0, its voice centred) */
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    synth_note_on(S, 0, 48, 100, 0, 1);
    synth_note_on(S, 0, 55, 90, 0, 2);
    synth_note_on(S, 0, 60, 110, 0, 3);
    synth_note_on(S, 0, 64, 80, 0, 4);
    for (b = 0; b < 200; b++) {
        memset(L, 0, sizeof L); memset(R, 0, sizeof R); memset(S1, 0, sizeof S1); memset(S2, 0, sizeof S2);
        synth_prepare(S, NB);
        i0 = instr_now();
        n0 = ns_now();
        synth_render(S, 0, NVOICE, L, R, S1, S2, NB);
        tn += ns_now() - n0;
        ti += instr_now() - i0;
        sink += L[3];
        if (b == 19) {
            early_i = (double)ti / (20.0 * NB * NV);
            early_n = (double)tn / (20.0 * NB * NV);
        }
        if (b == 2)
            alone(&eng_ei, &eng_en);
    }
    *ins = (double)ti / (200.0 * NB * NV);
    *ns = (double)tn / (200.0 * NB * NV);
}
/* the engine alone, on a copy of the chord's first sounding voice as it is now */
static void alone(double *ins, double *ns)
{
    static voice_t v;
    float xl[SUB];
    int i, rep;
    uint64_t i0, n0;
    v = S->v[0];
    for (i = 0; i < NVOICE; i++)
        if (S->v[i].engine == v.engine && v_sounding(&S->v[i])) {
            v = S->v[i];
            break;
        }
    v.pos = 0;                                   /* (whole sub-blocks, as voice_samples runs them) */
    rep = 40000;
    i0 = instr_now();
    n0 = ns_now();
    for (i = 0; i < rep; i++) {
        eng_run(&v, xl, SUB, &core_own[0], S->pl.sets);   /* (the table synth_prepare filled: the hybrid case's set) */
        sink += xl[5];
    }
    *ns = (double)(ns_now() - n0) / ((double)rep * SUB);
    *ins = (double)(instr_now() - i0) / ((double)rep * SUB);
}

/* ------------------------------------------------------------- a rung alone --- */
/* An engine spike's rung (dsp/spike/) in the engine-alone columns, measured as alone() measures an engine: the rung's
 * chunk called once, to turn its bytes into what its run needs, then its run over 40000 sub-blocks of a held 440 Hz
 * note. The control rate is outside the count, as it is for an engine (eng_chunk is the voice path's, not eng_run's).
 * Zeroed state first, as the hook hands a spike its block (zero is a spike's rest state); the note's phase starts there.
 *
 * The column is not the engines' column above, and the two are not read against each other. A rung is reached through
 * its interface: the hook calls its chunk and run through the rung's spike_t, and its state is a block of bytes in
 * memory. An engine's own row above is eng_run, which clang inlines into alone(). Read the rung rows against each
 * other, and the engine rows against each other. Within one build the counts repeat; a change elsewhere in this file
 * moves a row by a fraction (the labels move the code), and the same rung through another harness has read 7
 * instructions apart, so compare rows and not the last digit.
 *
 * The rungs left are the pulse's and PM's (spike_find.h): the chip section's rungs and the two LOFI rungs went with
 * the lofi engine, whose own cost is measured on the unit instead (app/dsp/bench.c's `lofi p1` / `p8` / `step` rows,
 * record 42).
 * What each row is benched with: the chunk hook's knobs e[] (0..1) and its raw X1..X4 bytes x[], keyed by the rung the
 * finder returns, so the names stay spike_find.h's one table; and each label carries its bytes, so a figure cannot
 * drift from what produced it.
 *
 *   pulse/naive   the control: the bake-off's own bytes (dsp/bench.c kb_pe, kb_x) - e1 0.4, the width 0.5 - 0.45 e1 =
 *                 0.32, and x1 127, which the rung does not read (pulse_ctl takes e[0] alone). */
typedef struct {
    const spike_t *sp;
    float e[4], x[4];
    const char *what;
} spcfg_t;
static const spcfg_t SPCFG[] = {
    {&PULSE_RUNGS[PULSE_NAIVE], {0.4f, 0.0f, 0.0f, 0.0f}, {127.0f, 0.0f, 0.0f, 0.0f},
     "pulse/naive, e1 0.4 (width 0.32), x1 127: the control"},
};
#define NSPCFG ((int)(sizeof SPCFG / sizeof SPCFG[0]))

static void spike_alone(const spike_t *sp, const float e[4], const float x[4], double *ins, double *ns)
{
    static _Alignas(16) uint8_t z[SPIKE_STATE];
    static float xl[SUB];
    int i, rep = 40000;
    uint64_t i0, n0;
    memset(z, 0, sizeof z);
    sp->note(z, 0.8f);
    sp->chunk(z, e, x, 440.0f, SUB);
    i0 = instr_now();
    n0 = ns_now();
    for (i = 0; i < rep; i++) {
        sp->run(z, xl, SUB);
        sink += xl[5];
    }
    *ns = (double)(ns_now() - n0) / ((double)rep * SUB);
    *ins = (double)(instr_now() - i0) / ((double)rep * SUB);
}

static void spikes(int argc, char **argv)
{
    int a, k, hdr = 0;
    for (a = 1; a < argc; a++) {
        const spike_t *sp;
        double ins, ns;
        int rows = 0;
        if (strcmp(argv[a], "--spike"))
            continue;
        a++;
        sp = spike_find(argv[a]);
        if (!sp) {
            fprintf(stderr, "eng_bench: no rung named \"%s\"; the rungs are:", argv[a]);
            for (k = 0; k < SPIKE_NRUNG; k++)
                fprintf(stderr, " %s", spike_rung(k)->name);
            fprintf(stderr, "\n");
            exit(2);
        }
        for (k = 0; k < NSPCFG; k++)
            if (SPCFG[k].sp == sp) {             /* (a rung may be held at more than one setting) */
                if (!hdr) {                      /* (a header only once a rung has resolved) */
                    printf("\na rung alone, as the engine-alone column above: its chunk configured once, then its run\n"
                           "on a held 440 Hz note, in instructions (and ns) a voice-sample\n");
                    printf("%-11s %-64s %14s\n", "rung", "configuration", "alone");
                    hdr = 1;
                }
                spike_alone(sp, SPCFG[k].e, SPCFG[k].x, &ins, &ns);
                printf("%-11s %-64s %6.1f (%5.1f)\n", sp->name, SPCFG[k].what, ins, ns);
                rows++;
            }
        if (!rows) {                             /* (only the rungs whose bytes the bench holds) */
            fprintf(stderr, "eng_bench: %s has no configuration here (the rungs it holds:", sp->name);
            for (k = 0; k < NSPCFG; k++)
                fprintf(stderr, " %s", SPCFG[k].sp->name);
            fprintf(stderr, ")\n");
            exit(2);
        }
    }
}

int main(int argc, char **argv)
{
    res_base();                                /* the frames tables, as app_init sets them (tests/host/res_base.h) */
    static const int DEF[] = {EG_HYBRID};
    int engines[NENGINE], ne = 0, a, k, nsp = 0;
    hyb_bank_hook_set(instr_find);               /* (2026-11-25) unbound, every hybrid preset but the piano's timed the
                                                  * 8 ms exciter, not its set */
    hyb_resolve_all();                         /* (as app_init: the render parses no set) */
    for (a = 1; a < argc; a++) {
        if (!strcmp(argv[a], "--spike")) {
            if (a + 1 >= argc) {
                fprintf(stderr, "eng_bench: --spike wants a rung's name\n");
                return 2;
            }
            a++;                                 /* (a rung's name: the finder's, never an engine's) */
            nsp++;
            continue;
        }
        for (k = 0; k < NENGINE; k++)
            if (!strcmp(argv[a], EG_NAME[k]))
                engines[ne++] = k;
    }
    if (!ne && !nsp)                             /* (asked for rungs alone, the harness benches no engine) */
        for (k = 0; k < (int)(sizeof DEF / sizeof DEF[0]); k++)
            engines[ne++] = DEF[k];
    if (ne) {
        printf("instructions (and ns) a voice-sample: the full path over 4.6 s and over its first 116 ms; the\n"
               "engine alone at the attack (the third block) and held (after 4.6 s)\n");
        printf("%-9s %-14s %14s %14s %14s %14s\n", "engine", "preset", "full", "full attack", "eng attack",
               "eng held");
    }
    for (a = 0; a < ne; a++) {
        double sfi = 0, sfn = 0, sei = 0, sen = 0, s1 = 0, s2 = 0, s3 = 0, s4 = 0;
        int n = 0;
        for (k = 0; k < NPRESETS; k++) {
            double fi, fn, ei, en;
            if (PRESETS[k].par[TP_ENGINE] != engines[a])
                continue;
            full(k, &fi, &fn);
            alone(&ei, &en);
            printf("%-9s %-14s %6.1f (%5.1f) %6.1f (%5.1f) %6.1f (%5.1f) %6.1f (%5.1f)\n", EG_NAME[engines[a]],
                   PRESETS[k].name, fi, fn, early_i, early_n, eng_ei, eng_en, ei, en);
            sfi += fi; sfn += fn; sei += ei; sen += en;
            s1 += early_i; s2 += early_n; s3 += eng_ei; s4 += eng_en;
            n++;
        }
        if (n)
            printf("%-9s %-14s %6.1f (%5.1f) %6.1f (%5.1f) %6.1f (%5.1f) %6.1f (%5.1f)\n\n", EG_NAME[engines[a]],
                   "MEAN", sfi / n, sfn / n, s1 / n, s2 / n, s3 / n, s4 / n, sei / n, sen / n);
    }
    if (nsp)
        spikes(argc, argv);
    return 0;
}
