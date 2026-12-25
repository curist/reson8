/* SPDX-License-Identifier: MPL-2.0 */
/* The probe build's split of a voice's time (XY_VPROF=1, synth.h synth_vprof): on a counting clock, sixteen PM voices
 * started in one block and a stereo hybrid chord each fill the engine, sub-block and loop buckets and the fresh chunk's,
 * and the three per-sample buckets nest inside the engine's own render time (synth_prof), as the profiler reads them.
 * docs/superpowers/plans/2026-11-18-shared-voice-path.md, Task 3. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "synth.h"
#include "res_fixture.h"
#include "res_base.h"                           /* res_base(): the frames wavetables, from the region */
#include "hybrid.h"
#include "instruments.h"

#if !XY_VPROF
#error "build with -DXY_VPROF=1"
#endif
#define N 256
static uint8_t par[NTRK + 1][NTP];
static _Alignas(16) uint8_t smem[SYNTH_BYTES];
static synth_t *S = (synth_t *)smem;
static float L[N], R[N], S1[N], S2[N];
static uint32_t ticks;
static uint32_t count_clk(void) { return ++ticks; }

static int sound(int trk, const char *nm)
{
    int k;
    for (k = 0; k < NPRESETS; k++)
        if (!strcmp(PRESETS[k].name, nm)) {
            memcpy(par[trk], PRESETS[k].par, NTP_SOUND);
            return 1;
        }
    fprintf(stderr, "vprof_test: no preset %s\n", nm);
    return 0;
}
static void blocks(int nb)
{
    while (nb-- > 0) {
        memset(L, 0, sizeof L); memset(R, 0, sizeof R); memset(S1, 0, sizeof S1); memset(S2, 0, sizeof S2);
        synth_prepare(S, N);
        synth_render(S, NVOICE / 2, NVOICE, L, R, S1, S2, N);
        synth_render(S, 0, NVOICE / 2, L, R, S1, S2, N);
    }
}
static int check(const char *name, int e)
{
    int c, bad = 0;
    uint32_t b[VP_N] = {0};
    for (c = 0; c < 2; c++) {
        int k;
        uint32_t in = 0;
        for (k = 0; k < VP_N; k++)
            b[k] += synth_vprof[c][e][k];
        in = synth_vprof[c][e][VP_ENG] + synth_vprof[c][e][VP_SUB] + synth_vprof[c][e][VP_LOOP];
        if (in > synth_prof[c][e]) {
            printf("FAIL: %s core %d: the buckets %u exceed the engine's render %u\n", name, c, in, synth_prof[c][e]);
            bad++;
        }
    }
    if (!b[VP_ENG] || !b[VP_SUB] || !b[VP_LOOP] || !b[VP_CFRESH] || !b[VP_CHELD]) {
        printf("FAIL: %s: an empty bucket: eng %u sub %u loop %u fresh %u held %u\n", name, b[VP_ENG], b[VP_SUB],
               b[VP_LOOP], b[VP_CFRESH], b[VP_CHELD]);
        bad++;
    }
    return bad;
}
static void reset(void)
{
    memset((void *)synth_vprof, 0, sizeof synth_vprof);
    memset((void *)synth_prof, 0, sizeof synth_prof);
}

int main(void)
{
    res_base();                                /* the frames tables, as app_init sets them (tests/host/res_base.h) */
    static const uint8_t KEYS[4][4] = {{48, 52, 55, 59}, {50, 53, 57, 60}, {62, 65, 69, 72}, {64, 67, 71, 74}};
    int t, j, bad = 0;
    hyb_bank_hook_set(instr_find);
    hyb_resolve_all();                         /* (as app_init: the render parses no set) */
    synth_clock = count_clk;
    for (t = 0; t < NTRK; t++)
        sound_default(par[t], EG_HYBRID);
    for (t = 0; t < 4; t++)
        if (!sound(t, "e-piano"))
            return 1;
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    reset();
    for (t = 0; t < 4; t++)
        for (j = 0; j < 4; j++)
            synth_note_on(S, t, KEYS[t][j], 100, 0, (uint32_t)(1 + t * 4 + j));
    blocks(172);
    bad += check("pm chord16", EG_PM);

    for (t = 0; t < NTRK; t++)
        sound_default(par[t], EG_HYBRID);
    if (!sound(0, "grand"))
        return 1;
    synth_init(S, par);
    reset();
    for (j = 0; j < 4; j++)
        synth_note_on(S, 0, KEYS[0][j], 100, 0, (uint32_t)(1 + j));
    blocks(172);
    bad += check("hybrid chord", EG_HYBRID);
    if (!bad)
        printf("  ok    vprof: engine, sub-block, loop and both chunk buckets filled, nested in the engine's render\n");
    return bad ? 1 : 0;
}
