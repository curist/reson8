#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The six residual rows against upstream's kernels (tests/host/efx_ins_match.c, tests/host/efx_ins_ref: 6bcf91c frozen):
# ours through the slot runner beside dsp/efx.c, dsp/fx.c and dsp/synth.c (as efx_test.sh builds them), the reference
# through its efx_insert, both -ffp-contract=off. Then the harness's controls, so that neither verdict is vacuous: built
# against itself (-DMATCH_SELF) every line must be bit-exact, and with the reference's input scaled by 1 + 2^-20
# (-DMATCH_SKEW) every line a finite dBFS.
#   tests/host/efx_ins_match.sh
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
. tests/host/res_gen.sh                      # the region's payload and fm1_res.h
"$PY" tools/gen_presets.py build/gen/presets.h
# the reference's source: efx_ins_ref.c as frozen, with the cheap-maths patches (efx_ins_ref/patches/*.patch, each
# listed in its SOURCES.txt) applied to a scratch copy, never to the frozen file
rm -rf build/host/efx_ins_ref.src && mkdir -p build/host/efx_ins_ref.src && cp tests/host/efx_ins_ref/efx_ins_ref.c build/host/efx_ins_ref.src/
for p in tests/host/efx_ins_ref/patches/*.patch; do
    [ -f "$p" ] || continue
    patch -s -d build/host/efx_ins_ref.src -p1 < "$p"
done
build() {   # $1 the binary, then the harness's own -D
    out="$1"; shift
    $CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST "$@" -Itests/host \
        -Itests/host/efx_ins_ref -Iapp/dsp -Ibase/include -Ibuild/gen -Iapp -c -o "$out.o" tests/host/efx_ins_match.c
    $CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wno-unused-parameter -Wdouble-promotion -Werror \
        -Ibase/include -Iapp/dsp -Itests/host/efx_ins_ref -c -o "$out.ref.o" build/host/efx_ins_ref.src/efx_ins_ref.c
    $CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Iapp/dsp \
        -Ibase/include -Ibuild/gen -Iapp -o "$out" "$out.o" "$out.ref.o" app/dsp/synth.c app/dsp/drumline.c \
        $DSP_MODS app/instruments.c -lm
}
build build/host/efx_ins_match_self -DMATCH_SELF
build build/host/efx_ins_match_skew -DMATCH_SKEW
build build/host/efx_ins_match
echo "-- the control: the reference against itself (every line bit-exact)"
build/host/efx_ins_match_self > build/host/efx_ins_match_self.txt || { cat build/host/efx_ins_match_self.txt; exit 1; }
n=$(grep -c ': bit-exact$' build/host/efx_ins_match_self.txt)
echo "$n lines bit-exact"
[ "$n" -gt 0 ] && ! grep -q 'absent\|peak' build/host/efx_ins_match_self.txt || { echo "FAIL: the self control"; exit 1; }
echo "-- the control: the reference's input skewed by 1 + 2^-20 (every line a finite difference)"
build/host/efx_ins_match_skew > build/host/efx_ins_match_skew.txt || { cat build/host/efx_ins_match_skew.txt; exit 1; }
m=$(grep -c ': peak -[0-9.]* dBFS$' build/host/efx_ins_match_skew.txt)
echo "$m lines a finite difference"
[ "$m" -eq "$n" ] && ! grep -q 'absent\|bit-exact' build/host/efx_ins_match_skew.txt || { echo "FAIL: the skew control"; exit 1; }
echo "-- this tree's rows"
build/host/efx_ins_match
