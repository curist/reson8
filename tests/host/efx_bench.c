/* SPDX-License-Identifier: MPL-2.0 */
/* Each catalog row in a track's slot, as on its bus (LOOM 8e7ef8b's efx_bench, over this tree's runner): efx_slot_set,
 * efx_slot_alloc and efx_slot_run, the pool installed and cleared to the end (efx_clear_step) before the first block, at
 * the row's defaults, on stereo noise and on mono noise (0.1), 400 blocks of 256 frames, the last 300 counted: host
 * instructions a sample, at full mix and at mix 90. Rows appended to the catalog appear here as they land.
 *
 * A guide, never the unit's figure: the host's instructions are not the FM-1's cycles, and a row's place in the budget
 * is decided on the unit (the spec's §6). Upstream measured about 4.4 of its cycles per host instruction for a slot
 * (2026-11-26, 396 MHz: lofi 92 here, ~400 cycles there); that ratio is theirs, at their clock, not ours.
 *
 * A row the slot cannot run on a track's bus is skipped with a note: ring and tape run on the voices there
 * (efx_slot_voice), so a bus never runs them. The phaser's jet and deep, a STYLE of its row (X2), are rows of their own
 * below its, as the reverb's lush is. Not in make test (timing-free but slow): run by hand.
 *   tests/host/efx_bench.sh */
/* hybrid-region: none -- the slot runner on noise, no voice and no instrument set (tools/lint_hybrid_region.py) */
/* region-base: none -- no voice plays: neither the frames tables nor the piano is read (tools/lint_hybrid_region.py) */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "efx.h"
#include "res_fixture.h"                       /* plat_res over the region's payload: what synth.c's link asks for */
#include "instr_count.h"

#define BN 256
#define NB 400                                 /* blocks a run */
#define SKIP 100                               /* the first, not counted (the glides settle) */
#define POOL_NB 66                             /* the firmware's count */
static int16_t pool[POOL_NB * EFX_INS_N];
static uint8_t slb[EFX_SLOT_BYTES] __attribute__((aligned(8)));
static float in_l[NB * BN], in_r[NB * BN], wl[NB * BN], wr[NB * BN];

static uint32_t rng;
static float noise(void)
{
    rng = rng * 1664525u + 1013904223u;
    return (float)(int32_t)rng * (1.0f / 2147483648.0f);
}
static void inputs(int mono)
{
    rng = 1u;
    for (int i = 0; i < NB * BN; i++) {
        in_l[i] = 0.1f * noise();
        in_r[i] = mono ? in_l[i] : 0.1f * noise();
    }
}
/* host instructions a sample over the counted blocks; -1: the row does not run on a track's bus, -2: the pool refused
 * its memory. sty: the phaser's STYLE (X2) when not 0 */
static double run_x(int ef, int mode, int mix, int sty, const uint8_t *xs)
{
    efx_slot_t *s = (efx_slot_t *)(void *)slb;
    const uint8_t knob[4] = {EFX[ef].def[0], EFX[ef].def[1], EFX[ef].def[2], (uint8_t)mix};
    uint64_t i0 = 0;
    memset(slb, 0, sizeof slb);
    efx_pool_set(pool, POOL_NB);
    efx_tempo(120.0f);
    efx_slot_set(s, ef, mode, knob);
    if (sty) {
        uint8_t xt[4] = {EFX[ef].xdef[0], (uint8_t)sty, EFX[ef].xdef[2], EFX[ef].xdef[3]};
        efx_slot_extras(s, xt);
    }
    if (xs)                                    /* (the extras whole: the delay's wobble and smear, a reverb's type) */
        efx_slot_extras(s, xs);
    if (efx_slot_voice(s))
        return -1.0;
    efx_slot_alloc(s, EFXP_TRACK);
    if (!efx_slot_held(s))
        return -2.0;
    while (efx_clear_step() > 0)
        ;
    memcpy(wl, in_l, sizeof wl);
    memcpy(wr, in_r, sizeof wr);
    for (int b = 0; b < NB; b++) {
        if (b == SKIP)
            i0 = instr_now();
        efx_slot_run(s, wl + b * BN, wr + b * BN, BN);
    }
    return (double)(instr_now() - i0) / ((double)(NB - SKIP) * BN);
}
static double run_s(int ef, int mode, int mix, int sty) { return run_x(ef, mode, mix, sty, 0); }
static double run(int ef, int mode, int mix) { return run_s(ef, mode, mix, 0); }
/* the rows of the reverb's types and the delay's extras (spec 2026-12-18): plate, lush, shimmer beside the row's lush S;
 * the delay with WOBBLE, SMEAR and both at 64 beside it plain */
static const struct { const char *name; int ef, mode; uint8_t xt[4]; } XR[] = {
    {"  plate", EF_REVERB, RV_PLATE, {RV_PLATE, 72, 0, 0}},
    {"  lush", EF_REVERB, RV_LUSH, {RV_LUSH, 48, 0, 0}},
    {"  shimmer", EF_REVERB, RV_SHIMMER, {RV_SHIMMER, 64, 0, 0}},
    {"  dl wob", EF_DELAY, 0, {64, 127, 64, 0}},
    {"  dl smr", EF_DELAY, 0, {64, 127, 0, 64}},
    {"  dl both", EF_DELAY, 0, {64, 127, 64, 64}},
};
#define NXR (int)(sizeof XR / sizeof XR[0])
int main(void)
{
    static double v[NEF][4], ph[2][4], xr[NXR][4];
    for (int mono = 0; mono < 2; mono++) {
        inputs(mono);
        for (int ef = 1; ef < NEF; ef++) {
            const int mode = ef == EF_REVERB ? EFX[ef].xdef[0] : 0;   /* (the reverb's type: its row's default) */
            v[ef][2 * mono] = run(ef, mode, 127);
            v[ef][2 * mono + 1] = run(ef, mode, 90);
        }
        for (int x = 0; x < NXR; x++) {
            xr[x][2 * mono] = run_x(XR[x].ef, XR[x].mode, 127, 0, XR[x].xt);
            xr[x][2 * mono + 1] = run_x(XR[x].ef, XR[x].mode, 90, 0, XR[x].xt);
        }
        for (int y = 0; y < 2; y++) {             /* (jet, deep: the phaser's STYLE 1 and 2) */
            ph[y][2 * mono] = run_s(EF_PHASER, 0, 127, y + 1);
            ph[y][2 * mono + 1] = run_s(EF_PHASER, 0, 90, y + 1);
        }
    }
    printf("host instructions a sample, a track's slot at its defaults (a guide, never the unit's figure)\n");
    printf("%-10s %9s %9s %9s %9s\n", "row", "stereo", "st mix90", "mono", "mono mix90");
    for (int ef = 1; ef < NEF; ef++) {
        if (v[ef][0] == -1.0) {
            printf("%-10s skipped: it runs on the voices on a track (efx_slot_voice), never on the bus\n", EF_NAME[ef]);
            continue;
        }
        if (v[ef][0] == -2.0) {
            printf("%-10s skipped: the pool (%d blocks) refused its memory\n", EF_NAME[ef], POOL_NB);
            continue;
        }
        printf("%-10s %9.1f %9.1f %9.1f %9.1f\n", EF_NAME[ef], v[ef][0], v[ef][1], v[ef][2], v[ef][3]);
    }
    for (int x = 0; x < NXR; x++)
        printf("%-10s %9.1f %9.1f %9.1f %9.1f\n", XR[x].name, xr[x][0], xr[x][1], xr[x][2], xr[x][3]);
    printf("%-10s %9.1f %9.1f %9.1f %9.1f\n", "  jet", ph[0][0], ph[0][1], ph[0][2], ph[0][3]);
    printf("%-10s %9.1f %9.1f %9.1f %9.1f\n", "  deep", ph[1][0], ph[1][1], ph[1][2], ph[1][3]);
    return 0;
}
