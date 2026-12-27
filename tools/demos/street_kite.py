#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Street Kite. Samba-inspired low drums and two bells meet a jungle break at 164.
WEAVE passes the marimba rhythm to the pluck. The bateria gets eight bars alone.
"""
from bands.turnstile import MIX, turnstile
from songkit import Song, drums, lane, mod_pat, notes, weave_pat

song = Song("street_kite", "Street Kite, samba and jungle in D minor", 164, "streetkite", "strings", master=MIX)
kit, low, pluck, sub, keys, vox, stab, wood = turnstile(song)

# Alternate a shorter high surdo with a heavy low answer on two and four.
stride = drums(2, s6="....8.......X...", s7="6.......7.......", s8="...6..5..4.6..5." "..5..6.4...6..75",
               s9="4.355.364.355.36").nudge(3, 2).nudge(11, 2).nudge(21, 2).nudge(30, -1)
stride = stride.lock(4, "d6.k1", 38).lock(20, "d6.k1", 38).lock(0, "d7.k1", 45).lock(16, "d7.k1", 45)
step = drums(2, s6="....X.....5.8..." "....8.....6.8.6.", s7="7......68....5.." "7..5...67......7",
             s8="...6..5..4.6..5.", s9="4.355.364.355.36").nudge(3, 2).nudge(19, 2)
question = drums(1, s6="8..7..X.........", s7="........6..6..7.", s8="..4..5......5..4")
answer = drums(1, s6="....X.......X...", s7="7.5....67.5....6", s8="...6..6....6..6.")
parade = question.then(answer).then(step).then(stride).then(question).then(
    drums(1, s6="X..X..X.........", s7="........7.7.8.8X"))
bells = drums(2, s10="7..5..6...7..6.." "..6..7..5..7..6.", s3=".3.4.3.5.3.4.3.5")
for i in (3, 10, 18, 24, 30):
    bells = bells.lock(i, "d10.k1", 55)
high = drums(2, s11="...5.....6....5." "..6....5...6....", s4="......6.......6.", s3="3.4.3.5.3.4.3.5.")
flash = drums(2, s10="................" "8..7..X.........", s5="........7..7..8." "..........6...7.",
              s3=".........3.4.3.5" ".3.4.3.5.3.4.3.5")
metal = flash.then(high).then(bells).then(flash)
brush = drums(2, s5="6.445.646.445.65" "6.445.646.445667", s2="...6......7....." "......6......7..")
break_a = drums(2, s1="X......7..8....." "X..7.....8.....6", s2="....8.......X..." "....X......8..7.",
                s3="6.4.5.4.6.435.4.", s5="..4...5..4....5." ".....4.5..5..4..").nudge(7, 1).nudge(21, 2)
break_b = drums(2, s1="X..7......8....6" "..8....7..8.....", s2="....X...6....8.." "....X.......X..7",
                s3="6.4.5.4.6.435.4.", s4="......5.......6.", s5=".....5.4...5..4." ".4....5..4...56.")
# Leave the low drums alone for the first half of each question, then answer in a flurry.
exchange = drums(2, s2="........8..7..8." "....6.......7...", s5=".........4...567" ".4.5..4..4.5..45")
solo = exchange.then(brush).then(drums(2, s2="...6......7....." "......6......7..")).then(exchange)
chop = break_a.then(break_b).then(break_a).then(break_b.trick(28, "multiply", 3).trick(31, "multiply", 2))
signal = drums(2, s2="8..7..X........." "........7..7..8.", s5="........5.5.6.78" "....4....4...56.").lock(30, "d2.send1", 47)
end = drums(2, s1="X..7......8.....X.....X.........", s2="....8.......X......8..X.........")

roots = ("D2", "A1", "G1", "A1")
bass = notes([(i, s, ln, v, n) for i, root in enumerate(roots)
              for s, ln, v, n in [(1, 4, 109, root), (7, 3, 100, root), (12, 3, 96, roots[(i + 1) % 4])]])
changes = [("F3", "A3", "C4", "E4"), ("E3", "G3", "C4", "E4"),
           ("F3", "A3", "A#3", "D4"), ("G3", "A#3", "C#4", "E4")]
comp = notes([(i, s, 2.1, v, chord) for i, chord in enumerate(changes)
              for s, v in ((3, 90), (10 if i % 2 else 9, 77))])
kite = notes([(0, 0, 2, 110, "A4"), (0, 3, 2, 104, "D5"), (0, 6, 4, 113, "E5"),
              (0, 11, 1, 98, "F5"), (0, 14, 2, 104, "E5"), (1, 2, 4, 108, "C5"),
              (2, 0, 2, 110, "A4"), (2, 3, 2, 104, "D5"), (2, 6, 3, 113, "F5"),
              (2, 11, 2, 99, "D5"), (3, 0, 4, 104, "C#5"), (3, 6, 2, 92, "A4")], 4)
sail = notes([(1, 7, 2, 102, "E4"), (1, 10, 3, 105, "G4"), (1, 14, 3, 108, "A4"),
              (3, 8, 2, 99, "G4"), (3, 11, 3, 112, "E4")], 4)
breeze = mod_pat(8, 16, lane(wood, "send1", bars={0: 16, 3: 54, 4: 21, 7: 62}))
lift = mod_pat(16, 8, lane("mst", "dfilt", bars={0: 58, 3: 64, 6: 64, 7.5: 48}))

# The signal first interrupts the break, then plays in full. On the return it
# takes every fourth bar. The pluck borrows the marimba rhythm one phrase at a time.
tail = notes([(0, 9, 2, 95, "F4"), (0, 12, 1, 92, "E4"), (1, 6, 2, 99, "D4"),
              (2, 9, 2, 93, "A#4"), (2, 12, 1, 91, "A4"), (3, 4, 2, 96, "G4")], 4)
kit.weave, kit.weave_cued = (kit, signal, "bars"), True
pluck.weave, pluck.weave_cued = (wood, kite, "pitch"), True
hint = weave_pat(4, (56, [1], 8))
pair = weave_pat(4, (0, [3], 12), (24, [1], 8), (32, [3], 14))
lift_off = weave_pat(4, (0, [3], 16), (32, [3], 12), (48, [1], 16))

song.part("street", 4, {low: stride + bells, wood: kite})
song.part("step", 8, {kit: brush, low: step + bells, keys: comp, sub: bass, vox: sail}, weave=hint)
song.part("flight", 8, {kit: chop, low: stride + high, keys: comp, sub: bass, wood: kite}, mod=breeze, weave=hint)
song.part("wind", 8, {kit: break_b, low: step + bells, sub: bass, vox: sail, pluck: tail}, weave=pair)
song.part("drums", 8, {kit: solo, low: parade + metal}, mod=lift)
song.part("call", 4, {kit: signal, low: question.then(answer) + bells, wood: kite})
song.part("return", 8, {kit: chop, low: step + bells, sub: bass, keys: comp, wood: kite, pluck: tail, vox: sail},
          mod=breeze, weave=lift_off)
song.part("glide", 8, {kit: break_a, low: stride + high, sub: bass, keys: comp, wood: kite}, weave=hint)
song.part("home", 4, {kit: brush, low: stride + bells, wood: kite})
song.part("stop", 2, {kit: end, low: question.then(drums(1, s6="X..8..X.........")),
                      wood: notes([(1, 6, 4, 112, "D5")])})
song.order(*song.parts)

if __name__ == "__main__":
    song.main()
