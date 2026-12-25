#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Dusk dub: a lo-fi dub at dusk — D minor, 84 BPM, a one-drop riddim that sits and a bass that leads.

The sync programme's features, each doing a dub's job (so a listener hears a tune first and a feature list second):

  Master FX tape   the whole mix on worn tape, its wow moderate (amount 55, mix 70): the lo-fi of the record
  CLIP's drive     55, gluing the mix and rounding the peaks the echoes pile up
  FX I             the dub delay: a dotted eighth with long repeats and a dark tone (the skank, the lead, the snare)
  FX II            a plate reverb, dark, for the pad, the lead and the rim
  THROW track      perc echo on the snare in the fills, perc ring on the rim, melodic echo and ring on the skank
  Insert 2         rumble on the kit (a sub tail between the kicks), univibe on the skank, juno chorus on the keys
  low cut          the skank and the lead (and the pad), so their echoes come back without lows
  the mixer        the mallet is set wet only: it is never heard dry, only through its sends. A scene mutes the
                   bass, the keys and the kit's sounds where a drop is wanted (kmute), and the tracks left out ring out

  T1  Velvet kit   the one-drop: kick and rim together on the third beat, hats in eighths, a ghost shaker
  T2  e-bass       the bass, mono: a long round note and a hop, the line that leads
  T3  clav         the skank on the offbeats (univibe, low cut)
  T4  dusty keys   sparse chords (juno chorus on Insert 2)
  T5  reed         the melodica: a few lines, legato, over the delay
  T6  organ        the bubble, short notes behind the skank
  T7  mallet       pings heard only as echoes (wet only)
  T8  pm pad       the dusk: the intro, the breakdown, the outro

Arrangement (the composer's call, no rounds): the chords are Dm7 - Gm7 - Dm7 - A7 for the verses and the breakdown,
Dm7 - Bbmaj7 - Gm7 - A7 for the second verse and the return, the bass's roots under them. The kit is a one-drop for
the first half and steppers (a kick on every beat) once the song returns. The two drops keep the same riddim playing
and take the sounds away by scene (kmute: the kick and the hats; the bass and the keys muted), so what is left is the
snare, the skank and the delay's returns; the second drop plays one bar and lets the rest ring.
Writes dusk_dub.xy; --check renders it with each paragraph's peaks. Run from anywhere:
python3 tools/demos/dusk_dub.py [--check]"""
from songkit import (BAR, Clip, Master, Slot, Song, drums, held, line, midi, name, notes)

song = Song("dusk_dub", "Dusk dub: a lo-fi dub at dusk, D minor", 84, project="dusk-dub", band="dusty",
            groove="lazy",
            master=Master(eq=(68, 64, 56), clip=55, fx=Slot("tape", 55, 72, mix=70)),
            about=["A one-drop riddim, the e-bass leading, a clav skank on the offbeats, the reed's few lines over a "
                   "dotted-eighth delay.",
                   "Master FX tape (wow, mix 70) and CLIP 55 on the whole mix; FX I the dub delay, FX II a plate; "
                   "the THROW track echoes the snare and the skank.",
                   "Rumble on the kit, univibe on the skank, juno on the keys; the low cut on the skank, the lead and "
                   "the pad (their echoes stay clean).",
                   "The mallet (T7) is wet only: it is heard through its sends alone, in every paragraph. The drops "
                   "mute by scene: the kit's kick and hats, the bass and the keys.",
                   "intro, riddim, verse, dub drop, second verse, breakdown, dub drop 2 (one bar, then only echoes), "
                   "return (steppers), outro; the drop comes back after the return."])

# ---- the tracks ---------------------------------------------------------------------------------------------------
song.track(11, None, "FX I: the dub delay", fx=Slot("delay", 110, 70, 44, mix=96))      # 1/8D, ~16 echoes, dark
song.track(12, None, "FX II: the plate", fx=Slot("plate", 84, 70, 40, mix=84))
kit = song.track(1, None, "Velvet: a round kick, a rim, dusty hats", level=100,
                 params={"d2.send1": 70, "d2.send2": 36, "d8.send1": 52, "d8.send2": 40, "d3.send1": 12,
                         "d4.send1": 30},
                 insert2=Slot("rumble", 42, 40, mix=50))
bass = song.track(2, "e-bass", "the bass", params={"oct": 2}, level=118, pan=64, send1=0, send2=0)
skank = song.track(3, "clav", "the skank", level=96, pan=82, send1=56, send2=30, lowcut=64,
                   insert2=Slot("univibe", 34, 84, 30, mix=100))
keys = song.track(4, "dusty keys", "the keys", level=84, pan=44, send1=20, send2=44,
                  insert2=Slot("juno", 64, 84, mix=80))
lead = song.track(5, "reed", "the melodica", vmode="legato", level=100, pan=60, send1=74, send2=36,
                  lowcut=58, porta=22)
organ = song.track(6, "organ", "the bubble", level=74, pan=96, send1=36, send2=20)
ping = song.track(7, "mallet", "the pings, wet only", level=104, pan=72, send1=112, send2=84, mix="wet")
pad = song.track(8, "pm pad", "the dusk", level=78, pan=64, send1=10, send2=64, lowcut=52)
throw = song.track(10, None, "the throws")

# ---- the harmony: a chord's root (the bass's), the skank's triad, the keys' voicing, the pad's two notes ------------
CH = {
    "Dm7":    ("D2", ("D4", "F4", "A4"), ("F3", "A3", "C4", "E4"), ("D3", "A3")),
    "Gm7":    ("G1", ("Bb3", "D4", "G4"), ("Bb3", "D4", "F4", "A4"), ("G3", "D4")),
    "A7":     ("A1", ("C#4", "E4", "G4"), ("C#4", "E4", "G4", "B4"), ("A3", "E4")),
    "Bbmaj7": ("Bb1", ("Bb3", "D4", "F4"), ("D4", "F4", "A4", "C5"), ("Bb3", "F4")),
}
A = ["Dm7", "Gm7", "Dm7", "A7"]
B = ["Dm7", "Bbmaj7", "Gm7", "A7"]
# the bass's last note of a bar steps to the next bar's root: semitones over this bar's root, by (chord, the next)
APP = {("Dm7", "Gm7"): -5, ("Gm7", "Dm7"): 5, ("Dm7", "A7"): -3, ("A7", "Dm7"): 4, ("Dm7", "Bbmaj7"): -2,
       ("Bbmaj7", "Gm7"): -1, ("Gm7", "A7"): 3}                # (A1 to G1, C2 to D2, B1 to A1, C#2 to D2 ...)


# ---- the bass: a long round note, a hop, space. cells (step, semitones over the root, len, vel); 99 the approach ------
ONE = [(0, 0, 5.5, 120), (8, 0, 3, 116), (12, 7, 1.5, 96), (14, 99, 1.5, 90)]
LEAD = [(0, 0, 5.5, 120), (6, 0, 1, 78), (8, 0, 3, 118), (12, 7, 1.5, 98), (14, 99, 1.5, 92)]
STEP = [(0, 0, 3, 120), (4, 0, 1.5, 96), (6, 12, 1, 86), (8, 0, 3, 118), (12, 7, 1.5, 100), (14, 99, 1.5, 92)]
SOLO = [(0, 0, 3, 118), (6, 12, 1, 84), (8, 0, 2, 112)]
LONG = [(0, 0, 15, 100)]


def bassline(chords, fig, extra=()) -> Clip:
    """fig over each chord's root; extra: (step, semitones, len, vel, cond) notes only on the passes the condition names
    (so a loop's second time round moves)"""
    n = len(chords)
    clip = line((CH[c][0], [(s, APP.get((c, chords[(b + 1) % n]), 7) if iv == 99 else iv, ln, v, 0)
                            for s, iv, ln, v in fig]) for b, c in enumerate(chords))
    plus = notes([(b, s, ln, v, name(midi(CH[c][0]) + iv)) for b, c in enumerate(chords)
                  for s, iv, ln, v, _ in extra], n) if extra else None
    if plus:
        clip = Clip(n, clip.notes + plus.notes)
        for b in range(n):
            for s, _, _, _, cond in extra:
                clip = clip.chance(b * BAR + s, cond)
    return clip


# ---- the skank: short chords on the offbeats; the last bar of a loop pushes ---------------------------------------------
def skanks(chords, vel: int = 98, push: bool = True, cond: str | None = None) -> Clip:
    cells = []
    for b, c in enumerate(chords):
        for i, s in enumerate((2, 6, 10, 14)):
            cells.append((b, s, 0.8, vel if i % 2 == 0 else vel - 12, CH[c][1]))
        if push and b == len(chords) - 1:
            cells.append((b, 15, 0.5, vel - 30, CH[c][1]))
    clip = notes(cells, len(chords))
    return clip.chance((len(chords) - 1) * BAR + 15, cond) if push and cond else clip


def skank_one(chords, vel: int = 100) -> Clip:
    """the second drop's one bar of skank, then rest (the delay carries the other three)"""
    return notes([(0, s, 0.8, vel - 8 * (i % 2), CH[chords[0]][1]) for i, s in enumerate((2, 6, 10, 14))], 4)


# ---- the keys: a chord on the one, answered late; and held for the intro, the breakdown and the outro -------------
def comp(chords, vel: int = 76) -> Clip:
    cells = []
    for b, c in enumerate(chords):
        cells += [(b, 0, 5.5, vel, CH[c][2]), (b, 10, 3, vel - 18, CH[c][2][1:])]
    return notes(cells, len(chords))


def hold(chords, which: int, vel: int = 66, every: int = 1) -> Clip:
    return held([CH[c][which] for c in chords], every=every, len_=15.5, vel=vel)


# ---- the bubble: single tones behind the skank ----------------------------------------------------------------------
def bubble(chords, vel: int = 76) -> Clip:
    cells = []
    for b, c in enumerate(chords):
        tri = CH[c][1]
        for s, k in zip((3, 7, 11, 15), (2, 1, 2, 0)):
            cells.append((b, s, 0.6, vel if s != 15 else vel - 14, name(midi(tri[k]) + 12)))
    return notes(cells, len(chords))


# ---- the melodica: few notes, each given room ----------------------------------------------------------------------------
def tune(*bars, only=()) -> Clip:
    """a line bar by bar; only: (bar, step, len, note, vel, cond) notes for the passes `cond` names (A:B)"""
    cells = [(b, s, ln, v, n) for b, bar in enumerate(bars) for s, ln, n, v in bar]
    cells += [(b, s, ln, v, n) for b, s, ln, n, v, _ in only]
    clip = notes(cells, 4)
    for b, s, _, _, _, cond in only:
        clip = clip.chance(b * BAR + s, cond)
    return clip


# the tune is two bars of a call and its answer over Dm7 - Gm7, then again and over A7 a held E: each time round the
# loop the last bar answers differently (a held note, then a displaced run, then in the return a climb)
L1 = tune([(2, 2, "A4", 92), (6, 2, "D5", 98), (10, 6, "F5", 104)],
          [(4, 2, "E5", 94), (8, 2, "D5", 92), (12, 3, "Bb4", 88)],
          [(2, 2, "A4", 92), (6, 2, "D5", 98), (10, 2, "E5", 96), (13, 2, "F5", 100)],
          [(10, 3, "C#5", 92)],
          only=[(3, 0, 8, "E5", 100, "1:2"), (3, 2, 4, "E5", 98, "2:2"), (3, 7, 2, "G5", 96, "2:2"),
                (1, 15, 1, "A4", 80, "2:2")])
L2 = tune([(0, 3, "D5", 96), (4, 2, "F5", 100), (8, 6, "A5", 106)],
          [(2, 2, "G5", 98), (6, 2, "F5", 96), (10, 6, "D5", 100)],
          [(0, 3, "Bb4", 94), (4, 2, "D5", 98), (8, 2, "F5", 100), (12, 3, "G5", 102)],
          [(10, 6, "C#5", 96)],
          only=[(3, 0, 6, "E5", 100, "1:2"), (3, 8, 2, "G5", 96, "1:2"), (3, 2, 4, "E5", 100, "2:2"),
                (3, 7, 2, "A5", 98, "2:2"), (0, 14, 2, "A5", 90, "2:2")])
L3 = tune([(10, 4, "F5", 94)],                                 # the return: the same tune, higher, three ways
          [(2, 4, "G5", 98), (8, 6, "D5", 96)],
          [(0, 4, "Bb5", 102), (6, 2, "A5", 96), (10, 4, "F5", 98)],
          [(12, 3, "C#5", 90)],
          only=[(0, 2, 6, "A5", 100, "1:3"), (0, 3, 3, "A5", 100, "2:3"), (0, 7, 2, "C6", 98, "2:3"),
                (0, 1, 7, "D6", 104, "3:3"), (3, 0, 10, "E5", 100, "1:3"), (3, 2, 6, "E5", 100, "2:3"),
                (3, 8, 2, "G5", 96, "2:3"), (3, 1, 4, "E5", 102, "3:3"), (3, 5, 2, "G5", 98, "3:3"),
                (3, 9, 4, "A5", 106, "3:3")])
L_OUT = tune([(2, 6, "A4", 84)], [], [(2, 6, "D5", 80)], [(0, 12, "A4", 76)])

# ---- the pings: mallet notes that are only ever heard as echoes (the track is wet only) ------------------------------------
P1 = tune([(10, 2, "A5", 88)], [(6, 2, "D6", 84)], [(12, 2, "F5", 86)], [(2, 2, "E6", 80), (8, 2, "C#6", 80)])
P2 = tune([(6, 2, "D6", 90), (12, 2, "A5", 84)], [(2, 2, "F6", 84)], [(8, 2, "G5", 86), (14, 2, "D6", 80)],
          [(4, 2, "E6", 84), (11, 2, "C#6", 82)])
P_SPARSE = tune([(10, 2, "A5", 84)], [], [(6, 2, "D6", 80)], [])

# ---- the throws: a note is 1 + the throw's bit (4 the perc echo, 12 the perc ring, 20 the melodic echo, 28 its ring) --------
ECHO_P, RING_P, ECHO_M, RING_M = 4, 12, 20, 28
TH_FILL = notes([(3, 12, 4, 100, ECHO_P)], 4)
TH_DROP = notes([(0, 8, 8, 100, RING_P), (2, 10, 4, 100, ECHO_M), (3, 12, 4, 100, ECHO_P)], 4)
TH_DROP2 = notes([(0, 0, 14, 100, RING_M), (3, 12, 4, 100, ECHO_P)], 4)

# ---- the kit: Velvet's one-drop, laid back (lazy groove 45 %) -------------------------------------------------------------
def kit_clip(**s: str) -> Clip:
    return drums(4, **s).pattern(1, 50, 45)


FILL = "................" * 3 + "............x.x."                  # the snare's push in the last bar
ONE_DROP = dict(s1="........x......." * 4, s8="........x..g...." * 4, s3="x.o.x.o.x.o.x.o." * 4,
                s9="..g...g...g...g." * 4)
K_RID = kit_clip(**{**ONE_DROP, "s1": "........x......." * 3 + "........x.....g."})
# a condition's pass counts on while a track keeps the same pattern from one paragraph to the next (a different pattern
# restarts it), so verse 2 has a kit of its own: the tom is on its second pass there and in the verse alike
K_VERSE = kit_clip(**{**ONE_DROP, "s2": FILL, "s4": "................" * 3 + "......o.........",
                      "s6": "................" * 3 + "..........g....."}).chance(58, "2:2", 6)   # (a tom, the second time)
K_VERSE2 = kit_clip(**{**ONE_DROP, "s2": FILL, "s4": "................" * 3 + "......o.........",
                       "s6": "................" * 3 + "........g.g....."}).chance(56, "2:2", 6).chance(58, "2:2", 6)
K_STEP = kit_clip(s1="x...x...x...x..." * 4, s8="........x..g...." * 4, s3="x.o.x.o.x.o.x.o." * 4,
                  s5="................" * 3 + "....x.......x...", s9="..g...g...g...g." * 4, s2=FILL,
                  s4="................" * 3 + "......o.........",
                  s6="................" * 3 + "........g.g.g...").chance(56, "3:3", 6).chance(58, "3:3", 6).chance(60, "3:3", 6)
K_BREAK = kit_clip(s3="g.o.g.o.g.o.g.o." * 4, s1="x..............." + "................" * 3,
                   s8="................" * 3 + "........x.......", s9="..g...g...g...g." * 4)
K_INTRO = kit_clip(s3="g.g.g.g.g.g.g.g." * 4, s9="..g...g...g...g." * 4, s8="................" * 3 + "........g.......")
K_OUT = kit_clip(s3="g.o.g.o.g.o.g.o." * 2 + "g.o.g.o.g.o....." + "................", s8="........x......." * 2 +
                 "................" * 2, s1="........x......." * 2 + "................" * 2)

# ---- the paragraphs ---------------------------------------------------------------------------------------------------
intro = song.part("intro", 4, {kit: K_INTRO, keys: hold(A, 2, 62), pad: hold(A, 3, 60), ping: P_SPARSE},
                  about="the keys hold the chords under the tape, the shaker ticks, a ping answers late")
riddim = song.part("riddim", 8, {kit: K_RID, bass: bassline(A, ONE, [(6, 0, 1, 76, "2:2"), (11, 12, 0.75, 84, "2:2")]), skank: skanks(A), keys: comp(A, 66),
                                 ping: P1},
                   about="the one-drop and the bass, the skank on the offbeats; the pings in the echo")
verse = song.part("verse", 8, {kit: K_VERSE, bass: bassline(A, LEAD, [(11, 12, 0.75, 86, "2:2")]), skank: skanks(A, cond="2:2"), keys: comp(A),
                               organ: bubble(A), lead: L1, ping: P1, throw: TH_FILL},
                  about="the reed's first line over the bubble; a perc echo throw on the snare's push")
drop = song.part("dub drop", 4, {kit: K_VERSE, skank: skanks(A, 104), organ: bubble(A, 70), ping: P2,
                                 throw: TH_DROP},
                 mute=[bass, keys], kmute={1: [1, 3, 4, 9]},
                 about="no kick, hats, bass or keys: the rim and snare, the skank in the delay; throws echo them")
verse2 = song.part("verse 2", 8, {kit: K_VERSE2, bass: bassline(B, LEAD, [(11, 12, 0.75, 86, "2:2")]), skank: skanks(B, cond="2:2"), keys: comp(B),
                                  organ: bubble(B), lead: L2, ping: P2, throw: TH_FILL},
                   about="Dm7 - Bbmaj7 - Gm7 - A7: the second line, higher")
brk = song.part("breakdown", 8, {kit: K_BREAK, bass: bassline(A, LONG), keys: hold(A, 2, 70), pad: hold(A, 3, 68),
                                 lead: L_OUT, ping: P1},
                mute=[skank, organ],
                about="the kit's hats, the bass held, keys and pad under the dusk; the skank and bubble out")
drop2 = song.part("dub drop 2", 4, {kit: K_VERSE, skank: skank_one(["Dm7"]), ping: P2, throw: TH_DROP2},
                  mute=[bass, keys, organ, lead], kmute={1: [1, 3, 4, 9, 2, 8]},
                  about="one bar of skank, then only what rings: the delay, the plate and the pings")
ret = song.part("return", 12, {kit: K_STEP, bass: bassline(B, STEP, [(2, 7, 1, 80, "3:3"), (10, 7, 1, 90, "3:3")]), skank: skanks(B, 102, cond="3:3"), keys: comp(B, 80),
                               organ: bubble(B), lead: L3, ping: P2, throw: TH_FILL},
                about="steppers: a kick on every beat, the bass walking, the reed's tune higher, three ways round")
outro = song.part("outro", 8, {kit: K_OUT, bass: bassline(A, SOLO), keys: hold(A, 2, 66), pad: hold(A, 3, 62),
                               skank: skank_one(["Dm7"], 84), ping: P1, lead: L_OUT},
                  mute=[organ], about="the bass alone with the keys and pad, a last bar of skank, the tape and the echoes ring")

song.order(intro, riddim, verse, drop, verse2, brk, drop2, ret, drop, outro)

if __name__ == "__main__":
    song.main()
