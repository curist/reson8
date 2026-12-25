#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The lagged sends' job in resumable pieces (Part 2, Task 7): for each fixture (short_stretch's short stretches, send_moves'
# moving send knobs, chain_race's second core chained to the encode), in both hosts (plain and the Bluetooth one), under
# every placement mode (the default two cores, LOOM_C2_SEED=1, LOOM_C2_REFUSE=1, and cores 0), the float mix dumps
# (LOOM_MIX_DUMP) are bit for bit the same for:
#   normal    the job sliced across the stretches' dues
#   upfront   LOOM_FX_UPFRONT=1: today's schedule, the whole job inline at block start before the sequencer, no handoff
#   badplan   LOOM_BAD_PLAN=1: render_sub corrupts the queue's plan word once, at a stretch whose effects' job still
#             owes pieces (core 1 takes nothing and runs no ensure; the first core completes the due); its LOOM_C2_DIMS
#             must say bad_plan 1 (the damage met an open job), else the run proved nothing and fails. Only in the
#             default and seed modes: refused and one-core runs never let core 1 read the plan word
# Every run also requires LOOM_C2_DIMS' items_both 0 and items_lost 0 (no item rendered twice or by neither core), with
# LOOM_LOAD=0 and LOOM_WORK=1 as c2_seed_test.sh runs (no host timing reaches a sample). The fixtures get a `cores` line
# written ahead of them (one of their own fails the test). A missing Bluetooth host, or one older than any .c or .h under
# app/, fails the test (it is not rebuilt).
set -eu
cd "$(dirname "$0")/../.."
HP=build/app/host/reson8_host
HB=build/app/host-bt/reson8_host
for h in "$HP" "$HB"; do
    if [ ! -x "$h" ]; then
        echo "  FAIL no host ($h): make host, and FM1B_BT_AUDIO_SIM=1 make host for the Bluetooth one"; exit 1
    fi
done
for h in "$HP" "$HB"; do
    if [ -n "$(find app \( -name '*.c' -o -name '*.h' \) -newer "$h" -print | head -1)" ]; then
        echo "  FAIL stale host ($h is older than an app source): make host (FM1B_BT_AUDIO_SIM=1 for $HB)"; exit 1
    fi
done
D=build/host/fx_slice
rm -rf "$D" && mkdir -p "$D"
FIX="short_stretch send_moves chain_race"
bad=0
runs=0
one() {   # HOST SCRIPT DIR [VAR=VALUE ...]: one run, its dump DIR/mix.f32, its counters' line DIR/dims
    h=$1 sc=$2 o=$3
    shift 3
    mkdir -p "$o"
    if ! env LOOM_LOAD=0 LOOM_WORK=1 LOOM_C2_DIMS=1 LOOM_MIX_DUMP="$o/mix.f32" "$@" "$h" "$sc" "$o" > "$o/log.txt" 2>&1; then
        echo "  FAIL $o: the run failed ($o/log.txt)"; tail -5 "$o/log.txt" | sed 's/^/       /'; return 1
    fi
    grep '^LOOM_C2_DIMS ' "$o/log.txt" > "$o/dims" || { echo "  FAIL $o: no LOOM_C2_DIMS line"; return 1; }
    [ -s "$o/mix.f32" ] && [ -s "$o/mix.f32.idx" ] || { echo "  FAIL $o: no mix dump"; return 1; }
    if ! grep -q ' items_both 0 items_lost 0$' "$o/dims"; then
        echo "  FAIL $o: an item rendered twice or by neither core ($(sed 's/.* items_both/items_both/' "$o/dims"))"
        return 1
    fi
}
same() { cmp -s "$1/mix.f32" "$2/mix.f32" && cmp -s "$1/mix.f32.idx" "$2/mix.f32.idx"; }
for f in $FIX; do
    src=tests/scenarios/$f.xy
    if [ ! -f "$src" ]; then
        echo "  FAIL no $src"; bad=1; continue
    fi
    for hn in plain bt; do
        h=$HP; [ $hn = bt ] && h=$HB
        for mode in default seed refuse one; do
            core=1
            case $mode in
                default) set -- ;;
                seed) set -- LOOM_C2_SEED=1 ;;
                refuse) set -- LOOM_C2_REFUSE=1 ;;
                one) core=0; set -- ;;
            esac
            d=$D/$f/$hn/$mode
            mkdir -p "$d"
            if grep -q '^cores ' "$src"; then
                echo "  FAIL $src has a cores line of its own: the test writes it"; bad=1; continue
            fi
            { echo "cores $core"; cat "$src"; } > "$d/$f.xy"
            sc=$d/$f.xy
            case $mode in default|seed) bp=1 ;; *) bp=0 ;; esac   # (refused and one-core runs: core 1 never reads
                                                                   #  the plan word, so a damaged one tests nothing)
            if ! one "$h" "$sc" "$d/normal" "$@" || ! one "$h" "$sc" "$d/upfront" "$@" LOOM_FX_UPFRONT=1; then
                bad=1; continue
            fi
            runs=$((runs + 2))
            if [ $bp = 1 ]; then
                if ! one "$h" "$sc" "$d/badplan" "$@" LOOM_BAD_PLAN=1; then
                    bad=1; continue
                fi
                runs=$((runs + 1))
                if ! grep -q ' bad_plan 1 ' "$d/badplan/dims"; then
                    echo "  FAIL $f $hn $mode: the damaged plan word never met an open effects' job ($d/badplan/dims)"
                    bad=1; continue
                fi
            fi
            ok=1
            if ! same "$d/normal" "$d/upfront"; then
                echo "  FAIL $f $hn $mode: the sliced job differs from the whole job up front ($d)"; bad=1; ok=0
            fi
            if [ $bp = 1 ] && ! same "$d/normal" "$d/badplan"; then
                echo "  FAIL $f $hn $mode: a damaged plan word differs from the normal run ($d)"; bad=1; ok=0
            fi
            if [ $ok = 1 ] && [ $bp = 1 ]; then
                echo "  ok   $f $hn $mode: slices, the whole job up front and a damaged plan word give one mix dump"
            elif [ $ok = 1 ]; then
                echo "  ok   $f $hn $mode: slices and the whole job up front give one mix dump (no plan word read here)"
            fi
        done
    done
done
echo "       $runs runs"
exit $bad
