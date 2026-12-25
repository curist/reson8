#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Overdrive. Neurofunk in F minor, 174. The two basses leave the downbeat to the kick.
The whistle falls a tone, then leaps up a fifth. The second bass answers in the gaps.
The last 32 bars before the coast keep both basses and all six other tracks running.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from bands.relay import relay  # noqa: E402
from songkit import Master, Pump, Song, drums, held, lane, midi, mod_pat, notes, picking, stabs, voicings

song = Song("overdrive", "Overdrive / Relay", 174, "overdrive", "chip",
            source=__file__, master=Master(eq=(76, 59, 67), comp=38, pump=Pump(42, "kick", 45, False), level=99))
kit, sub, jaw, keys, pad, pick, pipe, bow = relay(
    song, middle="growl", pick="metal gear", lead="ink whistle", bow="lava growl",
    levels=(111, 115, 111, 110, 99, 117, 113, 119), space=57)

ROOTS = ("F1", "F1", "C#2", "C2")
CH = voicings("G#3 C4 G4 | G#3 C4 F4 | G#3 C4 F4 | G3 C4 D#4")
STEP = drums(2, s1="X.........X.....X......o..X....o", s2="....X..g....X..g....X....g..X...",
             s3="o.7go.6go.7go6g.", s4="......x.......o.", s5="....o.......x...", s9="g3o4")
TURN = STEP.trick(28, "multiply", 3, sound=2).trick(30, "multiply", 4, sound=4)
HALF = drums(2, s1="X......o.....o..", s2="........X.......", s3="o...g.o.", s9="..g.")
ROLL = drums(4, s2="x...x...x...x..." * 3 + "x.x.x.x.x.x.x.x.", s3="o.g.").trick(60, "multiply", 4)


def bite(reverse=False):
    # Alternate long sweeps and clipped consonants. Each onset gets its own scan and filter.
    figures = ((1, 4, 6, 9, 11, 14), (2, 3, 7, 8, 10, 13, 15))
    part = notes((b, t, 2.7 if t in (1, 4, 10) else .8, 114 if i % 2 == 0 else 92,
                  midi(root) + (12, 24, 12, 19, 12, 13, 12)[i])
                 for b, root in enumerate(ROOTS) for i, t in enumerate(figures[(b + reverse) % 2]))
    for i, event in enumerate(part.notes):
        part = part.lock(event.step, "e2", (28, 92, 55, 116)[i % 4]).lock(event.step, "cut", (80, 62, 99)[i % 3])
    return part


FLOOR = notes((b, s, length, v, root) for b, root in enumerate(ROOTS)
              for s, length, v in [(1, 5.6, 115), (8, 1.5, 98), (11, 4.5, 111)])
SNARL = notes((b, t, 1.7, 100, midi(root) + up) for b, root in enumerate(ROOTS)
              for t, up in ((0, 24), (5, 19), (12, 24)))
HOOK = notes([(0, 3, 2, 95, "G5"), (0, 6, 4, 100, "F5"), (0, 13, 5, 108, "C6"),
              (1, 10, 3, 92, "G#5"), (2, 3, 2, 101, "G5"), (2, 6, 5, 95, "F5"),
              (3, 2, 4, 87, "D#5"), (3, 8, 6, 99, "G5")])
ECHO = notes([(0, 7, 4, 95, "C5"), (0, 13, 3, 102, "G#5"), (1, 2, 8, 109, "G5"),
              (2, 3, 2, 104, "G5"), (2, 6, 4, 116, "F5"), (2, 13, 8, 111, "C6"),
              (3, 9, 1, 96, "D#6"), (3, 11, 3, 110, "C6")])
CHOP = stabs(CH, (3, 10), (95, 79), 1.4)
AIR = held(CH, vel=78)
TEETH = picking(CH, (2, 0, 1, 0, 2, 1, 2, 0), vel=(91, 71), len_=.6)
OPEN = mod_pat(8, 16, lane("mst", "dfilt", bars={0: 39, 7: 64}), lane(pad, "send2", bars={0: 84, 7: 48}))
MOVE = mod_pat(8, 16, lane(jaw, "e3", bars={0: 15, 3: 75, 5: 24, 7: 98}),
               lane(bow, "cut", bars={0: 59, 5: 97, 7: 73}), lane(pick, "send1", bars={0: 21, 7: 61}))

intro = song.part("tunnel", 8, {kit: HALF, keys: CHOP, pad: AIR, pipe: HOOK}, mod=OPEN)
lift = song.part("intake", 4, {kit: ROLL, pick: TEETH, jaw: bite(), bow: SNARL})
a = song.part("impact", 8, {kit: STEP, jaw: bite(), sub: FLOOR, keys: CHOP, pipe: HOOK}, mod=MOVE)
b = song.part("swerve", 8, {kit: TURN, jaw: bite(True), sub: FLOOR, pick: TEETH, bow: SNARL}, mod=MOVE)
gap = song.part("under", 8, {kit: HALF, pad: AIR, pipe: ECHO, keys: held(CH, vel=85)}, mod=OPEN)
full = {sub: FLOOR, keys: CHOP, pad: AIR, pick: TEETH, bow: SNARL}
c = song.part("pursuit", 8, {**full, kit: STEP, jaw: bite(), pipe: HOOK}, mod=MOVE)
d = song.part("red", 8, {**full, kit: TURN, jaw: bite(True), pipe: ECHO}, mod=MOVE)
# The last eight keep the hook but double the rate of the metal ostinato.
sprint = song.part("sprint", 8, {**full, kit: TURN, jaw: bite(True), pipe: ECHO,
                  pick: picking(CH, (2, 1, 0, 2, 0, 1), every=1, vel=(93, 67), len_=.52)}, mod=MOVE)
end = song.part("coast", 4, {keys: notes([(0, 0, 24, 94, CH[0])], 4), pipe: notes([(0, 6, 18, 92, "F5")], 4)})
song.order(intro, lift, a, b, gap, lift, c, d, c, sprint, end)

if __name__ == "__main__":
    song.main()
