/* SPDX-License-Identifier: MPL-2.0 */
/* A kit's character moved from the drumline's own stage (char_bus, as engine.c's dl_char ran it) to the kit's slot
 * (synth_kit_slots: the runner's glides and its mix pass around the same stage), landing 8. What it did to the sound is
 * the start fade and rounding, not a new sound: each `kit <type> <mix>` case of tests/host/dsp_hash.c is rendered both
 * ways on the same kit and the same hits, and from frame 4,096 on (the mix's glide has snapped, ~3,900 frames) the
 * largest sample difference is read against the signal's own peak:
 *   the six non-ring types at mix 127   <= -140 dB (0 expected, and printed: a non-zero one is a denormal flush on a
 *                                          piece's edge, spec 9)
 *   the six non-ring types at mix 64    <= -120 dB (measured: 0 from frame 4,096 on; the hashes move only in the start
 *                                          fade before it)
 *   ring at both mixes                  printed only: its depth glide and phasor renormalisation happen once a 32-frame
 *                                          piece instead of once a call, so it moves throughout
 * It is the record's evidence for the 14 moved `kit` cases of dsp_hash.
 *   tests/host/kit_floor_test.sh */
/* hybrid-region: none -- a kit and its slots only, no hybrid voice sounds; the base is res_base() (tools/lint_hybrid_region.py) */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "synth.h"
#include "drumline.h"
#include "efx.h"
#include "res_fixture.h"                       /* plat_res over the region's payload */
#include "res_base.h"                           /* res_base(): the frames wavetables, from the region */

#define BLK 64
#define NB 160                                  /* blocks a case: 10,240 frames */
#define FROM 4096                               /* the glide has snapped by here */
static uint8_t par[NTRK + 1][NTP];
static uint8_t dpar[NTP];
static _Alignas(16) uint8_t smem[SYNTH_BYTES];
static uint8_t dbuf[DRUMLINE_BYTES] __attribute__((aligned(8)));
static int16_t pool[EFX_MAX * EFX_INS_N];
static float outl[2][BLK * NB], outr[2][BLK * NB];     /* [way]: 0 char_bus, 1 synth_kit_slots */
static int bad;

/* the default kit, its dynamic filter on, keys 1-3 hit and then the tails (dsp_hash's kit_case), the character through
 * `way` */
static void render(int way, int type, int mix)
{
    synth_t *s = (synth_t *)(void *)smem;
    drumline_t *dl = (drumline_t *)(void *)dbuf;
    uint8_t kpar[NTP] = {0};
    efx_slot_t *by[EP_TRK0 + 2 * NTRK] = {0};
    chbus_t kc;
    float L[BLK], R[BLK], S1[BLK], S2[BLK];
    int i, k, b;
    memset(dpar, 0, sizeof dpar);
    for (i = 0; i < DL_NSOUND; i++)
        for (k = 0; k < DP_N; k++)
            dpar[TP_DRUM(i, k)] = DL_DEFAULT_KIT[i][k];
    dfe_defaults(dpar);
    dpar[TP_R] = 64; dpar[TP_S] = 20;
    for (i = 0; i < DL_NSOUND; i++) {
        dpar[TP_DRUM(i, DP_SEND1)] = 64;
        dpar[TP_DRUM(i, DP_SEND2)] = 32;
    }
    kpar[TP_CTYPE] = (uint8_t)type; kpar[TP_CAMT] = 70; kpar[TP_CTONE] = 40; kpar[TP_CMIX] = (uint8_t)mix;
    memset(&kc, 0, sizeof kc);
    memset(smem, 0, sizeof smem);
    synth_init(s, par);
    efx_pool_set(pool, 66);
    synth_kit_set(s, 0, kpar, kpar);
    by[EP_TRACK(0, 0)] = synth_slot(s, 0, 0);
    by[EP_TRACK(0, 1)] = synth_slot(s, 0, 1);
    efx_place(by, EP_TRK0 + 2 * NTRK);
    while (efx_clear_step() > 0)
        ;
    drumline_init(dl, dpar);
    drumline_filter(dl, FT_DYNAMIC, 40, 80, 70, 100);
    for (b = 0; b < NB; b++) {
        if (b == 0)
            drumline_hit(dl, 0, 120, 0, 0, 0);
        if (b == 40) {
            drumline_hit(dl, 0, 70, 5, 1, 0);
            drumline_hit(dl, 1, 100, 0, 0, 0);
            drumline_hit(dl, 2, 90, 0, 0, 1);
        }
        memset(L, 0, sizeof L); memset(R, 0, sizeof R); memset(S1, 0, sizeof S1); memset(S2, 0, sizeof S2);
        drumline_render(dl, L, R, S1, S2, 0, BLK);
        if (way == 0)
            char_bus(&kc, kpar, L, R, BLK, mix);
        else
            synth_kit_slots(s, 0, L, R, 0, BLK);
        memcpy(&outl[way][b * BLK], L, sizeof L);
        memcpy(&outr[way][b * BLK], R, sizeof R);
    }
}

/* the case both ways: 1 when its difference is within `limit_db` (a limit of 0: printed only) */
static void floor_case(int type, int mix, float limit_db)
{
    float peak = 0.0f, diff = 0.0f, early = 0.0f, db;
    int i;
    char name[64];
    snprintf(name, sizeof name, "kit %s %d", EF_NAME[type], mix);
    render(0, type, mix);
    render(1, type, mix);
    for (i = 0; i < FROM; i++) {                /* (the start fade: the first frames, printed to show the move is there) */
        const float d = fabsf(outl[0][i] - outl[1][i]);
        if (d > early) early = d;
    }
    for (i = FROM; i < BLK * NB; i++) {
        float d;
        if (fabsf(outl[0][i]) > peak) peak = fabsf(outl[0][i]);
        if (fabsf(outr[0][i]) > peak) peak = fabsf(outr[0][i]);
        d = fabsf(outl[0][i] - outl[1][i]);
        if (d > diff) diff = d;
        d = fabsf(outr[0][i] - outr[1][i]);
        if (d > diff) diff = d;
    }
    db = diff > 0.0f && peak > 0.0f ? 20.0f * log10f(diff / peak) : -999.0f;
    printf("%-18s peak %.3g, before frame %d %.3g, after: largest difference %.3g (%.1f dB against the signal)", name,
           (double)peak, FROM, (double)early, (double)diff, (double)db);
    if (limit_db == 0.0f) {
        printf("  (printed)\n");
        bad += peak == 0.0f;                    /* (a silent run measures nothing) */
        return;
    }
    {   /* (a silent run measures nothing: no peak fails, and so does no move in the start fade -- both hold for every case) */
        const int ok = db <= limit_db && peak > 0.0f && early > 0.0f;
        printf("  %s\n", ok ? "ok" : "FAIL");
        bad += !ok;
    }
}

int main(void)
{
    int t, k;
    res_base();                                /* the frames tables, as app_init sets them (tests/host/res_base.h) */
    for (k = 0; k < NTRK + 1; k++)
        sound_default(par[k], EG_HYBRID);
    for (t = 1; t < NCT; t++) {
        floor_case(t, 127, t == CT_RING ? 0.0f : -140.0f);
        floor_case(t, 64, t == CT_RING ? 0.0f : -120.0f);
    }
    return bad != 0;
}
