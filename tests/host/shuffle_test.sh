#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The shuffle test (the data-centric render, spec 1.2, 4 step 1, 5): every fixture rendered under randomised placement
# and its float mix dump (LOOM_MIX_DUMP: engine.c's l r before the codec's scale) compared byte for byte -- not a
# 16-bit WAV, where a sub-LSB difference would hide -- with the run no placement decision reached:
#   REFUSE  LOOM_C2_REFUSE=<seed>: the master's, the effects' (and the encode's) jobs refused at random, so the
#           engine's first-core fallbacks run them; against the default run (two cores, the second's job inline)
#   SEED    LOOM_C2_SEED=<seed>: the second core a thread, its progress interleaved with the first's by a seeded coin
#           (which core takes which item, the shared kit's split, share, late, the master's core, fx_c2);
#           against one core (`cores 0`)
#   REFUSE_DEV, SEED_DEV  the same seeds with LOOM_ORDER_DEV=1 (app/dsp/synth.c synth_order: the device's order,
#           order_dev, on the host -- its tracks by sounding voices, out of index order), against the same unswitched
#           reference: a sum that follows the queue's order (the drums group's tracks before step 5b, spec 4.5b 1)
#           differs. The poisoned voice's, the shared track's and the steal's checks run in SEED_DEV too
#   DEFER   LOOM_C2_DEFER=2, the fault path: its output is not compared (spec 1.6: it renders the second core's items
#           again by design); every queue item rendered once (LOOM_C2_DIMS' items_both 0, items_lost 0) on every
#           fixture, and c2_failed > 0 on the fixtures tests/host/shuffle_defer.txt lists (`fixture host` lines)
#           (DEFER is not run under LOOM_ORDER_DEV: it checks only that each item renders once, which every REFUSE_DEV and
#           SEED_DEV run already checks per seed)
# seeds 1..4 a mode (1..16 with SHUFFLE_FULL=1, which adds the whole demo scores dusk_dub and arcade, made then by
# tools/demo_scores.py), each in the plain host and the Bluetooth one (FM1B_BT_AUDIO_SIM=1:
# build/app/host-bt/reson8_host, built by run_tests.sh's host-build step, never here; missing or older than an app
# source, the test fails). Every run with LOOM_LOAD=0 and LOOM_WORK=1: the host's clock reaches no sample
# (tools/mix_dumps.sh says why both), so the two load decisions are held and a difference is placement's.
# The fixtures: tests/host/shuffle_voices.xy (its `cores CORES` line set a run), tests/scenarios/short_stretch.xy,
# mst_events.xy, send_moves.xy, kit_split.xy, steal_cross.xy, nan_on_c2.xy, dg_order.xy, chain_race.xy and gate_cores.xy
# (the gate and jet: the song's place a slot reads on either core, render_sub's efx_song_set before the second core is
# handed the stretch -- spec 2026-12-16 1.3; its held chord on T4 the track the cores share), the demo scores
# with SHUFFLE_FULL=1 (the scenarios and the scores take a `cores` line written ahead of them; one of their own fails the
# test).
# The voice level (data-centric render step 5, spec 1.5): a track's voices are queue items, so the track at the cores'
# meeting point is rendered by both and joined after the wait. SEED prints each fixture's shared_trk at every seed
# (LOOM_C2_DIMS: the stretches a track both cores rendered), and the fixtures in SHARED below must share at some seed.
# steal_cross (a steal across tracks while the old track is shared: Review Focus 3, LOOM_C2_DIMS' steal_shared > 0 at
# some seed -- the stretches a voice faded out of the track both cores rendered) and nan_on_c2 (a voice made
# non-finite inside a shared track: Review Focus 2; its own expects, heals 1, hold every run) run seeds 1..8 (1..16 with
# SHUFFLE_FULL=1), and some SEED seed of nan_on_c2 must have rendered the poisoned voice on the second core inside the
# track both cores rendered that stretch (LOOM_C2_DIMS' poison_core 1, poison_shared 1). chain_race (the second core's
# chained job read in the window between the first core's look and its clear, with Bluetooth: spec 4.5b 2) runs seeds
# 1..8 (1..16 with SHUFFLE_FULL=1) too, and some SEED seed on the Bluetooth host must show a stretch whose chained job the
# first core found only after its wait (LOOM_C2_DIMS' chain_late > 0): the window placed, the returns kept.
# tests/host/vq_voices_test.sh is the voice level's own test (each track alone,
# backwards, a failing second core holding a shared part).
# Today's differences are tests/host/shuffle_expect.txt's `fixture mode host task` lines (host plain or bt), each a
# combination where some seed differs, tagged with the plan's task that clears it (the last, where several causes
# meet); each task removes its lines. A difference not listed fails the test, and so does a listed one no seed shows.
# The USB tap (data-centric render spec 4.7 item 7, plan Task 17): kit_split and dg_order record the USB audio input's
# track channels (their scores' `usbwav tap.wav` / `usbwavstop`, base/host/plat_host.c: the master on 1 and 2, the
# app's own after them), and every run's tap is compared byte for byte with the one-core run's -- the mix dump holds no
# tap. The comparison is `cmp` of the WAVs whole (a 6.6 MB file, about 5 ms): every run's mix is already compared with a
# reference's -- its own spread's, in `same` below -- and the tap fixtures also assert that the two-core reference's mix
# is the one-core run's, so the master's two channels are equal by that chain and the whole file's difference is the
# tap's. The reference's track 1 channel is held to carry the kit before any compare (tap_signal): two silent
# recordings would compare equal. TAPS' fixtures also assert the wait as a dimension, inside one run: LOOM_C2_DIMS' kpost2 (engine.c ws_kpost2,
# the shared kit's post on the second core, dg_post) and kpost0 (the first core's own, after the wait) both above 0 at
# some SEED run -- some stretches the second core reached the post, some it did not. The reference run's kpost2 is 0 by
# construction: its second core's job runs inline in the prep, before the drums (ws_d0done and ws_dgdone down), so
# kit_post2 never returns 1 there and the first core posts, after the wait (kpost0 every such stretch). kit_split's
# second core takes no synth voice, so its kit post zeroes its own tap store first (engine.c dg_post); dg_order's has
# the drums group's tracks in perc_*/dsn* before it (ws_dgdone).
# SHUFFLE_DIMS=1 prints each run's LOOM_C2_DIMS line.
# Each fixture's runs on a host are one job (the script again, `--pair FIXTURE HOST`), SHUFFLE_JOBS of them side by
# side (default every core); the jobs' outputs are printed after, in the fixtures' order.
set -eu
cd "$(dirname "$0")/../.."
SELF=$(pwd)/tests/host/shuffle_test.sh
MAIN=1; [ "${1:-}" = --pair ] && MAIN=0   # (--pair FIXTURE HOST: one job of the run below)
HP=build/app/host/reson8_host
HB=build/app/host-bt/reson8_host
if [ "$MAIN" = 1 ]; then
    for h in "$HP" "$HB"; do
        if [ ! -x "$h" ]; then
            echo "  FAIL no host ($h): make host, and FM1B_BT_AUDIO_SIM=1 make host for the Bluetooth one"; exit 1
        fi
    done
    if [ -n "$(find app \( -name '*.c' -o -name '*.h' \) -newer "$HB" -print | head -1)" ]; then
        echo "  FAIL stale Bluetooth host ($HB is older than an app source): FM1B_BT_AUDIO_SIM=1 make host"; exit 1
    fi
fi
EXP=tests/host/shuffle_expect.txt
DEF=tests/host/shuffle_defer.txt
D=build/host/shuffle
if [ "$MAIN" = 1 ]; then rm -rf "$D" && mkdir -p "$D"; fi
SEEDS="1 2 3 4"
FX="tests/host/shuffle_voices.xy tests/scenarios/short_stretch.xy tests/scenarios/mst_events.xy
    tests/scenarios/send_moves.xy tests/scenarios/kit_split.xy tests/scenarios/steal_cross.xy
    tests/scenarios/nan_on_c2.xy tests/scenarios/dg_order.xy tests/scenarios/chain_race.xy
    tests/scenarios/gate_cores.xy"
DEMOS=""                                       # (the demo scores: SHUFFLE_FULL's, made below)
SHARED="shuffle_voices short_stretch mst_events send_moves steal_cross nan_on_c2 dg_order gate_cores dusk_dub arcade"   # (every fixture
                                                # with a multi-voice track: some seed must share; kit_split and
                                                # chain_race have none: kits alone)
TAPS="kit_split dg_order"                      # (the fixtures recording the USB tap: the scores' usbwav lines)
SEEDS8="1 2 3 4 5 6 7 8"                        # (steal_cross's, nan_on_c2's and chain_race's seeds)
if [ "${SHUFFLE_FULL:-0}" = 1 ]; then
    SEEDS="1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16"
    SEEDS8=$SEEDS
    if [ "$MAIN" = 1 ]; then
        DEMOS=$("${PYTHON:-python3}" tools/demo_scores.py dusk_dub arcade) || { echo "  FAIL the demo scores"; exit 1; }
        FX="$FX $DEMOS"
    fi
fi
bad=0
for l in "$EXP" "$DEF"; do
    [ -f "$l" ] || { echo "  FAIL no $l (an empty file says no differences / no failures wanted)"; exit 1; }
done
# the expectation lines, checked: four words, a known mode and host, a task number
if [ -f "$EXP" ] && grep -v '^#' "$EXP" | grep -v '^[[:space:]]*$' |
        grep -qvE '^[a-z0-9_]+ (REFUSE|SEED)(_DEV)? (plain|bt) [0-9]+$'; then
    echo "  FAIL $EXP: a line not \`fixture REFUSE|SEED|REFUSE_DEV|SEED_DEV plain|bt task\`:"
    grep -v '^#' "$EXP" | grep -v '^[[:space:]]*$' | grep -vE '^[a-z0-9_]+ (REFUSE|SEED)(_DEV)? (plain|bt) [0-9]+$' | sed 's/^/       /'
    exit 1
fi
dup=$(grep -v '^#' "$EXP" | awk 'NF { print $1, $2, $3 }' | sort | uniq -d)
if [ -n "$dup" ]; then
    echo "  FAIL $EXP: a combination listed twice:"; printf '%s\n' "$dup" | sed 's/^/       /'; exit 1
fi
dup=$(grep -v '^#' "$DEF" | awk 'NF { print $1, $2 }' | sort | uniq -d)
if [ -n "$dup" ]; then
    echo "  FAIL $DEF: a line listed twice:"; printf '%s\n' "$dup" | sed 's/^/       /'; exit 1
fi
expected() {   # FIXTURE MODE HOST: the line's task, or nothing
    awk -v f="$1" -v m="$2" -v h="$3" '$1 == f && $2 == m && $3 == h { print $4 }' "$EXP" | head -1
}
defer_wants() {   # FIXTURE HOST: listed in shuffle_defer.txt
    grep -v '^#' "$DEF" | awk -v f="$1" -v h="$2" '$1 == f && $2 == h { x = 1 } END { exit !x }'
}
one() {   # HOST SCRIPT DIR [VAR=VALUE]: one run, its dump DIR/mix.f32 (+ .idx), its counters' line DIR/dims
    h=$1 sc=$2 o=$3
    shift 3
    mkdir -p "$o"
    if ! env LOOM_LOAD=0 LOOM_WORK=1 LOOM_C2_DIMS=1 LOOM_MIX_DUMP="$o/mix.f32" "$@" "$h" "$sc" "$o" > "$o/log.txt" 2>&1; then
        echo "  FAIL $o: the run failed ($o/log.txt)"; tail -5 "$o/log.txt" | sed 's/^/       /'; return 1
    fi
    grep '^LOOM_C2_DIMS ' "$o/log.txt" > "$o/dims" || { echo "  FAIL $o: no LOOM_C2_DIMS line"; return 1; }
    [ -s "$o/mix.f32" ] && [ -s "$o/mix.f32.idx" ] || { echo "  FAIL $o: no mix dump"; return 1; }
    [ "${SHUFFLE_DIMS:-0}" = 1 ] && echo "       $o: $(cat "$o/dims")"
    return 0
}
same() { cmp -s "$1/mix.f32" "$2/mix.f32" && cmp -s "$1/mix.f32.idx" "$2/mix.f32.idx"; }
tap_signal() {   # FILE: its track 1 channel holds something -- the tap's samples are ten 16-bit channels a frame, the master
                 # on the first two and track 1 on the third from byte 44 (app/engine.c tap_set: channels 3..10 are tracks
                 # 1..8). A recording that took nothing would compare equal to any other, so the reference is held to
                 # carry the kit before the compare means anything
    od -An -v -t d2 -j 44 "$1" 2>/dev/null |
        awk '{ for (i = 1; i <= NF; i++) if (k++ % 10 == 2 && $i != 0) { f = 1; exit } } END { exit !f }'
}
tap_want() {   # FIXTURE: its score records the USB tap
    case " $TAPS " in *" $1 "*) return 0 ;; esac
    return 1
}
taps() {   # DIR_A DIR_B: their recorded USB taps, byte for byte -- the whole WAV, the master's two channels included:
           # one `cmp` of a 6.6 MB file a run, a few ms. It is the tap's own compare because the master's equality is
           # already held by the mix compared with the same reference (`same`), and the reference's by the one above it
    [ -s "$1/tap.wav" ] && [ -s "$2/tap.wav" ] && tap_signal "$1/tap.wav" && cmp -s "$1/tap.wav" "$2/tap.wav"
}
pair() {   # FIXTURE HOST: the fixture's runs on one host and their checks (the --pair mode: each pair a job of its
           # own, side by side), its output the caller's to print; R.runs the runs it made, its status the verdict
    n=$1 hn=$2 runs=0 bad=0
    h=$HP; [ $hn = bt ] && h=$HB
    R=$D/$n/$hn
    one "$h" "$D/$n/c1/$n.xy" "$R/ref" || return 1
    one "$h" "$D/$n/c0/$n.xy" "$R/one" || return 1
    runs=$((runs + 2))
    if tap_want "$n"; then   # the stream's tap and the one core's the same, its mix too (the whole file's compare)
        if ! same "$R/one" "$R/ref"; then
            echo "  FAIL $n $hn: the two-core reference's mix is not the one-core run's ($R/ref)"; bad=1
        elif taps "$R/one" "$R/ref"; then
            echo "  ok   $n $hn: the USB tap as the one-core run, byte for byte"
        else
            echo "  FAIL $n $hn: the USB tap differs from the one-core run ($R)"; bad=1
        fi
    fi
    fs=$SEEDS
    case $n in steal_cross|nan_on_c2|chain_race) fs=$SEEDS8 ;; esac
    # (chain_race, kits alone, has order_dev equal to the host's order, so its SEED_DEV runs repeat SEED's; kept, a
    # run costs little and the loop stays one list for every fixture)
    for m in REFUSE SEED REFUSE_DEV SEED_DEV; do   # (_DEV: the device's order, against the unswitched reference)
        mm=${m%_DEV}
        ref=$R/ref; [ $mm = SEED ] && ref=$R/one
        diff=""
        for s in $fs; do
            if [ $m = $mm ]; then one "$h" "$D/$n/c1/$n.xy" "$R/$m/$s" "LOOM_C2_$mm=$s" || { bad=1; continue; }
            else one "$h" "$D/$n/c1/$n.xy" "$R/$m/$s" "LOOM_C2_$mm=$s" LOOM_ORDER_DEV=1 || { bad=1; continue; }; fi
            runs=$((runs + 1))
            same "$ref" "$R/$m/$s" || diff="$diff $s"
            if ! grep -q ' items_both 0 items_lost 0$' "$R/$m/$s/dims"; then
                echo "  FAIL $n $m $hn seed $s: an item rendered twice or by neither core ($(sed 's/.* items_both/items_both/' "$R/$m/$s/dims"))"
                bad=1
            fi
            if tap_want "$n"; then
                if ! taps "$R/one" "$R/$m/$s"; then
                    echo "  FAIL $n $m $hn seed $s: the USB tap differs from the one-core run ($R/$m/$s)"
                    bad=1
                fi
                rm -f "$R/$m/$s/tap.wav"      # (compared: the mix dump, its index and the log stay, the 6.6 MB WAV not)
            fi
        done
        t=$(expected "$n" $m $hn)
        if [ -z "$diff" ] && [ -z "$t" ]; then
            echo "  ok   $n $m $hn: the same mix dump as $(basename "$ref") at every seed, byte for byte"
        elif [ -n "$diff" ] && [ -n "$t" ]; then
            echo "  ok   $n $m $hn: differs at seeds$diff (expected: task $t clears it)"
        elif [ -n "$diff" ]; then
            echo "  FAIL $n $m $hn: differs from $(basename "$ref") at seeds$diff ($R), not in $EXP"; bad=1
        else
            echo "  FAIL $n $m $hn: the same as $(basename "$ref") at every seed, but $EXP expects a difference" \
                 "(task $t): remove its line"; bad=1
        fi
    done
    for m in SEED SEED_DEV; do   # (the voice level, the steal and the poisoned voice: in the device's order too)
        # the voice level: the stretches a track both cores rendered, each SEED seed; where wanted, some seed shares
        sh=$(for s in $fs; do sed -n 's/.* shared_trk \([0-9]*\) .*/\1/p' "$R/$m/$s/dims" 2>/dev/null; done | tr '\n' ' ')
        case " $SHARED " in
            *" $n "*)
                if printf '%s\n' $sh | grep -q '^[1-9]'; then echo "  ok   $n $m $hn: a track shared by both cores (shared_trk: $sh)"
                else echo "  FAIL $n $m $hn: no seed shared a track (shared_trk: $sh)"; bad=1; fi ;;
            *) echo "       $n $m $hn: shared_trk $sh" ;;
        esac
        if [ "$n" = steal_cross ]; then   # a steal's fade out of the track both cores shared, at some seed (Focus 3)
            ss=$(for s in $fs; do sed -n 's/.* steal_shared \([0-9]*\) .*/\1/p' "$R/$m/$s/dims" 2>/dev/null; done | tr '\n' ' ')
            if printf '%s\n' $ss | grep -q '^[1-9]'; then
                echo "  ok   $n $m $hn: a steal's fade left the track both cores shared at some seed (steal_shared: $ss)"
            else echo "  FAIL $n $m $hn: no steal's fade left a shared track (steal_shared: $ss)"; bad=1; fi
        fi
        if [ "$n" = chain_race ] && [ $hn = bt ]; then   # the chained job found after the wait, at some seed (4.5b 2)
            cl=$(for s in $fs; do sed -n 's/.* chain_late \([0-9]*\) .*/\1/p' "$R/$m/$s/dims" 2>/dev/null; done | tr '\n' ' ')
            if printf '%s\n' $cl | grep -q '^[1-9]'; then
                echo "  ok   $n $m $hn: the second core's chained job found after the wait at some seed (chain_late: $cl)"
            else echo "  FAIL $n $m $hn: no stretch's chained job found after the wait (chain_late: $cl)"; bad=1; fi
        fi
        if [ "$n" = nan_on_c2 ]; then   # the poisoned voice on the second core inside a shared track at some seed
            pc=$(for s in $fs; do sed -n 's/.* poison_core \([0-9-]*\) poison_shared \([0-9]*\) .*/\1\/\2/p' "$R/$m/$s/dims" 2>/dev/null; done | tr '\n' ' ')
            if printf '%s\n' $pc | grep -q '^1/1$'; then
                echo "  ok   $n $m $hn: the poisoned voice on the second core inside a shared track at some seed (core/shared: $pc)"
            else echo "  FAIL $n $m $hn: the poisoned voice never on the second core inside a shared track (core/shared: $pc)"; bad=1; fi
        fi
    done
    if tap_want "$n"; then   # the wait as a dimension, inside one run: some stretches the second core reached the
                             # shared kit's post, some it did not and the first posted it (kpost2, kpost0)
        kp=$(for s in $fs; do sed -n "s/.* kpost2 \([0-9]*\) kpost0 \([0-9]*\) .*/\1\/\2/p" "$R/SEED/$s/dims" 2>/dev/null; done | tr '\n' ' ')
        if printf '%s\n' $kp | grep -q '^[1-9][0-9]*/[1-9][0-9]*$'; then
            echo "  ok   $n $hn: the shared kit posted on the second core and after the wait at one seed (kpost2/kpost0: $kp)"
        else
            echo "  FAIL $n $hn: kpost2/kpost0 $kp: no seed had both the second core's post and the first core's"; bad=1
        fi
        k0=$(sed -n 's/.* kpost0 \([0-9]*\) .*/\1/p' "$R/ref/dims" 2>/dev/null)
        if [ "${k0:-0}" -gt 0 ]; then
            echo "  ok   $n $hn: the reference run's second core inline, the first core posted the shared kit (kpost0: $k0)"
        else
            echo "  FAIL $n $hn: the reference run posted the shared kit on neither core (kpost0 ${k0:-?})"; bad=1
        fi
    fi
    # the fault path: every item once; the failures where Step 2 saw them; and, kit_split's alone, the sums the
    # replay leaves (its second core holds no synth voice and ws_bus2 is set, so the replay renders nothing and a
    # shared kit posted twice, or not at all, would show in the mix -- the tap is the accepted whole-run loss)
    if one "$h" "$D/$n/c1/$n.xy" "$R/DEFER" LOOM_C2_DEFER=2; then
        runs=$((runs + 1))
        l=$(cat "$R/DEFER/dims")
        nf=$(printf '%s\n' "$l" | sed -n 's/.* c2_failed \([0-9]*\) .*/\1/p')
        if ! printf '%s\n' "$l" | grep -q ' items_both 0 items_lost 0$'; then
            echo "  FAIL $n DEFER $hn: an item rendered twice or by neither core ($(printf '%s' "$l" | sed 's/.* items_both/items_both/'))"
            bad=1
        elif defer_wants "$n" $hn && [ "${nf:-0}" -eq 0 ]; then
            echo "  FAIL $n DEFER $hn: no second-core job failed (c2_failed 0), and $DEF wants some"; bad=1
        elif [ "$n" = kit_split ] && ! same "$R/ref" "$R/DEFER"; then
            echo "  FAIL $n DEFER $hn: the replay's mix is not the reference's -- a kit posted twice, or not at all" \
                 "($(cat "$R/DEFER/dims"))"; bad=1
        else
            echo "  ok   $n DEFER $hn: every item rendered once, c2_failed ${nf:-?}$(defer_wants "$n" $hn && echo ' (> 0 wanted)' || true)$([ "$n" = kit_split ] && echo ', the mix as the reference')"
        fi
    else
        bad=1
    fi
    if tap_want "$n"; then   # (every run compared: the two the others were measured against go too)
        rm -f "$R/ref/tap.wav" "$R/one/tap.wav" "$R/DEFER/tap.wav"
    fi
    echo "$runs" > "$R.runs"
    return $bad
}
if [ "$MAIN" = 0 ]; then
    pair "$2" "$3"
    exit 0
fi
runs=0 pairs=""
for f in $FX; do
    n=${f##*/}; n=${n%.xy}
    if [ ! -f "$f" ]; then
        echo "  skip $n (no $f yet)"; continue
    fi
    for c in 0 1; do   # the score with its cores line: one core (SEED's reference), two (every other run)
        mkdir -p "$D/$n/c$c"
        if grep -q '^cores CORES$' "$f"; then
            sed "s/^cores CORES$/cores $c/" "$f" > "$D/$n/c$c/$n.xy"
        elif grep -q '^cores ' "$f"; then
            echo "  FAIL $f has a cores line of its own: the test writes it"; bad=1; continue 2
        else
            { echo "cores $c"; cat "$f"; } > "$D/$n/c$c/$n.xy"
        fi
    done
    pairs="$pairs $n plain $n bt"
done
# the pairs side by side (SHUFFLE_JOBS at a time, default every core: the runs are independent, each in its own
# directory), then their outputs in the fixtures' order
J=${SHUFFLE_JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)}
if [ -n "$pairs" ]; then
    printf '%s %s\n' $pairs | xargs -P "$J" -n 2 sh -c \
        'sh "$0" --pair "$2" "$3" > "$1/$2/$3.out" 2>&1 || : > "$1/$2/$3.failed"' "$SELF" "$D"
fi
set -- $pairs
while [ $# -ge 2 ]; do
    cat "$D/$1/$2.out"
    [ -f "$D/$1/$2.failed" ] && bad=1
    runs=$((runs + $(cat "$D/$1/$2.runs" 2>/dev/null || echo 0)))
    shift 2
done
# a line naming none of the test's fixtures is a typo, not a pass (a demo score's lines are read with SHUFFLE_FULL=1)
known=" "
for f in $FX dusk_dub arcade; do n=${f##*/}; known="$known${n%.xy} "; done   # (the demos' names, made or not)
for l in "$EXP" "$DEF"; do
    for f in $(grep -v '^#' "$l" | awk 'NF { print $1 }' | sort -u); do
        case "$known" in
            *" $f "*) ;;
            *) echo "  FAIL $l: \"$f\" is none of the test's fixtures"; bad=1 ;;
        esac
    done
done
echo "       $runs runs"
exit $bad
