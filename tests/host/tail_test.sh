#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The tail pool (app/dsp/tail.h) against the voices it takes the tails of: tests/host/tail_test.c on the factory presets
# and the region's instruments, then the same built with the address and undefined-behaviour sanitizers (make test-san's
# flags), which must report nothing.
#   tests/host/tail_test.sh
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
RES_GEN_MODE=split
. tests/host/res_gen.sh
"$PY" tools/gen_presets.py build/gen/presets.h
mkdir -p build/host
build() {   # OUTPUT FLAGS...
    out="$1"; shift
    $CC "$@" -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Iapp/dsp \
        -Ibase/include -Ibuild/gen2 -Ibuild/gen -Iapp -DRES_FIXTURE_FILE='"build/gen2/instr_res.bin"' \
        -DRES2_FIXTURE_FILE='"build/gen2/instr_res2.bin"' -o "$out" tests/host/tail_test.c app/dsp/synth.c \
        app/dsp/drumline.c $DSP_MODS app/instruments.c -lm
}
# the two builds side by side: one after the other they are over a minute. The checks' verdicts are the plain build's: in
# the sanitizers' a report alone fails
rm -f build/host/tail_test_san.txt
(build build/host/tail_test_san -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize=alignment
 build/host/tail_test_san > build/host/tail_test_san.txt 2>&1 || true) &
san=$!
fail=0
build build/host/tail_test -O2 || fail=1
[ $fail = 1 ] || build/host/tail_test || fail=1
wait $san || fail=1
if [ ! -f build/host/tail_test_san.txt ]; then
    echo "tail_test: the sanitizers' build failed"
    fail=1
elif grep -q 'runtime error:\|Sanitizer' build/host/tail_test_san.txt; then
    grep -m 5 -A 12 'runtime error:\|Sanitizer' build/host/tail_test_san.txt
    echo "tail_test: a sanitizer's report (build/host/tail_test_san.txt)"
    fail=1
elif ! grep -q '^tail_test: ' build/host/tail_test_san.txt; then
    tail -5 build/host/tail_test_san.txt
    echo "tail_test: the sanitizers' build did not reach its end"
    fail=1
else
    echo "tail_test: the sanitizers report nothing"
fi
exit $fail
