#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Skipping Stones, Inlet at 113 BPM. Run python3 tools/demos/skipping_stones.py --check.

Three, three, two. The marimba starts the rhythm on beat two. The guitar answers halfway through the next bar.
When the kick leaves, the piano takes both parts. The marimba comes back with the piano's high notes.
"""
from bands.inlet import MIX, inlet, pulse
from songkit import Song, drums, held, lane, line, mod_pat, notes, voicings

song = Song("skipping_stones", "Skipping Stones — Inlet in F# minor", 113, "skippingstones", band="dusty",
            groove="swing", master=MIX,
            about=["F#m9 | Aadd9/E | Dmaj9 | Bm9. The break and the first eight bars back use B major."])
kit, bass, keys, piano, pad, guitar, hum, wood = inlet(song)

# Two sets of 3+3+2, the second one split across the bar line. Omit the first attack every other bar.
STONE = notes([(0, 4, 1, 105, "C#4"), (0, 7, 1, 74, "F#4"), (0, 10, 1, 84, "A4"),
               (0, 12, 1, 97, "C#4"), (0, 15, 1, 72, "E4"), (1, 2, 1, 88, "F#4"),
               (1, 7, 1, 69, "C#4"), (1, 10, 1, 87, "A3")]).pattern(1, 50, 20).nudge(4, 2).nudge(12, 3)
# The second pair of bars follows the bass down to D and B. The high pickup only plays before a scene change.
BOUNCE = STONE.then(notes([(0, 4, 1, 97, "A3"), (0, 7, 1, 73, "D4"), (0, 10, 1, 88, "F#4"),
                           (0, 12, 1, 92, "A3"), (0, 15, 1, 66, "C#4"), (1, 2, 1, 85, "D4"),
                           (1, 7, 1, 73, "F#4"), (1, 10, 1, 86, "B3"), (1, 15, 1, 76, "C#5")])
                    .nudge(4, 2).nudge(12, 3).chance(31, "FILL"))
SPRAY = notes([(0, 4, 2, 94, "C#5"), (0, 7, 1, 72, "F#5"), (0, 10, 3, 87, "A5"),
               (1, 2, 2, 89, "E5"), (1, 5, 1, 73, "C#5"), (1, 8, 2, 80, "B4"),
               (2, 4, 2, 91, "A4"), (2, 7, 1, 69, "C#5"), (2, 10, 2, 84, "E5"),
               (3, 2, 2, 89, "D5"), (3, 5, 1, 71, "C#5"), (3, 8, 3, 83, "F#4")]).pattern(1, 50, 20)
ONE = notes([(0, 4, 1, 99, "C#4"), (0, 7, 1, 66, "C#4"), (0, 10, 1, 81, "C#4"),
             (1, 12, 1, 92, "C#4")]).pattern(1, 50, 20)
SKIP = notes([(1, 8, 2, 84, "E4"), (1, 11, 2, 78, "C#4"), (1, 14, 4, 93, "B3")], 2)
MINOR = SKIP.then(notes([(1, 8, 2, 84, "D4"), (1, 11, 2, 72, "C#4"), (1, 14, 2, 94, "F#3")]))
MAJOR = SKIP.then(notes([(1, 8, 2, 84, "D#4"), (1, 11, 2, 72, "C#4"), (1, 14, 2, 94, "F#3")]))
TWO = notes([(0, 2, 2, 90, "F#3"), (0, 5, 2, 77, "C#4"), (0, 8, 5, 92, "A3"),
             (2, 2, 2, 90, "F#3"), (2, 5, 2, 77, "A3"), (2, 8, 5, 92, "D4")], 4) + MINOR

ROOTS = ["F#1", "E1", "D2", "B1"]
STEP = [(2, 0, 4, 107, 0), (9, 0, 5, 103, 0)]
JUMP = [(2, 0, 3, 109, 0), (6, 12, 1.5, 78, 0), (9, 0, 4, 102, 0), (14, 0, 1.5, 90, 0)]
LOW = line((r, STEP) for r in ROOTS)
HIGH = line(zip(ROOTS, (JUMP, STEP, STEP, JUMP)))
CH = voicings("A3 C#4 E4 G#4 | A3 C#4 E4 B4 | A3 C#4 E4 F#4 | A3 C#4 D4 F#4")
CLAVE = notes([(b, s, ln, v, ch if s == 1 else ch[1:]) for b, ch in enumerate(CH)
               for s, ln, v in [(1, 5, 78), (10, 2, 64)]]).pattern(1, 50, 20).nudge(26, 2).nudge(58, 3)
VEIL = held(voicings("A3 C#4 | G#3 C#4 | A3 D4 | F#3 D4"), len_=17, vel=76)
# The melody starts below the marimba. The second answer lands on the major third of B.
HOOK = notes([(0, 10, 7, 96, "A3"), (1, 2, 3, 84, "C#4"), (1, 5, 2, 76, "E4"),
              (1, 8, 10, 98, "F#4"), (2, 3, 6, 88, "E4"), (2, 10, 6, 89, "C#4"), (3, 0, 8, 96, "B3")])
RAISE = notes([(0, 10, 7, 96, "A3"), (1, 2, 3, 84, "C#4"), (1, 5, 2, 76, "E4"),
               (1, 8, 10, 98, "A4"), (2, 3, 6, 88, "G#4"), (2, 10, 6, 89, "F#4"), (3, 0, 9, 94, "D#4")])
BRIGHT = held(voicings("F#3 A3 C#4 | E3 A3 C#4 | F#3 A3 D4 | F#3 B3 D#4"), vel=81)
GLINT = notes([(0, 4, 2, 93, "C#5"), (0, 7, 2, 74, "F#5"), (0, 10, 8, 85, "A5"),
               (1, 8, 2, 88, "E5"), (1, 11, 2, 80, "C#5"), (1, 14, 5, 94, "B4"),
               (2, 4, 2, 94, "A4"), (2, 7, 2, 77, "C#5"), (2, 10, 8, 90, "E5"),
               (3, 8, 2, 84, "D#5"), (3, 11, 2, 72, "C#5"), (3, 14, 2, 91, "F#4")])
# Leave a space for the echo on the second pass. Roll the B major chord up into the first kick.
REFLECT = notes([(0, 4, 5, 87, ("C#4", "C#5")), (0, 10, 9, 82, "A5"),
                 (1, 8, 4, 79, ("C#5", "E5")), (1, 14, 6, 73, "B4"),
                 (2, 4, 3, 82, "A4"), (2, 10, 7, 90, ("C#5", "E5")),
                 (3, 2, 9, 75, "B3"), (3, 5, 8, 78, "F#4"), (3, 8, 7, 86, "D#5"), (3, 11, 5, 82, "F#5")])

TICK = pulse(s3="..3...2...3...2.")
RIM = pulse(s8="............4..." "....5.......5...", s9="..32..3...32..3.", s3="..2.......3.....")
RUSH = pulse(s8="............5..." "....5.......5..2", s9="2232233222322322",
             s4="..3.......3.....", s3="......2.......2.").chance(31, "4:4", 8)
DRIFT = drums(2, s8="....3..........." "............4...", s9="..2...3...2...3.")
GAP = RUSH.chance(28, "NOTFILL", 1).chance(30, "NOTFILL", 3)

CAST = mod_pat(16, 16, lane(wood, "send1", "smooth", bars={0: 20, 7: 78, 11: 24, 15: 48}),
               lane("mst", "dfilt", "slow_end", bars={0: 42, 12: 64}))
PAN = mod_pat(8, 16, lane(wood, "pan", "smooth", bars={0: 78, 3: 36, 7: 78}),
              lane(guitar, "send1", "smooth", bars={0: 32, 6: 67, 7: 32}))
SKIM = mod_pat(32, 4, lane(wood, "pan", bars={0: 78, 3: 48, 7: 88}),
               lane(wood, "send1", bars={0: 28, 5: 42, 7.5: 89}),
               lane("mst", "dfilt", "slow_start", bars={0: 64, 6: 64, 7.75: 29}))
BREAK = mod_pat(32, 4, lane(piano, "send1", bars={0: 43, 3: 39, 4: 82, 6: 76, 7.75: 34}),
                lane(keys, "send2", bars={0: 36, 4: 68, 7: 36}),
                lane("mst", "dfilt", bars={0: 32, 5: 57, 7.75: 64}),
                lane(hum, "level", bars={0: 103, 3: 102, 4: 86, 7: 99}))
BACK = mod_pat(16, 16, lane(pad, "cut", "smooth", bars={0: 36, 12: 64, 15: 48}),
               lane(hum, "send1", "smooth", bars={0: 30, 6: 65, 8: 30, 15: 74}))
OUT = mod_pat(8, 16, lane("mst", "dfilt", "slow_start", bars={0: 64, 7: 28}),
              lane(wood, "send1", "smooth", bars={0: 34, 7: 90}))

first = song.part("one", 8, {kit: TICK, wood: ONE.then(STONE), guitar: MINOR}, mod=CAST)
second = song.part("two", 8, {kit: TICK, wood: BOUNCE, keys: CLAVE, bass: LOW}, mod=CAST)
three = song.part("three", 8, {kit: RIM, wood: STONE, guitar: MINOR, pad: VEIL, bass: HIGH}, mod=PAN)
four = song.part("four", 8, {kit: RIM, wood: ONE, guitar: TWO, hum: HOOK, keys: CLAVE, bass: LOW}, mod=PAN)
five = song.part("five", 8, {kit: GAP, wood: BOUNCE, keys: CLAVE, hum: HOOK, bass: HIGH}, mod=SKIM)
six = song.part("float", 8, {kit: DRIFT, keys: BRIGHT, piano: GLINT.then(REFLECT), hum: RAISE}, mod=BREAK)
seven = song.part("seven", 8, {kit: TICK, bass: LOW, keys: BRIGHT, hum: RAISE, guitar: MAJOR}, mod=BACK)
eight = song.part("eight", 8, {kit: RUSH, bass: HIGH, wood: BOUNCE.then(SPRAY), pad: VEIL, hum: HOOK, guitar: TWO},
                  mod=BACK)
reprise = song.part("reprise", 8, {kit: RIM, wood: SPRAY.then(BOUNCE), guitar: MINOR, pad: VEIL, bass: HIGH}, mod=PAN)
nine = song.part("sink", 8, {kit: RIM, bass: LOW, wood: ONE, pad: VEIL}, mod=OUT)
song.order(first, second, three, four, five, six, seven, eight, reprise, nine)

if __name__ == "__main__":
    song.main()
