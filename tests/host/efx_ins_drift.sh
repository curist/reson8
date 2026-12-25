#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The residual rows' drift report (the cheap-maths spec's 8.3, route a): upstream's frozen kernels (tests/host/
# efx_ins_ref) with every patch against the same without the cheap-maths ones (CHEAP below), each played through
# efx_ins_match.c's lines against itself (-DMATCH_SELF, its dump), and tools/drift.py over the lines those patches
# move: how far the cheap maths moved the six rows' sound, line by line, against the spec's 4.3 budgets (exit 1 when a
# line is outside). The byte gate (efx_ins_match.sh) proves the port; this states the move.
#   tests/host/efx_ins_drift.sh
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
CHEAP="qmath.patch"                       # the cheap-maths patches (efx_ins_ref/SOURCES.txt)
O=build/host/efx_ins_drift
rm -rf "$O" && mkdir -p "$O"
. tests/host/res_gen.sh                      # the region's payload and fm1_res.h
"${PYTHON:-python3}" tools/gen_presets.py build/gen/presets.h
PY="${PYTHON_DRIFT:-uv run --no-project --with numpy python}"   # (after res_gen.sh, which sets its own PY)
for side in with without; do
    W="$O/$side.src"
    mkdir -p "$W" && cp tests/host/efx_ins_ref/efx_ins_ref.c "$W/"
    for p in tests/host/efx_ins_ref/patches/*.patch; do
        [ -f "$p" ] || continue
        [ "$side" = without ] && case " $CHEAP " in *" $(basename "$p") "*) continue ;; esac
        patch -s -d "$W" -p1 < "$p"
    done
    # (efx_ins_match.sh's build, its self control)
    $CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -DMATCH_SELF -Itests/host \
        -Itests/host/efx_ins_ref -Iapp/dsp -Ibase/include -Ibuild/gen -Iapp -c -o "$O/$side.o" tests/host/efx_ins_match.c
    $CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wno-unused-parameter -Wdouble-promotion -Werror \
        -Ibase/include -Iapp/dsp -Itests/host/efx_ins_ref -c -o "$O/$side.ref.o" "$W/efx_ins_ref.c"
    $CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Iapp/dsp \
        -Ibase/include -Ibuild/gen -Iapp -o "$O/match_$side" "$O/$side.o" "$O/$side.ref.o" app/dsp/synth.c \
        app/dsp/drumline.c $DSP_MODS app/instruments.c -lm
    EFX_INS_DUMP="$O/$side.f32" "$O/match_$side" > "$O/$side.txt"
done
# the rows outside the budgets that the change was shown and its reason given for, each named in KNOWN (an ERE of the
# whole name): one not listed fails, and so does a name listed that is no longer outside (a list outliving its rows)
# (2026-12-17, the sweep: the hits input's lines -- noise bursts, where the metric's peak reader takes another octave
# (1,240 .. 1,540 cents) though level and bands are within 0.054 and 0.056 dB: univibe's lamp corners by the degree-3
# exp2 at 0.054 dB, the others under 0.05: accepted by the owner, 2026-12-17)
KNOWN="univibe 1 hits 256|univibe 1 hits 37/219/256|tremolo 1 hits 256|tremolo 1 hits 37/219/256|rumble 1 hits 256|rumble 1 hits 37/219/256|rumble 0 hits 256|rumble 0 hits 37/219/256"
$PY tools/drift.py "$O/without.f32" "$O/with.f32" > "$O/report.txt" || true
grep OUTSIDE "$O/report.txt" || true
tail -1 "$O/report.txt"
out=$(grep OUTSIDE "$O/report.txt" | sed 's/  .*//' || true)
new=$(printf '%s\n' "$out" | grep -v -E "^($KNOWN)\$" | grep . || true)
gone=$(printf '%s\n' "$KNOWN" | tr '|' '\n' | while read -r k; do printf '%s\n' "$out" | grep -q -E "^$k\$" || echo "$k"; done)
[ -z "$new" ] || { echo "outside, not in KNOWN:"; echo "$new"; exit 1; }
[ -z "$gone" ] || { echo "in KNOWN, no longer outside (delete it):"; echo "$gone"; exit 1; }
