#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Halation. Shoegaze in E, 96 BPM. The nylon guitar picks out B and E above a moving bass.
The singer leaves the last word of each line to the fuzz. During bars 25–56 steel anticipates
the chord change, the five-saw section arrives on it, and the four choir notes hang across it.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from bands.prism import pedals
from songkit import Master, Song, drums, held, lane, midi, mod_pat, notes, picking, voicings

song = Song("halation", "Halation / Prism", 96, "halation", "strings", source=__file__,
            master=Master(eq=(70, 59, 59), comp=32, level=103))
kit, bass, steel, haze, choir, nylon, singer, fuzz = pedals(song)

ROOT = ("E2", "C#2", "A1", "B1")
WIDE = voicings("E3 B3 F#4 | C#3 G#3 D#4 | A2 E3 B3 | B2 F#3 C#4")
AIR = voicings("G#3 B3 D#4 F#4 | G#3 B3 C#4 E4 | A3 B3 C#4 E4 | F#3 B3 C#4 D#4")
OPEN = voicings("G#4 B4 E5 | G#4 B4 E5 | A4 B4 E5 | F#4 B4 E5")
PICK = picking(OPEN, (1, 2, 0, 1, 2, 1, 0, 2), vel=(105, 78), len_=2.7)
PICK_UP = picking(OPEN, (2, 1, 0, 2, 1, 0), vel=(107, 83), len_=2.9)
LOW = notes((b, t, gate, vel, midi(root) + n) for b, root in enumerate(ROOT)
            for t, gate, vel, n in ((0, 6.8, 112, 0), (7, 2.8, 91, 0), (10, 5.7, 100, 7)))
WALL = held(WIDE, len_=17.5, vel=88)
HALO = notes((b, 2, 17, 81, ch) for b, ch in enumerate(AIR))
GUITAR = notes((b, t, length, v, WIDE[(b + advance) % 4]) for b in range(4)
               for t, length, v, advance in ((0, 6, 96, 0), (6, 5, 81, 0), (11, 3, 89, 0), (15, 2, 78, 1)))
CLOSE = drums(2, s1="X.....o...x.....X......o..x..o..", s2="....x.......X...", s3="o.g.x.o.", s5=".......g.......g")
CRASH = drums(4, s1="X.....o...x..o..", s2="....X.......X...", s4="o...x...o...x...", s10="..o...o...o...o.",
              s11="x" + "." * 31).trick(60, "multiply", 2, sound=2)
VERSE = notes([(0, 3, 5, 100, "B4"), (0, 9, 5, 94, "G#4"), (0, 15, 10, 107, "F#4"),
               (1, 9, 5, 87, "E4"), (2, 3, 5, 102, "B4"), (2, 9, 6, 105, "C#5"),
               (3, 0, 9, 109, "B4"), (3, 10, 4, 92, "F#4")])
CHORUS = notes([(0, 0, 8, 113, "E5"), (0, 9, 5, 99, "D#5"), (0, 15, 10, 106, "B4"),
                (1, 10, 4, 94, "G#4"), (2, 0, 7, 109, "C#5"), (2, 8, 8, 115, "E5"),
                (3, 0, 11, 107, "F#5"), (3, 12, 4, 90, "D#5")])
ANSWER = notes([(0, 12, 8, 108, "B5"), (1, 5, 6, 111, "G#5"), (1, 12, 6, 106, "E5"),
                (2, 11, 9, 110, "C#5"), (3, 7, 6, 101, "B4"), (3, 14, 4, 98, "F#5")])
BLOOM = mod_pat(16, 16, lane(haze, "cut", bars={0: 53, 6: 84, 10: 68, 15: 103}),
                lane(choir, "e1", bars={0: 25, 8: 69, 15: 40}), lane(steel, "send2", bars={0: 43, 15: 83}),
                lane(fuzz, "send1", bars={0: 20, 11: 68, 15: 34}), lane(nylon, "pan", bars={0: 99, 15: 61}))
TIDE = mod_pat(8, 16, lane(haze, "cut", bars={0: 97, 7: 50}), lane(choir, "e1", bars={0: 64, 7: 23}),
               lane(singer, "send2", bars={0: 50, 7: 98}))
window = song.part("window", 4, {nylon: PICK, singer: VERSE})
near = song.part("near", 8, {kit: CLOSE, bass: LOW, steel: GUITAR, nylon: PICK, singer: VERSE})
blur = song.part("blur", 8, {kit: CRASH, bass: LOW, haze: WALL, choir: HALO, fuzz: ANSWER}, mod=TIDE)
clear = song.part("clear", 4, {nylon: PICK_UP, singer: CHORUS})
band = {bass: LOW, steel: GUITAR, haze: WALL, choir: HALO}
white = song.part("white", 8, {**band, kit: CRASH, nylon: PICK, singer: CHORUS, fuzz: ANSWER}, mod=BLOOM)
drift = song.part("drift", 8, {**band, kit: CLOSE, nylon: PICK_UP, singer: VERSE, fuzz: ANSWER}, mod=BLOOM)
burn = song.part("burn", 8, {**band, kit: CRASH, nylon: PICK, singer: ANSWER, fuzz: CHORUS}, mod=BLOOM)
after = song.part("after", 8, {**band, kit: CRASH, nylon: PICK_UP, singer: CHORUS, fuzz: VERSE}, mod=TIDE)
dim = song.part("dim", 4, {haze: held(WIDE[:1], 4, 27, 80), choir: held(AIR[:1], 4, 30, 72),
                           nylon: notes([(0, 2, 7, 93, "B4"), (0, 10, 8, 83, "E5"), (1, 6, 8, 72, "B4")], 4)})
song.order(window, near, blur, clear, white, drift, burn, after, dim)

if __name__ == "__main__":
    song.main()
