#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The master effect against its parent colour and against a send (tests/host/master_fx_bench.c): host instructions a
# 256-frame block, a guide, never the unit's figure. EXTRA="-D..." adds compiler flags. Not in make test: run by hand.
#   tests/host/master_fx_bench.sh
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
. tests/host/res_gen.sh                      # the region's payload and fm1_res.h
"$PY" tools/gen_presets.py build/gen/presets.h
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST ${EXTRA:-} -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen \
    -Iapp -o build/host/master_fx_bench tests/host/master_fx_bench.c app/dsp/synth.c app/dsp/drumline.c \
    $DSP_MODS app/instruments.c -lm
build/host/master_fx_bench
