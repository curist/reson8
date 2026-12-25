#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Cathedral. 72 BPM. The harp leaves a three-note question hanging over D.
The choir enters above it in four parts. On the return the cello takes the minor third.
Bars 17–48 overlap long releases across changes of harmony, with no drums to hide a clipped tail.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from bands.relay import relay  # noqa: E402
from songkit import Master, Song, held, lane, mod_pat, notes, voicings

song = Song("cathedral", "Cathedral / Relay", 72, "cathedral", "chip",
            source=__file__, master=Master(eq=(68, 62, 64), comp=25, level=104))
kit, floor, cello, piano, choir, harp, flute, violin = relay(
    song, low="abyss", middle="cello", keys="grand", voices="monastery", lead="flute", bow="violin",
    levels=(90, 95, 107, 121, 97, 125, 104, 104), space=105)

NAVE = voicings("D3 A3 E4 | C3 G3 D4 | A#2 F3 C4 | G2 D3 A3")
ARCH = voicings("F4 A4 D5 E5 | E4 G4 C5 D5 | D4 F4 A4 C5 | D4 G4 A4 C5")
LIGHT = voicings("F3 C4 G4 | E3 A3 C4 | D3 A3 F4 | C3 G3 E4")
HIGH = voicings("A4 C5 E5 G5 | G4 C5 D5 E5 | F4 A4 D5 F5 | E4 G4 C5 E5")


def tide(chords, rings, reply):
    bass = notes((b, 0, 16, 92, ch[0]) for b, ch in enumerate(chords))
    inner = notes((b, 6, 13, 83, ch[1]) for b, ch in enumerate(chords))
    top = notes((b, 9, 12, 79, ch[2]) for b, ch in enumerate(rings))
    return {floor: bass, cello: inner, piano: held(chords, len_=16, vel=82),
            choir: held(rings, len_=16, vel=92), violin: top, harp: reply}


ASK = notes([(0, 0, 4, 102, "A4"), (0, 6, 5, 90, "E5"), (0, 10, 6, 112, "D5"),
             (1, 12, 3, 77, "G4"), (2, 0, 4, 95, "A4"), (2, 6, 6, 83, "C5"),
             (2, 10, 5, 107, "D5"), (3, 8, 4, 76, "A4"), (3, 14, 2, 81, "E4")])
ANSWER = notes([(0, 0, 5, 106, "C5"), (0, 6, 4, 83, "G5"), (0, 10, 7, 95, "F5"),
                (1, 8, 7, 92, "E5"), (2, 2, 5, 111, "D5"), (2, 8, 4, 95, "A5"),
                (2, 12, 7, 106, "F5"), (3, 7, 6, 88, "G5"), (3, 13, 3, 92, "E5")])
BREATH = notes([(0, 11, 13, 88, "A5"), (1, 9, 6, 76, "G5"), (2, 3, 14, 90, "F5"),
                (3, 4, 6, 84, "D5"), (3, 11, 4, 76, "C5")])
REPLY = notes([(0, 2, 13, 92, "C6"), (1, 0, 9, 80, "G5"), (1, 10, 8, 95, "E5"),
               (2, 4, 11, 83, "F5"), (3, 2, 10, 90, "G5")])
SWELL = mod_pat(8, 16, lane(choir, "e1", bars={0: 18, 4: 64, 7: 27}),
                lane(violin, "send2", bars={0: 48, 5: 94, 7: 68}), lane(harp, "send1", bars={0: 48, 7: 78}))
SUN = mod_pat(8, 16, lane(choir, "e1", bars={0: 27, 6: 87, 7: 38}),
              lane(choir, "e3", bars={0: 42, 4: 76, 7: 51}), lane(flute, "send2", bars={0: 60, 7: 100}))
A = tide(NAVE, ARCH, ASK)
B = tide(LIGHT, HIGH, ANSWER)
# Keep A ringing under the first two harp replies.
PEDAL = notes([(0, 0, 32, 72, "A3"), (2, 0, 31, 74, "A3")])
door = song.part("door", 4, {harp: ASK, cello: PEDAL})
aisle = song.part("aisle", 8, {piano: A[piano], choir: A[choir], harp: ASK, violin: A[violin]}, mod=SWELL)
rest = song.part("shadow", 4, {piano: B[piano], flute: REPLY})
nave = song.part("nave", 8, {**A, flute: BREATH}, mod=SWELL)
glass = song.part("glass", 8, {**B, flute: REPLY}, mod=SUN)
spire = song.part("spire", 8, {**B, flute: BREATH, violin: held(voicings("E5 G5|C5 E5|A4 F5|G4 E5"), vel=74)}, mod=SUN)
home = song.part("home", 8, {**A, flute: BREATH, cello: notes((b, 0, 16, 91, n)
                 for b, n in enumerate(("F3", "E3", "D3", "A#2")))}, mod=SWELL)
amen = song.part("amen", 4, {harp: notes([(0, 0, 5, 97, "A4"), (0, 6, 4, 87, "E5"),
                                   (0, 10, 7, 93, "D5"), (1, 0, 6, 69, "F4")], 4),
                              choir: notes([(0, 0, 38, 82, ARCH[0])], 4),
                              piano: notes([(0, 0, 32, 87, NAVE[0])], 4)})
song.order(door, aisle, rest, nave, glass, spire, home, amen)

if __name__ == "__main__":
    song.main()
