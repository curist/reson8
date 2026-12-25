/* SPDX-License-Identifier: MPL-2.0 */
/* The hardware profiler's kernels (app/dsp/bench.c) on the host: each kernel's fastest batch of 64 runs of BENCH_N
 * samples (of 30; the host's clock is too coarse for one run) in nanoseconds and instructions a sample, a line each (name, ns, instructions; tab-separated), for
 * tools/hw_bench.py to set beside the FM-1's. Instructions need macOS (proc_pid_rusage); elsewhere 0. app/dsp/synth.c is
 * linked beside this file, a translation unit of its own: the wavetable engine's rows are its synth_bench_frames, and
 * that is also what keeps WT one definition for the host as on the device.
 *   tests/host/hw_bench.sh */
#define XY_BENCH 1
/* hybrid-region: none -- its "hyb" rows are synthetic kernels, no set is parsed; the frames rows read the base through res_base() (tools/lint_hybrid_region.py) */
#include "../../app/dsp/bench.c"
#include <stdio.h>
#include <time.h>
#include "instr_count.h"                       /* instr_now, ns_now */
#include "res_fixture.h"                       /* plat_res over the region's payload (build/gen/instr_res.bin) */
#include "res_base.h"                           /* res_base(): the frames wavetables, from the region */

int main(void)
{
    res_base();                                /* the frames tables, as app_init sets them (tests/host/res_base.h) */
    static float ram[BENCH_RAM_BYTES / sizeof(float)];
    volatile float sink = 0.0f;
    for (int k = 0; k < bench_count(); k++) {
        uint64_t best_ns = (uint64_t)-1, best_i = (uint64_t)-1;
        bench_prep(k, ram);
        sink = bench_run(k);
        for (int r = 0; r < 30; r++) {
            uint64_t i0 = instr_now(), n0 = ns_now(), dn, di;
            for (int b = 0; b < 64; b++)
                sink = bench_run(k);
            dn = ns_now() - n0;
            di = instr_now() - i0;
            if (dn < best_ns)
                best_ns = dn;
            if (di < best_i)
                best_i = di;
        }
        printf("%s\t%.3f\t%.1f\n", bench_name(k), (double)best_ns / (64.0 * BENCH_N),
               (double)best_i / (64.0 * BENCH_N));
    }
    (void)sink;
    return 0;
}
