/* SPDX-License-Identifier: MPL-2.0 */
/* The master's effect against its parent colour, and against a send, in host instructions a 256-frame block (the
 * 2026-12-03 optimisation spike; a guide, never the unit's figure -- the host's instructions are not the FM-1's cycles).
 * Rows: the frozen colour's tape (1b131b2c's color_block, copied below), the slot's tape on the master's pair broken
 * into its parts (wow_run, char_bus, the rest), and the catalog's rows on the master's pair against a send's place.
 *   tests/host/master_fx_bench.sh */
/* hybrid-region: none -- the slot runner on noise, no voice and no instrument set (tools/lint_hybrid_region.py) */
/* region-base: none -- no voice plays: neither the frames tables nor the piano is read (tools/lint_hybrid_region.py) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "fastmath.h"
#include "efx.h"
#include "fx.h"
#include "synth.h"
#include "res_fixture.h"
#include "instr_count.h"

#define BN 256
#define NB 300
#define SKIP 100
#define POOL_NB 66
#define SRATE 44100.0f
static int16_t pool[POOL_NB * EFX_INS_N];
static uint8_t slb[EFX_SLOT_BYTES] __attribute__((aligned(8)));
static float in_l[NB * BN], in_r[NB * BN], wl[NB * BN], wr[NB * BN], mono[NB * BN];
static uint32_t rng;
static float noise(void)
{
    rng = rng * 1664525u + 1013904223u;
    return (float)(int32_t)rng * (1.0f / 2147483648.0f);
}
#define CNT_BEGIN(b) if ((b) == SKIP) i0 = instr_now()
#define CNT_END ((double)(instr_now() - i0) / (double)(NB - SKIP))   /* instructions a block */

/* ---- the frozen colour (1b131b2c app/dsp/fx.c color_block, tape arm), its state a local struct ---- */
#define MST_COL_LINE 128
#define MC_DELAY 64.0f
typedef struct {
    float c_g, c_mk, c_lp, c_dep, c_mix, c_z[2][2], c_ph, c_fph;
    int16_t c_line[2 * MST_COL_LINE];
    int32_t c_pos;
} old_t;
static inline float mc_sat(float x)
{
    x = fm_minf(fm_maxf(x, -1.5f), 1.5f);
    return x - x * x * x * (4.0f / 27.0f);
}
static void old_coefs(old_t *m, int amt, int tone, int mix)
{
    float a = (float)amt * (1.0f / 127.0f), t = (float)tone * (1.0f / 127.0f);
    float g = 0.5f * fm_exp2f(a * 3.585f), x = fm_minf(g * 0.7f, 1.5f);
    m->c_mix = (float)mix * (1.0f / 127.0f);
    m->c_g = g;
    m->c_mk = 0.7f / (x - x * x * x * (4.0f / 27.0f)) * (1.0f - 0.15f * a);
    m->c_lp = 1.0f - fm_expf(-FM_TWO_PI * (1500.0f * fm_exp2f(t * 3.585f)) / SRATE);
    m->c_dep = (4.0f + 28.0f * a) * m->c_mix;
}
/* NOSAT: the wow only (what the saturation and the two poles cost is the difference) */
static inline __attribute__((always_inline)) void old_block(old_t *m, float *l, float *r, uint32_t n, int nosat)
{
    const float mix = m->c_mix, lp = m->c_lp;
    float z00 = m->c_z[0][0], z01 = m->c_z[0][1], z10 = m->c_z[1][0], z11 = m->c_z[1][1];
    const float g = m->c_g, mk = m->c_mk, dep = m->c_dep, dw = 0.55f / SRATE, df = 6.1f / SRATE;
    float ph = m->c_ph, fph = m->c_fph;
    int32_t pos = m->c_pos;
    uint32_t i;
    for (i = 0; i < n; i++) {
        float d, fr, yl, yr, a0, a1;
        int32_t k, k0, k1;
        m->c_line[pos] = (int16_t)(fm_clampf(l[i], -1.99f, 1.99f) * 16384.0f);
        m->c_line[MST_COL_LINE + pos] = (int16_t)(fm_clampf(r[i], -1.99f, 1.99f) * 16384.0f);
        ph += dw;
        fph += df;
        if (ph >= 1.0f) ph -= 1.0f;
        if (fph >= 1.0f) fph -= 1.0f;
        d = MC_DELAY + dep * (fm_sin_turns(ph) + 0.125f * fm_sin_turns(fph));
        k = (int32_t)d;
        fr = d - (float)k;
        k0 = (pos - k) & (MST_COL_LINE - 1);
        k1 = (k0 - 1) & (MST_COL_LINE - 1);
        a0 = (float)m->c_line[k0], a1 = (float)m->c_line[k1];
        yl = (a0 + fr * (a1 - a0)) * (1.0f / 16384.0f);
        a0 = (float)m->c_line[MST_COL_LINE + k0], a1 = (float)m->c_line[MST_COL_LINE + k1];
        yr = (a0 + fr * (a1 - a0)) * (1.0f / 16384.0f);
        pos = (pos + 1) & (MST_COL_LINE - 1);
        if (nosat) {
            l[i] = yl;
            r[i] = yr;
            continue;
        }
        z00 += lp * (mc_sat(yl * g) * mk - z00);
        z01 += lp * (z00 - z01);
        z10 += lp * (mc_sat(yr * g) * mk - z10);
        z11 += lp * (z10 - z11);
        l[i] = yl + mix * (z01 - yl);
        r[i] = yr + mix * (z11 - yr);
    }
    m->c_ph = ph;
    m->c_fph = fph;
    m->c_pos = pos;
    m->c_z[0][0] = fm_flush(z00);
    m->c_z[0][1] = fm_flush(z01);
    m->c_z[1][0] = fm_flush(z10);
    m->c_z[1][1] = fm_flush(z11);
}
static old_t oldst;
static double b_old(int mix, int nosat)
{
    uint64_t i0 = 0;
    memset(&oldst, 0, sizeof oldst);
    old_coefs(&oldst, 64, 64, mix);
    memcpy(wl, in_l, sizeof wl);
    memcpy(wr, in_r, sizeof wr);
    for (int b = 0; b < NB; b++) {
        CNT_BEGIN(b);
        old_block(&oldst, wl + b * BN, wr + b * BN, BN, nosat);
    }
    return CNT_END;
}
/* ---- the new path's parts ---- */
static double b_wow(int piece)
{
    uint64_t i0 = 0;
    int16_t mem[EFX_BLOCK / 2];
    memset(mem, 0, sizeof mem);
    memcpy(wl, in_l, sizeof wl);
    memcpy(wr, in_r, sizeof wr);
    for (int b = 0; b < NB; b++) {
        CNT_BEGIN(b);
        for (int j = 0; j < BN; j += piece)
            efx_host_wow(mem, 4.0f + 28.0f * (64.0f / 127.0f), wl + b * BN + j, wr + b * BN + j, (uint32_t)piece);
    }
    return CNT_END;
}
static double b_char(int piece, int mix)
{
    uint64_t i0 = 0;
    chbus_t c;
    uint8_t par[TP_CMIX + 1];
    memset(&c, 0, sizeof c);
    memset(par, 0, sizeof par);
    par[TP_CTYPE] = CT_TAPE; par[TP_CAMT] = 64; par[TP_CTONE] = 64;
    memcpy(wl, in_l, sizeof wl);
    memcpy(wr, in_r, sizeof wr);
    for (int b = 0; b < NB; b++) {
        CNT_BEGIN(b);
        for (int j = 0; j < BN; j += piece)
            char_bus(&c, par, wl + b * BN + j, wr + b * BN + j, piece, mix);
    }
    return CNT_END;
}
/* ---- the slot in a place ---- */
/* place: 0 the master's pair, 1 a send (mono in), 2 a track's pair (efx_bench's) */
static int run_n = BN, run_mode = -1;
static uint32_t last_hash;
static uint32_t hash_to(int blocks)
{
    uint32_t h = 2166136261u;
    const uint32_t *a = (const uint32_t *)(const void *)wl, *b = (const uint32_t *)(const void *)wr;
    for (int i = 0; i < blocks * BN; i++)
        h = (h ^ a[i]) * 16777619u, h = (h ^ b[i]) * 16777619u;
    return h;
}
static int ran_ef;
static double b_slot(int ef, int mix, int place, int kn0, int kn1)
{
    efx_slot_t *s = (efx_slot_t *)(void *)slb;
    const int mode = run_mode >= 0 ? run_mode : ef == EF_REVERB ? EFX[ef].xdef[0] : 0;
    uint8_t knob[4] = {EFX[ef].def[0], EFX[ef].def[1], EFX[ef].def[2], (uint8_t)mix};
    uint64_t i0 = 0;
    if (kn0 >= 0) knob[0] = (uint8_t)kn0;
    if (kn1 >= 0) knob[1] = (uint8_t)kn1;
    memset(slb, 0, sizeof slb);
    efx_pool_set(pool, POOL_NB);
    efx_pool_reset();
    efx_tempo(120.0f);
    efx_block(BN);
    efx_slot_set(s, ef, mode, knob);
    if (place == 0)
        efx_slot_pair(s, 1);
    efx_slot_alloc(s, place == 0 ? EFXP_MASTER : place == 1 ? EFXP_SEND : EFXP_TRACK);
    if (!efx_slot_held(s))
        return -2.0;
    while (efx_clear_step() > 0)
        ;
    memcpy(wl, in_l, sizeof wl);
    memcpy(wr, in_r, sizeof wr);
    for (int b = 0; b < NB; b++) {
        CNT_BEGIN(b);
        if (place == 1)
            efx_send_run_lag(s, mono + b * BN, wl + b * BN, wr + b * BN, run_n);
        else
            efx_slot_run(s, wl + b * BN, wr + b * BN, run_n);
    }
    {
        const double c = CNT_END;
        ran_ef = efx_slot_run_ef(s);
        last_hash = hash_to(NB);
        return c;
    }
}
/* master_process whole, its slot off (the slot null) or bound: the groups, pump, comp, CLIP's limiter */
static uint8_t mst_mem[MASTER_BYTES] __attribute__((aligned(8)));
#define mst ((master_t *)(void *)mst_mem)
static double b_master(efx_slot_t *s)
{
    static float P1[BN], P2[BN], M1[BN], M2[BN], L[BN], R[BN];
    uint64_t i0 = 0;
    master_init(mst);
    master_slot(mst, s);
    for (int b = 0; b < NB; b++) {
        for (int i = 0; i < BN; i++) {
            P1[i] = in_l[b * BN + i]; P2[i] = in_r[b * BN + i];
            M1[i] = in_r[b * BN + i]; M2[i] = in_l[b * BN + i];
        }
        CNT_BEGIN(b);
        master_process(mst, P1, P2, M1, M2, L, R, BN);
    }
    return CNT_END;
}
int main(void)
{
    rng = 1u;
    for (int i = 0; i < NB * BN; i++) {
        in_l[i] = 0.3f * noise();
        in_r[i] = 0.3f * noise();
        mono[i] = 0.5f * (in_l[i] + in_r[i]);
    }
    if (getenv("DUMP_TAPE")) {                  /* (the wowed pair of a tone and of noise, amount 64, for a comparison between builds) */
        for (int t = 0; t < 2; t++) {
            for (int i = 0; i < NB * BN; i++) {
                in_l[i] = t ? 0.3f * noise() : 0.5f * fm_sin_turns((float)i * (10000.0f / 44100.0f));
                in_r[i] = in_l[i];
            }
            b_slot(EF_TAPE, 127, 0, 64, 0);
            FILE *f = fopen(getenv("DUMP_TAPE"), t ? "ab" : "wb");
            fwrite(wl + 20 * BN, sizeof(float), 100 * BN, f);
            fclose(f);
        }
        return 0;
    }
    printf("host instructions a 256-frame block (a guide, never the unit's figure)\n\n-- tape, amount 64 tone 64\n");
    printf("old colour tape, mix 127          %9.0f\n", b_old(127, 0));
    printf("old colour, wow only (no sat)     %9.0f\n", b_old(127, 1));
    printf("new slot tape on master, mix 127  %9.0f  hash %08x\n", b_slot(EF_TAPE, 127, 0, 64, 64), last_hash);
    printf("new slot tape on master, mix 60   %9.0f  hash %08x\n", b_slot(EF_TAPE, 60, 0, 64, 64), last_hash);
    printf("new slot tape on master, mix 100 amt 20 %6.0f  hash %08x\n", b_slot(EF_TAPE, 100, 0, 20, 90), last_hash);
    printf("  wow_run 8 x 32                  %9.0f\n", b_wow(32));
    printf("  wow_run 1 x 256                 %9.0f\n", b_wow(256));
    printf("  char_bus tape 8 x 32, mix 127   %9.0f\n", b_char(32, 127));
    printf("  char_bus tape 1 x 256, mix 127  %9.0f\n", b_char(256, 127));
    printf("master_process, slot off            %9.0f\n", b_master(0));
    {
        efx_slot_t *sl = (efx_slot_t *)(void *)slb;
        uint8_t knob[4] = {64, 64, 0, 127};
        memset(slb, 0, sizeof slb);
        efx_pool_set(pool, POOL_NB); efx_pool_reset(); efx_block(BN);
        efx_slot_set(sl, EF_TAPE, 0, knob); efx_slot_pair(sl, 1); efx_slot_alloc(sl, EFXP_MASTER);
        while (efx_clear_step() > 0) ;
        printf("master_process + tape slot 127      %9.0f\n", b_master(sl));
        master_slot(mst, 0);
    }
    run_n = 1;
    printf("tape on master, one frame a call  %9.0f   (the call's fixed cost, about)\n", b_slot(EF_TAPE, 127, 0, 64, 64));
    printf("tape on a track, one frame a call %9.0f\n", b_slot(EF_TAPE, 127, 2, 64, 64));
    run_n = 32;
    printf("tape on master, 32 frames a call  %9.0f\n", b_slot(EF_TAPE, 127, 0, 64, 64));
    run_n = BN;
    printf("tape on a track, mix 127          %9.0f\n", b_slot(EF_TAPE, 127, 2, 64, 64));
    for (int md = 0; md < 4; md++) {
        run_mode = md;
        printf("reverb mode %d  master %8.0f  send %8.0f\n", md, b_slot(EF_REVERB, 60, 0, -1, -1), b_slot(EF_REVERB, 60, 1, -1, -1));
    }
    run_mode = -1;
    printf("\n-- rows by place (knob defaults, mix 60)\n%-9s %10s %10s %10s\n", "row", "master", "send", "track");
    for (int ef = 1; ef < NEF; ef++) {
        double v[3];
        v[0] = b_slot(ef, 60, 0, -1, -1);
        v[1] = b_slot(ef, 60, 1, -1, -1);
        v[2] = b_slot(ef, 60, 2, -1, -1);
        printf("%-9s %10.0f %10.0f %10.0f%s\n", EF_NAME[ef], v[0], v[1], v[2], ran_ef == ef ? "" : "   (not running at the end: pass-through?)");
    }
    return 0;
}
