#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Linen Hours. The piano falls in thirds across D minor. The horn takes the B that turns it into G13."""
from bands.terrace import MIX, floor, terrace
from songkit import Song, drums, held, lane, line, mod_pat, notes, voicings

song = Song("linen_hours", "Linen Hours — Terrace", 119, "linenhours", band="dusty", groove="swing", master=MIX,
            about=["Dm9 | G13 | Cmaj9 | A7b9, two bars each. The last four bars stay on D minor."])
kit, bass, keys, piano, horn, guitar, pad = terrace(song)

# Leave the first eighth to the kick. The second bar climbs to the fifth and back.
ROOTS = ("D2", "G1", "C2", "A1")
LEAN = [(2, 0, 8, 106, 0), (14, 0, 1.5, 87, 0)]
STEP = [(2, 0, 4, 106, 0), (7, 7, 2, 80, 0), (10, 0, 4, 98, 0)]
LOW = line((r, f) for r in ROOTS for f in (LEAN, STEP))
WALK = line((r, f) for r, up in zip(ROOTS, (-6, 4, -4, 4))
            for f in (STEP, STEP + [(15, up, .8, 86, 0)]))
CH = voicings("F3 A3 C4 E4 | F3 A3 B3 E4 | E3 G3 B3 D4 | G3 Bb3 C#4 E4")
BED = held(CH, every=2, len_=26, vel=78)
COMP = notes([(2*i+b, t, ln, v, ch if not b else ch[1:]) for i, ch in enumerate(CH)
              for b, t, ln, v in [(0, 0, 9, 81), (0, 11, 4, 68), (1, 6, 6, 74)]])
TIES = held(voicings("C4 E4 | B3 E4 | B3 D4 | Bb3 C#4"), every=2, len_=31, vel=76)

HEAD = notes([(0, 2, 3, 101, "E5"), (0, 5, 1, 85, "C5"), (0, 6, 8, 99, "A4"),
              (1, 10, 3, 80, "F4"), (1, 13, 2, 85, "A4"), (2, 0, 10, 98, "B4"),
              (2, 14, 5, 84, "G4"), (3, 6, 4, 76, "E4")]).nudge(6, 2)
TAIL = notes([(0, 2, 3, 99, "D5"), (0, 5, 1, 85, "B4"), (0, 6, 7, 98, "G4"),
              (1, 3, 3, 76, "E4"), (1, 6, 4, 87, "G4"), (1, 11, 3, 87, "B4"),
              (2, 2, 9, 95, "Bb4"), (3, 2, 3, 85, "A4"), (3, 6, 6, 89, "C#5")])
TUNE = HEAD.then(TAIL)
HORN = notes([(2, 0, 12, 96, "B4"), (2, 14, 3, 81, "A4"), (3, 2, 8, 89, "G4"),
              (5, 10, 4, 86, "E4"), (6, 2, 6, 93, "G4"), (6, 9, 3, 80, "A4"),
              (6, 12, 9, 92, "Bb4"), (7, 6, 5, 83, "A4")])
ASK = notes([(0, 2, 3, 104, "E5"), (0, 5, 1, 89, "C5"), (0, 6, 8, 102, "A4"),
             (1, 10, 3, 83, "F4"), (1, 13, 2, 85, "A4")], 4)
PAIRS = ASK.then(notes([(0, 2, 3, 100, ("B4", "D5")), (0, 5, 1, 87, "B4"),
                       (0, 6, 8, 96, ("E4", "G4")), (1, 3, 4, 81, "D4")], 4))
PICK = notes([(1, 2, 3, 91, "A3"), (1, 5, 2, 85, "C4"), (1, 7, 3, 91, "E4"),
              (3, 10, 4, 88, "D4"), (3, 14, 2, 80, "B3"), (5, 0, 3, 95, "G3"),
              (5, 3, 4, 83, "B3"), (7, 11, 2, 88, "E4"), (7, 14, 2, 82, "G4")])

# The bridge starts on Bb. Keep A on top through the first change.
BRIDGE = held(voicings("D3 F3 C4 A4 | E3 G3 C4 A4 | E3 G3 Bb3 D4 | E3 G3 Bb3 C#4"),
              every=2, len_=28, vel=78)
SOLO = notes([(0, 0, 12, 97, "F4"), (1, 3, 3, 87, "A4"), (1, 6, 8, 96, "C5"),
              (2, 1, 6, 90, "G4"), (2, 10, 13, 93, "E4"), (4, 3, 2, 85, "G4"),
              (4, 6, 6, 96, "Bb4"), (4, 13, 9, 97, "D5"), (5, 11, 3, 82, "E5"),
              (6, 0, 11, 96, "C#5"), (7, 2, 5, 85, "A4")])
# Cut the rhythm section two beats early. Harmonise the first and third piano notes on the way back.
TURN = line((r, LEAN) for r in ("Bb1", "Bb1", "C2", "C2", "E2", "E2", "A1")).then(
    notes([(0, 2, 5, 98, "A1")]))
RETURN = notes([(0, 2, 3, 109, ("A4", "E5")), (0, 5, 1, 92, "C5"), (0, 6, 9, 105, ("F4", "A4")),
                (1, 10, 3, 84, "F4"), (1, 13, 2, 88, "A4"), (2, 0, 12, 106, ("G4", "B4")),
                (3, 2, 2, 87, "D5"), (3, 5, 1, 77, "E5"), (3, 6, 6, 95, "G5")]).then(TAIL)
END = ASK + notes([(2, 0, 6, 94, "E4"), (2, 6, 12, 86, ("A3", "D4"))], 4)
KICK = floor()
BEAT = floor(s3="..3...2...3...2.", s5="....4.......4...")
CUT = BEAT.then(BEAT).then(BEAT).then(drums(2, s1="x...x...x...x..." "x...x...........",
                                            s3="..3...2...3...2." "..3...2.........",
                                            s5="....4.......4..." "....4..........."))
DANCE = floor(s3="..3.......3.....", s4="......2.......2.", s5="....4.......4...", s8="...........2...." ".......2........")
OPEN = mod_pat(8, 16, lane("mst", "dfilt", bars={0: 39, 7: 62}), lane(piano, "send1", bars={0: 52, 7: 21}))
BEND = mod_pat(32, 4, lane(horn, "cut", bars={0: 55, 4: 70, 7: 58}),
               lane(horn, "send1", bars={0: 27, 6: 31, 7.5: 85}))
CLOSE = mod_pat(8, 16, lane("mst", "dfilt", bars={0: 63, 7: 44}), lane(piano, "send2", bars={0: 43, 7: 79}))

first = song.part("first", 8, {keys: BED, piano: TUNE, pad: TIES}, mod=OPEN)
step = song.part("step", 8, {kit: KICK, bass: LOW, keys: COMP, guitar: PICK})
room = song.part("room", 8, {kit: BEAT, bass: LOW, keys: COMP, piano: TUNE, guitar: PICK})
trade = song.part("trade", 8, {kit: DANCE, bass: WALK, keys: BED, piano: PAIRS, horn: HORN, pad: TIES})
brass = song.part("brass", 8, {kit: CUT, bass: TURN, keys: BRIDGE, horn: SOLO}, mod=BEND)
back = song.part("back", 8, {kit: DANCE, bass: WALK, keys: BED, piano: RETURN, guitar: PICK})
late = song.part("late", 8, {kit: DANCE, bass: WALK, keys: COMP, piano: PAIRS, guitar: PICK, horn: HORN}, mod=BEND)
last = song.part("last", 8, {kit: BEAT, bass: LOW, keys: BED, piano: TUNE}, mod=CLOSE)
stay = song.part("stay", 4, {piano: END, keys: held(voicings("D3 F3 A3 E4"), every=4, len_=42, vel=71)})
song.order(first, step, room, trade, brass, back, late, last, stay)

if __name__ == "__main__":
    song.main()
