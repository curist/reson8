#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The catalog's rows' cost on the host, a track's slot at a time (tests/host/efx_bench.c, LOOM 8e7ef8b over this tree's
# runner): host instructions a sample, stereo and mono noise, full mix and 90. A guide, never the unit's figure. Built
# as efx_test.sh builds the runner (dsp/efx.c beside fx.c and synth.c). Not in make test: run by hand.
#   tests/host/efx_bench.sh
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
. tests/host/res_gen.sh                      # the region's payload and fm1_res.h
"$PY" tools/gen_presets.py build/gen/presets.h
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen \
    -Iapp -o build/host/efx_bench tests/host/efx_bench.c app/dsp/synth.c app/dsp/drumline.c \
    $DSP_MODS app/instruments.c -lm
build/host/efx_bench
