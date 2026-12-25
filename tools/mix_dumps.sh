#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The engine's bits, measured: every tests/scenarios/*.xy and every demo score (made now by tools/demo_scores.py)
# through the host simulator with LOOM_MIX_DUMP (app/host.c), into DIR/<name>.f32 -- the output as float32, l r
# interleaved, as engine.c has it before the codec's scale -- and DIR/<name>.f32.idx (a line "count\tname", dsp_hash's
# DSP_HASH_DUMP format). Every case with LOOM_LOAD=0 and LOOM_WORK=1, so no host timing reaches a sample: LOOM_LOAD
# the overload guard's input, LOOM_WORK the profiler's clock (plat_cycles 0: no voice or track has a measured cost, so
# the note-start load check never takes a release tail for the host's timing, and the queue's order is the cost units'
# alone). With LOOM_LOAD=0 alone, rainy_sunday's dump differed between two runs (10 at a time, 2026-12-10: a
# host-timed cost over the load check's line). A scenario's verdict is not this tool's (a failing expect does not stop
# its dump): each run's log is DIR/run/<name>/log.txt. Two trees' DIRs compare file by file (dsp_hash's `dsp_hash`
# covers the synth and the kits; this covers engine.c: the groups, the sends, the master).
# Extra environment passes through (e.g. LOOM_C2_SEED=3 for a seeded second core). Needs the host simulator and
# build/gen filled by `make test` (the scenarios' generated inputs).
#   tools/mix_dumps.sh DIR [JOBS]
set -eu
[ $# -ge 1 ] || { echo "usage: tools/mix_dumps.sh DIR [JOBS]"; exit 2; }
mkdir -p "$1"
D=$(cd "$1" && pwd)
cd "$(dirname "$0")/.."
H=build/app/host/reson8_host
[ -x "$H" ] || { echo "mix_dumps: no $H (make host)"; exit 2; }
S=$("${PYTHON:-python3}" tools/demo_scores.py) || { echo "mix_dumps: the demo scores were not made"; exit 2; }
J="${2:-$(sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 4)}"
mkdir -p "$D/run"
rm -f "$D"/*.f32 "$D"/*.f32.idx
# each case: its dump and its log; the host's status ignored (a verdict), only a missing dump is this tool's failure.
# A score's own wavs (usbwav: the USB tap kit_split and dg_order record for the shuffle test) are dropped: 6.6 MB a case
# is not a dump this tool takes, and no set has needed one
export D H
{ ls tests/scenarios/*.xy; printf '%s\n' $S; } |
    xargs -P "$J" -n 1 sh -c 'n=${1##*/}; n=${n%.xy}; rm -rf "$D/run/$n" && mkdir -p "$D/run/$n";
        LOOM_LOAD=0 LOOM_WORK=1 LOOM_MIX_DUMP="$D/$n.f32" "$H" "$1" "$D/run/$n" > "$D/run/$n/log.txt" 2>&1 || true;
        rm -f "$D/run/$n"/*.wav;
        [ -s "$D/$n.f32.idx" ] || { echo "mix_dumps: $1 wrote no dump ($D/run/$n/log.txt)"; exit 255; }' sh
c=$(ls "$D"/*.f32 | wc -l | tr -d ' ')
b=$(cat "$D"/*.f32 | wc -c | tr -d ' ')
echo "mix_dumps: $c cases into $D ($b B)"
