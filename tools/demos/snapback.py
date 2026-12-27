#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Snapback. Burlap delays the backbeat. Velvet plays into the gaps.
WEAVE trades the snare roll between kits. The vocal and pluck share the half-time middle.
"""
from bands.turnstile import MIX, turnstile
from songkit import Song, drums, lane, mod_pat, notes, weave_pat

song = Song("snapback", "Snapback, jungle in F minor", 172, "snapback", "strings", master=MIX)
kit, low, pluck, sub, keys, vox, stab, wood = turnstile(song)

# Four bars of displaced backbeats. Leave holes in the hats for the other two drummers.
a = drums(2, s1="X......8..x.....X..6......x....6", s2="....X.......8.......X........X..",
          s3="6.4.6.5.7.4.6.53" "6.5.7.43..6.4.5.", s4="...........6............7.......",
          s5="......4..5....4...4....6...5...4").nudge(6, 2).nudge(23, 3)
b = drums(2, s1="X..8.....x.....6..x....X..8.....", s2="....X.......X.......X...7...X...",
          s3="6.47..5.6.43..5." "4.6.5.6.4.6.5...", s5=".....4.5...4..6..5....4..5....65",
          s4="......6....................6....").nudge(7, -2).nudge(17, 2)
run = a.then(b)
cut = drums(1, s1="X.....x..8......", s2="....X...7..6.78X", s3="6.5...5...4.....",
            s5="..4..5.4....5...").trick(13, "multiply", 2).lock(15, "d2.send1", 62)
chase = b.then(a).then(b).then(drums(1, s1="X..7......8.....", s2="....X.......X...",
                                      s3="6.4.5.6.5.4.5.6.")).then(cut)
slow = drums(2, s1="X.....6....8....X..5..........7.", s2="........X...............X.......",
             s5="...4.........4........4....4..5.", s3="6...4...6...4...6...4...6.4.4...")
rim = drums(2, s3="4.3...5.4...5.3.", s5=".......4......5....4..5.....5.6.")
coda = a.then(drums(1, s1="X..7......8.....", s2="....X.......X...")).then(
    drums(1, s1="X...............", s2="....8...........").lock(4, "d2.send1", 75))
reply = drums(2, s2="...............6...........7....", s7="...5.........5.......6...5......",
              s6="........5...............6.......", s9="...4...5...3...4").nudge(15, -2)
rush = drums(2, s2="...6..5.......7..6....5..6....8.", s6="........6..4............6..5....",
             s7=".....5.......6.....4...5.......5", s9=".3.4.3.5.3.4.3.5").trick(30, "multiply", 2)
weight = drums(2, s1="X.........7.....X.....7.........", s8="...5...6.....4.....4.......6..5.")
tick = drums(2, s3=".3...4...3...4..", s10="...6.....5............6.......5.")
steel = drums(2, s3=".3.4...5.3.4...4", s4="..........5...........6.........",
              s10="...6.............5.........6....", s11="..............5................6")
roll = drums(2, s2="...6..7.......6." "8..7..6.7.6.678X", s3=".3.4.3.4........").trick(30, "multiply", 3)
wind_up = a.then(drums(1, s1="X......8..x.....", s2="....X.......8...")).then(
    drums(1, s1="X...............", s2="....X...........").lock(4, "d2.send1", 74))

bass = notes([(0, 1, 5, 116, "F1"), (0, 8, 2, 97, "C2"), (0, 11, 4, 110, "F1"),
              (1, 0, 7, 116, "G#1"), (1, 10, 5, 108, "C2"), (2, 1, 9, 119, "C#2"),
              (2, 13, 2, 97, "G#1"), (3, 0, 5, 115, "A#1"), (3, 7, 6, 111, "C2")])
hold = notes([(i, 0, 13, 115, p) for i, p in enumerate(("F1", "G#1", "C#2", "C2"))])
chords = [("G#3", "C4", "D#4", "G4"), ("A#3", "C4", "D#4", "G4"),
          ("G#3", "C4", "D#4", "F4"), ("G3", "A#3", "C4", "F4")]
mist = notes([(i, s, 8, 85, ch) for i, (s, ch) in enumerate(zip((0, 3, 0, 6), chords))])
off = notes([(i, s, 1.4, 89, ch[1:]) for i, (s, ch) in enumerate(zip((6, 11, 3, 7), chords))])
call = notes([(0, 3, 2, 99, "C5"), (0, 6, 1, 87, "G#4"), (0, 9, 5, 104, "A#4"),
              (2, 3, 2, 99, "C5"), (2, 6, 1, 87, "G#4"), (2, 9, 3, 98, "F4"),
              (3, 11, 2, 90, "G4"), (3, 14, 1, 86, "G#4")], 4)
answer = notes([(1, 0, 7, 100, "D#5"), (1, 9, 4, 98, "C5"), (3, 0, 6, 103, "A#4"),
                (3, 7, 2, 93, "G#4"), (3, 10, 4, 98, "G4")])
open_up = mod_pat(8, 16, lane("mst", "dfilt", bars={0: 35, 5: 52, 7: 64}))
throw = mod_pat(8, 16, lane(vox, "send1", bars={0: 27, 3: 68, 5: 26, 7: 81}))

# T2's roll cuts across T1's off-sixteenths. Later T2 itself drops into
# the roll for a whole answering bar. The pluck takes its timing from the vocal.
echo = notes([(0, 0, 1, 100, "F4"), (0, 7, 1, 91, "G#4"), (1, 2, 1, 90, "C5"),
              (2, 0, 1, 99, "G#4"), (2, 7, 1, 95, "F4"), (3, 3, 1, 96, "G4")], 4)
kit.weave, kit.weave_cued = (low, roll, "steps"), True
low.weave, low.weave_cued = (low, roll, "bars"), True
pluck.weave, pluck.weave_cued = (vox, call, "pitch"), True
scratch = weave_pat(4, (24, [1], 6), (56, [1], 8))
swap = weave_pat(4, (0, [3], 16), (16, [2], 16), (32, [3], 16), (52, [1], 12))
stutter = weave_pat(4, (8, [1], 8), (24, [2], 8), (40, [1], 6), (48, [2], 16))

song.part("signal", 4, {kit: rim, keys: mist, vox: call, low: tick})
song.part("leak", 8, {kit: run, low: reply, keys: mist, sub: hold}, mod=open_up, weave=scratch)
song.part("snap", 8, {kit: run, low: reply + steel, sub: bass, vox: call})
song.part("cut", 8, {kit: chase, low: rush + tick, sub: bass, stab: off}, weave=stutter)
song.part("float", 8, {kit: slow, low: weight, sub: hold, keys: mist, vox: call + answer, pluck: echo},
          mod=throw, weave=weave_pat(4, (0, [3], 16), (32, [3], 16)))
song.part("snare", 4, {kit: wind_up, low: roll}, kmute={1: [3, 4]}, weave=scratch)
song.part("double", 8, {kit: chase, low: reply + steel, sub: bass, vox: call, stab: off, pluck: echo},
          mod=throw, weave=swap)
song.part("flip", 8, {kit: run, low: rush + steel, sub: bass, keys: mist, vox: answer}, weave=stutter)
song.part("tag", 4, {kit: coda, keys: mist})
song.order(*song.parts)

if __name__ == "__main__":
    song.main()
