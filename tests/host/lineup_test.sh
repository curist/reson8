#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The engine set (tests/host/lineup_test.c): the numbers are pinned, the set drives what is offered, the picker walks
# the numbers, and a number outside the set falls back to the hybrid. Then the pages and the host's picker, which must
# name none of the subtracted sampler's own.
#   tests/host/lineup_test.sh
set -e
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
. tests/host/res_gen.sh                        # the region's payload and fm1_res.h
"$PY" tools/gen_presets.py build/gen/presets.h
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen \
    -o build/host/lineup_test tests/host/lineup_test.c app/dsp/synth.c app/dsp/drumline.c $DSP_MODS -lm
build/host/lineup_test
# the sample engine's pages, its picture and its picker are gone with the engine: nothing in either file reads the
# factory rows any more (the region is the instruments', dsp/sample.c keeps the decoder alone)
! git grep -q -e 'EG_SAMPLE' -e 'smp_' -e 'PK_SAMPLE' app/pages.c app/host.c
# (the same again, failing: `!` is exempt from `set -e`, and this line is not the script's last, so the status above is
# discarded — a final `! git grep` would set the script's exit status, this one cannot; the `if` below is what makes a
# regression print its matches and stop, and these two files must not grow the sampler's names back)
if git grep -n -e 'EG_SAMPLE' -e 'smp_' -e 'PK_SAMPLE' app/pages.c app/host.c; then
    echo "lineup: the sampler's own is back in the pages or the host (the matches above)" >&2
    exit 1
fi
# the recorded sampler's rows, the region's access through them and the tools that made them are gone with the engine
# (the region is the instruments' directory now, app/instruments.c): nothing in the app, the tools or the tests names them any more
# (this script's own patterns are not the tree's: it is left out of the search)
if git grep -n -e 'SMP_FACT' -e 'SMP_NFACT' -e 'smp_get' -e 'smp_name' -e 'smp_slots' -e 'smp_factory' \
    -e 'smp_res_ok' -e 'smp_gen' -e 'smp_res_refresh' -e 'gen_samples' -e 'prep_recordings' -e 'prep_909' \
    app tools tests ':(exclude)tests/host/lineup_test.sh'; then
    echo "lineup: the recorded sampler's rows are back (the matches above)" >&2
    exit 1
fi
