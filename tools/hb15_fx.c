/* SPDX-License-Identifier: MPL-2.0 */
/* One send through fx.c for the HB15 listening round (tools/hb15_round.py): a mono float32 file in, stereo float32 out
 * (the send dry, and the effect's return at 0.7 beside it: fx_render.c's mix). Built once against each tree's fx.c.
 *   hb15_fx IN.f32 OUT.f32 PICK K0 K1 K2 K3 WOBBLE SMEAR BPM */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "fx.h"
#include "efx.h"

/* (no master here: fx.c's master calls the catalog's runner, stubbed) */
efx_slot_t *efx_post_slot;
void (*efx_post)(efx_slot_t *, float *, float *, int);
void efx_slot_run(efx_slot_t *s, float *l, float *r, int n) { (void)s; (void)l; (void)r; (void)n; }
void efx_slot_run_master(efx_slot_t *s, float *l, float *r, int n) { (void)s; (void)l; (void)r; (void)n; }

#define BLK 64
static int16_t dly_l[FX_DLY_LEN], dly_r[FX_DLY_LEN], rv[FX_RV_LEN];
static int16_t smear[FX_SMEAR_ROOM];
static uint8_t fxb[FXSLOT_BYTES] __attribute__((aligned(8)));

int main(int argc, char **argv)
{
    fxslot_t *fx = (fxslot_t *)fxb;
    uint8_t kn[4];
    float in[BLK], ol[BLK], orr[BLK], *src, *out;
    long n, i;
    FILE *f;
    if (argc != 11) {
        fprintf(stderr, "usage: hb15_fx IN.f32 OUT.f32 PICK K0 K1 K2 K3 WOBBLE SMEAR BPM\n");
        return 2;
    }
    f = fopen(argv[1], "rb");
    if (!f) { fprintf(stderr, "hb15_fx: no %s\n", argv[1]); return 1; }
    fseek(f, 0, SEEK_END);
    n = ftell(f) / 4;
    fseek(f, 0, SEEK_SET);
    src = calloc((size_t)n + BLK, 4);
    out = calloc((size_t)n * 2 + 2 * BLK, 4);
    if (fread(src, 4, (size_t)n, f) != (size_t)n) return 1;
    fclose(f);
    for (i = 0; i < 4; i++)
        kn[i] = (uint8_t)atoi(argv[4 + i]);
    fx_init(fx, dly_l, dly_r, rv);
    fx_smear_room(fx, smear, FX_SMEAR_ROOM);
    fx_tempo(fx, (float)atof(argv[10]));
    fx_set(fx, atoi(argv[3]), kn);
    fx_extras(fx, atoi(argv[8]), atoi(argv[9]));
    memset(in, 0, sizeof in);
    for (i = 0; i < 700; i++) {                              /* (a lush-family mode empties its line first) */
        memset(ol, 0, sizeof ol);
        memset(orr, 0, sizeof orr);
        fx_process(fx, in, ol, orr, BLK);
    }
    for (i = 0; i < n; i += BLK) {
        long k, m = n - i < BLK ? n - i : BLK;
        for (k = 0; k < BLK; k++)
            in[k] = i + k < n ? src[i + k] : 0.0f;
        memset(ol, 0, sizeof ol);
        memset(orr, 0, sizeof orr);
        fx_process(fx, in, ol, orr, BLK);
        for (k = 0; k < m; k++) {
            out[2 * (i + k)] = in[k] + 0.7f * ol[k];
            out[2 * (i + k) + 1] = in[k] + 0.7f * orr[k];
        }
    }
    f = fopen(argv[2], "wb");
    fwrite(out, 4, (size_t)n * 2, f);
    fclose(f);
    return 0;
}
