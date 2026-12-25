#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The mod envelopes' target walk (tests/host/menv_walk.c): build dsp/synth.c with the device's rules and run it.
#   tests/host/menv_walk_test.sh
set -e
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
. tests/host/res_gen.sh
"$PY" tools/gen_presets.py build/gen/presets.h
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen \
    -Iapp -o build/host/menv_walk tests/host/menv_walk.c app/dsp/synth.c app/dsp/drumline.c $DSP_MODS \
    app/instruments.c -lm
build/host/menv_walk
