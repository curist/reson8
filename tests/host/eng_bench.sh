#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# An engine's cost on the host, a preset at a time (tests/host/eng_bench.c): the full voice path and the engine alone.
#   tests/host/eng_bench.sh [engine ...]      (default: hybrid)
#   tests/host/eng_bench.sh --spike NAME ...   (an engine spike's rung alone, beside the engines' own numbers)
# The rungs left are the pulse's and PM's; the lofi engine's own cost is measured on the unit (app/dsp/bench.c).
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
. tests/host/res_gen.sh                        # the region's payload and fm1_res.h
"$PY" tools/gen_presets.py build/gen/presets.h
${CC:-cc} -O2 -ffp-contract=off -std=gnu99 -Wall -Wextra -Wdouble-promotion -Werror -Wno-unused-function \
    -DPLAT_HOST -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen \
    -Iapp ${BENCH_FLAGS:-} -o build/host/eng_bench tests/host/eng_bench.c app/dsp/drumline.c $DSP_MODS \
    app/instruments.c
build/host/eng_bench "$@"
