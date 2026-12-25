#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Window Seat, Side B at 76 BPM. Run python3 tools/demos/window_seat.py --check.

The Wurlitzer holds G and Bb while D slips down to Db. Two bars later C slips
down to B, turning Ab major into minor. The guitar leaves that change to the
flute. On the last pass the flute starts the guitar's tune an octave higher.
"""
from bands.side_b import backbeat, side_b
from songkit import COND, Master, Slot, Song, drums, held, lane, mod_pat, notes, voicings

song = Song("window_seat", "Window Seat — Side B in Eb", 76, "windowseat", band="dusty", groove="swing",
            master=Master(eq=(66, 64, 55), clip=32, comp=35, level=108, fx=Slot("tape", 32, 58, mix=50)),
            about=["Ebmaj9 | Eb9/Db | Abmaj9 | Abm6/9. The guitar leaves a bar for the flute.",
                   "The second verse trades the hats for a shaker and a descending marimba line."])
kit, ep, bass, guitar, flute, keys, wood, piano = side_b(song)

# New projects route every melodic track through COND. Only the marimba follows the Wurlitzer here.
for player in (ep, bass, guitar, flute, keys, piano):
    player.knobs["brain"] = "no"
wood.knobs["brain"] = "harmony"
song.track(COND, about="follow the Wurlitzer", e1=ep.n, e2=3, e3=0, e4=0)

# Keep the outer notes across the first change. The bridge walks back through Gm9 C7b9 Fm9 Bb13.
A = voicings("G3 Bb3 D4 F4 | G3 Bb3 Db4 F4 | G3 Bb3 C4 Eb4 | B3 Eb4 F4 Bb4")
B = voicings("F3 A3 Bb3 D4 | E3 Bb3 Db4 G4 | Ab3 C4 Eb4 G4 | Ab3 C4 D4 G4")
chords = notes([
    (0, 0, 8.5, 78, A[0]), (0, 11, 2, 61, A[0][1:]),
    (1, 0, 5.5, 74, A[1]), (1, 7, 6, 69, A[1]),
    (2, 0, 9, 76, A[2]), (2, 10, 1.5, 56, A[2][2:]),
    (3, 0, 6, 73, A[3]), (3, 8, 4.5, 68, A[3][1:]),
]).pattern(1, 50, 37).nudge(0, 3).nudge(16, 2).nudge(32, 4).nudge(48, 2)
walk = notes([
    (0, 0, 6, 110, "Eb2"), (0, 7, 2, 88, "Bb2"), (0, 10, 3, 103, "Eb2"), (0, 14, 1.5, 86, "D2"),
    (1, 0, 8, 112, "Db2"), (1, 10, 2, 86, "G2"), (1, 13, 2, 94, "Bb1"),
    (2, 0, 6, 113, "Ab1"), (2, 7, 2, 90, "Eb2"), (2, 10, 4, 102, "Ab2"),
    (3, 0, 7, 108, "Ab1"), (3, 8, 3, 96, "B1"), (3, 11, 2, 82, "Bb1"), (3, 14, 1, 76, "D2"),
]).pattern(1, 50, 40)
turn = notes([
    (0, 0, 7, 110, "G1"), (0, 8, 3, 99, "D2"), (0, 13, 2, 85, "B1"),
    (1, 0, 9, 110, "C2"), (1, 11, 2, 96, "G2"), (1, 14, 1.5, 85, "E2"),
    (2, 0, 9, 109, "F2"), (2, 10, 3, 90, "C2"),
    (3, 0, 7, 110, "Bb1"), (3, 8, 2, 96, "F2"), (3, 11, 2, 84, "Ab2"), (3, 14, 1, 86, "D2"),
]).pattern(1, 50, 40)

pick = notes([
    (0, 3, 2.5, 88, "Bb4"), (0, 6, 1, 72, "G4"), (0, 8, 5, 98, "F4"),
    (1, 2, 1.5, 76, "Eb4"), (1, 5, 1, 77, "F4"), (1, 7, 5.5, 94, "G4"),
    (2, 3, 2, 89, "Bb4"), (2, 6, 1, 76, "G4"), (2, 8, 4, 100, "C5"), (2, 13, 2, 80, "Bb4"),
], 4).pattern(1, 50, 32).nudge(8, 2).nudge(40, 3)
reply = notes([(3, 1, 4, 88, "B4"), (3, 6, 2, 75, "Bb4"), (3, 9, 5, 80, "F4")])
high = notes([
    (0, 3, 2, 76, "Bb5"), (0, 6, 1, 67, "G5"), (0, 8, 5, 83, "F5"),
    (1, 2, 2, 70, "Eb5"), (1, 5, 1, 64, "F5"), (1, 7, 6, 76, "G5"),
    (2, 3, 2, 78, "Bb5"), (2, 6, 1, 63, "G5"), (2, 8, 5, 79, "Eb5"),
    (3, 1, 4, 77, "F5"), (3, 6, 2, 69, "Eb5"), (3, 9, 4, 76, "Bb4"),
]).pattern(1, 50, 32)
fills = notes([(0, 13, 2, 86, "D5"), (1, 13, 2, 80, "Db5"), (2, 14, 1, 84, "C5"),
               (3, 2, 3, 92, ("Eb4", "B4")), (3, 10, 3, 85, ("D4", "Bb4"))])
middle = notes([
    (0, 2, 2, 92, "D5"), (0, 5, 1.5, 80, "F5"), (0, 8, 4, 97, "A5"),
    (1, 0, 5, 90, "G5"), (1, 7, 1, 80, "Db5"), (1, 9, 4, 89, "C5"),
    (2, 3, 2.5, 83, "Ab4"), (2, 6, 1, 75, "C5"), (2, 8, 6, 92, "Eb5"),
    (3, 1, 3, 94, "D5"), (3, 6, 1, 73, "C5"), (3, 8, 4, 86, "Bb4"),
]).pattern(1, 50, 36)
beat = backbeat(42, s1="x......o..x....." "x.....g..o...o..", s2="....o.......x..." "....o......g8...",
                s3="5.3.4.3.5.3.4.4g" "5.3.4.2.5.34..3.", s8=".........g......" "...g............")
lift = backbeat(42, s1="x......o..x....g" "x.....o..o...o..", s2="....o.......x...", s5="............g...",
                s3="5.3.4.3.5.3.4.3." "5.3.4.3.5.3.4...", s4="..............3.").chance(15, "2:2", 1)
ticks = drums(2, s9="..3...2...3...2.", s8="................" "............g...")

# Each bar starts the figure on C#5. COND snaps it to the nearest Wurlitzer tone, D, Db, C, then B.
mallets = notes([(0, 3, 2, 87, "C#5"), (0, 7, 1, 68, "Bb4"), (0, 10, 2, 74, "C#5"),
                 (0, 14, 1.5, 72, "Bb4")])
mallets = mallets.pattern(1, 50, 37).chance(7, "2:2").chance(10, "1:2").chance(14, "3:4")

# One eight-bar move across the second verse and the breakdown. Pull the drums
# under the last flute note, then open the keys and catch the guitar's last Bb.
passing = mod_pat(32, 4,
                  lane("mst", "dfilt", "slow_start", bars={0: 64, 2.5: 64, 3.75: 23, 4: 64}),
                  lane(wood, "pan", bars={0: 20, 3.5: 108, 4: 48}),
                  lane(keys, "cut", bars={0: 110, 4: 57, 6.5: 110}),
                  lane(guitar, "send1", "step", bars={0: 26, 6.75: 102, 7.25: 26}))
# Save the fullest echo for the last note of the flute solo.
air = mod_pat(16, 4,
              lane(flute, "send2", bars={0: 34, 2: 62, 3.75: 79}),
              lane(flute, "send1", "step", bars={0: 18, 3.5: 98}))
close = mod_pat(32, 4,
                lane("mst", "mfilt", "slow_start", bars={0: 64, 1: 64, 3.75: 25}),
                lane(guitar, "send2", bars={0: 36, 3: 82}))

long_chords = held(A, len_=15.75, vel=72)
opening = song.part("window", 4, {ep: long_chords, guitar: pick, kit: ticks},
                    mod=mod_pat(8, 16, lane("mst", "mfilt", bars={0: 31, 3: 64})),
                    about="Guitar and Wurlitzer come into focus.")
verse = song.part("ride", 4, {kit: beat, bass: walk, ep: chords, flute: reply})
hook = song.part("seat", 4, {kit: lift, bass: walk, ep: chords, guitar: pick, flute: reply})
bridge = song.part("change", 4, {kit: beat, bass: turn, keys: held(B, len_=11, vel=79), piano: middle})
second = song.part("passing", 4, {**verse.plays, kit: beat + ticks, wood: mallets},
                   kmute={1: [3]}, mod=passing, about="COND moves the marimba down a semitone each bar.")
breakdown = song.part("glass", 4, {keys: held(A, len_=15.75, vel=76), guitar: pick, piano: fills},
                      mod=passing, about="The same MOD pattern continues.")
reprise = song.part("reprise", 4, {**hook.plays, kit: lift.trick(28, "flam", 4, sound=2), ep: long_chords},
                    about="Long chords and a snare flam.")
last = song.part("return", 4, {kit: lift, bass: walk, ep: chords, flute: high, guitar: fills}, mod=air)
end = song.part("home", 4, {
    ep: held([A[2], A[3], A[0], ("G3", "C4", "F4")], len_=15.75, vel=72),
    bass: held([("Ab1",), ("Ab1",), ("Eb2",), ("Eb2",)], len_=10, vel=100),
    guitar: notes([(0, 3, 2, 87, "Bb4"), (0, 6, 1, 77, "G4"), (0, 8, 5, 95, "C5"),
                   (1, 1, 4, 90, "B4"), (1, 6, 2, 75, "Bb4"), (1, 9, 4, 84, "F4"),
                   (2, 0, 8, 94, "Eb4"), (3, 2, 9, 82, ("Bb3", "Eb4"))]),
}, mod=close, about="Ab turns minor once more, then two bars of Eb.")
song.order(opening, verse, hook, bridge, second, breakdown, reprise, last, end)

if __name__ == "__main__":
    song.main()
