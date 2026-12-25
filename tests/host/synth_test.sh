#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The voices' host test: generate the wavetables, build dsp/synth.c with the device's rules (C99, float
# only, no libm, no fused multiply-add), run the checks and the benchmark.
#   tests/host/synth_test.sh
set -e
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
. tests/host/res_gen.sh                        # the region's payload and fm1_res.h
"$PY" tools/gen_presets.py build/gen/presets.h
"$PY" tests/host/vox_ref_c.py build/host/vox_ref.h     # VOX's fixture header (tests/fixtures/vox_ref.json)
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen -Ibuild/host \
    -Iapp -o build/host/synth_test tests/host/synth_test.c app/dsp/synth.c app/dsp/drumline.c $DSP_MODS \
    app/instruments.c -lm
build/host/synth_test
