#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The track bus's host test (tests/host/bus_test.c) and its difference floor (tests/host/bus_floor_test.c): build
# dsp/synth.c with the device's rules and run both.
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
. tests/host/res_gen.sh                      # the region's payload and fm1_res.h
"$PY" tools/gen_presets.py build/gen/presets.h
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen \
    -Iapp -o build/host/bus_test tests/host/bus_test.c app/dsp/synth.c app/dsp/drumline.c $DSP_MODS \
    app/instruments.c -lm
build/host/bus_test
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen \
    -Iapp -o build/host/bus_floor_test tests/host/bus_floor_test.c app/dsp/synth.c app/dsp/drumline.c $DSP_MODS \
    app/instruments.c -lm
build/host/bus_floor_test
