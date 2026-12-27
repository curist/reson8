#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Phase Walk. A four-on-the-floor kick against 15-step toms and a 12-step iron bell.
When the kick drops out, the toms and bell carry the pulse. WEAVE brings in the snare and pitched replies.
"""
from bands.turnstile import turnstile
from songkit import Clip, Master, Pump, Song, drums, lane, mod_pat, notes, weave_pat

song = Song("phase_walk", "Phase Walk, tribal techno in G", 136, "phasewalk", "strings",
            master=Master(eq=(78, 60, 60), comp=39, pump=Pump(34, 2, 43, False), level=125))
kit, low, pluck, sub, keys, vox, stab, wood = turnstile(song)

# The toms answer each other across the end of their 15-step cycle. Only the kick marks the bar.
floor = drums(1, s1="X...8...X...8...")
wheel = drums(1, s6="...6.....7...4..", s7=".4....6....5....").drum_len(6, 15).drum_len(7, 15)
roll = floor + wheel
full = roll + drums(1, s8="..5....6..5....6", s5="....5.......6...")
ring = drums(1, s10="..7..4...6......").drum_len(10, 12).lock(5, "d10.k1", 55)
hiss = drums(2, s4="..6...6...6...7.")
mesh = (ring + hiss).euclid(9, 5, 16, 3, 55)
spark = Clip().euclid(11, 5, 16, 1, 72).euclid(3, 7, 16, 2, 63)
hands = drums(2, s5="....7.......7...", s3="5..4.3..5..4.34.", s9="...5...6...4...5").nudge(11, 2)
climb = drums(2, s2="....6.......7.......6.578.......", s5=".4.5...6.5.4...6",
              s9=".3.5.3.6.3.5.3.6").trick(24, "multiply", 3)
rim = drums(2, s8="...6..4....7...." ".....5.6.....6..", s3="4.3.4.3.4.3.4.3.")
breakdown = drums(2, s6="6...4....7....4.....6.....7.....", s7="..5....6...4.....5.....6.....6..",
                  s8="...6..4...6....5").nudge(3, 2).nudge(19, 2)
pickup = roll + drums(1, s2="............4.56")
stop = drums(2, s1="X...8...X...8...X...8...X.......", s6="...6.....7...4.....6............")

motor = notes([(b, s, ln, v, n) for b, end in enumerate(("D2", "F2", "D2", "G2"))
               for s, ln, v, n in [(2, 1.5, 114, "G1"), (6, 1, 92, "G1"), (9, 1.7, 111, "G1"),
                                   (14, 1.4, 97, end)]])
skip = notes([(0, 2, 4, 110, "G1"), (0, 10, 2, 110, "D2"), (1, 2, 5, 114, "G1"), (1, 11, 4, 105, "F2")])
hook = notes([(0, 3, 1, 89, ("G3", "A#3", "D4")), (0, 6, 0.8, 78, ("G3", "A#3", "D4")),
              (1, 11, 1.5, 91, ("F3", "A3", "D4"))], 2)
high = notes([(0, 3, 1, 92, ("A#3", "D4", "G4")), (0, 6, 1, 82, ("A#3", "D4", "G4")),
              (1, 11, 1.5, 91, ("A3", "D4", "F4")), (1, 14, 1, 82, ("G3", "C4", "D4"))])
sticks = notes([(0, 1, 1, 100, "D4"), (0, 7, 1, 87, "G3"), (0, 10, 1, 98, "A#3"),
                (1, 1, 1, 100, "D4"), (1, 5, 1, 88, "F4"), (1, 9, 1, 105, "G4")])
sweep = mod_pat(16, 8, lane(stab, "cut", bars={0: 38, 4: 83, 7.5: 56}),
                lane(kit, "level", bars={0: 106, 6: 119, 7.5: 114}))
space = mod_pat(16, 8, lane(wood, "send1", bars={0: 18, 6: 69, 7.5: 25}),
                lane("mst", "dfilt", bars={0: 64, 4: 42, 7.5: 62}))

# Keep the 15-step pair on T2 running free. T1 borrows the snare climb on alternate
# sixteenths. T3 keeps its notes but plays the bell's three written hits when cued.
chime = notes([(0, 3, 1, 98, "D5"), (0, 11, 1, 92, "A#4"), (1, 6, 2, 102, "G4")], 2)
kit.weave, kit.weave_cued = (kit, climb, "steps"), True
pluck.weave, pluck.weave_cued = (kit, ring, "pitch"), True
tease = weave_pat(4, (52, [1], 12))
knock = weave_pat(4, (16, [3], 16), (48, [3], 16), (52, [1], 12))
cross = weave_pat(4, (8, [1], 8), (16, [3], 16), (48, [1, 3], 16))

song.part("count", 4, {low: floor, kit: ring})
song.part("drift", 8, {kit: rim + ring, low: roll, sub: motor}, weave=tease)
song.part("grip", 8, {kit: hands + mesh, low: full, sub: motor, stab: hook}, mod=sweep)
song.part("wood", 8, {kit: rim + hiss, low: roll, sub: skip, wood: sticks, pluck: chime}, weave=knock)
song.part("bare", 4, {low: wheel, kit: ring})
song.part("circle", 8, {kit: rim + spark, low: breakdown, wood: sticks, pluck: chime}, mod=space, weave=cross)
song.part("lift", 2, {kit: climb, low: pickup, stab: hook})
song.part("cut", 2, {kit: climb, low: stop, stab: hook.lock(27, "send1", 80)})
song.part("land", 8, {kit: hands + mesh, low: full, sub: motor, stab: high, pluck: chime}, mod=sweep, weave=knock)
song.part("turn", 8, {kit: rim + spark, low: full, sub: motor, stab: hook, wood: sticks, pluck: chime}, weave=cross)
song.part("exit", 4, {kit: hands + ring, low: roll})
song.part("last", 2, {low: stop, stab: hook.lock(27, "send1", 80)})
song.order(*song.parts)

if __name__ == "__main__":
    song.main()
