#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Fragment. Breakcore, 220 BPM. A music box skips from 3+3+2 into 2+3+3.
Cut the break into one-bar pieces, flip the accents and pin the last snare against the next kick.
Bars 33–64 alternate two-bar edits with four-bar releases. No random triggers.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from bands.relay import relay  # noqa: E402
from songkit import Master, Song, drums, held, lane, midi, mod_pat, notes, stabs, voicings

song = Song("fragment", "Fragment / Relay", 220, "fragment", "chip",
            source=__file__, master=Master(comp=41, level=98))
kit, bass, grit, keys, choir, toy, lead, answer = relay(
    song, low="pulse bass", middle="fold punch", keys="glass keys", voices="vox stab",
    pick="box", lead="ink fuzz", bow="pip stairs", levels=(101, 100, 108, 117, 120, 119, 124, 122), space=51)
CH = voicings("B3 D4 F#4 | A3 C#4 E4 | G3 B3 D4 | F#3 A#3 C#4")
ROOT = ("B1", "A1", "G1", "F#1")


def scissors(flip):
    kicks = ("X..o..X...X..o..", "X....o.X.X....X.")
    back = ("....X..g...gX..o", "..g.X....o..X.x.")
    beat = drums(2, s1=kicks[flip] + kicks[1 - flip], s2=back[flip] + back[1 - flip],
                 s3="xgo6o7g4", s4="..o...x.......x.", s5="....o.......x...", s7=".......g.......o",
                 s9="o3g5g3o4", s11="...............g")
    for t in (4, 12, 20, 28, 31 if flip else 30):
        beat = beat.trick(t, "multiply", (3 if flip else 2) if t < 28 else 5, sound=2)
    return beat.trick(7, "multiply", 4, sound=7).trick(22, "multiply", 3, sound=4)


def music_box(offsets):
    tune = notes((b, s, 1.3, (112, 77, 96)[i % 3], midi(ch[n]) + 12)
                 for b, ch in enumerate(CH) for i, (s, n) in enumerate(zip(offsets, (2, 0, 1, 2, 1, 0))))
    for i, event in enumerate(tune.notes):
        tune = tune.lock(event.step, "pan", (34, 82, 61, 98)[i % 4])
    return tune


A, B = scissors(0), scissors(1)
TICK = music_box((0, 3, 6, 8, 11, 14))
TOCK = music_box((0, 2, 5, 8, 10, 13))
LOW = notes((b, s, length, 105, root) for b, root in enumerate(ROOT) for s, length in ((0, 5), (7, 2), (10, 4)))
EDGE = notes((b, t, 1, v, midi(r) + up) for b, r in enumerate(ROOT)
             for t, v, up in ((3, 109, 12), (6, 89, 19), (9, 107, 24), (14, 98, 12)))
CUT = notes((b, s, 1, 108, midi(ch[i]) + 12) for b, ch in enumerate(CH)
            for s, i in ((1, 1), (4, 2), (7, 0), (12, 1)))
TAIL = notes((b, t, 1.5, 106, midi(ch[n]) + 12) for b, ch in enumerate(CH) for t, n in ((9, 0), (13, 2), (15, 1)))
for i, event in enumerate(CUT.notes):
    CUT = CUT.lock(event.step, "cut", (106, 65, 92, 120)[i % 4]).lock(event.step, "send1", 78 if i % 4 == 3 else 12)
CHORD = stabs(CH, (2, 11), (96, 78), 2)
SHOUT = stabs(CH, (6, 14), (92, 86), 1)
BEND = mod_pat(4, 16, lane(grit, "cut", bars={0: 68, 2: 108, 3: 73}), lane(toy, "send1", bars={0: 21, 3: 73}))
wind = song.part("wind", 8, {keys: held(CH), toy: TICK})
start = song.part("crack", 8, {kit: A, bass: LOW, toy: TICK, grit: EDGE}, mod=BEND)
jump = song.part("jump", 8, {kit: B, bass: LOW, lead: CUT, choir: SHOUT, answer: TAIL})
still = song.part("still", 8, {keys: held(CH), choir: SHOUT, toy: TOCK})
base = {bass: LOW, grit: EDGE, choir: SHOUT, lead: CUT, answer: TAIL}
left = song.part("left", 2, {**base, kit: A, keys: CHORD, toy: TICK}, mod=BEND)
right = song.part("right", 2, {**base, kit: B, keys: CHORD, toy: TOCK}, mod=BEND)
wide = song.part("wide", 4, {**base, kit: B, keys: held(CH), toy: TICK}, mod=BEND)
stop = song.part("spring", 4, {toy: notes([(0, 0, 2, 111, "F#5"), (0, 3, 2, 85, "B4"), (0, 6, 3, 93, "D5"),
                                         (1, 0, 5, 99, "B4")], 4)})
song.order(wind, start, jump, still, left, right, wide, right, left, wide, (left, 4), (right, 4), wide, left, right, stop)

if __name__ == "__main__":
    song.main()
