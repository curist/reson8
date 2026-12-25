#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The frozen wavetable kernel (tests/host/frames_ref: our LOOM fork at 83f206e, its tables from its own generator) and
# its goldens: 24 kernel cases (cases.txt) and 5 lifetime sequences (life.txt), rendered and compared byte for byte.
#   tests/host/frames_ref.sh            compare with the tracked goldens, then run the controls (exit 1 on any failure)
#   tests/host/frames_ref.sh --emit     write them (the only writer)
#   tests/host/frames_ref.sh --golden DIR      compare with another directory's goldens
#   tests/host/frames_ref.sh --sched DIR       read cases.txt and life.txt from another directory
#   tests/host/frames_ref.sh --case NAME | --life NAME   one row only (--life also prints what the replay did)
# The controls run on copies in a temporary directory, never on the tracked goldens or manifests: a gate that cannot
# fail is not a gate, so each defect it exists to catch is injected once and must be caught.
set -eu
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
mkdir -p build/gen build/host tests/host/frames_ref/golden
. tests/host/frames_ref_src.sh                # (the frozen file with its patches, in a scratch copy)
frames_ref_src build/host/frames_ref.src
FR=build/host/frames_ref.src/frames_ref.c
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Itests/host/frames_ref \
    -Iapp/dsp -Ibase/include -Ibuild/gen -o build/host/frames_ref tests/host/frames_ref/run.c "$FR" -lm

if [ $# -gt 0 ]; then
    exec build/host/frames_ref "$@"
fi
build/host/frames_ref || exit 1

T=$(mktemp -d "${TMPDIR:-/tmp}/frames_ref.XXXXXX") || exit 1
trap 'rm -rf "$T"' EXIT INT TERM HUP
cp -R tests/host/frames_ref/golden "$T/golden"
bad=0
fail() {
    echo "  FAIL control: $*"
    bad=1
}
# a control whose command must fail, and must fail saying $2
must_fail() {
    want="$1"; pat="$2"
    shift 2
    if "$@" > "$T/out" 2>&1; then
        fail "$want: it passed (a gate that cannot fail)"
    elif ! grep -q "$pat" "$T/out"; then
        fail "$want: it failed, but not with '$pat'"
        sed 's/^/       /' "$T/out" | head -3
    else
        echo "  ok   control: $want"
    fi
}
# a control whose command must succeed and say $1
must_say() {
    want="$1"; pat="$2"
    shift 2
    if ! "$@" > "$T/out" 2>&1; then
        fail "$want: it failed"
        sed 's/^/       /' "$T/out" | head -3
    elif ! grep -q "$pat" "$T/out"; then
        fail "$want: it did not say '$pat'"
        sed 's/^/       /' "$T/out" | head -3
    else
        echo "  ok   control: $want ($(grep -m1 "$pat" "$T/out" | cut -c1-72))"
    fi
}

# 1. a golden with one byte changed (base's, where the fork's table is read)
cp -R "$T/golden" "$T/g1"
{ head -c 100 "$T/g1/base.f32"; printf '\377'; tail -c +102 "$T/g1/base.f32"; } > "$T/g1/base.new"
mv "$T/g1/base.new" "$T/g1/base.f32"
cmp -s "$T/g1/base.f32" "$T/golden/base.f32" && fail "a golden's byte: the copy was not changed"
must_fail "a golden with one byte changed" "FAIL base" build/host/frames_ref --golden "$T/g1"
# 2. a golden with one byte appended (the read is exactly n samples: an extra byte is a failure)
cp -R "$T/golden" "$T/g2"
printf 'X' >> "$T/g2/env_up.f32"
[ "$(wc -c < "$T/g2/env_up.f32")" -eq 16385 ] || fail "an appended byte: the copy was not lengthened"
must_fail "a golden with one byte appended" "FAIL env_up" build/host/frames_ref --golden "$T/g2"
# 3. a manifest cell: the steal's note case changed to mono. The row drives the replay, so the render moves and the
#    golden no longer matches ("editing a life.txt cell changes what is rendered")
mkdir -p "$T/m3"
cp tests/host/frames_ref/cases.txt "$T/m3/"
sed 's/^steal 3 frames frames steal 1184 /steal 3 frames frames mono 512 /' tests/host/frames_ref/life.txt > "$T/m3/life.txt"
grep -q '^steal 3 frames frames mono 512 ' "$T/m3/life.txt" || fail "the steal row's transition: the copy was not changed"
must_fail "a life.txt cell (the steal's transition) driving the render" "FAIL life_steal" \
    build/host/frames_ref --golden "$T/golden" --sched "$T/m3"
# 4. a manifest cell the goldens cannot see: the call sizes. They are the runner's loop, so changing them must change
#    what the reference is asked to render, which --life prints (the kernel's samples do not move with these sizes at
#    one pitch level, so the trace is the evidence, not a byte)
mkdir -p "$T/m4"
cp tests/host/frames_ref/cases.txt "$T/m4/"
sed 's/^mono 3 frames frames mono 512 2048 7,37,64$/mono 3 frames frames mono 512 2048 16/' tests/host/frames_ref/life.txt > "$T/m4/life.txt"
grep -q '^mono 3 frames frames mono 512 2048 16$' "$T/m4/life.txt" || fail "the mono row's calls: the copy was not changed"
must_say "a life.txt cell (the call sizes) reaching the render loop" "calls 16 16 16 16" \
    build/host/frames_ref --life mono --sched "$T/m4"
# 5. and the pre-state cell: `was` hybrid -> frames, which no golden can see (eng_init clears the block either way)
#    but which the replay must build, and says it did
mkdir -p "$T/m5"
cp tests/host/frames_ref/cases.txt "$T/m5/"
sed 's/^cross 3 hybrid /cross 3 frames /' tests/host/frames_ref/life.txt > "$T/m5/life.txt"
grep -q '^cross 3 frames ' "$T/m5/life.txt" || fail "the cross row's was: the copy was not changed"
must_say "a life.txt cell (was) reaching the pre-state" "cross: slot 3, pre silent," \
    build/host/frames_ref --life cross --sched "$T/m5"
must_say "the tracked cross row's own pre-state (another engine's block)" "cross: slot 3, pre other-engine," \
    build/host/frames_ref --life cross
# 6. the cadence record is the RENDERER's, not the caller's intent: a scratch build whose every call is one sample
#    must say so (the record used to be the caller's intended sizes, which is why this scratch edit once passed)
sed 's/got = frames_ref_life_run(&st, g_out + i, m);/got = frames_ref_life_run(\&st, g_out + i, 1);/' \
    tests/host/frames_ref/run.c > "$T/run_one.c"
grep -q 'frames_ref_life_run(&st, g_out + i, 1)' "$T/run_one.c" || fail "the one-sample driver: the copy was not changed"
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Itests/host/frames_ref \
    -Iapp/dsp -Ibase/include -Ibuild/gen -o "$T/frames_ref_one" "$T/run_one.c" "$FR" -lm
must_say "the cadence record is the renderer's (a driver of one sample a call says so)" "calls 1 1 1 1" \
    "$T/frames_ref_one" --life mono --sched "$T/m4"
# 7. the fade's gain is bounded from both sides: a scratch build whose fade overshoots must be refused, as loudly as
#    one that never gets there
sed 's|(1.0f - v->steal_gain) \* (1.0f / (float)SUB)|& * 3.0f|' "$FR" > "$T/frames_ref_over.c"
grep -q 'SUB) \* 3.0f' "$T/frames_ref_over.c" || fail "the overshooting fade: the copy was not changed"
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Itests/host/frames_ref \
    -Iapp/dsp -Ibase/include -Ibuild/gen -o "$T/frames_ref_over" tests/host/frames_ref/run.c "$T/frames_ref_over.c" -lm
must_fail "the fade's gain bounded from both sides (an overshoot fails)" "want 1 +- 1e-4" \
    "$T/frames_ref_over" --life steal
# 8. the five-row set: a manifest that drops a sequence and repeats another must be refused (and one that is short)
mkdir -p "$T/m8" "$T/m9"
cp tests/host/frames_ref/cases.txt "$T/m8/"
{ grep -v '^reuse ' tests/host/frames_ref/life.txt; grep '^cross ' tests/host/frames_ref/life.txt; } > "$T/m8/life.txt"
[ "$(grep -vc '^#' "$T/m8/life.txt")" -eq 5 ] || fail "the duplicated-sequence manifest: not five rows"
must_fail "a manifest with a sequence twice is refused, naming it" "cross: a row twice" \
    build/host/frames_ref --golden "$T/golden" --sched "$T/m8"
# ... and one short of a row: the missing name, not just the count
cp tests/host/frames_ref/cases.txt "$T/m9/"
grep -v '^reuse ' tests/host/frames_ref/life.txt > "$T/m9/life.txt"
must_fail "a manifest short of a sequence is refused, naming it" "reuse: no row" \
    build/host/frames_ref --golden "$T/golden" --sched "$T/m9"
# ... and a name the reference does not play: named, with the set it does play
mkdir -p "$T/m10"
cp tests/host/frames_ref/cases.txt "$T/m10/"
sed 's/^mono /bogus /' tests/host/frames_ref/life.txt > "$T/m10/life.txt"
must_fail "a row naming an unknown sequence is refused, naming it" \
    "bogus: not a sequence the reference plays (it plays: cold, reuse, cross, steal, mono)" \
    build/host/frames_ref --golden "$T/golden" --sched "$T/m10"
exit $bad
