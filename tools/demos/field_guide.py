#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Field Guide, Night Bus at 112 BPM in D dorian. Run python3 tools/demos/field_guide.py --check.

A song that teaches. Each lesson is one or two scenes and adds one thing the sequencer does, over the same four chords
(Dm9 | G13 | Bbmaj9 | A7sus to A7) and the same pluck hook, so the change is the thing you hear. Played from the Song
page it is one piece; on Arrange, press two neighbouring scenes in turn to hear one lesson's before and after.

  1 Steps          beat, hats       a kick, a clap and a shaker, then hats with accents and ghost notes (a step's velocity)
  2 Notes          bass, chords     long and short bass notes, four-note chords on one step
  3 Chance         chance           the same parts never twice alike: % chances, A:B cycles, a FILL roll before a change
  4 Tricks         tricks           ratchets on the hats, flams on the clap, the bass gliding (porta)
  5 Locks, feel    locks            the bass's cutoff locked step by step, late snare ghosts (nudge), the groove's swing
  6 Length, time   poly, pingpong   drums with their own lengths against the bar, the pad at a quarter a step, the pluck's
                                    run played forward then ping-pong
  7 Euclid         euclid           conga, tom and shaker spread by Euclid; the bell's note too
  8 Players        arp              the e-piano's chords arpeggiated, every other bar locked to strum
  9 The conductor  harmony, degree  the bell snaps one figure to each chord; the flute's scale degrees become chord notes
 10 Scenes, mix    drop, gate       a scene mutes the kick and stops the bass (no pattern); the organ through a gate
 11 MOD            sweep, sweep II  one 16-bar MOD pattern across two scenes: the pad opens, the pluck pans, its envelope
 12 Weave          weave            the bass woven by bars with a busier line
    Finale         all, home        everything, then the end

Not here: the time signature (it is the whole project's), throws (played, not saved).
"""
from bands.night_bus import night_bus
from songkit import (COND, Master, Pump, Song, drums, held, lane, line, mod_pat, notes, rest, woven, voicings,
                     Slot)

song = Song("field_guide", "Field Guide — Night Bus in D dorian, a lesson song", 112, "fieldguide", band="keys",
            groove="swing", master=Master(eq=(66, 64, 58), comp=34, pump=Pump(16, "kick", 46, False), level=108),
            about=["Dm9 | G13 | Bbmaj9 | A7sus A7. Twelve lessons, simple to hard, a scene or two each.",
                   "On Arrange, a lesson's scenes sit side by side: press one, then the next, to hear what it adds."])
kit, bass, ep, organ, pad, pluck, flute, bell = night_bus(song)

# The conductor follows the e-piano's chords. The bell snaps to them (harmony), the flute's scale degrees pick their
# notes (degree); every other track plays its own notes.
for t in (bass, ep, organ, pad, pluck):
    t.knobs["brain"] = "no"
bell.knobs["brain"] = "harmony"
flute.knobs["brain"] = "degree"
song.track(COND, about="follows the e-piano", e1=ep.n, e2=2, e3=2, e4=0)       # (D, dorian)
# The pluck's first mod envelope points at its cutoff at amount 0 (64); lesson 11's MOD lane opens it
pluck.params.update({"m1tgt": 10, "m1a": 0, "m1d": 28, "m1s": 0, "m1r": 28, "m1amt": 64})
organ.insert1 = Slot("gate", mix=92)

ROOTS = ["D2", "G1", "Bb1", "A1"]
A = voicings("F3 A3 C4 E4 | F3 A3 B3 E4 | F3 A3 C4 D4 | G3 A3 D4 E4")
A7 = ("G3", "A3", "C#4", "E4")
PAD = voicings("A4 C5 E5 | B4 D5 E5 | A4 D5 F5 | A4 D5 E5")
ORGAN = voicings("A4 C5 E5 F5 | A4 B4 E5 F5 | A4 C5 D5 F5 | A4 C#5 E5 G5")

# ---- lesson 1: steps. Digits are velocities (1 soft .. 9 loud), x 100, o 80, g a ghost at 45 -----------------------
FOUR = dict(s1="x...x...x...x...", s5="....x.......x...")
HATS = dict(s3="6..36..26..36.23", s4="..o...o...o...o.")
k_beat = drums(1, **FOUR, s9="4232423242324232")
k_hats = drums(1, **FOUR, **HATS)

# ---- lesson 2: notes. The root held, the octave and fifth short ------------------------------------------------------
FIG = [(0, 0, 5, 112, 0), (6, 12, 1, 96, 0), (8, 0, 1.5, 104, 0), (11, 7, 1, 92, 0), (14, 12, 1.5, 98, 0)]
b_plain = line((r, FIG) for r in ROOTS)
# A chord on the one held most of the bar and a shorter one after it; the last bar turns A7sus to A7
chords = notes([(0, 0, 6, 88, A[0]), (0, 10, 2, 72, A[0]),
                (1, 0, 6, 86, A[1]), (1, 10, 2, 70, A[1]),
                (2, 0, 6, 88, A[2]), (2, 10, 2, 72, A[2]),
                (3, 0, 6, 86, A[3]), (3, 8, 6, 84, A7)])

# ---- lesson 3: chance. Two bars of drums, ghost hats at 50-70 %, an open hat every fourth pass, a snare roll only in
# the bar before the scene changes (FILL); the bass's pickups at 50 %, a C#2 into D every second pass (2:2) -------
k_chance = drums(2, **FOUR, **HATS, s2="................" "............3579", s9="..g...g...g...g.")
k_chance = (k_chance.chance(2, 60, 9).chance(10, 50, 9).chance(18, 70, 9).chance(26, 40, 9)
            .chance(30, "1:4", 4).chance(28, "FILL", 2).chance(29, "FILL", 2).chance(30, "FILL", 2).chance(31, "FILL", 2))
PICK = FIG + [(3, 7, .5, 82, 0)]
b_chance = line((r, PICK) for r in ROOTS)
b_chance = b_chance.chance(3, 50).chance(19, 50).chance(35, 50).chance(51, 50)
b_chance = (b_chance + notes([(3, 15, .75, 90, "C#2")], 4)).chance(63, "2:2")

# ---- lesson 4: tricks. A ratchet doubles the hat into the bar line, a flam on the second clap, the bass glides up to
# its octave and down into the next bar ------------------------------------------------------------------------------
k_tricks = (drums(2, **FOUR, **HATS).trick(15, "multiply", 2, sound=3).trick(31, "multiply", 4, sound=3)
            .trick(28, "flam", 3, sound=5).trick(30, "rampup", 4, sound=4))
GLIDE = [(0, 0, 5, 112, 0), (6, 12, 1.5, 98, 4), (8, 0, 1.5, 104, 3), (11, 7, 1, 92, 0), (14, 12, 1.5, 98, 2)]
b_tricks = line((r, GLIDE) for r in ROOTS)

# ---- lesson 5: locks and feel. The cutoff locked on each bass note: dark on the root, open on the octave. Ghost snares
# a third of a step late, and the groove's swing at 45 % (the earlier lessons play straight) --------------------------
b_locks = b_plain
for bar in range(4):
    for st, cut in ((0, 46), (6, 96), (8, 58), (11, 74), (14, 104)):
        b_locks = b_locks.lock(bar * 16 + st, "cut", cut)
k_feel = (drums(1, **FOUR, **HATS, s2=".......g.......g").nudge(7, 8).nudge(15, 8).pattern(1, 50, 45))

# ---- lesson 6: length and time. Shaker, blip and conga loop every 3, 5 and 7 steps against the bar; the pad's
# pattern runs at a quarter a step (one bar, four chords: four bars); the pluck's run forward, then ping-pong --------
k_poly = (drums(1, **FOUR, s3="6...6...6...6...", s9="x.g.............", s11="o..g............",
                s8="x..o.3..........").drum_len(9, 3).drum_len(11, 5).drum_len(8, 7).pattern(1, 50, 45))
pads = notes([(0, 0, 3.75, 70, PAD[0]), (0, 4, 3.75, 66, PAD[1]), (0, 8, 3.75, 70, PAD[2]),
              (0, 12, 3.75, 68, PAD[3])]).pattern(4)
RUN = [(0, "A4"), (2, "D5"), (3, "E5"), (5, "G5"), (6, "A5"), (8, "D6"), (10, "E6"), (11, "A5"), (13, "G5"),
       (14, "E5")]
run = notes([(0, s, 1, 84 + 2 * i, n) for i, (s, n) in enumerate(RUN)]).pattern(1, 50, 45)
run_ping = run.direction("pingpong")

# ---- the hook: only A, D, E and G, notes every one of the four chords holds --------------------------------------
hook = notes([(0, 0, 1, 100, "D5"), (0, 3, 1, 84, "A4"), (0, 6, 1.5, 94, "E5"), (0, 8, 1, 90, "D5"),
              (0, 10, 2, 102, "A5"), (0, 13, 1, 86, "E5"),
              (1, 0, 1, 98, "D5"), (1, 3, 1, 82, "A4"), (1, 6, 1.5, 92, "E5"), (1, 8, 2, 100, "G5"),
              (1, 11, 1, 86, "E5"), (1, 13, 2, 90, "D5")])

# ---- lesson 7: Euclid. Conga 3 in 8, low tom 5 in 16 turned by 2, shaker 7 in 16; the bell's D6 5 in 16 -------------
k_euclid = (drums(1, **FOUR, s3="4...4...4...4...").euclid(8, 3, 8, 0, 96).euclid(6, 5, 16, 2, 74)
            .euclid(9, 7, 16, 0, 56).pattern(1, 50, 45))
bell_euc = rest().euclid(1, 5, 16, 0, 84, note="D6")

# ---- lesson 8: players. The chords held a bar each; the player locked to arp (1/16, bounce) on bars 1 and 3 and to
# strum on bars 2 and 4 ---------------------------------------------------------------------------------------------
arp = notes([(b, 0, 15.5, 84, A[b]) for b in range(4)])
for b, pl in enumerate(("arp", "strum", "arp", "strum")):
    arp = arp.lock(b * 16, "player", pl)
arp = arp.lock(0, "p1", 7).lock(0, "p2", 2).lock(32, "p1", 7).lock(32, "p2", 2)       # (1/16, bounce: the lists' numbers)

# ---- lesson 9: the conductor. The bell plays one figure; harmony moves each note to the chord's nearest. The flute
# writes scale degrees (D is the first), and degree plays the chord's note for each ---------------------------------
bell_fig = notes([(0, 0, 2, 70, "A5"), (0, 3, 1, 60, "D6"), (0, 6, 2, 66, "E6"), (0, 10, 3, 64, "A5")]).pattern(1, 50, 45)
DEG = notes([(0, 2, 5, 96, "D5"), (0, 8, 2, 88, "E5"), (0, 11, 4, 94, "F5"),
             (1, 0, 6, 98, "G5"), (1, 8, 3, 86, "F5"), (1, 12, 3, 84, "E5"),
             (2, 2, 8, 94, "F5"), (2, 12, 2, 82, "E5"), (2, 14, 2, 80, "D5"),
             (3, 0, 10, 92, "E5"), (3, 12, 3, 80, "D5")]).pattern(1, 50, 45)

# ---- lesson 10: the organ's chords through Insert 1's gate; the kick muted by the scene ---------------------------
organ_held = held(ORGAN, len_=15.75, vel=74)

# ---- lesson 11: one MOD pattern, 16 steps of a bar, across two 8-bar scenes ---------------------------------------
sweep = mod_pat(16, 16,
                lane(pad, "cut", bars={0: 36, 15: 112}),
                lane(pluck, "pan", bars={0: 30, 4: 98, 8: 30, 12: 98, 15: 64}),
                lane(pluck, "m1amt", "slow_start", bars={0: 64, 15: 108}),
                lane("mst", "dfilt", bars={0: 64, 6: 64, 7: 28, 8: 64}))

# ---- lesson 12: the bass woven by bars with a busier line: its own bar, then the other's ---------------------------
BUSY = [(0, 0, 1.5, 110, 0), (2, 12, .75, 90, 0), (4, 7, 1, 96, 0), (6, 10, 1, 92, 0), (8, 12, 1, 102, 0),
        (10, 7, .75, 88, 0), (12, 5, 1, 94, 0), (14, 3, 1.5, 96, 0)]
b_busy = line((r, BUSY) for r in ROOTS)
b_woven = woven(b_plain, b_busy, "bars")

# ---- the finale's drums: the felt groove with its chances and the Euclid conga ---------------------------------------
k_all = (drums(2, **FOUR, **HATS, s2=".......g.......g" ".......g....3579", s9="..g...g...g...g.")
         .nudge(7, 8).nudge(15, 8).nudge(23, 8).chance(2, 60, 9).chance(18, 70, 9).chance(30, "1:4", 4)
         .chance(28, "FILL", 2).chance(29, "FILL", 2).chance(30, "FILL", 2).chance(31, "FILL", 2)
         .euclid(8, 3, 8, 0, 90).pattern(1, 50, 45))

# ---- the parts --------------------------------------------------------------------------------------------------------
P = song.part
beat = P("beat", 4, {kit: k_beat}, about="1 Steps: kick on every beat, the clap on 2 and 4, a soft shaker.")
hats = P("hats", 4, {kit: k_hats}, about="1 Steps: hats, loud and soft steps.")
bassp = P("bass", 4, {kit: k_hats, bass: b_plain}, about="2 Notes: the bass, long roots, short octaves and fifths.")
chordp = P("chords", 4, {kit: k_hats, bass: b_plain, ep: chords}, about="2 Notes: four-note chords on one step.")
chance = P("chance", 8, {kit: k_chance, bass: b_chance, ep: chords, pluck: hook},
           about="3 Chance: ghost hats and pickups by %, an open hat 1:4, the snare roll only before a change.")
tricks = P("tricks", 8, {kit: k_tricks, bass: b_tricks, ep: chords, pluck: hook},
           about="4 Tricks: ratchets, a flam, the bass's glides.")
locks = P("locks", 8, {kit: k_feel, bass: b_locks, ep: chords, pluck: hook},
          about="5 Locks, feel: the bass's cutoff locked on each note, ghosts late, swing on.")
poly = P("poly", 8, {kit: k_poly, bass: b_plain, pad: pads, pluck: run},
         about="6 Length, time: drums looping on 3, 5, 7 steps; the pad a quarter a step; the run forward.")
ping = P("pingpong", 8, {kit: k_poly, bass: b_plain, pad: pads, pluck: run_ping},
         about="6 Length, time: the same run, ping-pong.")
euc = P("euclid", 8, {kit: k_euclid, bass: b_plain, pad: pads, bell: bell_euc},
        about="7 Euclid: conga 3/8, tom 5/16, shaker 7/16, the bell 5/16.")
arpp = P("arp", 8, {kit: k_feel, bass: b_plain, ep: arp, pad: pads},
         about="8 Players: arp on bars 1 and 3, strum on 2 and 4, locked on the steps.")
harm = P("harmony", 8, {kit: k_feel, bass: b_locks, ep: chords, bell: bell_fig},
         about="9 The conductor: one bell figure, moved to each chord.")
degree = P("degree", 8, {kit: k_feel, bass: b_locks, ep: chords, bell: bell_fig, flute: DEG},
           about="9 The conductor: the flute's scale degrees played as chord notes.")
drop = P("drop", 4, {kit: k_all, organ: organ_held, pad: pads, ep: chords}, stop=[bass], kmute={1: [1]},
         about="10 Scenes, mix: the kick muted by the scene, the bass stopped (no pattern), the organ gated.")
gate = P("gate", 4, {kit: k_all, bass: b_plain, organ: organ_held, pad: pads, pluck: hook},
         about="10 Scenes, mix: the kick and bass back.")
sweep1 = P("sweep", 8, {kit: k_all, bass: b_plain, pad: pads, pluck: hook}, mod=sweep,
           about="11 MOD: the pad opens, the pluck pans and brightens, the drums dip at bar 8.")
sweep2 = P("sweep II", 8, {kit: k_all, bass: b_locks, pad: pads, pluck: hook, organ: organ_held}, mod=sweep,
           about="11 MOD: the same pattern carries on.")
weave = P("weave", 8, {kit: k_all, bass: b_woven, pad: pads, pluck: hook, flute: DEG},
          about="12 Weave: the bass's own bar, then the busier line's.")
alls = P("all", 8, {kit: k_all, bass: b_locks, ep: chords, pad: pads, pluck: hook, flute: DEG, bell: bell_fig},
         about="Finale.")
home = P("home", 4, {
    kit: k_hats,
    bass: notes([(0, 0, 14, 108, "D2"), (2, 0, 15, 100, "D2")], 4),
    ep: notes([(0, 0, 14, 82, A[0]), (2, 0, 30, 76, ("F3", "A3", "B3", "E4"))], 4),
    pad: held([PAD[0], PAD[0], PAD[3], PAD[3]], len_=15.75, vel=62),
    pluck: notes([(0, 0, 1, 96, "D5"), (0, 3, 1, 80, "A4"), (0, 6, 1.5, 90, "E5"), (0, 8, 6, 86, "D5")], 4),
}, about="Dm6/9, held.")
song.order(beat, hats, bassp, chordp, chance, tricks, locks, poly, ping, euc, arpp, harm, degree, drop, gate,
           sweep1, sweep2, weave, alls, home)

if __name__ == "__main__":
    song.main()
