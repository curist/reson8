#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Halation. Shoegaze in E, 96 BPM. The nylon guitar picks out B and E above a moving bass.
The singer carries each line in one breath and leaves the space after it to the reed. During bars 25-56
steel anticipates the chord change, the five-saw section arrives on it, and a distant choir hangs across it.

The load is in clean effects: a shimmer reverb on the choir, univibes on the saws, the nylon and the reed, a
juno on the steel. With lush S and a 1/8 echo on the sends they take the effects' memory to its last block. The
backing's tails leave the singer a voice, also with the tail pool: past 82 on the guitars, or 72 on the saws and the
choir, the end of the singer's line is cut at the bar lines.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from bands.prism import prism
from songkit import Master, Slot, Song, drums, held, lane, midi, mod_pat, notes, picking, rest, voicings

song = Song("halation", "Halation / Prism", 96, "halation", "strings", source=__file__,
            master=Master(eq=(70, 59, 59), comp=32, level=103))
kit, bass, steel, haze, choir, nylon, singer, reed = prism(
    song, ("e-bass", "steel", "supersaw", "far choir", "nylon", "alto", "ink reed"),
    (109, 110, 114, 95, 127, 127, 113, 116),
    settings={1: dict(params={"d2.send2": 46, "d4.send2": 24}),
              2: dict(vmode="mono", cut=63, r=68),
              3: dict(pan=22, r=82, lowcut=40, insert2=Slot("juno", 3, 70, mix=94)),
              4: dict(e3="5", e2=90, a=58, r=66, cut=69, lowcut=46, send2=74,
                      insert2=Slot("univibe", 22, 52, 0, mix=54)),
              5: dict(volume=127, a=80, r=66, send2=60, lowcut=40,
                      insert2=Slot("reverb", 92, 84, 78, mix=48, mode=11, extras=(56,))),   # (shimmer)
              6: dict(pan=102, r=82, send1=67, insert1=Slot("tremolo", 40, 26, 127, mix=70),
                      insert2=Slot("univibe", 26, 52, 0, mix=50)),
              7: dict(r=94, porta=19, send2=77),
              8: dict(insert2=Slot("univibe", 29, 69, 37, mix=46))},
    echo=Slot("delay", 86, 62, 60, mix=100, extras=(64, None, 0, 0)),
    room=Slot("lush", 96, 92, 64, mix=112, extras=(12, 50)))   # (12: its small type, lush S)


def tied(clip):
    """legato: a note goes on into the next when they are a step apart or less; a longer rest is a breath"""
    ns = clip.notes
    return notes([(*divmod(e.step, 16), n.step - e.step + 0.5 if n and n.step - e.step - e.len <= 1 else e.len,
                   e.vel, e.notes[0]) for e, n in zip(ns, (*ns[1:], None))], clip.bars)


ROOT = ("E2", "C#2", "A1", "B1")
WIDE = voicings("E3 B3 F#4 | C#3 G#3 D#4 | A2 E3 B3 | B2 F#3 C#4")
AIR = voicings("G#3 B3 D#4 F#4 | G#3 B3 C#4 E4 | A3 B3 C#4 E4 | F#3 B3 C#4 D#4")
OPEN = voicings("G#4 B4 E5 | G#4 B4 E5 | A4 B4 E5 | F#4 B4 E5")
PICK = picking(OPEN, (1, 2, 0, 1, 2, 1, 0, 2), vel=(105, 78), len_=2.7)
PICK_UP = picking(OPEN, (2, 1, 0, 2, 1, 0), vel=(107, 83), len_=2.9)
LOW = notes((b, t, gate, vel, midi(root) + n) for b, root in enumerate(ROOT)
            for t, gate, vel, n in ((0, 6.8, 112, 0), (7, 2.8, 91, 0), (10, 5.7, 100, 7)))
WALL = held(WIDE, len_=15.6, vel=88)
HALO = notes((b, 2, 13.4, 81, ch) for b, ch in enumerate(AIR))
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
SUNG_VERSE, SUNG_CHORUS, SUNG_ANSWER = tied(VERSE), tied(CHORUS), tied(ANSWER)
LATE = rest(4).then(ANSWER)
BLOOM = mod_pat(16, 16, lane(haze, "cut", bars={0: 53, 6: 84, 10: 68, 15: 103}),
                lane(choir, "e1", bars={0: 25, 8: 69, 15: 40}), lane(steel, "send2", bars={0: 43, 15: 83}),
                lane(reed, "send1", bars={0: 20, 11: 68, 15: 34}), lane(nylon, "pan", bars={0: 99, 15: 61}))
TIDE = mod_pat(8, 16, lane(haze, "cut", bars={0: 97, 7: 50}), lane(choir, "e1", bars={0: 64, 7: 23}),
               lane(singer, "send2", bars={0: 50, 7: 98}))
window = song.part("window", 4, {nylon: PICK, singer: SUNG_VERSE})
near = song.part("near", 8, {kit: CLOSE, bass: LOW, steel: GUITAR, nylon: PICK, singer: SUNG_VERSE})
blur = song.part("blur", 8, {kit: CRASH, bass: LOW, haze: WALL, choir: HALO, reed: ANSWER}, mod=TIDE)
clear = song.part("clear", 4, {nylon: PICK_UP, singer: SUNG_CHORUS})
band = {bass: LOW, steel: GUITAR, haze: WALL, choir: HALO}
white = song.part("white", 8, {**band, kit: CRASH, nylon: PICK, singer: SUNG_CHORUS, reed: LATE}, mod=BLOOM)
drift = song.part("drift", 8, {**band, kit: CLOSE, nylon: PICK_UP, singer: SUNG_VERSE, reed: LATE}, mod=BLOOM)
burn = song.part("burn", 8, {bass: LOW, haze: WALL, choir: HALO, kit: CRASH, nylon: PICK, singer: SUNG_ANSWER,
                             reed: CHORUS}, mod=BLOOM)
after = song.part("after", 8, {**band, kit: CRASH, nylon: PICK_UP, singer: SUNG_CHORUS, reed: VERSE}, mod=TIDE)
dim = song.part("dim", 4, {haze: held(WIDE[:1], 4, 27, 80), choir: held(AIR[:1], 4, 30, 72),
                           nylon: notes([(0, 2, 7, 93, "B4"), (0, 10, 8, 83, "E5"), (1, 6, 8, 72, "B4")], 4)})
song.order(window, near, blur, clear, white, drift, burn, after, dim)

if __name__ == "__main__":
    song.main()
