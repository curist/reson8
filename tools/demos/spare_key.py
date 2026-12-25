#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Spare Key. The guitar taps out two short notes and a long one. The trumpet stretches them across the bar."""
from bands.terrace import MIX, floor, terrace
from songkit import Song, held, lane, line, mod_pat, notes, voicings

song = Song("spare_key", "Spare Key — Terrace", 122, "sparekey", band="dusty", groove="swing", master=MIX,
            about=["Gm9 | Ebmaj9 | Cm9 | D7. Four bars without the kick before the horn comes back."])
kit, bass, keys, piano, horn, guitar, pad = terrace(song)

# In the opening the piano's left hand has the bass line.
LEFT = held(voicings("G2 D3 | Eb3 Bb3 | C3 G3 | D3 A3"), every=2, len_=25, vel=89)
CH = voicings("Bb3 D4 F4 A4 | G3 Bb3 D4 F4 | G3 Bb3 D4 Eb4 | F#3 A3 C4 E4")
CUSHION = held(CH, every=2, len_=30, vel=74)
SHORT = notes([(2*i+b, s, ln, v, ch if b == 0 else ch[:3]) for i, ch in enumerate(CH)
               for b, s, ln, v in [(0, 2, 10, 79), (1, 0, 4, 70), (1, 10, 4, 75)]])
INNER = held(voicings("D4 F4 | D4 G4 | Eb4 G4 | E4 F#4"), every=2, len_=31, vel=74)
ROOTS = ("G1", "Eb2", "C2", "D2")
SKIP = [(2, 0, 3, 107, 0), (6, 0, 2, 86, 0), (10, 0, 5, 101, 0)]
HOLD = [(1, 0, 9, 107, 0), (11, 7, 2, 87, 0)]
LOW = line((r, f) for r in ROOTS for f in (SKIP, HOLD))
RUN = line((r, f) for r, iv in zip(ROOTS, (7, -2, 1, -6))
           for f in (SKIP, HOLD + [(14, iv, 1.4, 94, 0)]))

# D-D-A lands on the ninth. A low answer comes in just before the downbeat.
PICK = notes([(0, 3, 1, 98, "D4"), (0, 6, 2, 89, "D4"), (0, 10, 6, 102, "A4"),
              (1, 6, 3, 92, "F4"), (1, 11, 3, 86, "D4"), (1, 15, 4, 89, "Bb3"),
              (2, 6, 2, 91, "D4"), (2, 10, 6, 99, "G4"), (3, 6, 4, 92, "F4"),
              (4, 3, 1, 98, "G3"), (4, 6, 2, 88, "G3"), (4, 10, 6, 105, "D4"),
              (5, 6, 3, 89, "Eb4"), (5, 10, 4, 85, "G4"), (6, 3, 1, 91, "A3"),
              (6, 6, 2, 84, "A3"), (6, 10, 5, 96, "E4"), (7, 3, 3, 83, "D4"),
              (7, 6, 6, 88, "C4")]).nudge(6, 2).nudge(70, 2)
PUNCT = notes([(1, 0, 4, 97, ("Bb4", "D5")), (1, 4, 2, 78, "A4"),
               (3, 10, 3, 98, "Bb4"), (3, 13, 3, 82, "A4"), (4, 0, 6, 91, "G4"),
               (5, 2, 5, 96, ("G4", "Bb4")), (7, 11, 3, 90, "F#4"), (7, 14, 2, 84, "A4")])
BRASS = notes([(0, 2, 3, 93, "D4"), (0, 6, 5, 90, "D4"), (0, 13, 12, 106, "A4"),
               (1, 11, 3, 84, "Bb4"), (2, 0, 10, 101, "G4"), (2, 14, 6, 91, "F4"),
               (3, 6, 6, 84, "D4"), (4, 2, 3, 94, "G4"), (4, 6, 5, 89, "G4"),
               (4, 13, 10, 102, "D5"), (5, 10, 4, 90, "C5"), (6, 0, 6, 93, "A4"),
               (6, 7, 3, 83, "G4"), (6, 10, 10, 98, "F#4"), (7, 6, 5, 84, "D4")])
FILL = notes([(1, 10, 2, 84, "Bb3"), (1, 14, 3, 89, "D4"), (3, 10, 3, 89, "G3"),
              (3, 14, 4, 85, "Bb3"), (5, 9, 3, 86, "G3"), (5, 13, 4, 91, "C4"),
              (7, 10, 2, 85, "A3"), (7, 13, 3, 90, "D4")])
# A four-bar detour through Bb major, then a suspended dominant.
VAMP = held(voicings("A3 C4 Eb4 G4 | A3 C4 D4 F4 | G3 Bb3 D4 F4 | G3 A3 C4 E4"), len_=15, vel=79)
CHANGE = line((r, SKIP) for r in ("F1", "Bb1", "Eb2", "D2"))
BREAK = notes([(0, 0, 7, 104, "C5"), (0, 10, 3, 87, "A4"), (0, 13, 3, 84, "C5"),
               (1, 2, 9, 101, "D5"), (1, 14, 4, 96, "F5"), (2, 3, 3, 84, "D5"),
               (2, 6, 7, 95, "Bb4"), (3, 0, 8, 96, "A4"), (3, 10, 3, 79, "F#4")])
# The piano leaves beat four free for the echo. Bring back the guitar underneath the horn.
FLOAT = notes([(0, 0, 8, 90, "C5"), (0, 13, 3, 80, "A4"), (1, 2, 10, 96, ("F4", "D5")),
               (2, 0, 4, 92, "Bb4"), (2, 6, 3, 83, "A4"), (2, 10, 8, 96, "G4"),
               (3, 5, 3, 92, "F#4"), (3, 9, 2, 76, "D4")])
ECHO = notes([(1, 0, 5, 99, "A5"), (1, 6, 4, 87, "F5"), (2, 10, 3, 90, "D5"),
              (3, 2, 3, 85, "Bb4"), (3, 6, 6, 98, "G4"), (5, 0, 5, 95, "D5"),
              (5, 6, 3, 86, "Bb4"), (6, 12, 5, 93, "A4"), (7, 8, 4, 92, "F#4")])
END = notes([(0, 3, 1, 90, "D4"), (0, 6, 2, 81, "D4"), (0, 10, 8, 96, "A4"),
             (1, 10, 3, 87, "Bb4"), (1, 14, 2, 84, "A4"), (2, 0, 14, 94, "G4")], 4)
BEAT = floor(s5="....4.......4...", s3="..3...3...3...3.")
FULL = floor(s5="....4.......5...", s4="..2.......2.....", s3="......3.......3.", s9="...2.......2...2")
LIGHT = floor(s3="..2.......2.....")
DREAM = mod_pat(8, 16, lane(guitar, "send1", bars={0: 60, 6: 28}), lane("mst", "dfilt", bars={0: 43, 7: 62}))
RISE = mod_pat(32, 4, lane(pad, "cut", bars={0: 42, 5: 69, 7.75: 54}),
               lane(horn, "cut", bars={0: 53, 5: 72, 7.75: 58}))
WAIT = mod_pat(16, 4, lane(piano, "send1", bars={0: 21, 2: 27, 3.5: 87}),
               lane("mst", "dfilt", bars={0: 49, 2: 62, 3.75: 38}))
DIM = mod_pat(8, 16, lane(kit, "level", bars={0: 109, 5: 103, 7: 78}),
              lane(guitar, "send2", bars={0: 32, 7: 68}))

door = song.part("door", 8, {keys: CUSHION, piano: LEFT, guitar: PICK}, mod=DREAM)
hall = song.part("hall", 8, {keys: SHORT, piano: LEFT, horn: BRASS, pad: INNER}, mod=RISE)
dance = song.part("dance", 8, {kit: BEAT, bass: LOW, keys: SHORT, guitar: PICK})
reply = song.part("reply", 8, {kit: FULL, bass: RUN, keys: CUSHION, guitar: PICK, piano: PUNCT})
sing = song.part("sing", 8, {kit: FULL, bass: LOW, keys: SHORT, guitar: FILL, horn: BRASS, pad: INNER}, mod=RISE)
turn = song.part("turn", 4, {kit: LIGHT, bass: CHANGE, keys: VAMP, piano: BREAK})
pause = song.part("pause", 4, {keys: VAMP, piano: FLOAT}, mod=WAIT)
again = song.part("again", 8, {kit: FULL, bass: RUN, keys: SHORT, guitar: PICK, horn: BRASS, piano: ECHO}, mod=RISE)
stairs = song.part("stairs", 8, {kit: BEAT, bass: LOW, keys: SHORT, guitar: PICK, piano: PUNCT}, mod=DIM)
shut = song.part("shut", 4, {keys: held(voicings("G3 Bb3 D4 A4"), every=4, len_=42), guitar: END})
song.order(door, hall, dance, reply, sing, turn, pause, again, stairs, shut)

if __name__ == "__main__":
    song.main()
