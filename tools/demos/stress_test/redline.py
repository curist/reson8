#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Redline. Jazz fusion in G minor, 156. A three-note trumpet call answered by two short brass punches.
The walking bass climbs into E-flat, turns through D7 and comes home under an extended G minor.
Bars 33–64 give the same turnaround to the horn, guitar and keys before the band plays it together.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from bands.relay import relay  # noqa: E402
from songkit import Master, Song, drums, held, lane, midi, mod_pat, notes, stabs, voicings

song = Song("redline", "Redline / Relay", 156, "redline", "strings", groove="swing",
            source=__file__, master=Master(comp=34, level=103))
kit, walk, clav, piano, brass, guitar, horn, string = relay(
    song, low="bass", middle="clav", voices="brass stack", pick="steel", bow="ensemble",
    levels=(103, 118, 108, 111, 99, 124, 122, 97), space=51)

CH = voicings("A#3 D4 F4 A4 | A3 C4 E4 G4 | G3 A#3 D4 F4 | F#3 C4 D#4 A4")
UP = voicings("D4 F4 A4 | C4 E4 G4 | A#3 D4 F4 | C4 D#4 F#4")
RIDE = drums(2, s1="X......o..x.....x..o......x..o..", s2="....x..g....X..g....x....g..X...",
             s3="x.og7.o.", s4="......o.......o.", s8="...g.....o....g.", s9="6g47").pattern(1, 50, 28)
FILL = drums(2, s1="X......o..x.....x..o......x..o..", s2="....x..g....X..g....x..g..g.X...",
             s3="x.og7.o.", s6="..............................xo", s7="...........................o.x..",
             s4="......o.......o.", s9="6g47").trick(28, "multiply", 3, sound=2).pattern(1, 50, 28)
LINE = voicings("G1 A#1 D2 E2 | F2 A2 G2 F2 | D#2 G2 A#2 C#3 | D3 A2 F#2 F#1")
BASS = notes((b, i * 4, 3.65, (116, 89, 104, 97)[i], n) for b, bar in enumerate(LINE) for i, n in enumerate(bar))
COMP = stabs(CH, (0, 7, 10), (92, 83), 2.3).nudge(7, -2).nudge(26, 2)
PUSH = stabs(CH, (2, 6, 13), (97, 82), 1.7)
HITS = stabs(UP, (6, 9), (88, 99), 1.6)
BED = held([ch[:2] for ch in UP], vel=70)
FUNK = notes((b, s, .7, v, ch[i]) for b, ch in enumerate(CH)
             for s, i, v in ((1, 0, 95), (4, 2, 72), (7, 1, 102), (11, 2, 88), (14, 0, 106))).pattern(1, 50, 28)
LICK = notes((b, s, 1.4, v, midi(ch[i]) + 12) for b, ch in enumerate(CH)
             for s, i, v in ((3, 1, 97), (6, 0, 74), (10, 1, 100), (13, 2, 104))).pattern(1, 50, 24)
HEAD = notes([(0, 0, 3, 108, "D5"), (0, 3, 2, 87, "F5"), (0, 6, 5, 112, "A5"), (0, 13, 2, 98, "G5"),
              (1, 0, 6, 101, "E5"), (1, 11, 2, 84, "A4"), (1, 14, 3, 107, "C5"),
              (2, 2, 2, 85, "D5"), (2, 5, 6, 114, "F5"), (2, 13, 2, 96, "G5"),
              (3, 0, 3, 111, "F#5"), (3, 3, 2, 91, "D#5"), (3, 6, 6, 96, "C5"), (3, 14, 2, 102, "A4")])
SOLO = notes((b, s, 1.7 if i < 5 else 3, 108 if i in (0, 3, 5) else 84, n)
             for b, bar in enumerate(voicings("G4 A4 A#4 D5 F5 A5 | G5 E5 C5 A4 C5 D5 | "
                                               "D#5 F5 G5 A#5 G5 F5 | F#5 D#5 D5 C5 A4 F#4"))
             for i, (s, n) in enumerate(zip((0, 3, 5, 7, 9, 12), bar)))
ROOM = mod_pat(8, 16, lane(guitar, "send1", bars={0: 18, 6: 54, 7: 13}),
               lane(string, "cut", bars={0: 58, 6: 93, 7: 64}))
count = song.part("count", 4, {kit: RIDE, walk: BASS, clav: FUNK})
head = song.part("head", 8, {kit: RIDE, walk: BASS, piano: COMP, horn: HEAD, brass: HITS})
trade = song.part("trade", 8, {kit: FILL, walk: BASS, piano: PUSH, guitar: HEAD, clav: FUNK}, mod=ROOM)
bridge = song.part("bridge", 8, {piano: held(CH, vel=92), string: BED, horn: SOLO})
lift = song.part("lift", 4, {kit: FILL, walk: BASS, piano: PUSH, brass: HITS})
band = {walk: BASS, clav: FUNK, brass: HITS, string: BED}
a = song.part("horn", 8, {**band, kit: RIDE, piano: COMP, horn: SOLO, guitar: LICK}, mod=ROOM)
b = song.part("guitar", 8, {**band, kit: FILL, piano: PUSH, guitar: SOLO, horn: HEAD}, mod=ROOM)
c = song.part("keys", 8, {**band, kit: RIDE, piano: SOLO, guitar: LICK, horn: HEAD}, mod=ROOM)
d = song.part("shout", 8, {**band, kit: FILL, piano: COMP, guitar: HEAD, horn: HEAD}, mod=ROOM)
tag = song.part("tag", 4, {piano: notes([(0, 0, 22, 107, CH[0])], 4), walk: notes([(0, 0, 10, 112, "G1")], 4),
                           horn: notes([(0, 0, 3, 102, "D5"), (0, 3, 2, 91, "F5"), (0, 6, 13, 107, "G5")], 4)})
song.order(count, head, trade, bridge, lift, a, b, c, d, tag)

if __name__ == "__main__":
    song.main()
