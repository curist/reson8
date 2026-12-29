#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# `expect shed`'s TRIPS operand is compared unless the word is a comment (app/host.c, expect_more): '>1' and '0x2' are
# expect_val's own forms and reach it. A PASSING scenario cannot catch an operand that is dropped -- a dropped check
# only weakens -- so this runs the deliberately WRONG ones and requires the host to FAIL on them, and the right ones to
# pass. The script trips the ladder twice (a level 2 and a level 3 for the first burst, nothing new for the second), so
# the trips are 2 and the level is 3; a new project has no inserts, so the mask is 0.
# `expect slot`'s PLACE and WHICH are validated the same way: a place no track or send is (`bogus` reads as -1) and a
# WHICH outside 1..2 must fail the run, or the check would pass with a zero it never asked about.
#   tests/host/host_operand_test.sh      (needs the host simulator: ./build.sh --host)
set -eu
cd "$(dirname "$0")/../.."
H=build/app/host/reson8_host
D=build/host/shed_operand
rm -rf "$D" && mkdir -p "$D"
bad=0
base() {
    cat <<'EOF'
wait 300
bandnew keys
wait 100
load 0
load 95
wait 25
load 60
wait 400
load 95
wait 25
load 60
wait 50
EOF
}
run() {   # run NAME EXPECTED-EXIT(0|1) LINE
    { base; echo "$3"; echo "load 0"; echo "wait 100"; } > "$D/$1.xy"
    if "$H" "$D/$1.xy" "$D/$1" > "$D/$1.log" 2>&1; then got=0; else got=1; fi
    if [ "$got" = "$2" ]; then
        echo "  ok   $1: exit $2, as the operand says ($3)"
    else
        echo "  FAIL $1: exit $got, wanted $2 ($3)"
        tail -3 "$D/$1.log"
        bad=1
    fi
}
run greater-wrong 1 "expect shed 3 0 >99"       # (parsed, and false: the trips are 2)
run hex-wrong     1 "expect shed 3 0 0x7f"      # (parsed, and false)
run greater-right 0 "expect shed 3 0 >1"        # (parsed, and true)
run hex-right     0 "expect shed 3 0 0x2"       # (parsed: two trips)
run comment       0 "expect shed 3 0            # (a comment is not an operand)"
run plain-wrong   1 "expect shed 3 0 1"         # (the plain operand still compares: one trip would be wrong)
run plain-right   0 "expect shed 3 0 2"
# (the slot's operands; a new project's places all ask nothing, so every one of them is held: 1)
run slot-bogus-place 1 "expect slot bogus 1 0"       # (no place: atoi gives -1, never track 0)
run slot-track0     1 "expect slot 0 1 0"           # (tracks count from 1)
run slot-which0     1 "expect slot 1 0 0"           # (an insert is 1 or 2)
run slot-which3     1 "expect slot 1 3 0"
run slot-track      0 "expect slot 1 1 1"
run slot-fx         0 "expect slot fx1 2 1"
run slot-master     0 "expect slot mstr 1 1"
exit $bad
