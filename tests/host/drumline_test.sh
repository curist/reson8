#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Build and run the drumline's host test (tests/host/drumline_test.c): WAVs in build/host/drum_*.wav
# (each key, and drum_beat.wav).
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
mkdir -p build/host build/gen
. tests/host/res_gen.sh                        # the region's payload and fm1_res.h
"${PYTHON:-python3}" tools/gen_kits.py build/gen/kits.h >/dev/null   # (the factory kits: no key names a hole model)
"${PYTHON:-python3}" tools/gen_presets.py build/gen/presets.h   # synth.c's factory presets (not left by an earlier test)
${CC:-cc} -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen \
    -Iapp -o build/host/drumline_test tests/host/drumline_test.c app/dsp/drumline.c $DSP_MODS app/dsp/synth.c \
    app/instruments.c -lm
build/host/drumline_test
