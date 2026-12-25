#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Sun Ferry, Inlet at 115 BPM. Run python3 tools/demos/sun_ferry.py --check.

The piano keeps coming back to F# over the moving bass. At the break the Wurlitzer slips from C major
to A minor, leaving the piano's F# exposed as the sixth. The bass steps up from D through D# to E.
"""
from bands.inlet import MIX, inlet, pulse
from songkit import Song, drums, held, lane, line, mod_pat, notes, voicings

song = Song("sun_ferry", "Sun Ferry — Inlet in E minor", 115, "sunferry", band="dusty", groove="swing", master=MIX,
            about=["Em9 | Cmaj9 | Gmaj9 | D6/9. Two bars each. The right hand comes in a sixteenth before beat two."])
kit, bass, keys, piano, pad, guitar, hum, wood = inlet(song)

# The second bar of each chord leaves beat one to the kick. On the busier pass a short fifth leads into the next root.
ROOTS = ["E1", "C2", "G1", "D2"]
LONG = [(1, 0, 12, 104, 0)]
PUSH = [(2, 0, 7, 106, 0), (11, 0, 3, 94, 0)]
LOW = line((r, fig) for r in ROOTS for fig in (LONG, PUSH))
ROLL = line((r, fig) for r in ROOTS for fig in ([(1, 0, 6, 108, 0), (9, 0, 4, 98, 0)],
                                                 PUSH + [(15, 7, .75, 72, 0)]))
CH = voicings("G3 B3 D4 F#4 | G3 B3 D4 E4 | A3 B3 D4 F#4 | A3 B3 E4 F#4")
BED = held(CH, every=2, len_=20, vel=72)
TOUCH = notes([(2*i+b, s, ln, v, ch if b == 0 else ch[1:]) for i, ch in enumerate(CH)
               for b, s, ln, v in [(0, 2, 10, 76), (1, 6, 4, 60)]])
AIR = held(voicings("B3 E4 | C4 E4 | B3 D4 | A3 D4"), every=2, len_=33, vel=72)

# B, F#, G. The second time the top note holds for a bar instead of falling straight back.
CALL = notes([(0, 3, 2, 91, "B4"), (0, 6, 3, 81, "F#4"), (0, 10, 6, 96, "G4"),
              (1, 10, 4, 70, "E4"), (2, 3, 2, 93, "B4"), (2, 6, 2, 83, "F#4"),
              (2, 10, 16, 98, "G4")], 4).nudge(10, 2)
ANSWER = notes([(0, 3, 2, 90, "D5"), (0, 6, 3, 87, "B4"), (0, 10, 6, 94, "A4"),
                (1, 6, 6, 72, "G4"), (2, 3, 3, 84, "E4"), (2, 10, 10, 91, "F#4"),
                (3, 10, 3, 68, "A4")])
HOOK = CALL.then(ANSWER)
# In the spaces between calls, catch a higher pair of notes. Save the octave leap for the return.
RIPPLES = HOOK + notes([(1, 2, 5, 69, ("D5", "F#5")), (3, 10, 3, 76, "E5"), (3, 13, 3, 68, "D5"),
                        (5, 1, 4, 72, ("B4", "D5")), (6, 6, 3, 64, "A4"), (7, 13, 3, 75, "B4")])
HIGH = notes([(0, 3, 3, 87, "B5"), (0, 6, 3, 72, "F#5"), (0, 10, 8, 93, "G5"),
              (2, 3, 3, 85, "B5"), (2, 6, 3, 71, "F#5"), (2, 10, 9, 89, "G5"),
              (3, 6, 5, 81, "E5"), (3, 12, 4, 70, "D5")]).then(ANSWER)
PICK = notes([(1, 2, 3, 88, "G3"), (1, 6, 4, 81, "B3"), (3, 11, 4, 89, "E4"),
              (5, 2, 2, 88, "D4"), (5, 5, 3, 78, "B3"), (7, 3, 6, 94, "F#4")])
VOICE = notes([(0, 6, 12, 95, "E4"), (1, 3, 3, 82, "G4"), (1, 6, 8, 93, "B4"),
               (2, 0, 14, 90, "A4"), (2, 14, 9, 88, "G4"),
               (4, 6, 12, 93, "D4"), (5, 3, 3, 81, "G4"), (5, 6, 9, 99, "D5"),
               (6, 0, 6, 90, "B4"), (6, 6, 14, 88, "A4"), (7, 8, 6, 76, "F#4")])
BRIDGE = held(voicings("E3 G3 B3 D4 | E3 G3 B3 C4 | D3 G3 B3 F#4"), every=2, len_=31, vel=79)
BRIDGE = BRIDGE.then(notes([(0, 0, 15, 82, ("D3", "A3", "C4", "E4")),
                            (1, 0, 14, 80, ("F#3", "A3", "B3", "D#4"))]))
TURN = line((r, LONG) for r in ("C2", "C2", "A1", "A1", "G1", "G1", "D2", "D#2"))
SUSPEND = CALL.then(notes([(0, 3, 3, 88, "B4"), (0, 6, 3, 74, "F#4"), (0, 10, 14, 93, "G4"),
                           (2, 2, 6, 82, "E5"), (2, 9, 5, 72, "D5"), (3, 0, 5, 79, "B4"),
                           (3, 6, 6, 85, "F#5")]))
DOTS = notes([(0, 14, 2, 84, "B3"), (1, 7, 1, 64, "E4"), (1, 14, 2, 90, "B3")])
END = notes([(0, 3, 3, 84, "B4"), (0, 6, 3, 76, "F#4"), (0, 10, 7, 85, "G4"),
             (1, 10, 4, 66, "E4"), (2, 3, 3, 72, "B4"), (2, 6, 13, 71, "F#4"), (3, 4, 7, 64, "E4")], 4)
TAP = pulse(s9="..2...2...3...2.")
WALK = pulse(s9="..3...2...3...2.", s8="....5.......4..." "....5......2....", s3="......2.......3.")
WAKE = pulse(s9="..32..2...32..22", s8="....5.......4..." "....5.......4..2", s4="......3.......2.")
BARE = drums(2, s9="..2.......2.....", s8="............3..." "....3...........")
# Clear the last two kicks only on the pass into the break.
EASE = WALK.chance(24, "NOTFILL", 1).chance(28, "NOTFILL", 1)

OPEN = mod_pat(16, 16, lane("mst", "dfilt", "smooth", bars={0: 38, 15: 62}),
               lane(piano, "send1", "slow_end", bars={0: 76, 12: 44}),
               lane(pad, "cut", bars={0: 35, 5: 61, 7: 49}),
               lane(kit, "d1.volume", bars={0: 42, 4: 68, 8: 74}))
ARC = mod_pat(16, 16, lane(pad, "cut", "smooth", bars={0: 42, 10: 68, 15: 48}),
              lane(piano, "send1", "smooth", bars={0: 44, 12: 38, 15: 70}))
EBB = mod_pat(32, 4, lane("mst", "dfilt", "slow_start", bars={0: 64, 5: 63, 7.75: 32}),
              lane(piano, "send1", bars={0: 38, 6: 40, 7.5: 92}),
              lane(bass, "level", bars={0: 117, 6: 117, 7.75: 80}))
HUSH = mod_pat(32, 4, lane(keys, "send2", bars={0: 42, 6: 88, 7: 42}),
               lane("mst", "dfilt", "slow_start", bars={0: 32, 5: 58, 7: 30}),
               lane(piano, "send1", bars={0: 56, 4: 33, 7.5: 96}),
               lane(bass, "level", bars={0: 95, 3: 110, 7: 104, 7.75: 74}))
LIFT = mod_pat(16, 16, lane("mst", "dfilt", "slow_end", bars={0: 52, 3: 64}),
               lane(hum, "cut", "smooth", bars={0: 48, 10: 71, 15: 56}),
               lane(pad, "cut", bars={0: 46, 7: 64, 12: 54, 15: 39}),
               lane(piano, "send2", bars={8: 85, 11: 61, 15: 42}))
LEAVE = mod_pat(8, 16, lane("mst", "dfilt", "smooth", bars={0: 60, 7: 30}),
                lane(piano, "send2", "smooth", bars={0: 50, 7: 88}))

start = song.part("jetty", 8, {kit: TAP, piano: CALL, pad: AIR}, mod=OPEN)
push = song.part("push", 8, {kit: TAP, bass: LOW, piano: HOOK, keys: BED}, mod=OPEN)
cross = song.part("cross", 8, {kit: WALK, bass: LOW, keys: TOUCH, piano: HOOK, wood: DOTS}, mod=ARC)
far = song.part("far", 8, {kit: WALK, bass: ROLL, pad: AIR, piano: RIPPLES, guitar: PICK}, mod=ARC)
sing = song.part("sing", 8, {kit: WAKE, bass: LOW, keys: TOUCH, guitar: PICK, hum: VOICE})
ebb = song.part("ebb", 8, {kit: EASE, bass: LOW, keys: BED, piano: RIPPLES, wood: DOTS}, mod=EBB)
still = song.part("still", 8, {keys: BRIDGE, bass: TURN, piano: SUSPEND, kit: BARE}, mod=HUSH)
run = song.part("run", 8, {kit: WAKE, bass: ROLL, keys: TOUCH, pad: AIR, hum: VOICE, wood: DOTS}, mod=LIFT)
home = song.part("home", 8, {kit: WAKE, bass: ROLL, piano: HIGH, pad: AIR, guitar: PICK, hum: VOICE}, mod=LIFT)
shore = song.part("shore", 8, {kit: TAP, bass: LOW, piano: END, guitar: PICK, keys: BED}, mod=LEAVE)
last = song.part("moor", 4, {piano: END, keys: notes([(0, 0, 46, 74, ("E3", "G3", "B3"))], 4)})
song.order(start, push, cross, far, sing, ebb, still, run, home, shore, last)

if __name__ == "__main__":
    song.main()
