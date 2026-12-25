#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The Mix page's audio mutes in the DSP (tests/host/mixmute_test.c): muted, wet only, a kit's keys; no clicks.
#   tests/host/mixmute_test.sh
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
. tests/host/res_gen.sh                      # the region's payload and fm1_res.h
"$PY" tools/gen_presets.py build/gen/presets.h
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen \
    -Iapp -o build/host/mixmute_test tests/host/mixmute_test.c app/dsp/synth.c app/dsp/drumline.c $DSP_MODS \
    app/instruments.c -lm
build/host/mixmute_test
