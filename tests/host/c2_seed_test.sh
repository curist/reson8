#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The seeded second core (app/host.c, data-centric render step 1): the machinery the shuffle test runs on.
# tests/host/c2_seed.xy in two modes --
#   LOOM_C2_REFUSE=<seed>  the second core refuses the master's, the effects' (and the encode's) jobs at random, so the
#                          engine's first-core fallbacks run them; the voices' job inline as ever
#   LOOM_C2_SEED=<seed>    the second core a thread, its progress interleaved with the first's by a seeded coin at
#                          every plat_cpu2_sync and plat_cpu2_busy
# -- each deterministic for a seed: the same seed twice gives the same float mix dump (LOOM_MIX_DUMP), byte for byte;
# and the seeds move the placement: seeds 1..8 give at least two distinct LOOM_C2_DIMS lines in each mode. Whether the
# mix is the same across seeds is the shuffle test's (it is not asked here). Every queue item is rendered once
# (LOOM_C2_DIMS' items_both and items_lost 0), REFUSE is never late, LOOM_C2_FAULT shows both counters fire, and
# LOOM_WRONG_CORE=1, LOOM_WRONG_SINK=1 and LOOM_KIT_TWICE=1 (a stage on the other core, a post into the other core's
# group sink, a kit voice rendered twice) each abort naming what they planted. LOOM_LOAD=0 and LOOM_WORK=1: no host timing
# reaches the run (tools/mix_dumps.sh says why both). Needs the host simulator (make host).
# Then the same in the Bluetooth host (FM1B_BT_AUDIO_SIM=1 make host: build/app/host-bt/reson8_host, built by run_tests.sh's
# host-build step beside the plain one (before it), never here), where the encode's job, c2_tail and the last stretch's master on the
# first core run: each mode there too, and LOOM_C2_DEFER=1 (its held job runs at the plat_cpu2_busy poll) must finish.
# A missing Bluetooth host, or one older than any .c or .h under app/, fails the test (it is not rebuilt).
set -eu
cd "$(dirname "$0")/../.."
H=build/app/host/reson8_host
HB=build/app/host-bt/reson8_host
if [ ! -x "$HB" ]; then
    echo "  FAIL no Bluetooth host ($HB): FM1B_BT_AUDIO_SIM=1 make host"; exit 1
fi
if [ -n "$(find app \( -name '*.c' -o -name '*.h' \) -newer "$HB" -print | head -1)" ]; then
    echo "  FAIL stale Bluetooth host ($HB is older than an app source): FM1B_BT_AUDIO_SIM=1 make host"; exit 1
fi
D=build/host/c2_seed
if [ "${1:-}" = bt ]; then H=$HB; D=build/host/c2_seed_bt; fi   # (the second pass, below: the Bluetooth host)
rm -rf "$D" && mkdir -p "$D"
bad=0
one() {   # MODE SEED DIR [HOST]: one run, its dump in DIR/mix.f32, its counters' line in DIR/dims
    mkdir -p "$3"
    env LOOM_LOAD=0 LOOM_WORK=1 LOOM_C2_DIMS=1 LOOM_MIX_DUMP="$3/mix.f32" "LOOM_C2_$1=$2" "${4:-$H}" tests/host/c2_seed.xy "$3" \
        > "$3/log.txt" 2>&1 || { echo "  FAIL LOOM_C2_$1=$2: the run failed ($3/log.txt)"; tail -5 "$3/log.txt"; return 1; }
    grep '^LOOM_C2_DIMS ' "$3/log.txt" > "$3/dims" || { echo "  FAIL LOOM_C2_$1=$2: no LOOM_C2_DIMS line"; return 1; }
    [ -s "$3/mix.f32" ] && [ -s "$3/mix.f32.idx" ] || { echo "  FAIL LOOM_C2_$1=$2: no mix dump"; return 1; }
}
for m in REFUSE SEED; do
    for s in 1 2 3 4 5 6 7 8; do
        one $m $s "$D/$m/$s" || bad=1
    done
    one $m 1 "$D/$m/1again" || bad=1
    if cmp -s "$D/$m/1/mix.f32" "$D/$m/1again/mix.f32" && cmp -s "$D/$m/1/mix.f32.idx" "$D/$m/1again/mix.f32.idx" &&
        cmp -s "$D/$m/1/dims" "$D/$m/1again/dims"; then
        echo "  ok   LOOM_C2_$m: the same seed twice, the same mix dump byte for byte ($(wc -c < "$D/$m/1/mix.f32" | tr -d ' ') B)" \
             "and the same counters"
    else
        echo "  FAIL LOOM_C2_$m: seed 1 twice differs ($D/$m/1, $D/$m/1again)"; bad=1
    fi
    n=$(cat "$D/$m"/[1-8]/dims 2>/dev/null | sort -u | wc -l | tr -d ' ')
    if [ "$n" -ge 2 ]; then
        echo "  ok   LOOM_C2_$m: seeds 1..8 give $n distinct placements"
    else
        echo "  FAIL LOOM_C2_$m: seeds 1..8 give $n distinct LOOM_C2_DIMS lines (2 or more wanted)"; bad=1
    fi
    sort -u "$D/$m"/[1-8]/dims 2>/dev/null | sed 's/^/       /'
    if cat "$D/$m"/[1-8]/dims | grep -qv ' items_both 0 items_lost 0$'; then
        echo "  FAIL LOOM_C2_$m: an item rendered twice or by neither core (items_both / items_lost above)"; bad=1
    else
        echo "  ok   LOOM_C2_$m: every queue item rendered once (items_both 0, items_lost 0)"
    fi
done
# REFUSE runs the voices' job inline: the second core is never busy, so never late
if cat "$D/REFUSE"/[1-8]/dims | grep -qv '^LOOM_C2_DIMS late 0 '; then
    echo "  FAIL LOOM_C2_REFUSE: the second core late (late above), with the voices' job inline"; bad=1
else
    echo "  ok   LOOM_C2_REFUSE: never late (late 0)"
fi
# whether a kit is shared reads the stretch's frames alone (the data-centric render's Task 17: share = n >=
# KIT_SHARE_N), so kit_short (the short stretches, no kit shared) is one count at every seed, in both modes
k=$(cat "$D/REFUSE"/[1-8]/dims "$D/SEED"/[1-8]/dims 2>/dev/null | sed -n 's/^LOOM_C2_DIMS late [0-9]* kit_short \([0-9]*\) .*/\1/p' |
    sort -u)
if [ "$(printf '%s\n' "$k" | grep -c .)" = 1 ]; then
    echo "  ok   kit_short the same at every seed, REFUSE and SEED ($k short stretches, no kit shared)"
else
    echo "  FAIL kit_short differs across seeds or modes (share must read the frames alone): $(printf '%s ' $k)"; bad=1
fi
# the counters fire: LOOM_C2_FAULT renders one synth voice twice (both) or takes one and renders it not (lost), once --
# a voice whose take does not post its track (engine.c core2_job), so the voice's sound is doubled or lost while its
# track still plays: the mix dump differs from the same run without the fault
mkdir -p "$D/nofault"
LOOM_LOAD=0 LOOM_WORK=1 LOOM_MIX_DUMP="$D/nofault/mix.f32" "$H" tests/host/c2_seed.xy "$D/nofault" > "$D/nofault/log.txt" 2>&1 ||
    { echo "  FAIL the run without a fault failed ($D/nofault/log.txt)"; bad=1; }
for f in both lost; do
    mkdir -p "$D/fault-$f"
    LOOM_LOAD=0 LOOM_WORK=1 LOOM_C2_DIMS=1 LOOM_C2_FAULT=$f LOOM_MIX_DUMP="$D/fault-$f/mix.f32" "$H" tests/host/c2_seed.xy \
        "$D/fault-$f" > "$D/fault-$f/log.txt" 2>&1 || true
    l=$(grep '^LOOM_C2_DIMS ' "$D/fault-$f/log.txt" || echo none)
    w=$([ $f = both ] && echo ' items_both 1 items_lost 0$' || echo ' items_both 0 items_lost 1$')
    if printf '%s\n' "$l" | grep -q "$w"; then
        echo "  ok   LOOM_C2_FAULT=$f: counted ($(printf '%s' "$l" | sed 's/.* items_both/items_both/'))"
    else
        echo "  FAIL LOOM_C2_FAULT=$f: not counted ($l)"; bad=1
    fi
    if [ -s "$D/fault-$f/mix.f32" ] && ! cmp -s "$D/nofault/mix.f32" "$D/fault-$f/mix.f32"; then
        echo "  ok   LOOM_C2_FAULT=$f: the voice's sound $([ $f = both ] && echo doubled || echo lost) (the mix dump differs from the run without it)"
    else
        echo "  FAIL LOOM_C2_FAULT=$f: the mix dump is the run's without the fault (no voice's sound changed)"; bad=1
    fi
done
# the host's ownership checks, each proved wired by a plant that must abort naming it (step 7 Task 10):
#   LOOM_WRONG_CORE=1  the second core's job calls ret_into for core 0 once: engine.c ENG_ON_CORE names the stage
#   LOOM_WRONG_SINK=1  one posting take of the second core's handed SK_MEL: synth_bus_out's registry check (unarmed)
#   LOOM_KIT_TWICE=1   one shared-kit voice of the second core's rendered again through render_kit_item: the kits' masks
# while the fault path's replay (core 1's index on the first core, by design: LOOM_C2_FAULT above, the shuffle test's
# LOOM_C2_DEFER=2) does not abort
for pl in "WRONG_CORE|engine: ret_into (|names core 0, runs on core 1" \
          "WRONG_SINK|synth_bus_out: track|on core 1 into core 0's group sink" \
          "KIT_TWICE|engine: kit track|rendered twice in one stretch"; do
    v=${pl%%|*}; w=${pl#*|}; w1=${w%%|*}; w2=${w#*|}
    mkdir -p "$D/plant-$v"
    if (env LOOM_LOAD=0 LOOM_WORK=1 "LOOM_$v=1" "$H" tests/host/c2_seed.xy "$D/plant-$v" > "$D/plant-$v/log.txt" 2>&1) \
            2>/dev/null; then   # (the subshell: the shell's own "Abort trap" line kept out of the test's)
        echo "  FAIL LOOM_$v=1: the run passed (the check it plants against never fired)"; bad=1
    elif grep -F "$w1" "$D/plant-$v/log.txt" | grep -qF "$w2"; then
        echo "  ok   LOOM_$v=1: aborts ($(grep -F "$w1" "$D/plant-$v/log.txt" | head -1))"
    else
        echo "  FAIL LOOM_$v=1: failed, not naming \"$w1 ... $w2\" ($D/plant-$v/log.txt)"; tail -3 "$D/plant-$v/log.txt"; bad=1
    fi
done
if [ "${1:-}" = bt ]; then
    # the held job runs at the plat_cpu2_busy poll: LOOM_C2_DEFER=1 finishes (it spun in mst_finish before), the run's bars shown
    mkdir -p "$D/defer"
    if env LOOM_LOAD=0 LOOM_WORK=1 LOOM_C2_DIMS=1 LOOM_C2_DEFER=1 "$H" tests/host/c2_seed.xy "$D/defer" > "$D/defer/log.txt" 2>&1 &
        p=$!; n=0; while kill -0 $p 2>/dev/null && [ $n -lt 120 ]; do sleep 1; n=$((n + 1)); done; kill -0 $p 2>/dev/null; then
        kill $p; echo "  FAIL Bluetooth host, LOOM_C2_DEFER=1: still running after 120 s (spins?)"; bad=1
    elif wait $p && grep -q '^LOOM_C2_DIMS ' "$D/defer/log.txt"; then
        echo "  ok   Bluetooth host, LOOM_C2_DEFER=1: finishes ($(grep '^LOOM_C2_DIMS ' "$D/defer/log.txt" | cut -c1-60))"
    else
        echo "  FAIL Bluetooth host, LOOM_C2_DEFER=1: the run failed ($D/defer/log.txt)"; bad=1
    fi
    exit $bad
fi
sh "$0" bt || bad=1
exit $bad
