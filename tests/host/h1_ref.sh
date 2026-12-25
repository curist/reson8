#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The h1 gate's reference: h1's own TIDE, KNOT, PIP, LAVA, TURBO, KOI, URCHIN, INK, HAUNT and ORBIT, frozen at c7734d9 (tests/host/h1_ref/h1, copied unchanged), played
# through tests/host/h1_ref/cases.txt and compared byte for byte with golden/SHA256SUMS (every case) and the full
# samples of the cases synth_test replays (golden/*.f32, listed in golden/FULL).
#   tests/host/h1_ref.sh           render and compare (exit 1 on any difference), then the control
#   tests/host/h1_ref.sh --emit    write SHA256SUMS and the full cases (the only writer)
set -eu
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
R=tests/host/h1_ref
O=build/host/h1_ref.out
mkdir -p build/host "$O"
rm -f "$O"/*.f32
# the reference's sources: h1's files as copied, with the design's cuts (patches/*.patch, each listed in SOURCES.txt)
# applied to a scratch copy, never to the copied files
W=build/host/h1_ref.src
rm -rf "$W" && mkdir -p "$W" && cp -R $R/h1 "$W/h1"
for p in $R/patches/*.patch; do
    [ -f "$p" ] || continue
    patch -s -d "$W" -p1 < "$p"
done
# (h1's own flags, its tools/build_host.sh: no FMA; its files build as they are, warnings and all)
$CC -std=c99 -O2 -ffp-contract=off -fno-fast-math -w -I$R -Iapp/dsp -Ibase/include -o build/host/h1_ref $R/h1_ref.c "$W/h1/inst_tide.c" \
    "$W/h1/inst_knot.c" "$W/h1/inst_pip.c" "$W/h1/inst_lava.c" "$W/h1/inst_turbo.c" "$W/h1/inst_koi.c" \
    "$W/h1/inst_urchin.c" "$W/h1/inst_ink.c" "$W/h1/inst_haunt.c" "$W/h1/inst_orbit.c" "$W/h1/gfx.c"
build/host/h1_ref $R/cases.txt "$O"
if [ "${1:-}" = "--emit" ]; then
    (cd "$O" && shasum -a 256 *.f32) > $R/golden/SHA256SUMS
    rm -f $R/golden/*.f32
    for c in $(cat $R/golden/FULL); do cp "$O/$c.f32" $R/golden/; done
    echo "h1-ref: emitted $(wc -l < $R/golden/SHA256SUMS | tr -d ' ') sums, $(wc -w < $R/golden/FULL | tr -d ' ') full cases"
    exit 0
fi
. tests/host/h1_sums.sh
h1_sums "h1-ref" "$O"
# the control: a sum with one digit changed must fail (a gate that cannot fail is not a gate)
T=$(mktemp -d "${TMPDIR:-/tmp}/h1_ref.XXXXXX") || exit 1
trap 'rm -rf "$T"' EXIT INT TERM HUP
awk 'NR == 1 { $1 = (substr($1, 1, 1) == "0" ? "1" : "0") substr($1, 2) } { print }' $R/golden/SHA256SUMS > "$T/sums"
cmp -s "$T/sums" $R/golden/SHA256SUMS && { echo "  FAIL control: the sum was not changed"; exit 1; }
if SUMS="$T/sums" h1_sums "h1-ref" "$O" > "$T/out" 2>&1; then
    echo "  FAIL control: a changed sum passed"; exit 1
fi
echo "  ok   control: a changed sum fails"
