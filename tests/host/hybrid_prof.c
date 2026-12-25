/* SPDX-License-Identifier: MPL-2.0 */
/* Felt's cost on the host, by window: hyb_start's instructions, then
 * instructions a sample over a held note's first 2 s (0-10 ms, the crossfade at 50-100 ms, held), 16 samples a call
 * as eng_run gives them. macOS only (instr_now). tests/host/hybrid_render.sh prof [CFLAGS] */
/* hybrid-region: none -- it profiles the builtin piano, no other set from the region (tools/lint_hybrid_region.py) */
#include <stdio.h>
#include "../../app/dsp/hybrid.c"
#include "instr_count.h"
#include "instruments.h"                    /* instr_builtin (app/instruments.c) */
#include "res_fixture.h"                       /* plat_res over the region's payload (build/gen/instr_res.bin) */

static hyb_voice_t hv;
static hyb_work_t hw;
static smp_cache_t hc;
static float o[16];

int main(void)
{
    static const int notes[] = {21, 36, 48, 60, 72, 84}, ms[] = {10, 50, 100, 200, 500, 1000, 2000};
    static const hyb_par_t p = {64, 64, 64, 64, 64, 0, 64};
    hyb_builtin_hook = instr_builtin;      /* (the piano is the region's: as app_init sets it) */
    hyb_init();
    printf("note  hyb_start   instructions a sample over: 0-10 ms  10-50  50-100  0.1-0.2 s  0.2-0.5  0.5-1  1-2\n");
    for (int j = 0; j < (int)(sizeof notes / sizeof notes[0]); j++) {
        int nt = notes[j], n = 0;
        uint64_t a;
        smp_cache_reset(&hc);
        a = instr_now();
        hyb_start(&hv, hyb_resolve(HYB_ID_PIANO), nt, 100, &p, (float)nt, 0);
        printf("%4d  %9llu  ", nt, (unsigned long long)(instr_now() - a));
        for (int w = 0; w < 7; w++) {
            int end = ms[w] * 441 / 10, n0 = n;
            a = instr_now();
            for (; n < end; n += 16)
                hyb_render(&hv, &hw, &hc, &p, (float)nt, 1, o, 16);
            printf(" %7.0f", (double)(instr_now() - a) / (n - n0));
        }
        printf("\n");
    }
    return 0;
}
