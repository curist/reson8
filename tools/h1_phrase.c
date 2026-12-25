/* SPDX-License-Identifier: MPL-2.0 */
/* h1's own side of an h1 listening round (tools/h1_round.py): one of h1's instruments (TIDE .. INK, and BONK, TILT,
 * HAUNT and ORBIT for their own round), its own unchanged
 * code (tests/host/h1_ref/h1, or a scratch copy of it with one declared substitution), played through h1's own voice
 * path as far as a round needs it — block() a control block, note() at a note, render(), h1's ADSR (core/synth.c
 * mod_run's att/kd/sus/kr and voice_block's stages, the envelope stepped from its last value across the block as
 * h1's mix does), a note-off clearing the voice's gate (h1's voice_off: RAIN strikes only while it is held), h1's mix
 * gain (InstDef.gain x algo_gain) and the instrument's post on the mix (PIP's CRUNCH, KOI's SINK: core/synth.c runs
 * it on the instrument's sum each block; here the mono sum is its left, a copy of it its right, and the left is kept)
 * — on eight voices, mono, dry. Velocity is the event's
 * but the rounds play 127, where h1's velocity gain is 1 and its velocity low-pass open (core/synth.c vel_set).
 *   h1_phrase OUT.f32 INST ALGO K1 K2 K3 K4 "T:NOTE:VEL:DUR ..."     (K: 0..127 bytes; T, DUR in ms; a 1.5 s tail)
 *   H1_PHRASE_BENCH=1: the run's instructions and voice-samples on stderr (tools/h1_cost.py); H1_PHRASE_NORENDER=1
 *   with it skips render() alone, so the difference is the instrument's own code a voice-sample. */
#include "h1/internal.h"
#include "h1/dsp.h"
#include "instr_count.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

f32 sin_tab[SIN_N + 1];

void dsp_init(void)                              /* (h1 c7734d9 core/synth.c:127-131) */
{
    int i;
    for (i = 0; i <= SIN_N; i++)
        sin_tab[i] = sin_turns((f32)i / (f32)SIN_N);
}

/* (h1 core/synth.c:23: TIDE's, KNOT's, PIP's, LAVA's, TURBO's, KOI's, URCHIN's and INK's rows) */
static const f32 ALGO_GAIN[][NALGO] = {{1.000f, 1.000f, 1.334f, 1.259f, 0.891f, 1.334f, 1.259f, 0.841f},
                                    {1.000f, 0.891f, 1.000f, 0.668f, 0.841f, 1.259f, 0.841f, 0.841f},
                                    {0.841f, 1.000f, 1.000f, 1.000f, 0.841f, 1.585f, 1.000f, 1.000f},
                                    {0.841f, 0.794f, 1.000f, 0.891f, 1.000f, 0.891f, 1.496f, 1.000f, 1.426f},
                                    {1.189f, 1.000f, 1.000f, 1.189f, 1.585f, 1.000f, 1.259f, 1.000f},
                                    {1.000f, 1.000f, 1.189f, 1.189f, 1.122f, 1.000f, 0.750f, 1.259f},
                                    {1.000f, 1.122f, 0.891f, 1.122f, 1.413f, 1.189f, 1.189f, 1.000f},
                                    {1.122f, 0.750f, 1.000f, 1.000f, 1.000f, 1.000f, 1.000f, 0.841f}};
static const InstDef *const REF[] = {&inst_tide, &inst_knot, &inst_pip, &inst_lava, &inst_turbo, &inst_koi,
                                     &inst_urchin, &inst_ink};
#ifdef H1_PHRASE_EXTRA                         /* (the instruments the gate's reference does not hold yet: BONK,
                                                 * TILT, HAUNT and ORBIT, their own sources out of the pin; h1_cost.py
                                                 * and their own rounds build with it) */
static const f32 EXTRA_GAIN[][NALGO] = {{0.794f, 1.000f, 1.000f, 1.000f, 0.668f, 0.794f, 0.708f, 1.000f},
                                        {0.750f, 0.668f, 0.750f, 0.750f, 1.059f, 1.000f, 1.189f, 0.447f},
                                        {0.794f, 0.841f, 0.750f, 1.679f, 0.668f, 1.413f, 1.000f, 1.000f},
                                        {1.122f, 0.794f, 0.794f, 0.794f, 0.794f, 0.668f, 0.668f, 0.750f}};
static const InstDef *const EXTRA[] = {&inst_bonk, &inst_tilt, &inst_haunt, &inst_orbit};
#endif
uint8_t opt[NOPT];                               /* (PIP's picture reads them; the picture never runs here) */
H1State st;                                      /* (INK's, BONK's and TILT's pictures read it, and never run here) */
void eng_post(int type, int a) { (void)type; (void)a; }
#define SR 44100.0f
#define MAXEV 64
#define NV 8

typedef struct { int on, off, note, vel; } ev_t;

int main(int argc, char **argv)
{
    static Voice v[NV];
    static uint8_t stage[NV];
    static f32 vt[CTRL], rt[CTRL];
    const InstDef *d = 0;
    const f32 *gain = 0;
    ev_t ev[MAXEV];
    int nev = 0, inst, algo, i, n, f, end = 0;
    int bench = getenv("H1_PHRASE_BENCH") != 0, noren = getenv("H1_PHRASE_NORENDER") != 0;
    uint64_t bi0 = 0, bvi = 0;
    uint32_t rng = 0x2F6E2B1u, stamp[NV] = {0}, clock = 0;
    f32 *out, att, kd, sus, kr, dt = (f32)CTRL / SR, brate = SR / (f32)CTRL;
    Blk b;
    char *tok, *save;
    if (getenv("H1_PHRASE_SEED"))                /* (another seed for the notes' r1 and r2: h1 against itself) */
        rng = (uint32_t)strtoul(getenv("H1_PHRASE_SEED"), 0, 0);
    if (!rng) {                                  /* (xorshift stays at 0: every note's r1 and r2 would be 0) */
        fprintf(stderr, "h1_phrase: H1_PHRASE_SEED must not be 0\n");
        return 2;
    }
    FILE *fo;
    if (argc != 9) {
        fprintf(stderr, "usage: h1_phrase OUT.f32 INST ALGO K1 K2 K3 K4 \"T:NOTE:VEL:DUR ...\"\n");
        return 2;
    }
    inst = atoi(argv[2]);
    algo = atoi(argv[3]);
    {
        int nref = (int)(sizeof REF / sizeof REF[0]);
        const f32 *grow = 0;
#ifdef H1_PHRASE_EXTRA
        int nextra = (int)(sizeof EXTRA / sizeof EXTRA[0]);
#endif
        if (inst >= 0 && inst < nref) {
            d = REF[inst];
            grow = ALGO_GAIN[inst];
        }
#ifdef H1_PHRASE_EXTRA
        else if (inst >= nref && inst < nref + nextra) {
            d = EXTRA[inst - nref];
            grow = EXTRA_GAIN[inst - nref];
        }
#endif
        if (!d || algo < 0 || algo >= NALGO || !d->algo[algo]) {
            fprintf(stderr, "h1_phrase: no such instrument or algorithm\n");
            return 2;
        }
        gain = grow;
    }
    memset(&b, 0, sizeof b);
    for (i = 0; i < 4; i++)
        b.k[i] = (f32)atoi(argv[4 + i]) * (1.0f / 127.0f);
    b.algo = algo;
    b.sr = SR;
    b.isr = 1.0f / SR;
    b.step = dt;
    b.bpm = 120.0f;
    for (tok = strtok_r(argv[8], " ", &save); tok && nev < MAXEV; tok = strtok_r(0, " ", &save)) {
        int t, nt, vel, dur;
        if (sscanf(tok, "%d:%d:%d:%d", &t, &nt, &vel, &dur) != 4) {
            fprintf(stderr, "h1_phrase: an event is T:NOTE:VEL:DUR, not %s\n", tok);
            return 2;
        }
        ev[nev].on = (int)((f32)t * 0.001f * SR) / CTRL * CTRL;     /* (h1's notes start a control block) */
        ev[nev].off = (int)((f32)(t + dur) * 0.001f * SR) / CTRL * CTRL;
        ev[nev].note = nt;
        ev[nev].vel = vel;
        if (ev[nev].off + (int)(1.5f * SR) > end)
            end = ev[nev].off + (int)(1.5f * SR);
        nev++;
    }
    /* h1's ENV (InstParams.env, the instrument's defaults): core/synth.c mod_run */
    att = dt / (0.0015f * exp2fx((f32)d->def.env[0] * 0.114f));
    kd = onepole_k(0.02f * exp2fx((f32)d->def.env[1] * 0.08f), brate);
    sus = (f32)d->def.env[2] * 0.01f;
    kr = onepole_k(0.015f * exp2fx((f32)d->def.env[3] * 0.084f), brate);
    dsp_init();
    n = end / CTRL * CTRL + CTRL;
    out = calloc((size_t)n, sizeof *out);
    for (i = 0; i < NV; i++)
        v[i].idx = (uint8_t)i;
    if (bench)
        bi0 = instr_now();
    for (f = 0; f < n; f += CTRL) {
        int e, j;
        d->block(&b);
        for (e = 0; e < nev; e++) {
            if (ev[e].off == f)
                for (i = 0; i < NV; i++)
                    if (stage[i] && stage[i] < 4 && v[i].note == ev[e].note) {
                        stage[i] = 4;
                        v[i].gate = 0;           /* (h1's voice_off: the key let go; RAIN stops striking) */
                    }
            if (ev[e].on == f) {
                int pick = -1;
                for (i = 0; i < NV && pick < 0; i++)
                    if (!stage[i])
                        pick = i;
                for (i = 0; i < NV && pick < 0; i++)   /* (none free: the oldest, as h1 steals) */
                    if (pick < 0 || stamp[i] < stamp[pick])
                        pick = i;
                if (pick < 0)
                    pick = 0;
                v[pick].note = (uint8_t)ev[e].note;
                v[pick].vel = (uint8_t)ev[e].vel;
                v[pick].pitch = v[pick].target = (f32)ev[e].note;
                v[pick].gate = 1;
                v[pick].age = 0.0f;
                v[pick].r1 = rng_f(&rng);
                v[pick].r2 = rng_f(&rng);
                if (getenv("H1_PHRASE_R2"))      /* (every note's r2 fixed, the draw still taken: PIP's and LEAD's
                                                  * starting width held, r1 as drawn) */
                    v[pick].r2 = (f32)atof(getenv("H1_PHRASE_R2"));
                stage[pick] = 1;
                stamp[pick] = ++clock;
                d->note(&v[pick], &b);
            }
        }
        for (i = 0; i < NV; i++) {
            f32 e0, e1, de, g;
            if (!stage[i])
                continue;
            e0 = v[i].env;
            switch (stage[i]) {                   /* (core/synth.c voice_block) */
            case 1:
                v[i].env += att;
                if (v[i].env >= 1.0f) {
                    v[i].env = 1.0f;
                    stage[i] = 2;
                }
                break;
            case 2:
            case 3:
                v[i].env += (sus - v[i].env) * kd;
                break;
            default:
                v[i].env -= v[i].env * kr + 0.00002f;
                if (v[i].env <= 0.0003f) {
                    v[i].env = 0.0f;
                    stage[i] = 0;
                }
                break;
            }
            e1 = v[i].env;
            if (!noren)
                d->render(&v[i], &b, vt, CTRL);
            bvi += (uint64_t)CTRL;
            v[i].age += dt;
            g = d->gain * gain[algo];
            de = (e1 - e0) * (1.0f / (f32)CTRL);
            for (j = 0; j < CTRL; j++)
                out[f + j] += vt[j] * (e0 + de * (f32)j) * g;
        }
        if (d->post) {                           /* (the instrument's mix effect, on its sum: PIP's CRUNCH, KOI's
                                                  * SINK; its right channel a copy of the mono sum, discarded) */
            memcpy(rt, out + f, sizeof rt);
            d->post(&b, out + f, rt, CTRL);
        }
    }
    if (bench)
        fprintf(stderr, "bench instr=%llu vs=%llu\n", (unsigned long long)(instr_now() - bi0),
                (unsigned long long)bvi);
    fo = fopen(argv[1], "wb");
    if (!fo || fwrite(out, sizeof *out, (size_t)n, fo) != (size_t)n) {
        fprintf(stderr, "h1_phrase: cannot write %s\n", argv[1]);
        return 1;
    }
    fclose(fo);
    return 0;
}
