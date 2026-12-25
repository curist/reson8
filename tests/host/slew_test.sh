#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Build and run the slot runner's slew test (tests/host/slew_test.c, ported from upstream's): every knob, mix, extra and
# effect of the catalog stepped while the slot plays, the click in dB. As efx_test.sh builds efx.c (synth.c's char_bus).
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
. tests/host/res_gen.sh                      # the region's payload and fm1_res.h
"$PY" tools/gen_presets.py build/gen/presets.h
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen \
    -Iapp -o build/host/slew_test tests/host/slew_test.c app/dsp/synth.c app/dsp/drumline.c \
    $DSP_MODS app/instruments.c -lm
build/host/slew_test "$@"
