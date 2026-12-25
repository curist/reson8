#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# One scenario in the simulator, failed on the undo guard's line: the host's exit status, or 1 when its output holds a
# "PROBE unsaved with no stage" line (app/ui/say.c mark_dirty_at: a saved change marked in a frame that opened, merged into
# or applied no undo stage). Its output is kept as it came (tests/run_tests.sh's run helper logs it). Every scenario
# runs through it (tests/run_tests.sh); tests/host/scenario_guard_test.sh checks that it fails the wrong one.
#   sh tests/host/scenario_run.sh HOST SCRIPT DIR
set -u
[ $# -eq 3 ] || { echo "usage: scenario_run.sh HOST SCRIPT DIR"; exit 2; }
out=$(mktemp "${TMPDIR:-/tmp}/scenario_run.XXXXXX") || exit 2
trap 'rm -f "$out"' EXIT
"$1" "$2" "$3" > "$out" 2>&1
st=$?
cat "$out"
probes=$(sed -n 's/^PROBE unsaved with no stage: //p' "$out" | awk '!seen[$0]++')   # (each place once, in order)
probe=$(printf '%s\n' "$probes" | head -1)
if [ -n "$probe" ]; then
    echo "a saved change with no undo stage ($probe): the undo guard (app/ui/say.c mark_dirty_at). It printed and passed" \
         "in every scenario but undo_guard, undo_saved and take_dirty until 2026-12-04 (landing 6); a setting that" \
         "undo leaves out calls dirty_allow() first"
    printf '%s\n' "$probes" | sed '1d; s/^/  and also: /'
    exit 1
fi
exit $st
