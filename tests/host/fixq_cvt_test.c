/* SPDX-License-Identifier: MPL-2.0 */
/* The conversion's edges (app/dsp/fixq.h fq_cvt / fq_put / fq_rng_end; spec 1.4, Q1's): ties to even, the ends of the
 * contribution limit, NaN and the infinities (the FPU's saturating ends), the flag set once a loop and on its core
 * only, and a block with a flagged contribution healed by the engine's check (the flag is what engine.c's block check
 * reads; that check's zeroing is the heal test's and the simulator's). The host computes the device's function
 * (fm1_fpu.h's ftoi (even)): these are its cases, and the device's start log (engine.c fq_edge_log) shows its own */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "fixq.h"

static int bad;
static void eq(const char *what, int32_t got, int32_t want)
{
    if (got != want) {
        printf("fixq_cvt: %s: got %ld, want %ld\n", what, (long)got, (long)want);
        bad++;
    }
}
/* one loop of n contributions into a zeroed sink cell; returns the flag it left */
static int loop(const float *xs, int n, int core, int32_t *sum)
{
    float cell = 0.0f;
    fq_rng_t g = { 0, 0 };
    int j;
    fq_flag[0] = fq_flag[1] = 0u;
    for (j = 0; j < n; j++)
        fq_put(&cell, xs[j], &g);
    fq_rng_end(&g, core);
    *sum = (int32_t)fq_get(&cell);
    return fq_flag[core != 0];
}
int main(void)
{
    const float L = 134217728.0f, M = (float)FQ_LIM_RAW;   /* 2^27; the limit */
    int32_t s;
    eq("0.5 ties to 0", fq_cvt(0.5f), 0);
    eq("1.5 ties to 2", fq_cvt(1.5f), 2);
    eq("2.5 ties to 2", fq_cvt(2.5f), 2);
    eq("-0.5 ties to 0", fq_cvt(-0.5f), 0);
    eq("-1.5 ties to -2", fq_cvt(-1.5f), -2);
    eq("0.49999997 to 0", fq_cvt(0.49999997f), 0);
    eq("0.50000006 to 1", fq_cvt(0.50000006f), 1);
    eq("-2.7 to -3", fq_cvt(-2.7f), -3);
    eq("2^23 + 1 kept", fq_cvt(8388609.0f), 8388609);   /* (an odd integer in [2^23, 2^24): adding a half and
                                                          * truncating would round it up a step) */
    eq("2^24 * 0.5 (half a Q8.24 one)", fq_cvt(0.5f * 16777216.0f), 8388608);
    eq("+2^27 - 8", fq_cvt(L - 8.0f), 134217720);
    eq("+2^31 saturates", fq_cvt(2147483648.0f), INT32_MAX);
    eq("-2^31 exact", fq_cvt(-2147483648.0f), INT32_MIN);
    eq("-2^32 saturates", fq_cvt(-4294967296.0f), INT32_MIN);
    eq("NaN to the top", fq_cvt(NAN), INT32_MAX);
    eq("+inf to the top", fq_cvt(INFINITY), INT32_MAX);
    eq("-inf to the bottom", fq_cvt(-INFINITY), INT32_MIN);
    {   /* the flag, once a loop: in range none; at or past +-the limit (rounded), NaN, inf: set, on that core only */
        float ok[24], x[3];
        int j;
        for (j = 0; j < 24; j++)
            ok[j] = (j & 1) ? M - 8.0f : -(M - 8.0f);
        eq("24 in range: no flag", loop(ok, 24, 0, &s), 0);
        eq("24 in range: their sum", s, 0);
        for (j = 0; j < 24; j++)
            ok[j] = M - 8.0f;
        eq("24 at the top: no flag", loop(ok, 24, 1, &s), 0);
        eq("24 at the top: no wrap", s, 24 * (int32_t)(FQ_LIM_RAW - 8u));
        for (j = 0; j < 24; j++)
            ok[j] = -(M - 8.0f);
        eq("24 at the bottom: no flag", loop(ok, 24, 0, &s), 0);
        eq("24 at the bottom: no wrap", s, 24 * -(int32_t)(FQ_LIM_RAW - 8u));
        x[0] = 1.0f; x[1] = M; x[2] = 2.0f;
        eq("+limit: flagged", loop(x, 3, 0, &s), 1);
        eq("+limit: the other core's flag untouched", fq_flag[1], 0);
        x[1] = -M;
        eq("-limit: flagged", loop(x, 3, 1, &s), 1);
        eq("-limit: the other core's flag untouched", fq_flag[0], 0);
        x[1] = -(M - 8.0f);
        eq("-(limit - 8): no flag", loop(x, 3, 0, &s), 0);
        x[1] = NAN;
        eq("NaN: flagged", loop(x, 3, 0, &s), 1);
        x[1] = INFINITY;
        eq("+inf: flagged", loop(x, 3, 1, &s), 1);
        x[1] = -INFINITY;
        eq("-inf: flagged", loop(x, 3, 0, &s), 1);
        x[0] = x[1] = x[2] = 3e9f;
        eq("past 2^31 three times: flagged (the sink wraps, defined, and the block is healed)", loop(x, 3, 0, &s), 1);
    }
    {   /* the heal: engine.c's check, `if (!finite_bits(chk) || fq_flag[0] || fq_flag[1])` -- the block zeroed, heal
         * due, the flags cleared -- fires on a flagged loop's block and on no other */
        float x[2] = { 1.0f, NAN }, mix[4] = { 0.25f, -0.25f, 0.5f, 0.0f };
        int heal = 0, j;
        loop(x, 2, 1, &s);
        if (fq_flag[0] || fq_flag[1]) {
            fq_flag[0] = fq_flag[1] = 0u;
            for (j = 0; j < 4; j++)
                mix[j] = 0.0f;
            heal = 1;
        }
        eq("heal: due", heal, 1);
        eq("heal: the block zeroed", mix[0] == 0.0f && mix[2] == 0.0f, 1);
        eq("heal: the flags cleared", fq_flag[0] | fq_flag[1], 0);
    }
    if (bad)
        return 1;
    printf("fixq_cvt: ties to even, the limit's ends, NaN and +-inf, the flag a loop and a core: all cases\n");
    return 0;
}
