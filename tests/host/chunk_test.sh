#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# A held voice's chunk against the whole one, over random playing (tests/host/chunk_test.c): built with
# SYNTH_QUICK_CHECK, which aborts on a voice that differs by a bit.
#   tests/host/chunk_test.sh [SEEDS [FIRST]]
# Two trees' samples: SYNTH_C=PATH takes another synth.c (its folder's headers first), CHECK=0 leaves the check out;
# compare the two runs' lines.
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
SYNTH_C="${SYNTH_C:-app/dsp/synth.c}"
RES_GEN_MODE=split
SEEDS="${1:-40}"
FIRST="${2:-1}"
set --
. tests/host/res_gen.sh
mkdir -p build/host
[ "${CHECK:-1}" = 0 ] || CC="$CC -DSYNTH_QUICK_CHECK"
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -I"$(dirname "$SYNTH_C")" \
    -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen2 -Ibuild/gen -Iapp \
    -DRES_FIXTURE_FILE='"build/gen2/instr_res.bin"' -DRES2_FIXTURE_FILE='"build/gen2/instr_res2.bin"' \
    -o build/host/chunk_test tests/host/chunk_test.c "$SYNTH_C" app/dsp/drumline.c $DSP_MODS app/instruments.c
build/host/chunk_test "$SEEDS" "$FIRST"
