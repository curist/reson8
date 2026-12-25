#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The shuffle test's voice level (the data-centric render spec 1.5, 4 step 5; the gate spike's test, spike-vq 7f52b6fb):
# the queue's items are voices, a track's together, the two cores taking from the two ends (claims by track while the
# ends are apart, by voice near them); a track wholly on one core is posted by that core when it takes the track's
# innermost voice, and the one track at the meeting point is rendered by both -- each core's part in its own integer
# pair -- and posted on the first core after the wait (synth_join_begin, the voices both gave back, synth_join_post).
# tests/host/shuffle_voices.xy one track a run, its notes alone and soloed (LOOM_SOLO: eight tracks, an engine or voice
# path each, chords of four ringing into the next, four to seven voices), so the queue is that track's voices and the
# meeting point falls inside it; its float mix dump (LOOM_MIX_DUMP) against one core's, byte for byte:
#   two cores, the second's job inline (it takes the whole queue);
#   LOOM_C2_SEED=1..8: the second core a thread interleaved with the first by a seeded coin, so the meeting point falls
#     inside the track at some seeds (it was the spike's LOOM_VQ_KICK, a hand-placed kick: the seed places it now);
#   LOOM_VREV=1 (a track's voices listed the other way, ascending: app/dsp/synth.c synth_order), one core, seeds 1..4;
# and some seed shared the track (LOOM_C2_DIMS' shared_trk: the stretches a track both cores rendered).
# Then the fault path with a track shared: tests/scenarios/nan_on_c2.xy (T2's eight voices, beside the shared
# kit) with LOOM_C2_SEED=1..8 and LOOM_C2_DEFER=2 (a voices' job that posted the shared kit reported failed at
# its wait, app/host.c): each run to its end, every queue item rendered once (items_both 0, items_lost 0), and some
# failed job held a shared track's part in its pair, replayed on the first core (failed_shared > 0). Its mix is not
# compared: the fault path renders the second core's items again by design (spec 1.6).
# Every run with LOOM_LOAD=0 and LOOM_WORK=1 (tools/mix_dumps.sh says why both). Needs the host simulator (make host).
set -eu
cd "$(dirname "$0")/../.."
H=build/app/host/reson8_host
D=build/host/vq_voices
[ -x "$H" ] || { echo "  FAIL no host ($H): make host"; exit 1; }
rm -rf "$D" && mkdir -p "$D"
bad=0
one() {   # SCRIPT DIR [VAR=VALUE ...]: one run, its dump DIR/mix.f32 (+ .idx), its counters' line DIR/dims
    sc=$1 o=$2
    shift 2
    mkdir -p "$o"
    if ! env LOOM_LOAD=0 LOOM_WORK=1 LOOM_C2_DIMS=1 LOOM_MIX_DUMP="$o/mix.f32" "$@" "$H" "$sc" "$o" > "$o/log.txt" 2>&1; then
        echo "  FAIL $o: the run failed ($o/log.txt)"; tail -5 "$o/log.txt" | sed 's/^/       /'; return 1
    fi
    grep '^LOOM_C2_DIMS ' "$o/log.txt" > "$o/dims" || { echo "  FAIL $o: no LOOM_C2_DIMS line"; return 1; }
    [ -s "$o/mix.f32" ] || { echo "  FAIL $o: no mix dump"; return 1; }
}
dim() { v=$(sed -n "s/.* $1 \([0-9-]*\).*/\1/p" "$2/dims"); echo "${v:-0}"; }   # (absent: 0)
same() { cmp -s "$1/mix.f32" "$2/mix.f32" && cmp -s "$1/mix.f32.idx" "$2/mix.f32.idx"; }
for t in 1 2 3 4 5 6 7 8; do
    T=$D/T$t
    mkdir -p "$T"
    for c in 0 1; do
        mkdir -p "$T/c$c" && sed "s/^cores CORES$/cores $c/" tests/host/shuffle_voices.xy |
            grep -v "^notes [^$t] " > "$T/c$c/run.xy"   # (track t's notes alone: the queue its voices)
    done
    one "$T/c0/run.xy" "$T/one" LOOM_SOLO=$t || { bad=1; continue; }
    runs="two:$T/c1/run.xy:"
    for s in 1 2 3 4 5 6 7 8; do runs="$runs seed$s:$T/c1/run.xy:LOOM_C2_SEED=$s"; done
    runs="$runs vrev:$T/c0/run.xy:"
    for s in 1 2 3 4; do runs="$runs vrev$s:$T/c1/run.xy:LOOM_C2_SEED=$s"; done
    diff="" sh=""
    for r in $runs; do
        name=${r%%:*}; rest=${r#*:}; sc=${rest%%:*}; ev=${rest#*:}
        vr=0; case $name in vrev*) vr=1 ;; esac
        if [ -n "$ev" ]; then one "$sc" "$T/$name" LOOM_SOLO=$t LOOM_VREV=$vr "$ev" || { bad=1; continue; }
        else one "$sc" "$T/$name" LOOM_SOLO=$t LOOM_VREV=$vr || { bad=1; continue; }; fi
        same "$T/one" "$T/$name" || diff="$diff $name"
        sh="$sh $(dim shared_trk "$T/$name")"
        if ! grep -q ' items_both 0 items_lost 0$' "$T/$name/dims"; then
            echo "  FAIL T$t $name: an item rendered twice or by neither core"; bad=1
        fi
    done
    if [ -z "$diff" ]; then echo "  ok   T$t: every run the one core's mix dump, byte for byte (shared:$sh)"
    else echo "  FAIL T$t: differs from one core at$diff ($T)"; bad=1; fi
    if printf '%s\n' $sh | grep -qv '^0$'; then echo "  ok   T$t: a track shared by both cores at some run"
    else echo "  FAIL T$t: no run shared a track (shared_trk 0 at every seed)"; bad=1; fi
done
# the fault path with a track shared: the failed job's takes replayed on the first core, its pair dropped first
F=$D/fault
fs=0 ff=0
for s in 1 2 3 4 5 6 7 8; do
    one tests/scenarios/nan_on_c2.xy "$F/$s" LOOM_C2_SEED=$s LOOM_C2_DEFER=2 || { bad=1; continue; }
    if ! grep -q ' items_both 0 items_lost 0$' "$F/$s/dims"; then
        echo "  FAIL nan_on_c2 fault seed $s: an item rendered twice or by neither core ($(sed 's/.* items_both/items_both/' "$F/$s/dims"))"
        bad=1
    fi
    ff=$((ff + $(dim c2_failed "$F/$s"))); fs=$((fs + $(dim failed_shared "$F/$s")))
done
if [ "$ff" -gt 0 ] && [ "$fs" -gt 0 ]; then
    echo "  ok   nan_on_c2, a failing second core: every item rendered once; $ff jobs failed, $fs holding a shared track's part"
else echo "  FAIL nan_on_c2, a failing second core: $ff jobs failed, $fs holding a shared track's part (both > 0 wanted)"; bad=1; fi
exit $bad
