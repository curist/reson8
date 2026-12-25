#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Oddwire. Drill & bass at 192 BPM. A marimba plays a five-note cell against an F# pedal.
The rim and hats loop independently. Bars 33–64 cut the breaks into 3, 5, 7 and 1 bar scenes,
then permute the order. Every stutter, nudge and reversal is written into the project.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from bands.prism import circuitry
from songkit import Master, Song, drums, held, lane, midi, mod_pat, notes, stabs, voicings

song = Song("oddwire", "Oddwire / Prism", 192, "oddwire", "strings", source=__file__,
            master=Master(eq=(73, 59, 65), comp=37, level=104))
kit, sub, saw, keys, vox, wood, lead, pip = circuitry(song)

CH = voicings("A3 C#4 G#4 | G#3 B3 E4 | F#3 A3 C#4 | B3 D4 F#4")
ROOT = ("F#1", "E2", "D2", "B1")


def splice(back):
    # The snare keeps its grid. The hat comes back two steps earlier than the rim.
    snares = "....X..g...gX..o" + "..g.X....o..X.x."
    kicks = "X....x....X..o..X..o...X..X....o"
    part = drums(2, s1=kicks[8:] + kicks[:8] if back else kicks, s2=snares,
                 s3="o6g7x4g6o57gg...", s4="......x.......o.", s5="...g.....o...g..",
                 s8="..o...g..x..o..g", s9="g.4g5.o.", s10="x.......o.......")
    part = part.drum_len(3, 13).drum_len(8, 15)
    for t, n in ((4, 3), (11, 5), (15, 4), (20, 2), (28, 6), (30, 3)):
        part = part.trick(t, "multiply", 8 - n if back else n, sound=2)
    return part.trick(6, "multiply", 4, sound=4).trick(9, "multiply", 3, sound=8).nudge(11, -3).nudge(30, 4)


def packet(row):
    tune = notes((b, t, .65, 110 if i % 3 == 0 else 87, midi(ch[n]) + 12)
                 for b, ch in enumerate(CH) for i, (t, n) in enumerate(zip(row, (1, 2, 0, 2, 1, 0, 1))))
    for i, e in enumerate(tune.notes):
        tune = tune.lock(e.step, "pan", (26, 82, 55, 105)[i % 4]).lock(e.step, "cut", (77, 112, 90)[i % 3])
        if i % 7 == 5:
            tune = tune.trick(e.step, "multiply", 3).lock(e.step, "send1", 88)
    return tune


A, B = splice(False), splice(True)
HALF = drums(2, s1="X......o.....x..", s2="........X.......", s3="x..g..o.", s8="..o...g..x..o..g").drum_len(8, 15)
BASS = notes((b, s, gate, v, root) for b, root in enumerate(ROOT)
             for s, gate, v in ((0, 4.8, 117), (6, 1.8, 86), (9, 4, 111), (14, 1.5, 95)))
TEAR = notes((b, t, .9, 103, midi(r) + n) for b, r in enumerate(ROOT)
             for t, n in ((1, 24), (4, 12), (7, 19), (10, 12), (13, 24), (15, 19)))
for i, e in enumerate(TEAR.notes):
    TEAR = TEAR.lock(e.step, "cut", (54, 102, 78, 116, 88, 65)[i % 6])
CELL = notes([(0, 0, 2, 116, "F#5"), (0, 3, 1, 88, "C#5"), (0, 5, 2, 103, "A5"),
              (0, 9, 1, 96, "G#5"), (0, 12, 2, 108, "E5")])
SPLIT = packet((0, 2, 5, 7, 10, 12, 15))
CROSS = packet((1, 3, 4, 6, 9, 11, 14))
BEEP = notes([(0, 1, 1, 94, "A5"), (0, 6, 2, 82, "C#6"), (0, 11, 1, 96, "E5"),
              (1, 4, 2, 94, "F#5"), (1, 10, 1, 102, "C#5"), (1, 15, 1, 81, "B4")]).trick(31, "multiply", 4)
STAB = stabs(CH, (2, 7, 13), (89, 78), 1.5)
VOWEL = stabs(CH, (4, 11), (97, 85), 1.2)
SPIN = mod_pat(16, 4, lane(vox, "e1", steps={0: 20, 6: 92, 11: 36, 15: 86}),
               lane(wood, "send1", steps={0: 14, 9: 71, 15: 24}), lane(keys, "cut", steps={0: 68, 12: 115, 15: 81}))
boot = song.part("boot", 8, {kit: HALF, wood: CELL, keys: held(CH, vel=73)})
first = song.part("first", 8, {kit: A, sub: BASS, wood: CELL, lead: SPLIT, keys: STAB}, mod=SPIN)
flip = song.part("flip", 8, {kit: B, sub: BASS, saw: TEAR, vox: VOWEL, pip: BEEP}, mod=SPIN)
rest = song.part("air", 8, {wood: CELL.direction("pingpong"), keys: held(CH, vel=73), pip: BEEP})
bus = {sub: BASS, saw: TEAR, keys: STAB, vox: VOWEL}
three = song.part("three", 3, {**bus, kit: A, wood: CELL, lead: SPLIT, pip: BEEP}, mod=SPIN)
five = song.part("five", 5, {**bus, kit: B, wood: CELL.direction("reverse"), lead: CROSS, pip: BEEP}, mod=SPIN)
seven = song.part("seven", 7, {**bus, kit: A, wood: CELL.direction("pingpong"), lead: CROSS,
                              pip: BEEP.direction("reverse")}, mod=SPIN)
one = song.part("one", 1, {**bus, kit: B, wood: CELL, lead: SPLIT.direction("reverse"), pip: BEEP}, mod=SPIN)
# The last seven bars shift the cell up a fifth and put snare rolls on the ghost beats.
UP = notes([(0, 0, 2, 110, "C#6"), (0, 3, 1, 84, "G#5"), (0, 5, 2, 99, "E6"),
            (0, 9, 1, 89, "D#6"), (0, 12, 2, 104, "B5")])
LAST = B.trick(7, "multiply", 5, sound=2).trick(25, "multiply", 6, sound=2)
last = song.part("last", 7, {**bus, kit: LAST, wood: CELL.then(UP), lead: SPLIT, pip: BEEP}, mod=SPIN)
off = song.part("off", 4, {wood: CELL.then(notes([(0, 0, 5, 111, "F#5"), (0, 6, 4, 88, "C#5"),
                                                (0, 12, 4, 82, "F#4")], 3)), keys: held(CH[:1], 4, 22, 78)})
song.order(boot, first, flip, rest, three, five, seven, one, five, three, one, last, off)

if __name__ == "__main__":
    song.main()
