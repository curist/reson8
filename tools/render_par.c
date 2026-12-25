/* SPDX-License-Identifier: MPL-2.0 */
/* A sound's own bytes, rendered: the engine spikes' and the bake-off's renderer (docs/superpowers/plans/2026-11-17-engine-spikes.md,
 * spec §8). Track 2 of a new project plays the events it is given, through the real voice path - the amp and filter
 * envelopes, the SVF, the character stage, the pan - and the track's dry voice output is written as mono float32 at
 * 44.1 kHz, unclipped and unnormalised, 1.5 s past the last event's end: the same capture tools/preset_scripts.c takes
 * for its dry comparisons, and with the FX sends forced to 0 (the bake-off compares engines, not the FX).
 *
 *   render_par OUT.f32 [--spike NAME] [--preset NAME] [--set key=val ...] [--saw-blep] [--key-pan N] EVENT...
 *   EVENT   t_ms:note:vel:len_ms        (vel 0..127; absolute on the render's clock)
 *
 * --preset copies a factory preset's sound onto the track (tools/gen_presets.py); without one the track starts from
 * sound_default(EG_HYBRID). --set writes one sound byte by its lower-case TP_ name, in the order given, after the
 * preset: e1 e2 e3 e4 x1 x2 x3 x4 vmode porta volume a d s r fa fd fs fr cut res fenv ktrk ftype send1 send2 ltype
 * lspeed lamt ldest lx lx2 ctype camt ctone cmix oct, or by its TP_ number (0..NTP_SOUND-1). --spike names a rung of dsp/spike by its name (spike_find.h's
 * one table: the pm and pulse rungs; an unknown name exits 2 and lists every name there is).
 *
 * Two host switches reproduce a voice a preset cannot: --saw-blep band-limits the pulse pad's saw (the blind pair's
 * other rung). --key-pan N adds hyb_key_pan(note, N) to every voice's pan (synth.c's pan site), and it is there for
 * tools/lofi_ref.py --check, which holds the landing against a captured record of the ladder's renders: the ladder's
 * page carried the section's four bytes on our voice's X page, where X3 is also the hybrid's width, so every note of
 * a captured render is panned by the key and a preset (whose pan is the track's) cannot say so - --check renders the
 * record's voice with the row's own X3 here. Absent, the pan is the device's - `--key-pan 0` too, which adds 0.
 *
 * The waits are the reference tool's (a whole 256-sample block at a time, as preset_scripts' run()), so a phrase this
 * plays and the same phrase render_presets.sh plays land on the same samples: that is how the two are compared. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "synth.h"
#include "fixq.h"                             /* fq_flag_take: a render that flags the track bus */
#include "res_fixture.h"                       /* plat_res over the region's payload (build/gen/instr_res.bin) */
#include "res_base.h"                           /* res_base(): the frames wavetables, from the region */
#include "hybrid.h"                           /* hyb_bank_hook_set: the instruments' finder, as the firmware sets it */
#include "instruments.h"                      /* instr_find: nylon's and bass's sets come from the region */
#include "spike/spike_find.h"                /* (the rungs a --spike may name: the pm and the pulse rungs) */

#define N 256

typedef struct {
    const char *name;
    const spike_t *sp;
} rung_t;

/* the rungs this render knows by its own table - the pm and the pulse ones, in this order; a name it does not hold
 * here is the shared finder's (spike_find.h, the same two sets) */
static const rung_t RUNG[] = {
    {"pm/ref", &PM_RUNGS[PM_REF]},
    {"pm/int", &PM_RUNGS[PM_INT]},
    {"pm/int-q", &PM_RUNGS[PM_INT_Q]},
    {"pm/int-nofb", &PM_RUNGS[PM_INT_NOFB]},
    {"pm/int-ramp", &PM_RUNGS[PM_INT_RAMP]},
    {"pm/int-nodc", &PM_RUNGS[PM_INT_NODC]},
    {"pm/int-dcsel", &PM_RUNGS[PM_INT_DCSEL]},
    {"pulse/ref", &PULSE_RUNGS[PULSE_REF]},
    {"pulse/int", &PULSE_RUNGS[PULSE_INT]},
    {"pulse/naive", &PULSE_RUNGS[PULSE_NAIVE]}
};
#define NRUNG ((int)(sizeof RUNG / sizeof RUNG[0]))

/* the TP_ names --set takes, lower case, as spec's plan writes them */
static const struct {
    const char *name;
    int tp;
} KEY[] = {
    {"e1", TP_E1}, {"e2", TP_E2}, {"e3", TP_E3}, {"e4", TP_E4},
    {"x1", TP_X1}, {"x2", TP_X2}, {"x3", TP_X3}, {"x4", TP_X4},
    {"vmode", TP_VMODE}, {"porta", TP_PORTA}, {"volume", TP_VOLUME},
    {"a", TP_A}, {"d", TP_D}, {"s", TP_S}, {"r", TP_R},
    {"fa", TP_FA}, {"fd", TP_FD}, {"fs", TP_FS}, {"fr", TP_FR},
    {"cut", TP_CUT}, {"res", TP_RES}, {"fenv", TP_FENV}, {"ktrk", TP_KTRK}, {"ftype", TP_FTYPE},
    {"send1", TP_SEND1}, {"send2", TP_SEND2},
    {"ltype", TP_LTYPE}, {"lspeed", TP_LSPEED}, {"lamt", TP_LAMT}, {"ldest", TP_LDEST}, {"lx", TP_LX},
    {"lx2", TP_LX2},
    {"ctype", TP_CTYPE}, {"camt", TP_CAMT}, {"ctone", TP_CTONE}, {"cmix", TP_CMIX},
    {"oct", TP_OCT}
};
#define NKEY ((int)(sizeof KEY / sizeof KEY[0]))

#define TRK 1                                    /* track 2: the reference tools' sound track */
#define MAX_ACT 256

typedef struct {
    int t;                                       /* ms */
    int on, note, vel, tag;
} act_t;

static uint8_t par[NTRK + 1][NTP];
static _Alignas(16) uint8_t mem[SYNTH_BYTES];
static float L[N], R[N], S1[N], S2[N];
static float *out;
static long out_n;

static void die(int code, const char *msg, const char *arg)
{
    fprintf(stderr, "render_par: %s%s%s\n", msg, arg ? ": " : "", arg ? arg : "");
    exit(code);
}

/* n samples are one wait: the reference tool renders whole blocks until the wait is used up, so a phrase here and the
 * same phrase there land on the same samples */
static void advance_ms(synth_t *s, int ms)
{
    long n = (long)ms * 441 / 10, i;
    for (; n > 0; n -= N) {
        memset(L, 0, sizeof L);
        memset(R, 0, sizeof R);
        memset(S1, 0, sizeof S1);
        memset(S2, 0, sizeof S2);
        synth_prepare(s, N);
        synth_render(s, 0, NVOICE, L, R, S1, S2, N);
        for (i = 0; i < N; i++) {
            out[out_n++] = (L[i] + R[i]) * 0.5f;
        }
    }
}

static int act_cmp(const void *a, const void *b)
{
    const act_t *x = (const act_t *)a, *y = (const act_t *)b;
    if (x->t != y->t)
        return x->t < y->t ? -1 : 1;
    return x->on - y->on;                        /* (an off before an on at the same ms) */
}

int main(int argc, char **argv)
{
    res_base();                                /* the frames tables, as app_init sets them (tests/host/res_base.h) */
    static act_t act[MAX_ACT];
    static struct { int tp, val; } set[NKEY + NTP_SOUND];
    int nset = 0;
    const char *spike = 0, *preset = 0, *path = 0;
    synth_t *s = (synth_t *)mem;
    int nact = 0, i, t, last_end = 0, nout_ms;
    long cap;

    for (i = 1; i < argc; i++) {
        const char *w = argv[i];
        if (!strcmp(w, "--spike") && i + 1 < argc)
            spike = argv[++i];
        else if (!strcmp(w, "--preset") && i + 1 < argc)
            preset = argv[++i];
        else if (!strcmp(w, "--saw-blep"))      /* the pulse pad's saw band-limited (the blind pair's rung) */
            synth_host_saw_blep = 1;
        else if (!strcmp(w, "--key-pan") && i + 1 < argc) {   /* a rung's key pan: the section's X3 on the hybrid's
                                                               * width (tools/lofi_ref.py --check) */
            int v = atoi(argv[++i]);
            synth_host_key_pan = v < 0 ? 0 : v > 127 ? 127 : v;
        }
        else if (!strcmp(w, "--set") && i + 1 < argc) {
            char key[16];
            const char *kv = argv[++i], *eq = strchr(kv, '=');
            int k, v, found = 0;
            if (!eq || (size_t)(eq - kv) >= sizeof key)
                die(2, "--set wants key=val", kv);
            memcpy(key, kv, (size_t)(eq - kv));
            key[eq - kv] = 0;
            v = atoi(eq + 1);
            if (key[0] >= '0' && key[0] <= '9') {   /* a sound byte by its TP_ number (a fit's recipe: tools/h1_reach_round.py) */
                k = atoi(key);
                if (k < 0 || k >= NTP_SOUND || nset == NKEY + NTP_SOUND)
                    die(2, "--set: no such sound byte, or too many", key);
                set[nset].tp = k;
                set[nset].val = v < 0 ? 0 : v > 127 ? 127 : v;
                nset++;
                continue;
            }
            for (k = 0; k < NKEY; k++)
                if (!strcmp(key, KEY[k].name)) {
                    set[nset].tp = KEY[k].tp;
                    set[nset].val = v < 0 ? 0 : v > 127 ? 127 : v;   /* (applied below: a default would wipe it) */
                    nset++;
                    found = 1;
                }
            if (!found)
                die(2, "unknown --set name", key);
        } else if (!path && w[0] != '-')
            path = w;
        else {                                   /* one argument may hold a whole phrase, as the shell quotes one: a
                                                  * tool that passes it as a single string plays every event, not the
                                                  * first and silence after it */
            const char *q = w;
            for (;;) {
                int note, vel, len, tag = nact, used = 0;
                while (*q == ' ' || *q == '\t')
                    q++;
                if (!*q)
                    break;
                if (sscanf(q, "%d:%d:%d:%d%n", &t, &note, &vel, &len, &used) != 4 || used <= 0)
                    die(2, "an event is t_ms:note:vel:len_ms", q);
                q += used;
                if (nact + 2 > MAX_ACT)
                    die(2, "too many events", 0);
                act[nact].t = t, act[nact].on = 1, act[nact].note = note, act[nact].vel = vel, act[nact].tag = tag;
                nact++;
                act[nact].t = t + len, act[nact].on = 0, act[nact].note = note, act[nact].vel = vel,
                    act[nact].tag = tag;
                nact++;
                if (t + len > last_end)
                    last_end = t + len;
            }
        }
    }
    if (!path)
        die(2, "no output file", 0);
    if (!nact)
        die(2, "no events", 0);

    for (i = 0; i < NTRK; i++)
        sound_default(par[i], EG_HYBRID);
    memset(par[NTRK], 0, NTP);                   /* (the conductor's row: the shared LFO, off) */
    if (preset) {
        int k, found = -1;
        for (k = 0; k < NPRESETS; k++)
            if (!strcmp(PRESETS[k].name, preset))
                found = k;
        if (found < 0)
            die(2, "unknown --preset", preset);
        memcpy(par[TRK], PRESETS[found].par, NTP_SOUND);
    }
    if (spike) {
        int k;
        for (k = 0; k < NRUNG; k++)
            if (RUNG[k].sp && !strcmp(RUNG[k].name, spike))
                synth_spike = RUNG[k].sp;
        if (!synth_spike)
            synth_spike = spike_find(spike);
        if (!synth_spike) {
            fprintf(stderr, "render_par: unknown --spike \"%s\"; the rungs there are:", spike);
            for (k = 0; k < NRUNG; k++)
                if (RUNG[k].sp)
                    fprintf(stderr, " %s", RUNG[k].name);
            fprintf(stderr, "\n");
            return 2;
        }
    }
    for (i = 0; i < nset; i++)
        par[TRK][set[i].tp] = (uint8_t)set[i].val;
    /* the capture is the voice's own output: no sends, whatever the preset or the sets said */
    par[TRK][TP_SEND1] = par[TRK][TP_SEND2] = 0;

    qsort(act, (size_t)nact, sizeof(act_t), act_cmp);

    nout_ms = last_end + 1500;                   /* (the plan's tail: 1.5 s past the last event's end) */
    cap = (long)nout_ms * 441 / 10 + (long)(nact + 2) * N;   /* (each wait renders whole blocks: up to N - 1 more
                                                             * than it asks, and there are at most nact + 1 waits) */
    out = (float *)malloc((size_t)cap * sizeof(float));
    if (!out)
        die(1, "out of memory", 0);

    hyb_bank_hook_set(instr_find);            /* (the instruments: the region's sets, as the firmware finds them; without it
                                                * a preset of a set in the region plays its attack's click alone) */
    hyb_resolve_all();                         /* (as app_init: the render parses no set) */
    synth_init(s, par);
    synth_tempo(s, 120.0f);
    t = 0;
    for (i = 0; i < nact; i++) {
        if (act[i].t > t) {
            advance_ms(s, act[i].t - t);
            t = act[i].t;
        }
        if (act[i].on)
            synth_note_on(s, TRK, act[i].note, act[i].vel, 0, (uint32_t)act[i].tag);
        else
            synth_note_off(s, TRK, (uint32_t)act[i].tag);
    }
    advance_ms(s, nout_ms - t);
    if (fq_flag_take())                         /* (on the FM-1 a flagged block is silenced and healed) */
        fprintf(stderr, "render_par: %s: an integer sink's flag was set -- a contribution past its limit\n", path);

    {
        FILE *f = fopen(path, "wb");
        if (!f)
            die(1, "cannot write", path);
        if (fwrite(out, sizeof(float), (size_t)out_n, f) != (size_t)out_n)
            die(1, "short write", path);
        if (fclose(f))
            die(1, "cannot close", path);
    }
    printf("%s: %ld samples (%.3f s) at %d Hz%s\n", path, out_n, (double)out_n / 44100.0, 44100,
           spike ? ", a spike's" : "");
    free(out);
    return 0;
}
