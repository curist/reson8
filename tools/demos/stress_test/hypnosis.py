#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Hypnosis. 150 BPM, rolling psytrance in E. Kick on the one, bass on the other three sixteenths.
Three rows of plucks turn at different rates. The little falling sigh opens out into a rising line.
The second drop holds all eight tracks for 32 bars while the filters trade places.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from bands.relay import relay  # noqa: E402
from songkit import Master, Pump, Song, drums, held, lane, midi, mod_pat, notes, picking, voicings

song = Song("hypnosis", "Hypnosis / Relay", 150, "hypnosis", "chip",
            source=__file__, master=Master(eq=(75, 58, 65), comp=36, pump=Pump(39, "kick", 44, False), level=101))
kit, bass, acid, keys, pad, pluck, lead, glass = relay(
    song, low="pulse bass", middle="squelch", keys="pm pluck", voices="pulse choir",
    pick="bent pluck", lead="ink flute", bow="crystal", levels=(111, 99, 96, 119, 102, 111, 118, 113), space=74)
CH = voicings("B3 E4 G4 | B3 E4 F4 | C4 E4 G4 | B3 D4 F#4")
TOP = voicings("E4 G4 B4 | E4 F4 B4 | E4 G4 C5 | D4 F#4 B4")
FOUR = drums(2, s1="X...", s2="....x.......x...", s3="5g..", s4="..x.", s9="g4o6")
FILL = FOUR.trick(28, "multiply", 4, sound=2)
ROLL = notes((b, t, .72, (0, 91, 113, 104)[t % 4], r)
             for b, r in enumerate(("E1", "E1", "C2", "B1")) for t in range(16) if t % 4)
RASP = notes((b, t, 1.25, 99, midi(r) + up) for b, r in enumerate(("E2", "E2", "C3", "B2"))
             for t, up in ((1, 0), (6, 12), (9, 7), (11, 12), (15, 0)))
FAST = picking(CH, (0, 1, 2, 1, 0, 2, 1, 2), every=1, vel=(96, 73), len_=.53)
OFF = notes((b, t, 1, 95 if i % 2 == 0 else 78, ch[i % 3]) for b, ch in enumerate(TOP)
            for i, t in enumerate((1, 4, 7, 10, 13, 15)))
HIGH = picking(TOP, (0, 2, 1, 0, 1, 2), every=2, vel=(85, 68), len_=.8)
WASH = held(TOP, vel=70)
SIGH = notes([(0, 3, 4, 98, "B5"), (0, 8, 7, 103, "G5"), (1, 2, 2, 89, "F5"), (1, 5, 9, 108, "E5"),
              (2, 11, 3, 106, "C6"), (3, 0, 7, 111, "B5"), (3, 10, 4, 88, "F#5")])
RISE = notes([(0, 3, 4, 97, "E5"), (0, 8, 7, 109, "G5"), (1, 2, 2, 91, "B5"), (1, 5, 8, 103, "C6"),
              (2, 9, 2, 92, "G5"), (2, 12, 5, 110, "E6"), (3, 5, 8, 103, "B5")])
IN = mod_pat(8, 16, lane("mst", "dfilt", bars={0: 42, 7: 64}), lane(keys, "cut", bars={0: 47, 7: 94}))
OUT = mod_pat(16, 16, lane(acid, "cut", bars={0: 56, 7: 115, 15: 58}), lane(acid, "res", bars={0: 44, 13: 85}),
              lane(keys, "cut", bars={0: 116, 8: 50, 15: 108}), lane(pluck, "pan", bars={0: 84, 7: 30, 15: 94}),
              lane(glass, "send1", bars={0: 11, 11: 75, 15: 32}), lane(pad, "e1", bars={0: 28, 15: 83}))
intro = song.part("seed", 8, {kit: FOUR, keys: FAST, pluck: OFF}, mod=IN)
wheel = song.part("wheel", 8, {kit: FOUR, bass: ROLL, keys: FAST, pluck: OFF, acid: RASP}, mod=OUT)
turn = song.part("turn", 8, {kit: FILL, bass: ROLL, acid: RASP, lead: SIGH, glass: HIGH}, mod=OUT)
air = song.part("float", 8, {lead: RISE, pad: WASH, pluck: OFF}, mod=IN)
core = {bass: ROLL, keys: FAST, acid: RASP, pad: WASH, pluck: OFF, glass: HIGH}
fall = song.part("fall", 8, {**core, kit: FOUR, lead: SIGH}, mod=OUT)
rise = song.part("rise", 8, {**core, kit: FILL, lead: RISE}, mod=OUT)
last = song.part("summit", 8, {**core, kit: FILL, lead: RISE, keys: picking(CH, (2, 1, 0), every=1)}, mod=OUT)
end = song.part("hush", 4, {pad: notes([(0, 0, 26, 78, TOP[0])], 4), pluck: OFF})
song.order(intro, wheel, turn, air, fall, rise, fall, last, end)

if __name__ == "__main__":
    song.main()
