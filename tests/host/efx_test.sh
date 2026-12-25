#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Build and run the effects catalog's host test (tests/host/efx_test.c): dsp/efx.c against dsp/fx.c, whose kernels and
# reverb modes the catalog names, and against dsp/synth.c, whose character stage (char_bus) the slot's bus entries run
# (as bus_test.sh builds synth.c: the engine set's sources and the instruments' region).
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
. tests/host/res_gen.sh                      # the region's payload and fm1_res.h
"$PY" tools/gen_presets.py build/gen/presets.h
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen \
    -Iapp -o build/host/efx_test tests/host/efx_test.c app/dsp/synth.c app/dsp/drumline.c \
    $DSP_MODS app/instruments.c -lm
build/host/efx_test
