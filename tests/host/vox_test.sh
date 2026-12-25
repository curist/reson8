#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# VOX's kernel (app/dsp/vox.c, tests/host/vox_test.c): the twin's steady cases and causal gesture traces
# (tests/fixtures/vox_ref.json, through tests/host/vox_ref_c.py: the pitch, formants, re-strike, droop, swell,
# velocity's EFFORT lift, the knobs' glide for VOWEL/BODY/EFFORT with their fast-motion click ratios and 30 ms mod
# envelope, dense overlapping legato dips, AIR toggled mid-note with the tracker running), the ends and the table's
# bounds, the note kinds, held notes finite and bounded, a call split anywhere bit-identical to whole chunks, AIR 0
# running no breath, the glottal table read from the generated region through instr_vox() over res_fixture.h's
# payload (its bytes equal the compiled reference and both render alike), and a null base silent. Its tables and the
# instruments' region come from tools/gen_vox.py and tools/gen_instruments.py through tests/host/res_gen.sh
# (tests/host/gen_region.sh).
#   tests/host/vox_test.sh
set -e
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/host
. tests/host/res_gen.sh
"$PY" tests/host/vox_ref_c.py build/host/vox_ref.h
$CC -O2 -ffp-contract=off -std=gnu99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST \
    -Itests/host -Iapp -Iapp/dsp -Ibase/include -Ibuild/gen -Ibuild/host -o build/host/vox_test \
    tests/host/vox_test.c app/dsp/vox.c app/instruments.c -lm
build/host/vox_test
