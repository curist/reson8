#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The host's value names against a knob whose stored mode makes it inert (app/host.c value_of). The page's list then
# reads "-" at every position while the knob still holds and stores its byte, so `knob` / `lock` answer from the
# knob's plain list - but only from an all-"-" list, not from any miss: under E1 `step` E3's list is the step duties
# (12.5 25 50 75 %), so 37.5 % is no name there and answering from the depths' list would store 50 % (2) without a
# word. From the repository, after `sh tools/build.sh --host`:
#   sh tests/host/knob_names_test.sh
set -eu
cd "$(dirname "$0")/../.."
H=build/app/host/reson8_host
D=build/app/tests/knob_names
rm -rf "$D" && mkdir -p "$D/step" "$D/inert"
[ -x "$H" ] || { echo "knob-names: no $H (sh tools/build.sh --host)"; exit 1; }

# (a) a miss in a list that names something is still "no value": under STEP, 37.5% (the depths' third) is refused
# rather than stored as the 50% the plain list has at position 2, and the list's own names still resolve
cat > "$D/step.xy" <<'XY'
wait 300
knob 1 engine lofi
knob 1 e2 pulse
knob 1 e1 step
knob 1 e3 75%                     # (STEP's fourth: the active list's own name)
expect par1.e3 3
knob 1 e3 37.5%                   # (the depths' third: no name under STEP)
XY
rc=0
"$H" "$D/step.xy" "$D/step" > "$D/step.out" 2>&1 || rc=$?
if [ "$rc" != 2 ]; then
    tail -5 "$D/step.out"
    echo "knob-names: FAIL: under step, knob 1 e3 37.5% exited $rc, not 2 (it was accepted, and stored)"
    exit 1
fi
grep -q 'demo: no value "37.5%"' "$D/step.out" || {
    tail -5 "$D/step.out"
    echo "knob-names: FAIL: the refusal is not the old \"no value\""
    exit 1
}
echo "  ok    knob-names: under step, 37.5% is refused, 75% still names STEP's fourth"

# (b) the all-"-" list is the case the fallback serves: under `tri` (X2's table is the wave RAM's alone) the knob's
# plain list still names the byte, for `knob` and for `lock`
cat > "$D/inert.xy" <<'XY'
wait 300
knob 1 engine lofi
knob 1 e2 tri
knob 1 x2 voxa                    # (inert: named from the table's plain list)
expect par1.x2 11
lock 1 1 1 x2 voxa
expect lock 1 1 1 x2 11
XY
"$H" "$D/inert.xy" "$D/inert" > "$D/inert.out" 2>&1 || {
    tail -5 "$D/inert.out"
    echo "knob-names: FAIL: under tri, the table's plain-list name did not resolve"
    exit 1
}
echo "  ok    knob-names: under tri, knob / lock x2 voxa still resolve (11)"
echo "  knob-names: 2 checks, all ok"
