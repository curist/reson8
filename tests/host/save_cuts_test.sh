#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Power cuts and failed writes in a project's saves (tests/host/save_cuts_test.c): the app's project.c over fm1-base's
# storage.c on a simulated flash, linked as heal_test.sh links engine.c and project.c.
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
. tests/host/res_gen.sh                      # the region's payload and fm1_res.h
"$PY" tools/gen_presets.py build/gen/presets.h
"$PY" tools/gen_kits.py build/gen/kits.h >/dev/null
"$PY" tools/gen_bands.py build/gen/bands.h
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -Wno-unused-parameter -Wno-unused-function \
    -DPLAT_HOST -DFM1B_UAC_CH=10 -Itests/host -Iapp/dsp -Ibase/include -Ibase/device -Ibuild/gen -Iapp -Iapp/seq \
    -o build/host/save_cuts_test tests/host/save_cuts_test.c app/dsp/synth.c app/dsp/drumline.c \
    $DSP_MODS app/seq/seq.c app/seq/pattern.c app/container.c app/instruments.c -lm
build/host/save_cuts_test
