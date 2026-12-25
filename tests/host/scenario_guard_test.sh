#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The undo guard fails the run (tests/host/scenario_run.sh): a scenario that marks a saved change with no undo stage
# (app/ui/say.c mark_dirty_at's "PROBE unsaved with no stage") must FAIL, naming the probe's file:line; a PASSING scenario
# cannot show that a probe line is caught, so this runs the deliberately wrong one (guard_unstaged.xy, the host's
# `dirtymark`) and requires the failure, and setup_cmds.xy (the simulator's setting shortcuts, which allow their mark)
# to pass with no probe line.
#   tests/host/scenario_guard_test.sh      (needs the host simulator: ./build.sh --host)
set -u
cd "$(dirname "$0")/../.."
H=build/app/host/reson8_host
D=build/host/scenario_guard
rm -rf "$D" && mkdir -p "$D/unstaged" "$D/setup_cmds"
bad=0
if sh tests/host/scenario_run.sh "$H" tests/host/guard_unstaged.xy "$D/unstaged" > "$D/unstaged.log" 2>&1; then
    echo "  FAIL guard_unstaged: passed; a mark with no undo stage must fail the run"
    bad=1
elif ! grep -q '^a saved change with no undo stage (.*app/host\.c:[0-9][0-9]*): the undo guard' "$D/unstaged.log"; then
    echo "  FAIL guard_unstaged: failed without the rule's message naming the probe's file:line"
    tail -5 "$D/unstaged.log"
    bad=1
else
    echo "  ok   guard_unstaged: failed with the rule's message"
fi
if ! sh tests/host/scenario_run.sh "$H" tests/scenarios/setup_cmds.xy "$D/setup_cmds" > "$D/setup_cmds.log" 2>&1; then
    echo "  FAIL setup_cmds: failed"
    tail -5 "$D/setup_cmds.log"
    bad=1
elif grep -q 'PROBE unsaved with no stage' "$D/setup_cmds.log"; then
    echo "  FAIL setup_cmds: a probe line printed"
    grep 'PROBE unsaved with no stage' "$D/setup_cmds.log"
    bad=1
else
    echo "  ok   setup_cmds: passed, no probe line"
fi
exit $bad
