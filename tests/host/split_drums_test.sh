#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The drums shared between the cores (app/engine.c, rated-320 2026-11-04) against one core, in the host simulator:
# tests/host/split_drums.xy (a busy beat on analytic and x models) with one core and with two, T1 alone sounding
# (LOOM_SOLO=1: the synth voices' sum takes the cores' order, the kit's must not): the same WAV, byte for byte (each
# drum voice the second core takes adds into its own buffer, which starts at zero, in the same order), and the second
# core did take drum voices. T1's kit holds a drive and a phaser, and its score's gaps are longer than the kit's 0.1 s
# hold, so the hold arms, runs out and stops inside the run. A third run is the second core's job held to its wait
# (LOOM_C2_DEFER=1, app/host.c: a legal schedule of the same code, which the inline run never takes): the same WAV,
# and the shared kit's post took the second core's branch (ws_bus2) in some stretches -- the frame-for-frame check of
# the kit's hold (it is armed, never read from the voices the other core is clearing) and of its slots on that core.
# A fourth run fails each such job at its wait (LOOM_C2_DEFER=2, as a fault after the post would): the first core's
# fault path re-renders what the second took, its synth voices (unheard: LOOM_SOLO) but never the kit's voices, which
# that post has already summed and run through the slots -- the kit the same, byte for byte. Above the shared kit's
# items the synth items come out of the order turned, always (the dearest at the first core's end: app/dsp/synth.c
# synth_order, its own test synth_test's order_emitted_turned), and the runs above are the same with it. A short
# stretch (n < KIT_SHARE_N) shares no kit, the second core free or not (the data-centric render spec 1.3: share from
# the stretch's frames alone): it renders whole on core 1, as many stretches in every run.
# Needs the host simulator (make host).
set -eu
cd "$(dirname "$0")/../.."
H=build/app/host/reson8_host
D=build/host/split_drums
rm -rf "$D" && mkdir -p "$D/1" "$D/2" "$D/3" "$D/4"
for c in 1 2 3 4; do
    sed "s/^cores CORES$/cores $((c == 1 ? 0 : 1))/" tests/host/split_drums.xy > "$D/$c/run.xy"
    LOOM_C2_DEFER=$((c == 3 ? 1 : c == 4 ? 2 : 0)) LOOM_LOAD=0 LOOM_SOLO=1 "$H" "$D/$c/run.xy" "$D/$c" > "$D/$c/log.txt" 2>&1 ||
        { tail -5 "$D/$c/log.txt"; exit 1; }
done
bad=0
n1=$(sed -n 's/^split: core 1 rendered \([0-9]*\) drum voices.*/\1/p' "$D/1/log.txt")
n2=$(sed -n 's/^split: core 1 rendered \([0-9]*\) drum voices.*/\1/p' "$D/2/log.txt")
if [ "${n1:-x}" = 0 ] && [ "${n2:-0}" -gt 0 ]; then echo "  ok   the second core took drum voices ($n2 voice-stretches; one core: 0)"
else echo "  FAIL the second core's drum voices: one core ${n1:-none}, two ${n2:-none}"; bad=1; fi
if [ -s "$D/1/split_drums.wav" ] && cmp -s "$D/1/split_drums.wav" "$D/2/split_drums.wav"; then
    echo "  ok   the same sound with one core and two, byte for byte ($(wc -c < "$D/2/split_drums.wav" | tr -d ' ') B)"
else echo "  FAIL the sound differs with two cores (or none: $D/1, $D/2)"; bad=1; fi
if [ -s "$D/1/split_drums.wav" ] && cmp -s "$D/1/split_drums.wav" "$D/3/split_drums.wav"; then
    echo "  ok   the same sound with the second core's job held to its wait, byte for byte"
else echo "  FAIL the sound differs with the second core deferred ($D/1, $D/3)"; bad=1; fi
b3=$(sed -n 's/^split: .* the shared kit.s post on it \([0-9]*\) stretches.*/\1/p' "$D/3/log.txt")
b2=$(sed -n 's/^split: .* the shared kit.s post on it \([0-9]*\) stretches.*/\1/p' "$D/2/log.txt")
if [ "${b3:-0}" -gt 0 ] && [ "${b2:-x}" = 0 ]; then
    echo "  ok   the deferred second core took the shared kit's post ($b3 stretches; inline: 0)"
else echo "  FAIL the shared kit's post on the second core: deferred ${b3:-none}, inline ${b2:-none}"; bad=1; fi
b4=$(sed -n 's/^split: .* the shared kit.s post on it \([0-9]*\) stretches.*/\1/p' "$D/4/log.txt")
if [ "${b4:-0}" -gt 0 ] && [ -s "$D/1/split_drums.wav" ] && cmp -s "$D/1/split_drums.wav" "$D/4/split_drums.wav"; then
    echo "  ok   a second core failing after the kit's post: the same sound, byte for byte ($b4 failed stretches)"
else echo "  FAIL a second core failing after the kit's post (${b4:-none} stretches): $D/1, $D/4"; bad=1; fi
w1=$(sed -n 's/^split: .* no kit shared short \([0-9]*\)$/\1/p' "$D/1/log.txt")
w2=$(sed -n 's/^split: .* no kit shared short \([0-9]*\)$/\1/p' "$D/2/log.txt")
w3=$(sed -n 's/^split: .* no kit shared short \([0-9]*\)$/\1/p' "$D/3/log.txt")
if [ "${w2:-0}" -gt 0 ] && [ "${w1:-x}" = "$w2" ] && [ "${w3:-x}" = "$w2" ]; then   # (inline: the second core free)
    echo "  ok   a short stretch shares no kit, the second core free or not, the sound the same ($w2 stretches: one core, inline, deferred)"
else echo "  FAIL no kit shared in a short stretch: one core ${w1:-none}, inline ${w2:-none}, deferred ${w3:-none}"; bad=1; fi
exit $bad
