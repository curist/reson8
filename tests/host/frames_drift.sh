#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The frames gate's drift report (the cheap-maths spec's 8.3, route a): the frozen wavetable reference with every patch
# against the same without the cheap-maths ones (CHEAP below), both rendering every row of tests/host/frames_ref's
# cases.txt and life.txt, and tools/drift.py over the rows those patches move: how far the cheap maths moved the
# kernel's sound, row by row, against the spec's 4.3 budgets (exit 1 when a row is outside). The byte gates
# (frames_ref.sh, frames_match.sh) prove the port; this states the move.
#   tests/host/frames_drift.sh
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh                      # build/gen (the reference's run.c includes from it)
. tests/host/frames_ref_src.sh
CC="${CC:-cc}"
PY="${PYTHON_DRIFT:-uv run --no-project --with numpy python}"
CHEAP="qmath.patch ripple-phasor.patch"                 # the cheap-maths patches (frames_ref/SOURCES.txt)
O=build/host/frames_drift
rm -rf "$O" && mkdir -p "$O"
for side in with without; do
    if [ "$side" = with ]; then frames_ref_src "$O/$side.src"; else frames_ref_src "$O/$side.src" $CHEAP; fi
    $CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host \
        -Itests/host/frames_ref -Iapp/dsp -Ibase/include -Ibuild/gen -o "$O/frames_$side" tests/host/frames_ref/run.c \
        "$O/$side.src/frames_ref.c" -lm
    mkdir -p "$O/$side"
    "$O/frames_$side" --emit --golden "$O/$side" > /dev/null
    # (every row, by name, as one dump for drift.py: the .f32 and its .idx)
    : > "$O/$side.f32"; : > "$O/$side.f32.idx"
    for f in $(cd "$O/$side" && ls *.f32 | sort); do
        cat "$O/$side/$f" >> "$O/$side.f32"
        echo "$(($(wc -c < "$O/$side/$f") / 4))	${f%.f32}" >> "$O/$side.f32.idx"
    done
done
rc=0
$PY tools/drift.py "$O/without.f32" "$O/with.f32" > "$O/report.txt" || rc=$?
grep OUTSIDE "$O/report.txt" || true
tail -1 "$O/report.txt"
exit $rc
