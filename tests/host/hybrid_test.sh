#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The hybrid engine's set (tests/host/hybrid_test.c): the builtin parses, the zone lookup answers, every corrupt or
# unknown record is refused whole and falls back, a later minor's padding is skipped by the strides, and the voice
# renders (the attack, the join against the Python twin, the colour, the damper, a retrigger, a bend, the ends).
#   tests/host/hybrid_test.sh
set -e
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
. tests/host/res_gen.sh                        # the region's payload and fm1_res.h
"$PY" tools/gen_hybrid.py build/gen/hybrid_set.h
"$PY" tests/host/hybrid_ref_c.py build/host/hybrid_ref.h
"$PY" tests/host/sets_ref_c.py build/host/sets_ref.h          # (every region set's fixture)
uv run --with numpy python tests/host/held_fixture.py build/host/held_rec.h build/host/held_ref.h   # (numpy)
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Iapp -Iapp/dsp -Ibase/include \
    -Ibuild/gen -Ibuild/host -Itests/host -o build/host/hybrid_test tests/host/hybrid_test.c app/dsp/hybrid.c \
    app/dsp/sample.c app/instruments.c -lm
build/host/hybrid_test
