#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Bastion. An orchestral march in D minor, 120 BPM. Three attacks divide a bar into 3+3+2 eighths.
The harp plays the call alone before the trumpet takes it. In bars 25–56 every kick in the
three-hit signal starts notes on all seven pitched tracks. The second signal changes the accents.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from bands.prism import orchestra
from songkit import Master, Song, drums, held, lane, midi, mod_pat, notes, picking, voicings

song = Song("bastion", "Bastion / Prism", 120, "bastion", "strings", source=__file__,
            master=Master(eq=(72, 61, 65), comp=33, level=103))
kit, bass, cello, piano, brass, harp, horn, violins = orchestra(song)

ROOTS = ("D2", "A#1", "G1", "A1")
LOW = voicings("D3 A3 | F3 A#3 | D3 G3 | E3 A3")
KEYS = voicings("F3 A3 D4 E4 | F3 A3 A#3 D4 | G3 A#3 D4 F4 | E3 A3 C#4 E4")
HIGH = voicings("F4 A4 D5 | D4 F4 A4 | D4 G4 A#4 | C#4 E4 A4")
CALL = voicings("D4 A4 F4 | D4 F4 A4 | G4 D5 A#4 | A4 E4 C#4")
REPLY = voicings("A4 F4 E4 | F4 A4 D5 | A#4 G4 D4 | E4 A4 C#5")
A, B = (0, 6, 12), (0, 3, 10)


def signal(rows, beats, strength, gates):
    return notes((b, t, gates[i], strength - (0, 16, 6)[i], row[i])
                 for b, row in enumerate(rows) for i, t in enumerate(beats))


def chords(rows, beats, strength, gates):
    return signal([(ch, ch, ch) for ch in rows], beats, strength, gates)


def tutti(beats, tune, high):
    # Every section reads the same attacks. Leave a breath before the next downbeat.
    hits = "".join("X" if t == 0 else "x" if t in beats else "." for t in range(16))
    short = (1.8, 1.3, 2.2)
    long = (4.8, 4.6, 3.1) if beats == A else (2.4, 6.2, 4.8)
    return {
        kit: drums(4, s1=hits, s6=hits, s7="...o.....o.....o", s2="....o.......x.gg", s11="x" + "." * 63),
        bass: signal([(midi(r), midi(r) + 7, midi(r) + 12) for r in ROOTS], beats, 114, short),
        cello: chords(LOW, beats, 92, long), piano: chords(KEYS, beats, 90, short),
        brass: chords(HIGH, beats, 89, short), harp: signal(HIGH, beats, 116, short),
        horn: signal(tune, beats, 106, long),
        violins: chords([ch[1:] for ch in HIGH], beats, 87, long) if high else signal(REPLY, beats, 89, long),
    }


FIRST = tutti(A, CALL, False)
SECOND = tutti(B, REPLY, True)
ROLL = drums(2, s6="x.....o.....x...", s2="....o.......x..." + "....o...o.o.x.xx").trick(30, "multiply", 4, sound=2)
RIPPLE = picking(HIGH, (0, 1, 2, 1, 0, 2), every=2, vel=(105, 78), len_=1.8)
ARC = mod_pat(8, 16, lane(brass, "cut", bars={0: 73, 5: 103, 7: 91}),
              lane(horn, "send2", bars={0: 33, 6: 58, 7: 71}), lane(violins, "pan", bars={0: 76, 7: 99}))

watch = song.part("watch", 4, {harp: signal(CALL, A, 113, (4, 4, 3)), cello: held(LOW, vel=78)})
march = song.part("march", 8, {kit: ROLL, bass: FIRST[bass], piano: FIRST[piano], horn: FIRST[horn], harp: RIPPLE})
hush = song.part("hush", 8, {violins: FIRST[violins], harp: RIPPLE, cello: held(LOW, vel=78)})
rally = song.part("rally", 4, {kit: ROLL, brass: SECOND[brass], horn: SECOND[horn], bass: SECOND[bass]})
gate = song.part("gate", 8, FIRST, mod=ARC)
siege = song.part("siege", 8, SECOND, mod=ARC)
# The harp runs between the three chords, then the high strings carry the call above the trumpet.
runs = notes((b, t, 1, 92, ch[i]) for b, ch in enumerate(HIGH) for t, i in ((2, 1), (4, 2), (8, 1), (10, 0), (14, 1)))
flags = song.part("flags", 8, {**tutti(A, REPLY, True), harp: FIRST[harp] + runs}, mod=ARC)
octaves = signal([[midi(n) + 12 for n in row] for row in CALL], B, 98, (2.4, 6.2, 4.8))
crown = song.part("crown", 8, {**tutti(B, CALL, False), violins: octaves}, mod=ARC)
seal = song.part("seal", 4, {kit: drums(4, s1="X" + "." * 63, s11="x" + "." * 63),
                             bass: notes([(0, 0, 12, 118, "D2")], 4), cello: held(LOW[:1], 4, 35, 91),
                             piano: held(KEYS[:1], 4, 27, 108), horn: notes([(0, 0, 24, 97, "D4")], 4)})
song.order(watch, march, hush, rally, gate, siege, flags, crown, seal)

if __name__ == "__main__":
    song.main()
