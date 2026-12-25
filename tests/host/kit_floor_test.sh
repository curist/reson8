#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# A kit's character through the drumline's own stage against the kit's slot (tests/host/kit_floor_test.c): the move of
# landing 8 is the start fade and rounding, not a sound. Built as bus_test.sh builds its floor.
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
. tests/host/res_gen.sh                      # the region's payload and fm1_res.h
"$PY" tools/gen_presets.py build/gen/presets.h
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen \
    -Iapp -o build/host/kit_floor_test tests/host/kit_floor_test.c app/dsp/synth.c app/dsp/drumline.c $DSP_MODS \
    app/instruments.c -lm
build/host/kit_floor_test
