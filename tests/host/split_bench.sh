#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The two cores' split of the voice pool on the host (tests/host/split_bench.c): the critical path with
# the old fixed split and with app/engine.c split_at's.
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
. tests/host/res_gen.sh                        # the region's payload and fm1_res.h
"$PY" tools/gen_presets.py build/gen/presets.h
${CC:-cc} -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen \
    -Iapp -o build/host/split_bench tests/host/split_bench.c app/dsp/synth.c app/dsp/drumline.c $DSP_MODS \
    app/instruments.c -lm
build/host/split_bench
