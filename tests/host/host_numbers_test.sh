#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# A value the host cannot read ends the run; it is never stored as 0 (app/host.c, hnum). On 2026-12-04 (S3) `param 1
# d3.ftype lp` stored 0, the kit key's filter off, with no error. Each line below must FAIL the run (exit 2) and say what
# it could not read; the right ones must pass.
#   tests/host/host_numbers_test.sh      (needs the host simulator: make host)
set -eu
cd "$(dirname "$0")/../.."
H=build/app/host/reson8_host
D=build/host/host_numbers
rm -rf "$D" && mkdir -p "$D"
bad=0
run() {   # run NAME EXPECTED-EXIT(0|2) LINE [WORDS-THE-LOG-MUST-HOLD]
    { printf 'wait 300\nprojnew\nwait 100\n'; echo "$3"; echo "wait 50"; } > "$D/$1.xy"
    "$H" "$D/$1.xy" "$D/$1" > "$D/$1.log" 2>&1 && got=0 || got=$?
    if [ "$got" = "$2" ] && { [ -z "${4:-}" ] || grep -q "$4" "$D/$1.log"; }; then
        echo "  ok   $1: exit $2 ($3)"
    else
        echo "  FAIL $1: exit $got, wanted $2 ($3)"
        tail -3 "$D/$1.log"
        bad=1
    fi
}
run param-word-list 0 "param 1 d3.ftype lp"
run param-word-names 2 "param 1 d3.ftype zz" " lp "
run param-word-number 2 "param 1 volume lp" "takes a number"
run param-word-tail 2 "param 1 d3.ftype 7x" "no value"
run param-range 2 "param 1 d3.ftype 300" "out of range"
run param-bad-track 2 "param x d3.ftype 1" "not a number"
run knob-track 2 "knob 1x volume 50" "not a number"
run mst-word 2 "mst pumpby zzz" "not a master value"
run quant-word 2 "quant 1 1 lots" "not a number"
run lock-word 2 "lock 1 1 x volume 5" "not a number"
run wvstep-word 2 "wvstep 1 1 1 four" "not a number"
run param-huge 2 "param 1 x1 4294967297" "not a number"
run splash-seed-high 0 "splash 4294967295"
run splash-seed-neg 2 "splash -1" "not a number"
run splash-seed-word 2 "splash abc" "not a number"
run splash-seed-huge 2 "splash 4294967296" "not a number"
run euc-track 2 "euc 9 1 1 4 0 0 100" "euc T PAT E"
run euc-length 2 "euc 1 1 1 4 200 0 100" "LENGTH is 0..64"
run euc-velocity 2 "euc 1 1 1 4 0 0 200" "VELOCITY is 0..127"
run euc-note 2 "euc 2 1 1 4 0 0 100 200" "NOTE is 0..127"
run euc-bounds-ok 0 "euc 1 1 1 4 64 0 127 127"
exit $bad
