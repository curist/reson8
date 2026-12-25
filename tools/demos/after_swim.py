#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""After Swim, Inlet at 111 BPM. Run python3 tools/demos/after_swim.py --check.

The thumb moves under the open E string. A wordless synth line takes over the high notes and the guitar falls
back to two strings. The guitar introduces the B, Bb, A descent in the break. It comes back in the piano ending.
"""
from bands.inlet import MIX, inlet, pulse
from songkit import Song, drums, held, lane, line, mod_pat, notes, voicings

song = Song("after_swim", "After Swim — Inlet in B minor", 111, "afterswim", band="dusty", groove="swing", master=MIX,
            about=["Bm11 | Dmaj9 | Gmaj9 | A9sus4. The refrain starts on G and ends on B minor.",
                   "On the way out G major turns to G minor and the piano comes to rest on Dmaj9."])
kit, bass, keys, piano, pad, guitar, hum, wood = inlet(song)

VERSE = voicings("B2 F#3 A3 D4 | D3 A3 D4 F#4 | G2 D3 B3 F#4 | A2 E3 D4 F#4")
REFRAIN = voicings("G2 D3 B3 F#4 | A2 E3 C#4 F#4 | F#2 C#3 A3 E4 | B2 F#3 A3 D4")


def fingerpick(shapes, thumb_only=False):
    # The thumb anticipates the second bar. Delay the first high note and catch the open E just ahead of beat four.
    cells = []
    for i, (root, fifth, inner, top) in enumerate(shapes):
        cells += [(2*i, 0, 9, 91, root), (2*i, 6, 6, 77, fifth),
                  (2*i, 14, 8, 82, root), (2*i+1, 6, 7, 75, fifth)]
        if not thumb_only:
            cells += [(2*i, 3, 7, 73, inner), (2*i, 9, 3, 88, top), (2*i, 12, 5, 72, "E4"),
                      (2*i+1, 2, 9, (84, 93, 87, 79)[i], top), (2*i+1, 10, 5, 74, inner),
                      (2*i+1, 13, 4, 66, "E4")]
    part = notes(sorted(cells), 8).pattern(1, 50, 12)
    if not thumb_only:
        for i in range(4):
            part = part.nudge(32*i+3, 2).nudge(32*i+12, -2).nudge(32*i+18, (1, -1, 2, 3)[i])
    return part


PICK = fingerpick(VERSE)
THUMB = fingerpick(VERSE, thumb_only=True)
HIGH = fingerpick(REFRAIN)
# As the melody climbs, keep just the high strings between its phrases.
REPLY = notes([(1, 6, 4, 89, "B3"), (1, 9, 5, 81, "D4"), (1, 12, 5, 90, "F#4"),
               (3, 6, 4, 83, "C#4"), (3, 9, 6, 76, "E4"), (3, 12, 5, 85, "F#4"),
               (5, 6, 5, 87, "A3"), (5, 9, 6, 80, "C#4"), (5, 12, 4, 83, "E4"),
               (7, 6, 6, 87, "B3"), (7, 9, 4, 76, "D4"), (7, 12, 7, 86, "E4")]).pattern(1, 50, 12)
# Keep a high E between the chords. Carry lets the other pad voice move without a new attack.
V = voicings("A3 C#4 D4 F#4 | A3 C#4 D4 E4 | A3 B3 D4 F#4 | G3 B3 D4 E4")
R = voicings("A3 B3 D4 F#4 | A3 B3 C#4 F#4 | A3 C#4 E4 G#4 | A3 C#4 D4 F#4")
BED = held(V, every=2, len_=28, vel=74)
WASH = held(voicings("D4 E4 | C#4 E4 | B3 E4 | D4 E4"), every=2, len_=33, vel=69)
LIGHT = held(voicings("D4 F#4 | C#4 F#4 | C#4 E4 | D4 F#4"), every=2, len_=33, vel=73)
CHORDS = notes([(2*i+b, s, ln, v, ch) for i, ch in enumerate(R)
                for b, s, ln, v in [(0, 2, 11, 76), (1, 3, 5, 69)]])
ROOT = [(1, 0, 13, 107, 0)]
LATE = [(1, 0, 6, 105, 0), (10, 0, 4, 92, 0)]
BASS = line((r, fig) for r in ("B1", "D2", "G1", "A1") for fig in (ROOT, LATE))
LIFT = line((r, fig) for r in ("G1", "A1", "F#1", "B1") for fig in (LATE, ROOT))

# A long breath in the fourth bar. The answer enters one eighth before the first phrase did.
SING = notes([(0, 6, 3, 91, "F#4"), (0, 9, 5, 89, "E4"), (0, 14, 10, 99, "D4"),
              (1, 10, 5, 92, "A3"), (2, 1, 5, 80, "B3"), (2, 6, 16, 97, "D4"),
              (4, 4, 4, 96, "F#4"), (4, 8, 6, 88, "E4"), (4, 14, 10, 98, "B4"),
              (5, 10, 4, 90, "A4"), (5, 14, 5, 81, "F#4"), (6, 3, 13, 95, "E4"),
              (7, 6, 3, 74, "D4"), (7, 9, 6, 86, "C#4")])
FLY = notes([(0, 2, 10, 99, "B4"), (0, 12, 3, 86, "A4"), (0, 15, 11, 94, "F#4"),
             (2, 2, 11, 99, "A4"), (2, 13, 3, 86, "B4"), (3, 0, 12, 92, "C#5"),
             (4, 2, 10, 101, "A4"), (4, 12, 3, 87, "F#4"), (4, 15, 10, 92, "E4"),
             (5, 10, 4, 89, "C#4"), (6, 0, 18, 98, "D4"), (7, 4, 7, 80, "B3")])
# The last refrain peaks on E5. Hold the C# over F#m until it resolves up to D over Bm.
SOAR = notes([(0, 2, 10, 97, "B4"), (0, 12, 3, 84, "A4"), (0, 15, 10, 90, "F#4"),
              (2, 2, 8, 94, "A4"), (2, 11, 3, 81, "B4"), (2, 14, 9, 94, "C#5"),
              (3, 7, 6, 99, "E5"), (3, 13, 11, 88, "C#5"), (4, 10, 4, 82, "B4"),
              (4, 14, 9, 94, "A4"), (5, 10, 6, 89, "C#5"), (6, 0, 9, 99, "D5"),
              (6, 9, 4, 83, "A4"), (6, 13, 7, 86, "F#4"), (7, 4, 4, 79, "E4"), (7, 8, 7, 84, "D4")])
ECHO = notes([(1, 12, 4, 84, "A4"), (2, 2, 5, 72, "F#4"), (3, 8, 6, 91, "E5"),
              (5, 11, 3, 81, "F#4"), (5, 14, 6, 78, "A4"), (7, 6, 7, 87, "E4")])
# First four bars of the break belong to the guitar. The synth joins at the turn to G.
FREE = notes([(0, 0, 10, 92, "B2"), (0, 3, 8, 73, "F#3"), (0, 6, 6, 81, "D4"), (0, 9, 5, 86, "E4"),
              (0, 14, 8, 95, "F#4"), (1, 4, 5, 79, "A4"), (1, 10, 7, 84, "F#4"),
              (2, 0, 11, 89, "D3"), (2, 4, 6, 76, "A3"), (2, 7, 6, 82, "C#4"),
              (2, 10, 7, 87, "E4"), (3, 2, 12, 90, ("F#3", "D4")), (3, 13, 4, 67, "A3"),
              (4, 0, 12, 92, "G2"), (4, 5, 7, 74, "D3"), (4, 9, 9, 87, ("B3", "E4")),
              (5, 2, 8, 80, "G3"), (5, 6, 10, 86, ("Bb3", "E4")), (5, 11, 4, 66, "D4"),
              (6, 0, 12, 94, ("D3", "A3")), (6, 6, 7, 76, "F#4"), (6, 12, 8, 85, "E4"),
              (7, 2, 8, 81, "A2"), (7, 6, 5, 73, "E3"), (7, 10, 6, 85, ("B3", "C#4"))])
DUET = notes([(4, 3, 6, 86, "F#4"), (4, 9, 8, 83, "E4"), (5, 2, 10, 92, "D4"),
              (5, 13, 3, 82, "E4"), (6, 0, 10, 95, "F#4"), (6, 11, 5, 85, "E4"),
              (7, 0, 6, 80, "D4"), (7, 6, 7, 86, "C#4")])
KNOCK = notes([(0, 12, 2, 101, "A3"), (1, 4, 2, 96, "E4"), (1, 11, 2, 80, "A3")])
BRUSH = drums(2, s9="..2...3...2...3.", s8="............3..." "................")
SOFT = pulse(s9="..2...3...2...3.", s3="..2.......2.....")
BEAT = pulse(s8="....4.......4..." "....5.......4...", s9="2.32..3.2.32..3.", s3="......2.......3.")
FULL = pulse(s8="....5.......4...", s9="2132223221322232", s4="......3.......3.", s5="............2...")
PULL = FULL.chance(24, "NOTFILL", 1).chance(28, "NOTFILL", 1).chance(28, "NOTFILL", 5)

# One bar each of Gmaj7 and Gm6. The B falls through Bb to A against the D in the piano.
TAIL = notes([(0, 0, 14, 81, ("G3", "B3", "D4", "F#4")), (1, 0, 15, 80, ("G3", "Bb3", "D4", "E4")),
              (2, 0, 27, 80, ("D3", "A3", "C#4", "F#4"))], 4)
OUT = notes([(0, 0, 9, 91, "G2"), (0, 6, 5, 82, "B3"), (0, 12, 5, 76, "E4"),
             (1, 6, 6, 78, "Bb3"), (1, 12, 4, 73, "E4"), (2, 0, 10, 88, "D3"),
             (2, 6, 6, 82, "A3"), (2, 12, 11, 81, "E4")], 4)

IN = mod_pat(16, 16, lane(guitar, "send2", "smooth", bars={0: 68, 9: 32, 15: 42}),
             lane("mst", "dfilt", "slow_end", bars={0: 36, 15: 60}),
             lane(guitar, "e2", bars={0: 42, 6: 69, 10: 54, 15: 59}),
             lane(pad, "cut", bars={0: 34, 5: 54, 7: 38}))
WARM = mod_pat(8, 16, lane(hum, "cut", "smooth", bars={0: 49, 5: 67, 7: 56}),
               lane(hum, "send1", "smooth", bars={0: 28, 6: 38, 7: 72}))
SUN = mod_pat(16, 16, lane(pad, "cut", "smooth", bars={0: 43, 10: 68, 15: 43}),
              lane("mst", "dfilt", "smooth", bars={0: 54, 6: 64, 13: 64, 15: 40}))
SOLO = mod_pat(32, 4, lane(guitar, "send1", bars={0: 24, 2: 36, 3.5: 74, 4: 26, 7: 48}),
               lane(guitar, "pan", bars={0: 62, 3: 60, 5: 46}),
               lane(hum, "send2", bars={4: 82, 6: 46, 7.5: 72}))
PEAK = mod_pat(64, 4, lane(pad, "cut", bars={0: 44, 6: 57, 11: 66, 15.75: 38}),
               lane(hum, "cut", bars={0: 54, 7: 61, 11: 74, 15.75: 52}),
               lane(hum, "send1", bars={0: 28, 6: 52, 8: 25, 14: 32, 15.5: 86}),
               lane("mst", "dfilt", bars={0: 56, 4: 64, 14: 64, 15.75: 45}))
CLOSE = mod_pat(8, 16, lane("mst", "dfilt", "smooth", bars={0: 58, 7: 24}),
                lane(guitar, "send1", "smooth", bars={0: 24, 5: 68, 7: 28}))

porch = song.part("porch", 8, {guitar: PICK, pad: WASH}, mod=IN)
feet = song.part("feet", 8, {guitar: PICK, kit: SOFT, bass: BASS, wood: KNOCK}, mod=IN)
verse = song.part("verse", 8, {guitar: THUMB, keys: BED, bass: BASS, kit: BEAT, hum: SING}, mod=WARM)
lift = song.part("lift", 8, {kit: FULL, bass: LIFT, guitar: HIGH, pad: LIGHT, hum: FLY}, mod=SUN)
turn = song.part("turn", 8, {kit: PULL, bass: LIFT, keys: CHORDS, pad: LIGHT, piano: ECHO, wood: KNOCK}, mod=SUN)
alone = song.part("alone", 8, {guitar: FREE, hum: DUET}, mod=SOLO)
breath = song.part("breath", 8, {kit: BRUSH, keys: BED, guitar: THUMB, hum: SING, pad: WASH}, mod=WARM)
back = song.part("back", 8, {kit: BEAT, bass: BASS, guitar: PICK, keys: BED, wood: KNOCK})
returning = song.part("return", 8, {kit: FULL, bass: LIFT, guitar: HIGH, pad: LIGHT, hum: FLY}, mod=PEAK)
last = song.part("last", 8, {kit: FULL, bass: LIFT, keys: CHORDS, pad: LIGHT, hum: SOAR, guitar: REPLY}, mod=PEAK)
dusk = song.part("dusk", 8, {kit: SOFT, bass: BASS, guitar: PICK, pad: WASH}, mod=CLOSE)
end = song.part("end", 4, {piano: TAIL, guitar: OUT})
song.order(porch, feet, verse, lift, turn, alone, breath, back, returning, last, dusk, end)

if __name__ == "__main__":
    song.main()
