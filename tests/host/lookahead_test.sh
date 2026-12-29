#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The look-ahead (engine.c: the sequencer a block ahead of the sound) against the sequencer live, in the host
# simulator: tests/host/lookahead_rec.xy (keys recorded at every offset across the step boundaries, a knob recorded)
# with it off and on, the projects saved: the same bytes; and the MIDI each sends: the same messages at the same
# times, but the transport's stop (FC, and the CC giving a knob back), which the look-ahead sends a block (5.8 ms) later: a stop reaches the
# sequencer after the block it has already made. And the same script without REC: a different project (so the
# recording is there to compare). A third leg, tests/host/lookahead_meter.xy: a pattern switch cued and the meter set to
# 3/4 and back to 4/4 mid-sixteenth while playing (the time signature's UI write), off and on: the same MIDI out and
# project; and with the meter left out, another MIDI out (it is not vacuous). A fourth, tests/scenarios/songplace.xy (its
# expects left out: the values are the look-ahead's): the song's place each stretch (LOOM_SONG_LOG, the gate's and jet's
# feed), off and on, the same floats at the same frames up to its tempo change (tests/host/song_place_cmp.py: a stop a
# block later, REC's first key -- its third transport run -- a block later, as the look-ahead has them; the count-in's
# downbeat inside a block among them). A fifth, tests/scenarios/gate_cores.xy (the gate on a track's and a kit's Insert 2
# and on FX 1, jet synced on Master FX: the place's readers), off and on: the place log the same (song_place_cmp.py),
# and the mix dump (LOOM_MIX_DUMP, LOOM_WORK=1: no host timing reaches a sample) the same bytes up to the tempo change
# -- the first stretch after its "place: " echo, the earlier of the two runs'. A sixth, tests/scenarios/gate_countin.xy
# (a held chord through the gate, REC with a bar's count-in, its downbeat inside a block), off and on: in each run's
# mix dump the gate's step 1 rises within a frame of the downbeat and the step before it is shut
# (tests/host/gate_edge.py), and the place log the same (song_place_cmp.py, the downbeat mid-block among it). Needs
# the host simulator (./build.sh --host).
set -eu
cd "$(dirname "$0")/../.."
H=build/app/host/reson8_host
D=build/host/lookahead
rm -rf "$D" && mkdir -p "$D/off" "$D/on" "$D/norec" "$D/moff" "$D/mon" "$D/mnone" "$D/soff" "$D/son" "$D/goff" "$D/gon" \
    "$D/coff" "$D/con"
for m in off on norec; do
    v=0; [ $m = on ] && v=1
    sed "s|^projsave 1 la_test|projsave 1 la_test\nstoresave $D/$m/store.bin|" tests/host/lookahead_rec.xy > "$D/$m/run.xy"
    [ $m = norec ] && sed -i.bak "s/^press REC$/wait 1/; s/^release REC$/wait 1/" "$D/$m/run.xy"
    LOOM_LOAD=0 LOOM_LOOKAHEAD=$v "$H" "$D/$m/run.xy" "$D/$m" > "$D/$m/log.txt" 2>&1 || { tail -5 "$D/$m/log.txt"; exit 1; }
done
for m in moff mon mnone; do
    v=0; [ $m = mon ] && v=1
    sed "s|^projsave 1 la_test|projsave 1 la_test\nstoresave $D/$m/store.bin|" tests/host/lookahead_meter.xy > "$D/$m/run.xy"
    [ $m = mnone ] && sed -i.bak "s|^meter .*|wait 1|" "$D/$m/run.xy"
    LOOM_LOAD=0 LOOM_LOOKAHEAD=$v "$H" "$D/$m/run.xy" "$D/$m" > "$D/$m/log.txt" 2>&1 || { tail -5 "$D/$m/log.txt"; exit 1; }
done
for m in soff son; do
    v=0; [ $m = son ] && v=1
    sed '/^expect song /d' tests/scenarios/songplace.xy > "$D/$m/run.xy"
    LOOM_LOAD=0 LOOM_LOOKAHEAD=$v LOOM_SONG_LOG=1 "$H" "$D/$m/run.xy" "$D/$m" > "$D/$m/log.txt" 2>&1 || { tail -5 "$D/$m/log.txt"; exit 1; }
done
for m in goff gon coff con; do
    v=0; case $m in gon|con) v=1 ;; esac
    sc=tests/scenarios/gate_cores.xy; case $m in c*) sc=tests/scenarios/gate_countin.xy ;; esac
    LOOM_LOAD=0 LOOM_WORK=1 LOOM_LOOKAHEAD=$v LOOM_SONG_LOG=1 LOOM_MIX_DUMP="$D/$m/mix.f32" "$H" \
        "$sc" "$D/$m" > "$D/$m/log.txt" 2>&1 || { tail -5 "$D/$m/log.txt"; exit 1; }
done
bad=0
uv run --no-project python tests/host/song_place_cmp.py "$D/soff/log.txt" "$D/son/log.txt" --late 3 --mid || bad=1
uv run --no-project python tests/host/song_place_cmp.py "$D/goff/log.txt" "$D/gon/log.txt" || bad=1
for m in off on; do   # (the count-in's downbeat through the gate: each run's own sound)
    uv run --no-project python tests/host/gate_edge.py "$D/c$m/log.txt" "$D/c$m/mix.f32" "look-ahead $m" || bad=1
done
uv run --no-project python tests/host/song_place_cmp.py "$D/coff/log.txt" "$D/con/log.txt" --mid || bad=1
# gate_cores' mix up to the tempo change: the frame of the first stretch after the echo, the earlier run's (8 bytes a frame)
f=$(for m in goff gon; do sed -n '/^place: /,$p' "$D/$m/log.txt" | awk '$1 == "song" { print $2; exit }'; done | sort -n | head -1)
if [ -z "$f" ] || [ "$f" -lt 100000 ]; then echo "  FAIL gate_cores: no stretch after its echo (\"$f\")"; bad=1
else
    for m in goff gon; do head -c $((f * 8)) "$D/$m/mix.f32" > "$D/$m/upto.f32"; done
    if [ "$(wc -c < "$D/gon/upto.f32")" -eq $((f * 8)) ] && cmp -s "$D/goff/upto.f32" "$D/gon/upto.f32"; then
        echo "  ok   gate_cores' mix, look-ahead off and on: the same bytes to the tempo change (frame $f)"
    else echo "  FAIL gate_cores' mix differs with the look-ahead before the tempo change (frame $f; $D/goff, $D/gon)"; bad=1; fi
fi
if cmp -s "$D/off/store.bin" "$D/on/store.bin"; then echo "  ok   what was recorded: the same project, byte for byte"
else echo "  FAIL what was recorded differs (the projects: $D/off, $D/on)"; bad=1; fi
if cmp -s "$D/off/store.bin" "$D/norec/store.bin"; then echo "  FAIL nothing was recorded (the same project without REC)"; bad=1
else echo "  ok   ... and it is a recording (without REC: another project)"; fi
# (the stop also gives the MIDI track's E1 back, a final B3 00 00 a block later with the look-ahead, as the FC: only that
# last line of the file is left out of the comparison, and only if it is the one B3 00 00 in the run)
for m in off on; do
    grep -v ": FC " "$D/$m/midi_out.txt" > "$D/$m/midi.txt"
    if [ "$(grep -c ': B3 00 00 ' "$D/$m/midi.txt")" = 1 ] && tail -n 1 "$D/$m/midi.txt" | grep -q ': B3 00 00 '; then
        sed '$d' "$D/$m/midi.txt" > "$D/$m/midi.tmp" && mv "$D/$m/midi.tmp" "$D/$m/midi.txt"
    fi
done
if cmp -s "$D/off/midi.txt" "$D/on/midi.txt"; then echo "  ok   the MIDI out: the same messages at the same times ($(wc -l < "$D/on/midi.txt" | tr -d ' '))"
else echo "  FAIL the MIDI out differs:"; diff "$D/off/midi.txt" "$D/on/midi.txt" | head -8; bad=1; fi
# not vacuous: the MIDI track's (4: status B3) E1 ramp sends its CCs, each run
for m in off on; do
    n=$(grep -c ': B3 ' "$D/$m/midi_out.txt" || true)
    if [ "$n" -gt 10 ]; then echo "  ok   a lock ramp's CCs in the MIDI out, look-ahead $m ($n)"
    else echo "  FAIL the MIDI track's ramp sent $n CCs with the look-ahead $m (more than ten expected)"; bad=1; fi
done
# Euclid's notes in the MIDI out (tests/host/lookahead_rec.xy): the kit's sound 3 (0x90 0x26, KIT_NOTE0 + 2) 4 over its
# 16-step pattern, and the MIDI track's note 62 (0x93 0x3E) one over its 32 with offset 1. The run plays from 384 ms to
# the stop at 2,816 ms: under 20 sixteenths at 120 BPM, so the kit's hits at steps 0, 4, 8, 12 and 16 are 5, and the MIDI
# track's hit at step 2 (506 ms) is 1; both legs must have each count
for m in off on; do
    n1=$(grep -c ': 90 26 64 ' "$D/$m/midi_out.txt" || true)
    n2=$(grep -c ': 93 3E 64 ' "$D/$m/midi_out.txt" || true)
    if [ "$n1" = 5 ] && [ "$n2" = 1 ]; then echo "  ok   Euclid's notes in the MIDI out, look-ahead $m (kit 5, MIDI track 1)"
    else echo "  FAIL Euclid's notes in the MIDI out, look-ahead $m: kit $n1 (want 5), MIDI track $n2 (want 1)"; bad=1; fi
done
# the meter leg: the stop's FC and the last B3 00 00 left out as above
for m in moff mon mnone; do
    grep -v ": FC " "$D/$m/midi_out.txt" > "$D/$m/midi.txt"
    if [ "$(grep -c ': B3 00 00 ' "$D/$m/midi.txt")" = 1 ] && tail -n 1 "$D/$m/midi.txt" | grep -q ': B3 00 00 '; then
        sed '$d' "$D/$m/midi.txt" > "$D/$m/midi.tmp" && mv "$D/$m/midi.tmp" "$D/$m/midi.txt"
    fi
done
if cmp -s "$D/moff/midi.txt" "$D/mon/midi.txt"; then echo "  ok   the meter leg (a cued pattern, 3/4 and 4/4 set mid-sixteenth): the same MIDI out ($(wc -l < "$D/mon/midi.txt" | tr -d ' '))"
else echo "  FAIL the meter leg's MIDI out differs:"; diff "$D/moff/midi.txt" "$D/mon/midi.txt" | head -8; bad=1; fi
if cmp -s "$D/moff/store.bin" "$D/mon/store.bin"; then echo "  ok   the meter leg: the same project, byte for byte"
else echo "  FAIL the meter leg's projects differ ($D/moff, $D/mon)"; bad=1; fi
if cmp -s "$D/mon/midi.txt" "$D/mnone/midi.txt"; then echo "  FAIL the meter leg's meter changed nothing (the same MIDI out without it)"; bad=1
else echo "  ok   ... and the meter is heard (without it: another MIDI out)"; fi
echo "       the stop: $(grep ': FC ' "$D/off/midi_out.txt" | cut -d: -f1) live, $(grep ': FC ' "$D/on/midi_out.txt" | cut -d: -f1) ahead"
exit $bad
