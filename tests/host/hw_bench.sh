#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The hardware profiler's kernels on the host (tests/host/hw_bench.c): a line each, name, ns and instructions a sample.
# app/dsp/synth.c is linked beside it as a translation unit of its own: the engine rows ask the wavetable kernel through
# synth_bench_frames, which only synth.c can define (bench.c does not include frames.h: the kernel's wrapper is the row, and the tables are the region's, read through synth_wt). dsp_srcs.sh makes the generated headers synth.c's engines need, and
# presets.h is made here as the other host builds of synth.c make it. The script ends by requiring the engine's two rows
# in the output.
#   tests/host/hw_bench.sh
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/host build/gen
. tests/host/res_gen.sh                      # the region's payload and fm1_res.h (the frames rows read the tables from it)
"$PY" tools/gen_presets.py build/gen/presets.h      # synth.c's factory presets, as every host build beside it makes
$CC -O2 -ffp-contract=off -std=gnu99 -Wall -Wextra -Wdouble-promotion -Werror -Wno-unused-function \
    -DPLAT_HOST -DXY_BENCH=1 -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen -Iapp -o build/host/hw_bench \
    tests/host/hw_bench.c app/dsp/synth.c app/dsp/drumline.c $DSP_MODS app/instruments.c -lm
out=$(build/host/hw_bench)
printf '%s\n' "$out"
# the wavetable and h1 engines' rows and the first maths row (app/dsp/bench.c): exact names, one TSV line each (tools/hw_bench.py reads them)
for row in "frames still" "frames scan+ripple at the note's rate" "h1 tide moon" "h1 knot pure" "vox 440" "vox air 440" "m exp2"; do
    printf '%s\n' "$out" | cut -f1 | grep -Fxq "$row" || { echo "hw_bench: no '$row' row" >&2; exit 1; }
done
# the other modes compile on their own: 4 (the maths rows alone, the census's unit build), 3 (the code kernels
# alone, which measures the flash cache by code size, so it links no maths row) and 5 (VOX's cost spike)
for m in 3 4 5; do
    $CC -O2 -ffp-contract=off -std=gnu99 -Wall -Wextra -Wdouble-promotion -Werror -Wno-unused-function -DPLAT_HOST -DXY_BENCH=$m -Itests/host \
        -Iapp/dsp -Ibase/include -Ibuild/gen -Iapp -c -o build/host/hw_bench_m$m.o app/dsp/bench.c
done
if nm build/host/hw_bench_m3.o | grep -q "km_"; then
    echo "hw_bench: mode 3 links the maths rows" >&2; exit 1
fi
nm build/host/hw_bench_m4.o | grep -q "km_exp2" || { echo "hw_bench: mode 4 has no maths row" >&2; exit 1; }
nm build/host/hw_bench_m5.o | grep -q "kb_vox_run\|k_vox_440" || { echo "hw_bench: mode 5 has no VOX row" >&2; exit 1; }
