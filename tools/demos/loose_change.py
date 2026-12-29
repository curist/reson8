#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Loose Change, Side B at 86 BPM. Run python3 tools/demos/loose_change.py --check.

A two-bar cut in D minor. The second time, the same piano pickup lands on C
major. The marimba repeats the pickup in the gaps. The middle eight stretches
the beat to half time and gives the chords to the Wurlitzer.
"""
from bands.side_b import backbeat, side_b
from songkit import Master, Pump, Slot, Song, drums, held, notes, rest, voicings

song = Song("loose_change", "Loose Change — Side B in D minor", 86, "loosechange", band="dusty", groove="swing",
            master=Master(eq=(65, 66, 57), clip=40, comp=39, pump=Pump(16, "kick", 46, False),
                          fx=Slot("tape", 38, 56, mix=54), level=108),
            about=["Dm9 | G13 | Cmaj9 | A7b9. The last three sixteenths of the piano phrase come back on wood."])
kit, ep, bass, guitar, flute, keys, wood, piano = side_b(song)
# The piano's notes stop as they are let go, as if cut from a record. The middle eight's players ring.
piano.knobs["r"] = 58
# The flute answers the guitar's solo in the middle eight, so it stands as far forward.
flute.knobs["level"] = 112

A = voicings("F3 A3 C4 E4 | F3 A3 B3 E4 | E3 G3 B3 D4 | G3 Bb3 C#4 E4")
B = voicings("A3 C4 D4 F4 | G3 B3 C4 E4 | F3 A3 Bb3 D4 | G3 Bb3 C#4 E4")

# Shorten the second chord to two notes on the retrigger, like catching the end of a sample.
cut = notes([
    (0, 0, 3.5, 90, A[0]), (0, 6, 4, 82, A[0]), (0, 11, 1.5, 63, A[0][2:]),
    (1, 1, 5, 89, A[1]), (1, 7, 1, 68, A[1][2:]), (1, 9, 4, 78, A[1]),
    (2, 0, 3.5, 87, A[2]), (2, 6, 5, 84, A[2]), (2, 11, 1.5, 61, A[2][2:]),
    (3, 1, 5, 84, A[3]), (3, 7, 1, 64, A[3][2:]), (3, 9, 2.5, 79, A[3]), (3, 12, 1, 68, A[3][1:]),
]).pattern(1, 50, 54).nudge(0, 2).nudge(32, 3).lock(55, "cut", 74).lock(57, "cut", 110)
low = notes([
    (0, 0, 4, 112, "D2"), (0, 6, 1, 93, "A2"), (0, 8, 3, 108, "D3"), (0, 13, 2, 83, "A2"),
    (1, 0, 5, 110, "G2"), (1, 7, 2, 95, "D2"), (1, 10, 3, 99, "G1"), (1, 15, .7, 82, "B1"),
    (2, 0, 5, 112, "C2"), (2, 6, 1, 90, "G2"), (2, 8, 4, 105, "C3"), (2, 14, 1, 90, "Bb2"),
    (3, 0, 5, 108, "A2"), (3, 7, 1, 89, "E2"), (3, 9, 3, 99, "A1"), (3, 14, 1, 92, "C#2"),
]).pattern(1, 50, 43)
half_low = notes([(0, 0, 9, 109, "Bb1"), (0, 11, 4, 92, "F2"), (1, 0, 9, 108, "A1"), (1, 10, 4, 95, "E2"),
                  (2, 0, 8, 109, "G1"), (2, 10, 4, 96, "D2"), (3, 0, 7, 107, "A1"), (3, 9, 5, 98, "E2")])

pickup = notes([(0, 13, .8, 78, "A4"), (0, 14, .8, 90, "C5"), (0, 15, .7, 79, "D5")])
theme = notes([
    (0, 0, 5, 104, ("A4", "E5")), (0, 7, 1.5, 86, "D5"), (0, 10, 3, 95, "C5"),
    (1, 1, 3, 98, "B4"), (1, 5, 1, 84, "A4"), (1, 7, 4, 100, "G4"),
    (2, 0, 5, 104, ("G4", "E5")), (2, 7, 1.5, 87, "D5"), (2, 10, 4, 94, "G5"),
    (3, 1, 3, 102, "E5"), (3, 5, 1, 80, "D5"), (3, 7, 4, 93, "C#5"),
])
run_in = rest().then(pickup).pattern(1, 50, 48)
lead = theme + run_in.then(run_in)
answer = notes([
    (0, 13, .8, 86, "A4"), (0, 14, .8, 98, "C5"), (0, 15, .7, 87, "D5"),
    (1, 10, 2, 96, "E5"), (2, 13, 1, 94, "G4"), (2, 15, .7, 85, "B4"),
    (3, 3, 1.5, 86, "Bb4"), (3, 6, 1, 79, "A4"), (3, 10, 2, 97, "E4"),
]).pattern(1, 50, 48)
solo = notes([
    (0, 2, 4, 93, "F4"), (0, 7, 1, 78, "A4"), (0, 9, 5, 97, "C5"),
    (1, 1, 3, 94, "B4"), (1, 5, 1.5, 79, "G4"), (1, 8, 6, 95, "E4"),
    (2, 2, 3, 93, "D4"), (2, 6, 1, 80, "F4"), (2, 8, 4, 96, "A4"), (2, 13, 2, 87, "Bb4"),
    (3, 0, 6, 96, "A4"), (3, 9, 2, 76, "G4"), (3, 12, 3, 93, "E4"),
]).pattern(1, 50, 42)

beat = backbeat(54, s1="x.....o.x....o.." "x......o..x....g", s2="....x.......o..." "....x....g..o...",
                s3="6.3.4.3.5.3.4..3" "5.3.4..35.3.4.3.", s9="...g.......3....")
claps = backbeat(54, s1="x.....o.x....o.." "x..g...o..x.....", s2="....x.......o...", s5="....g.......4...",
                 s3="5.3.4.3.5.3.4..3" "5.3.4..35.3.4...", s4="................" "..............4.")
half = drums(2, s1="x......g..o....." "x.....o....o....", s2="........x.......", s3="5..34..35.3.4.3.",
             s8="..............g." "...3............").pattern(1, 50, 54).nudge(8, 4).nudge(24, 3)
count = drums(1, s8="...g......4.....", s9="4.2.4.3.4.2.4.3.").pattern(1, 50, 54)

intro = song.part("count", 2, {keys: held(A[:2], len_=15.5, vel=82), kit: count, piano: run_in})
verse = song.part("cut", 4, {kit: beat, bass: low, keys: cut, piano: lead})
hook = song.part("coins", 4, {kit: claps, bass: low, keys: cut, piano: lead, wood: answer})
bridge = song.part("half", 4, {kit: half, ep: held(B, len_=15.5, vel=78), bass: half_low, guitar: solo})
echo = song.part("half II", 4, {kit: half, ep: held(B, len_=15.5, vel=78), bass: half_low, flute: solo})
breakdown = song.part("wood", 4, {kit: count, keys: cut, wood: answer, piano: run_in.then(run_in)})
out = song.part("spent", 2, {
    bass: notes([(0, 0, 7, 107, "D2"), (0, 8, 3, 93, "A2"), (1, 0, 9, 105, "D2")]),
    keys: notes([(0, 0, 4, 88, A[0]), (0, 6, 5, 78, A[0]), (1, 0, 14, 76, ("F3", "A3", "B3", "E4"))]),
    wood: pickup.then(notes([(0, 1, 6, 94, "E5")])).pattern(1, 50, 48),
    piano: notes([(0, 0, 7, 94, "F5"), (0, 8, 4, 88, "E5"), (1, 0, 13, 93, ("A4", "D5"))]),
}, about="The pickup runs into a held Dm6/9.")
song.order(intro, verse, hook, verse, bridge, echo, breakdown, verse, hook, out)

if __name__ == "__main__":
    song.main()
