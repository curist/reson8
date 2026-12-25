#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The h1 gate's drift report (the cheap-maths spec's 8.3, route a): h1's reference with every patch against the same
# without the cheap-maths ones (CHEAP below), both played through tests/host/h1_ref/cases.txt, and tools/drift.py over
# the cases those patches move: how far the cheap maths moved h1's sound, case by case, against the spec's 4.3 budgets
# (exit 1 when a case is outside). The byte gate (h1_ref.sh, h1_match.sh) proves the port; this states the move.
#   tests/host/h1_drift.sh
set -eu
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
PY="${PYTHON_DRIFT:-uv run --no-project --with numpy python}"
R=tests/host/h1_ref
CHEAP="koi-phasor.patch qmath.patch haunt-turns.patch orbit-turns.patch"                       # the cheap-maths patches (SOURCES.txt)
O=build/host/h1_drift
rm -rf "$O" && mkdir -p "$O"
for side in with without; do
    W="$O/$side.src"
    mkdir -p "$W" "$O/$side" && cp -R $R/h1 "$W/h1"
    for p in $R/patches/*.patch; do
        [ -f "$p" ] || continue
        [ "$side" = without ] && case " $CHEAP " in *" $(basename "$p") "*) continue ;; esac
        patch -s -d "$W" -p1 < "$p"
    done
    # (h1_ref.sh's build: h1's own flags, no FMA)
    $CC -std=c99 -O2 -ffp-contract=off -fno-fast-math -w -I$R -Iapp/dsp -Ibase/include -o "$O/h1_$side" $R/h1_ref.c "$W/h1/inst_tide.c" \
        "$W/h1/inst_knot.c" "$W/h1/inst_pip.c" "$W/h1/inst_lava.c" "$W/h1/inst_turbo.c" "$W/h1/inst_koi.c" \
        "$W/h1/inst_urchin.c" "$W/h1/inst_ink.c" "$W/h1/inst_haunt.c" "$W/h1/inst_orbit.c" "$W/h1/gfx.c"
    "$O/h1_$side" $R/cases.txt "$O/$side"
    # (every case, in cases.txt's order, as one dump for drift.py: the .f32 and its .idx)
    : > "$O/$side.f32"; : > "$O/$side.f32.idx"
    awk '!/^#/ && NF { print $1 }' $R/cases.txt | while read -r c; do
        cat "$O/$side/$c.f32" >> "$O/$side.f32"
        echo "$(($(wc -c < "$O/$side/$c.f32") / 4))	$c" >> "$O/$side.f32.idx"
    done
done
# the rows outside the budgets that the change was shown and its reason given for, each named in KNOWN (an ERE of the
# whole name): one not listed fails, and so does a name listed that is no longer outside (a list outliving its rows)
# (2026-12-17, the sweep: PIP's discontinuous algorithms at full knobs -- 4-bit steps read from a table, a shift register
# clocked by the pitch, naive edges under full vibrato and zap -- turn a change in the sixth digit into a step moved by
# a sample; built with exact maths the reference moves the same way (pip_a1_k0 outside too), so it is the kernel's
# sensitivity read by the metric, not the cheap forms' size: accepted by the owner, 2026-12-17)
KNOWN="pip_a1_k127|pip_a5_k127|pip_a6_k127"
$PY tools/drift.py "$O/without.f32" "$O/with.f32" > "$O/report.txt" || true
grep OUTSIDE "$O/report.txt" || true
tail -1 "$O/report.txt"
out=$(grep OUTSIDE "$O/report.txt" | sed 's/  .*//' || true)
new=$(printf '%s\n' "$out" | grep -v -E "^($KNOWN)\$" | grep . || true)
gone=$(printf '%s\n' "$KNOWN" | tr '|' '\n' | while read -r k; do printf '%s\n' "$out" | grep -q -E "^$k\$" || echo "$k"; done)
[ -z "$new" ] || { echo "outside, not in KNOWN:"; echo "$new"; exit 1; }
[ -z "$gone" ] || { echo "in KNOWN, no longer outside (delete it):"; echo "$gone"; exit 1; }
