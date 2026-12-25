#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The fault path through engine_render (tests/host/heal_test.c): a NaN voice and a runaway voice each silence their
# block and heal at the next; the heal's own cost on the host, every track slot a reverb or a delay (a guide). The test
# includes engine.c and project.c for their statics, linked as engine_slot_test.sh links them.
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
    -DPLAT_HOST -DFM1B_UAC_CH=10 -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen -Iapp -Iapp/seq \
    -o build/host/heal_test tests/host/heal_test.c app/dsp/synth.c app/dsp/drumline.c \
    $DSP_MODS app/seq/seq.c app/seq/pattern.c app/container.c app/instruments.c -lm
build/host/heal_test
