#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Funk strut: a funk-rock strut — E minor, 102 BPM, a swung kit that drags its backbeat, a bass that talks, a clav
chanking sixteenths, a clean Wurlitzer under tremolo, a distorted lead that plays the riff and sings the hook.

  T1  Burlap kit   tight kick, a snare that drags a hair late, ghost snares (key 5), hats in swung sixteenths, a ride
                   and a crash for the choruses
  T2  e-bass       the bass, mono: the pocket in the verse, the riff in unison with the lead, eighths in the chorus
                   (autowah on Insert 2: each note quacks)
  T3  ep200        the clean chords, the hybrid's Wurlitzer (PM's e-piano before 2026-12-09): long ones that
                   shimmer, short answers (tremolo on Insert 2, eighths of the tempo)
  T4  clav         the chank: muted sixteenths, a dyad at a time (low cut)
  T5  pulse lead   the voice of the song: the riff, the verse's chant, the hook, the solo (rat on Insert 2, low cut)
  T6  pm brass     the horns: stabs that answer the hook and the lines' last word (low cut)
  T7  pulse lead   the hook an octave up, the final chorus's second and fourth time round (clean)

What each feature is for (a listener hears the song first):

  Master FX chorus   light and wide (mix 34): the room the band plays in, not an effect you pick out. (A room reverb on
                     the whole mix was the other choice: FX II is already the room, and a second one would wash the
                     chank)
  CLIP's drive       75: the band mix's glue, the horns' and the crash's peaks rounded together
  FX I               a 1/16 slap: the clav, the lead's phrases, the rim
  FX II              a room: the snare, the horns, the piano, the lead's tail
  Insert 2           autowah on the bass, tremolo on the piano, rat on the lead
  low cut            the clav, the lead, the piano, the horns and the octave line: the bass has the bottom
  scene mutes        the breakdown takes the kick, the snare, the open hat, the ride and the crash out of the kit
                     (kmute) and the lead and the horns off the stage; its second time round the toms and
                     ghosts build the way back
  nudge              the backbeat's steps (2 and 4) drag late by 4 ticks
  A:B conditions     each loop moves the second time round (the pass table is at the end of the file)

Left out, on purpose: the mixer's wet only and solo (a dry funk band has no part that should be heard only through its
sends), the throws (a band does not throw its parts), the conductor (no track follows it, so it would change nothing
you hear), the weave, and the pump (a live kit does not duck the band).

Arrangement (the composer's call, no rounds): intro 4 (the piano's chords shimmer, the clav, the bass at bar 3), groove 8
(the riff: lead and bass in unison), verse 8 (the pocket, the lead chanting), chorus 8 (C - D - Em, the hook, the horns
answering), verse 2 8, chorus 8, breakdown 8 (no kick, no snare: the piano, the bass, the clav, the toms building
back), solo 12 (three times round, each higher), final chorus 16 (the hook doubled an octave up the
second and fourth time), outro 8 (the riff and a stop, twice).
Writes funk_strut.xy; --check renders it with each paragraph's peaks. Run from anywhere:
python3 tools/demos/funk_strut.py [--check]"""
from songkit import BAR, Clip, Master, Slot, Song, drums, midi, name, notes

song = Song("funk_strut", "Funk strut: a funk-rock strut, E minor", 102, project="funk-strut", band="strings",
            groove="swing",                            # (the band's kit: Burlap, the ghost snare on key 5)
            master=Master(eq=(66, 62, 50), clip=75, fx=Slot("chorus", 34, 52, 14, mix=34, extras=(120,))),
            about=["A funk-rock strut in E minor: a swung kit that drags the backbeat, a talking bass (autowah), a clav "
                   "chanking sixteenths, a clean Wurlitzer under tremolo, a distorted lead (rat) with the riff and the hook.",
                   "Master FX chorus, light and wide (mix 34), and CLIP's drive 75 on the whole mix; FX I a 1/16 slap "
                   "delay, FX II a room; the low cut on the clav, the lead, the piano and the horns.",
                   "The breakdown mutes by scene (the kit's kick, snare, open hat, ride and crash; the lead and the horns) "
                   "and builds back on its second time round.",
                   "intro, groove, verse, chorus, verse 2, chorus, breakdown, solo (three times round), final chorus "
                   "(16 bars), outro (the riff, a stop, the riff, a stop). No mixer wet only: no part wanted it."])

# ---- the tracks ---------------------------------------------------------------------------------------------------
song.track(11, None, "FX I: a slap", fx=Slot("delay", 45, 26, 60, mix=70))              # 1/16, two repeats, a dark tone
song.track(12, None, "FX II: a room", fx=Slot("room", 60, 40, 50, mix=72))
kit = song.track(1, None, "Burlap: tight kick, a late snare, ghosts", level=118,
                 params={"d2.send2": 40, "d5.send2": 16, "d8.send1": 34, "d11.send2": 44, "d10.send2": 20,
                         "d2.k4": 60, "d2.ftype": 1, "d2.cut": 86, "d3.ftype": 1, "d3.cut": 76, "d3.decay": 40,
                         "d4.ftype": 1, "d4.cut": 76, "d9.k1": 50})   # (a darker top: low-pass on the snare and hats (ftype 1: the kit key's filter is off by default), the snare's noise, the shaker)
bass = song.track(2, "e-bass", "the bass", params={"oct": 2}, vmode="mono", level=120, pan=64, send1=0, send2=0,
                  insert2=Slot("autowah", 52, 60, 34, mix=72))
keys = song.track(3, "ep200", "the clean chords", params={"r": 48}, level=88, pan=46, send1=0, send2=34, lowcut=50,
                  insert2=Slot("tremolo", 4, 56, 30, mix=100))
clav = song.track(4, "clav", "the chank", params={"r": 20}, level=92, pan=84, send1=30, send2=12, lowcut=64)
lead = song.track(5, "pulse lead", "the riff, the hook, the solo", vmode="legato", level=104, pan=64, send1=40,
                  send2=30, lowcut=54, insert2=Slot("rat", 60, 48, 80, mix=100))
horn = song.track(6, "pm brass", "the horns", params={"r": 36}, level=96, pan=40, send1=16, send2=34, lowcut=56)
high = song.track(7, "pulse lead", "the hook, an octave up", vmode="legato", level=84, pan=58, send1=30, send2=40,
                  lowcut=60)

# ---- the harmony --------------------------------------------------------------------------------------------------
# a chord: its bass root, its third's semitones (a minor chord's 3, a dominant's 4), the piano's two guide tones, the clav's
# note (the third or the seventh), the horns' top two
CH = {
    "Em7": ("E2", 3, ("G3", "D4"), ("D5",), ("E5", "G5"), ("E3", "B3")),
    "A7":  ("A1", 4, ("G3", "C#4"), ("C#5",), ("E5", "G5"), ("A2", "E3")),
    "B7":  ("B1", 4, ("A3", "D#4"), ("D#5",), ("F#5", "A5"), ("B2", "F#3")),
    "C":   ("C2", 4, ("G3", "E4"), ("B4",), ("C5", "E5"), ("C3", "G3")),
    "D":   ("D2", 4, ("F#3", "A3"), ("C5",), ("D5", "F#5"), ("D3", "A3")),
}
VERSE = ["Em7", "Em7", "A7", "A7"]                      # (the last bar's last beat is B7: each part turns it its way)
CHORUS = ["C", "D", "Em7", "Em7"]                       # (and B7 the second time round)
DEG = {"R": 0, "O": 12, "5": 7, "4": 5, "7": 10, "6": 9}


def deg(d, third: int) -> int:
    """a figure's degree as semitones over the chord's root"""
    return third if d == "3" else DEG[d]


def build(events, bars: int = 4) -> Clip:
    """events: (bar, step, len, vel, note or chord), or the same with a sixth: an A:B condition for that step. A step
    holds one condition, so two events on a step with different ones fail here"""
    clip = notes([e[:5] for e in events], bars)
    conds: dict[int, str | None] = {}
    for e in events:
        st, c = e[0] * BAR + e[1], e[5] if len(e) > 5 else None
        if st in conds and conds[st] != c:
            raise ValueError(f"funk_strut: step {st} has two conditions {conds[st]!r} and {c!r}")
        conds[st] = c
    for st, c in conds.items():
        if c:
            clip = clip.chance(st, c)
    return swung(clip)


def swung(clip: Clip, groove: int = 34) -> Clip:
    """the pattern's options: sixteenths a step, half-step notes, the swing's amount (the project's groove is swing)"""
    return clip.pattern(1, 50, groove)


# ---- the bass: a figure a bar over the bar's root; (step, degree, len, vel) ----------------------------------------------
POCKET = [(0, "R", 2.5, 122), (3, "R", 0.5, 70), (6, "O", 0.5, 100), (8, "R", 1.5, 114), (11, "3", 0.5, 84),
          (12, "5", 1, 104), (14, "4", 0.5, 92), (15, "3", 0.5, 74)]
POCKET2 = [(0, "R", 1.5, 120), (3, "R", 0.5, 74), (4, "7", 0.5, 92), (6, "5", 1, 100), (8, "R", 1.5, 116),
           (10, "O", 0.5, 100), (11, "7", 0.5, 88), (12, "5", 1, 102), (14, "R", 1, 96)]
POCKET_A = [(0, "R", 2, 120), (3, "R", 0.5, 70), (6, "R", 0.5, 86), (7, "O", 0.5, 100), (8, "7", 1.5, 104),
            (10, "5", 0.5, 96)]                                     # (the last bar goes on by its pass: bass_turn)
BUSY = [(0, "R", 1.5, 122), (2, "R", 0.5, 70), (3, "O", 0.5, 100), (5, "7", 0.5, 88), (6, "5", 1, 100),
        (8, "R", 1.5, 116), (10, "R", 0.5, 74), (11, "O", 0.5, 100), (12, "5", 1, 102), (14, "7", 0.5, 90),
        (15, "R", 0.5, 76)]
BUSY_A = BUSY[:7]
DRIVE = [(0, "R", 1.5, 124), (3, "R", 0.5, 80), (4, "R", 1, 104), (6, "O", 0.5, 98), (8, "R", 1.5, 114),
         (11, "R", 0.5, 84), (12, "5", 1, 104), (14, "O", 0.5, 98), (15, "R", 0.5, 70)]
HOLD = [(0, "R", 2, 124), (3, "R", 0.5, 80), (6, "O", 0.5, 100), (8, "R", 1.5, 114)]


def bar_notes(b: int, chord: str, fig, vel: int = 0) -> list:
    root, third = midi(CH[chord][0]), CH[chord][1]
    return [(b, s, ln, v + vel, name(root + deg(d, third))) for s, d, ln, v in fig]


def bassline(chords, figs, extra=()) -> Clip:
    return build([e for b, (c, f) in enumerate(zip(chords, figs)) for e in bar_notes(b, c, f)] + list(extra))


# the last bar's last beat is B7 and then home: B at the beat, E's leading note on the "a" (the first time round), or
# the B on the and and the leading note (the second)
TURN_B = [(3, 12, 1.5, 104, "B1", "1:2"), (3, 14, 1, 110, "D#2", "1:2"),
          (3, 13, 0.5, 96, "B1", "2:2"), (3, 15, 1, 110, "D#2", "2:2")]
TURN_C = [(3, 12, 1, 106, "E2", "1:2"), (3, 11, 0.5, 90, "B1", "2:2"), (3, 13, 0.5, 100, "B1", "2:2"),
          (3, 15, 1, 110, "D#2", "2:2")]

# a loop's last pass before the chorus (the verses, the solo's third) steps B to C, the chorus's bVI, not D# to E
TURN_TO_C = [(3, 12, 1.5, 104, "B1", "1:2"), (3, 14, 1, 110, "D#2", "1:2"),
             (3, 13, 0.5, 96, "B1", "2:2"), (3, 15, 1, 112, "C2", "2:2")]

# ---- the riff: E . . E . . G . A . . G . E . D, the lead's and, two octaves down, the bass's -------------------------------
RIFF = [(0, 0, 1.5, 118), (3, 0, 0.5, 96), (6, 3, 1, 104), (8, 5, 1.5, 112), (11, 3, 0.5, 92), (13, 0, 1, 100),
        (15, -2, 0.5, 90)]
CLIMB = [(8, 1.5, 112, "B4"), (11, 0.5, 96, "D#5"), (12, 1, 106, "F#5"), (14, 2, 116, "E5")]     # B7: the way back to E


def riff_notes(b: int, chord: str, root: str, vel: int = 0, whole: bool = True) -> list:
    """the riff over a chord (Em7 or A7), from its root note; the last bar's second half is CLIMB, not RIFF's"""
    r, third = midi(root), CH[chord][1]
    return [(b, s, ln, v + vel, name(r + (third if iv == 3 else iv))) for s, iv, ln, v in RIFF if whole or s < 8]


def riff_lead(vel: int = 0) -> Clip:
    ev = []
    for b, c in enumerate(VERSE):
        ev += riff_notes(b, c, "E4" if c == "Em7" else "A4", vel, b < 3)
    return build(ev + [(3, s, ln, v + vel, n) for s, ln, v, n in CLIMB])


def riff_bass(vel: int = 6, stop: bool = False) -> Clip:
    """the riff in the bass: the lead's notes, two octaves down; stop: the last bar a hit on the one and nothing after"""
    ev = []
    for b, c in enumerate(VERSE):
        ev += riff_notes(b, c, CH[c][0], vel, b < 3)
    if stop:
        ev = [e for e in ev if e[0] < 3] + [(3, 0, 6, 124, "E1")]
    else:
        ev += [(3, 8, 1.5, 122, "B1"), (3, 11, 0.5, 100, "D#2"), (3, 12, 1, 112, "F#2"), (3, 14, 2, 120, "E2")]
    return build(ev)


# ---- the clav's chank: muted sixteenths, a dyad at a time ------------------------------------------------------------------
CHANK = [(0, 70), (2, 100), (3, 62), (5, 92), (7, 72), (8, 62), (10, 100), (11, 60), (13, 90), (14, 58), (15, 78)]
LITE = [(2, 90), (5, 76), (10, 92), (13, 78)]


def chank(chords, cells=CHANK, vel: int = 0, until: int = 16, extra=(), octave: int = 0) -> Clip:
    """a dyad on each cell's step; `until`: the last bar's cells from step 8 on are left to `extra`"""
    ev = [(b, s, 0.3, v + vel, tuple(name(midi(n) + 12 * octave) for n in CH[c][3])) for b, c in enumerate(chords) for s, v in cells
          if not (b == len(chords) - 1 and s >= until)]
    return build(ev + list(extra))


def turn_chank(vel: int = 0) -> list:
    """the last bar of a verse's loop: the A7 chank to the and of three, then B7's dyad pushed, then home"""
    return [(3, 8, 0.3, 96 + vel, CH["A7"][3]), (3, 11, 0.3, 80 + vel, CH["A7"][3]), (3, 13, 0.3, 94 + vel, CH["B7"][3])]   # (no note on the "a": the bass walks B to C or E there)


# ---- the piano: long chords that shimmer, short answers ----------------------------------------------------------------------
def piano(chords, kind: str, vel: int) -> Clip:
    ev = []
    for b, c in enumerate(chords):
        v = CH[c][2]
        if kind == "verse":
            ev += [(b, 0, 6, vel, v), (b, 10, 1.5, vel + 10, v), (b, 13, 1, vel, v)]
        elif kind == "chorus":
            ev += [(b, 0, 7, vel + 8, v), (b, 8, 5, vel, v), (b, 14, 1.5, vel - 6, v)]
        else:
            ev += [(b, 0, 15.5, vel, v)]
    return build(ev)


# ---- the kit ----------------------------------------------------------------------------------------------------------------
def bars(*per_bar: dict) -> Clip:
    """a kit's bars: each a {sound: 16 characters}, a sound a bar leaves out resting"""
    keys = sorted({k for b in per_bar for k in b})
    for b in per_bar:
        assert all(len(v) == BAR for v in b.values()), b
    return drums(len(per_bar), **{f"s{k}": "".join(b.get(k, "." * BAR) for b in per_bar) for k in keys})


def drag(clip: Clip, ticks: int = 4) -> Clip:
    """the backbeat drags: every bar's steps 4 and 12 (the beats 2 and 4) late by `ticks`; then the pattern's options"""
    for b in range(clip.bars):
        for s in (4, 12):
            clip = clip.nudge(b * BAR + s, ticks)
    return swung(clip, 36)


HAT, HAT8 = "ogogogogogogogog", "ogggogggogggoggg"
KICK, SNARE = "x.....x...x.....", "....X.......X..."
GHOST_A, GHOST_B = "..g....g.g.g..g.", "..g..g.g.g....gg"
GROOVE_A = {1: KICK, 2: SNARE, 3: HAT, 5: GHOST_A}
GROOVE_B = {1: "x.....x...x...x.", 2: SNARE, 3: HAT, 5: GHOST_B}
FILL = {1: "x.....x...x...x.", 2: "....X.......x.xX", 3: "xgogxgogxgog....", 5: "..g....g.g......",
        6: "............x.x.", 7: "..............x."}
SOFT = {3: HAT8, 2: "....x.......x..."}

K_INTRO = drag(bars({3: HAT8, 8: "....g.......g..."}, {3: HAT8, 8: "....g.......g...", 9: "..g...g...g...g."},
                    {1: "x.......x.......", 3: HAT, 2: SNARE}, FILL))
K_GROOVE = drag(bars(GROOVE_A, GROOVE_B, GROOVE_A, FILL))
K_VERSE = drag(bars({**GROOVE_A, **SOFT}, {**GROOVE_B, **SOFT}, {**GROOVE_A, **SOFT},
                    {**FILL, 2: "....x.......x.x.", 3: "ogogogogogog...."}))
K_VERSE2 = drag(bars({**GROOVE_A, 4: "..............g."}, {**GROOVE_B, 4: ".......o........"}, GROOVE_A, FILL)
                .chance(BAR * 3 + 12, "2:2", 6))
CH_BAR = {1: "x.....x.x.....x.", 2: SNARE, 3: "x...x...x...x...", 4: "..o...o...o...o.", 5: "..g.............",
          10: "..o...o...o...o."}
CH_BAR_B = {**CH_BAR, 1: "x.....x.x..x..x.", 5: "..g.....g......."}
CH_FILL = {1: "x.....x.x.x...x.", 2: "....X.......X.xX", 3: "x...x...x.......", 4: "..o...o.........",
           6: "..........x.x...", 7: "............x.xx"}
K_CHORUS = drag(bars({**CH_BAR, 11: "X..............."}, CH_BAR_B, CH_BAR, CH_FILL).chance(0, "1:2", 11))
BRK = {**GROOVE_A, 3: HAT8, 5: "......g.........", 8: "....x.......x...", 9: "g.g.g.g.g.g.g.g."}
# (the scene mutes the kick, the snare, the open hat, the ride and the crash: the hats, the rim, the ghosts and the toms
# are left; the second time round the last bar's toms and a roll of ghosts build the way back)
K_BREAK = drag(bars(BRK, {**BRK, 5: "..g..g.g........"}, BRK,
                    {**BRK, 6: "........x.x.x.xx", 7: "............x.xx", 5: "...g.g.g.g.g...."})
               .chance(BAR * 3 + 8, "2:2", 6).chance(BAR * 3 + 10, "2:2", 6).chance(BAR * 3 + 12, "2:2", 6)
               .chance(BAR * 3 + 14, "2:2", 6).chance(BAR * 3 + 15, "2:2", 6).chance(BAR * 3 + 12, "2:2", 7)
               .chance(BAR * 3 + 14, "2:2", 7).chance(BAR * 3 + 15, "2:2", 7)
               .chance(BAR * 3 + 3, "2:2", 5).chance(BAR * 3 + 5, "2:2", 5).chance(BAR * 3 + 7, "2:2", 5)
               .chance(BAR * 3 + 9, "2:2", 5).chance(BAR * 3 + 11, "2:2", 5))
RIDE = {1: KICK, 2: SNARE, 10: "x.o.x.o.x.o.x.o.", 3: "....x.......x...", 5: GHOST_A}
K_SOLO = drag(bars({**RIDE, 11: "X..............."}, {**RIDE, 1: "x.....x...x...x.", 5: GHOST_B}, RIDE,
                   {1: "x.....x...x...x.", 2: "....X.......X.xX", 10: "x.o.x.o.x.o.x...", 3: "....x.......x...",
                    6: "..........x.x...", 7: "............x.xx"}).chance(0, "1:3", 11))
K_OUTRO = drag(bars(GROOVE_A, GROOVE_B, GROOVE_A, {1: "x...............", 11: "X..............."}))


# ---- the lead: the verse's chant, the hook, the solo -------------------------------------------------------------------------
VERSE_L = [(0, 2, 2, 96, "B4"), (0, 6, 1, 100, "D5"), (0, 7, 1, 104, "E5"), (0, 8, 4, 100, "D5"), (0, 14, 2, 92, "B4"),
           (1, 2, 2, 94, "A4"), (1, 6, 1, 98, "B4"), (1, 7, 1, 102, "D5"), (1, 8, 6, 100, "B4"),
           (2, 0, 2, 100, "C#5"), (2, 3, 1, 104, "E5"), (2, 4, 2, 100, "E5"), (2, 7, 1, 96, "D5"), (2, 8, 2, 98, "C#5"),
           (2, 12, 2, 92, "A4"),
           (3, 0, 3, 94, "A4"), (3, 4, 2, 98, "C#5"), (3, 8, 2, 100, "E5"), (3, 12, 3, 104, "D#5")]
VERSE_L2 = [(0, 0, 2, 96, "G4"), (0, 2, 2, 98, "B4"), (0, 6, 1, 102, "E5"), (0, 7, 1, 106, "G5"), (0, 8, 4, 104, "E5"),
            (0, 14, 2, 94, "D5"),
            (1, 2, 2, 96, "D5"), (1, 6, 1, 100, "E5"), (1, 7, 1, 104, "D5"), (1, 8, 6, 100, "B4"),
            (2, 0, 2, 102, "E5"), (2, 3, 1, 106, "G5"), (2, 4, 2, 104, "E5"), (2, 7, 1, 98, "C#5"), (2, 8, 2, 100, "A4"),
            (2, 12, 2, 94, "C#5"),
            (3, 0, 3, 96, "E5"), (3, 4, 2, 100, "C#5"), (3, 8, 2, 102, "A4"), (3, 12, 3, 106, "D#5")]
PASS2 = [(0, 1, 1, 88, "E5", "2:2"), (1, 14, 2, 96, "D5", "2:2"), (3, 7, 1, 92, "E5", "2:2")]
HOOK = [(0, 0, 2, 112, "E5"), (0, 2, 2, 108, "G5"), (0, 4, 6, 106, "A5"), (0, 10, 2, 98, "G5"), (0, 12, 2, 100, "E5"),
        (0, 14, 2, 96, "D5"),
        (1, 0, 2, 112, "F#5"), (1, 2, 2, 108, "A5"), (1, 4, 6, 104, "B5"), (1, 10, 2, 98, "A5"), (1, 12, 2, 100, "F#5"),
        (1, 14, 2, 96, "E5"),
        (2, 0, 2, 110, "G5"), (2, 2, 2, 106, "B5"), (2, 4, 2, 104, "A5"), (2, 6, 2, 100, "G5"), (2, 8, 6, 104, "E5")]
HOOK_END = [(3, 8, 2, 92, "B4", "1:2"), (3, 11, 1, 96, "D5", "1:2"), (3, 13, 3, 100, "E5", "1:2"),       # (the first time
            (3, 9, 1, 94, "B4", "2:2"), (3, 10, 1, 98, "E5", "2:2"), (3, 12, 2, 104, "F#5", "2:2"),    # round it lands
            (3, 14, 2, 108, "A5", "2:2")]                                            # on E, the second it leans on B7)
HOOK_UP = [(b, s, ln, v - 14, name(midi(n) + 12), "2:2") for b, s, ln, v, n in HOOK if b < 2]

# the solo: bars 1 and 2 and the start of 3 are the same each time round; the rest by its pass, on steps no other uses
SOLO = [(0, 0, 3, 100, "B4"), (0, 4, 1, 98, "D5"), (0, 5, 1, 98, "E5"), (0, 8, 4, 106, "G5"), (0, 14, 2, 96, "E5"),
        (1, 0, 2, 100, "D5"), (1, 2, 1, 98, "E5"), (1, 3, 1, 98, "D5"), (1, 4, 2, 100, "B4"), (1, 8, 6, 104, "A4"),
        (2, 0, 2, 102, "C#5"), (2, 3, 1, 100, "E5"),
        (2, 4, 4, 108, "A5", "1:3"), (2, 8, 2, 100, "G5", "1:3"), (2, 10, 2, 98, "E5", "1:3"),
        (2, 12, 4, 100, "C#5", "1:3"), (3, 0, 4, 100, "A4", "1:3"), (3, 4, 2, 102, "C#5", "1:3"),
        (3, 6, 2, 104, "E5", "1:3"), (3, 8, 4, 104, "C#5", "1:3"), (3, 13, 3, 108, "D#5", "1:3"),
        (2, 5, 1, 104, "A5", "2:3"), (2, 7, 1, 106, "B5", "2:3"), (2, 9, 3, 110, "C#6", "2:3"),
        (2, 13, 3, 102, "A5", "2:3"), (3, 1, 2, 104, "G5", "2:3"), (3, 3, 2, 106, "E5", "2:3"),
        (3, 5, 1, 106, "C#5", "2:3"), (3, 7, 1, 106, "E5", "2:3"), (3, 9, 5, 112, "F#5", "2:3"),
        (3, 14, 2, 100, "D#5", "2:3"),
        (2, 6, 2, 112, "E6", "3:3"), (2, 11, 1, 108, "D6", "3:3"), (2, 14, 2, 110, "C#6", "3:3"),
        (3, 2, 4, 114, "B5", "3:3"), (3, 10, 1, 110, "A5", "3:3"), (3, 11, 1, 110, "B5", "3:3"),
        (3, 12, 4, 116, "D#6", "3:3")]
SOLO_L = build(SOLO).trick(BAR * 2 + 4, "porta", 4).trick(BAR * 3 + 9, "porta", 5).trick(BAR * 3 + 12, "porta", 6)


# ---- the horns -----------------------------------------------------------------------------------------------------------------
def stabs(chords, steps=(0, 7, 10), vel: int = 104, extra=()) -> Clip:
    """the chord's three notes struck short on the steps, the first loudest"""
    return build([(b, s, 0.5 if s == 7 else 0.75 if s else 1, vel - (0 if i == 0 else 10), CH[c][4])
                  for b, c in enumerate(chords) for i, s in enumerate(steps)] + list(extra))


# ---- the clips of each paragraph ----------------------------------------------------------------------------------------------
P_INTRO = build([(0, 0, 15.5, 66, CH["Em7"][2]), (1, 0, 15.5, 64, CH["Em7"][2]), (2, 0, 15.5, 66, CH["A7"][2]),
                 (3, 0, 7.5, 66, CH["A7"][2]), (3, 8, 7.5, 70, CH["B7"][2])])
C_INTRO = build([(b, s, 0.3, v, CH["Em7" if b < 2 else "A7"][3]) for b in (2, 3) for s, v in LITE])
B_INTRO = build([(2, 0, 2, 118, "E2"), (2, 3, 0.5, 72, "E2"), (2, 6, 0.5, 98, "E3"), (2, 8, 1.5, 110, "E2"),
                 (2, 12, 1, 100, "B2"), (2, 14, 0.5, 90, "A2"),
                 (3, 0, 2, 118, "A1"), (3, 3, 0.5, 72, "A1"), (3, 6, 0.5, 98, "A2"), (3, 8, 1.5, 110, "A1"),
                 (3, 12, 1, 104, "B1"), (3, 14, 1, 100, "B1")])
H_INTRO = build([(3, 6, 0.5, 96, CH["Em7"][4]), (3, 10, 0.5, 102, CH["B7"][4]), (3, 14, 1, 108, CH["Em7"][4])])

B_GROOVE = riff_bass()
C_GROOVE = chank(VERSE, CHANK, 0, 8, [(3, 8, 0.3, 96, CH["A7"][3]), (3, 11, 0.3, 80, CH["A7"][3]),
                                      (3, 13, 0.3, 94, CH["B7"][3]), (3, 15, 0.3, 100, CH["B7"][3])])
H_GROOVE = build([(3, 14, 1, 106, CH["Em7"][4]), (1, 8, 1, 100, CH["Em7"][4], "2:2"),
                  (3, 11, 0.5, 98, CH["B7"][4], "2:2")])

B_VERSE = bassline(VERSE, [POCKET, POCKET2, POCKET_A, POCKET_A[:6]], TURN_TO_C)
C_VERSE = chank(VERSE, CHANK, -6, 8, turn_chank(-6))
K_VERSE_P = piano(VERSE, "verse", 66)
L_VERSE = build(VERSE_L + PASS2)
H_VERSE = build([(1, 12, 0.5, 90, CH["Em7"][4], "2:2"), (3, 14, 1, 100, CH["B7"][4], "2:2")])

B_CHORUS = bassline(CHORUS, [DRIVE, DRIVE, DRIVE, HOLD], TURN_C)
C_CHORUS = chank(CHORUS, LITE, -8)
K_CHORUS_P = piano(CHORUS, "chorus", 68)
L_CHORUS = build(HOOK + HOOK_END)
H_CHORUS = stabs(CHORUS, extra=[(3, 14, 1, 100, CH["B7"][4], "2:2")])

B_VERSE2 = bassline(VERSE, [BUSY, POCKET2, BUSY, BUSY_A], TURN_TO_C)
C_VERSE2 = chank(VERSE, CHANK, -2, 8, turn_chank(-2))
K_VERSE2_P = piano(VERSE, "verse", 70)
L_VERSE2 = build(VERSE_L2 + PASS2)
H_VERSE2 = build([e for b, c in enumerate(VERSE) for e in ((b, 6, 0.5, 92, CH[c][4]), (b, 12, 0.75, 98, CH[c][4]))
                  if not (b == 3 and e[1] == 12)] + [(3, 14, 1.5, 104, CH["B7"][4])])

LONG = [(0, "R", 6, 108), (8, "R", 1, 96), (10, "5", 1, 98), (12, "R", 3, 104)]
B_BREAK = bassline(VERSE, [LONG, LONG, LONG, LONG[:3]],
                   [(3, 12, 1, 102, "B1", "1:2"), (3, 14, 1, 108, "D#2", "1:2"),
                    (3, 11, 0.5, 90, "A1", "2:2"), (3, 13, 0.5, 100, "B1", "2:2"), (3, 15, 1, 110, "D#2", "2:2")])
C_BREAK = chank(VERSE, LITE, -4, 8, [(3, 8, 0.3, 90, CH["A7"][3]), (3, 10, 0.3, 90, CH["B7"][3], "2:2"),
                                     (3, 14, 0.3, 100, CH["B7"][3], "2:2")])
K_BREAK_P = piano(VERSE, "held", 72)

B_SOLO = bassline(VERSE, [POCKET, BUSY, POCKET_A, POCKET_A[:6]],
                  [(3, 12, 1.5, 104, "B1", "1:3"), (3, 14, 1, 110, "D#2", "1:3"), (3, 13, 2, 100, "B1", "2:3"),
                   (3, 11, 0.5, 92, "A1", "3:3"), (3, 15, 1, 112, "C2", "3:3")])
C_SOLO = chank(VERSE, CHANK, -8, 8, [(b, s, ln, v, tuple(name(midi(n) - 12) for n in ch)) for b, s, ln, v, ch in turn_chank(-8) if s != 13], -1)   # (no D#4 on 13: the horns' E4 is there)
K_SOLO_P = piano(VERSE, "verse", 62)
LOW = {"Em7": ("E4", "G4"), "B7": ("F#4", "A4")}      # (an octave under the lead's line: the horns do not mask it)
H_SOLO = build([(1, 12, 0.5, 96, LOW["Em7"], "2:3"), (3, 14, 0.5, 100, LOW["B7"], "2:3"),
                (3, 10, 0.5, 100, LOW["B7"], "3:3"), (3, 13, 1.5, 108, LOW["Em7"], "3:3")])

B_FINAL = bassline(CHORUS, [DRIVE, DRIVE, DRIVE, HOLD], TURN_C)
H_FINAL = stabs(CHORUS, vel=108, extra=[(3, 14, 1, 104, CH["B7"][4], "2:2")])
HI_FINAL = build(HOOK_UP + [(3, 9, 1, 80, "B5", "2:2"), (3, 10, 1, 88, "E6", "2:2"), (3, 12, 2, 94, "F#6", "2:2"),
                            (3, 14, 2, 98, "A6", "2:2")])

L_OUTRO = build([e for b, c in enumerate(["Em7", "Em7", "A7"])
                 for e in riff_notes(b, c, "E4" if c == "Em7" else "A4", 4)] + [(3, 0, 6, 120, ("B4", "E5"))])
B_OUTRO = riff_bass(stop=True)
C_OUTRO = build([(b, s, 0.3, v, CH["Em7" if b < 2 else "A7"][3]) for b in range(3) for s, v in LITE]
                + [(3, 0, 0.3, 100, CH["Em7"][3])])
K_OUTRO_P = build([(0, 0, 8, 62, CH["Em7"][2]), (1, 0, 8, 60, CH["Em7"][2]), (2, 0, 8, 62, CH["A7"][2]),
                   (3, 0, 15.5, 74, CH["Em7"][2] + ("E4",))])
H_OUTRO = build([(3, 0, 1.5, 116, CH["Em7"][4])])

# ---- the paragraphs ------------------------------------------------------------------------------------------------------------
intro = song.part("intro", 4, {kit: K_INTRO, keys: P_INTRO, clav: C_INTRO, bass: B_INTRO, horn: H_INTRO},
                  about="the piano's chords shimmer under the hats; the clav, the bass at bar 3, the horns tag the bar before the groove")
groove = song.part("groove", 8, {kit: K_GROOVE, bass: B_GROOVE, clav: C_GROOVE, lead: riff_lead(), horn: H_GROOVE},
                   about="the riff: lead and bass in unison over Em7 - Em7 - A7 - B7; the second time the horns punch it")
verse = song.part("verse", 8, {kit: K_VERSE, bass: B_VERSE, clav: C_VERSE, keys: K_VERSE_P, lead: L_VERSE,
                               horn: H_VERSE},
                  about="the pocket: the bass talks, the clav chanks, the lead chants over the piano; the horns answer the second time")
chorus = song.part("chorus", 8, {kit: K_CHORUS, bass: B_CHORUS, clav: C_CHORUS, keys: K_CHORUS_P, lead: L_CHORUS,
                                 horn: H_CHORUS},
                   about="C - D - Em: the hook, the horns answering, eighths in the bass, the open hats")
verse2 = song.part("verse 2", 8, {kit: K_VERSE2, bass: B_VERSE2, clav: C_VERSE2, keys: K_VERSE2_P, lead: L_VERSE2,
                                  horn: H_VERSE2},
                   about="the same changes, the lead higher, the bass busier, the horns riding along")
brk = song.part("breakdown", 8, {kit: K_BREAK, bass: B_BREAK, clav: C_BREAK, keys: K_BREAK_P},
                mute=[lead, horn], kmute={1: [1, 2, 4, 10, 11]},
                about="no kick, no snare, no lead: the piano shimmering, the bass long, the clav; the toms and ghosts build the second time")
solo = song.part("solo", 12, {kit: K_SOLO, bass: B_SOLO, clav: C_SOLO, keys: K_SOLO_P, lead: SOLO_L, horn: H_SOLO},
                 about="the lead over the verse's changes, three times round, each higher; the ride; the horns join the last two")
final = song.part("final chorus", 16, {kit: K_CHORUS, bass: B_FINAL, clav: C_CHORUS, keys: K_CHORUS_P, lead: L_CHORUS,
                                       horn: H_FINAL, high: HI_FINAL},
                  about="the chorus four times: a crash on every other one, the hook doubled an octave up the second and fourth")
outro = song.part("outro", 8, {kit: K_OUTRO, bass: B_OUTRO, clav: C_OUTRO, keys: K_OUTRO_P, lead: L_OUTRO,
                               horn: H_OUTRO},
                  about="the riff in unison and a stop on the one, twice: the second leaves the crash and the piano ringing")

song.order(intro, groove, verse, chorus, verse2, chorus, brk, solo, final, outro)

# The passes each conditioned clip runs (a pass is one time round its 4 bars; the count restarts when the track plays
# another pattern or rests, which every clip below does between paragraphs):
#   kit      K_VERSE2 (tom 2:2)         verse 2: passes 1-2, the tom on 2        K_BREAK (toms, ghosts 2:2)  passes 1-2
#            K_CHORUS (crash 1:2)       each chorus: passes 1-2, the crash on 1; the final chorus 1-4, on 1 and 3
#            K_SOLO (crash 1:3)         solo: passes 1-3, the crash on 1
#   bass     B_VERSE, B_VERSE2, B_CHORUS, B_BREAK (1:2 / 2:2)    passes 1-2 each; B_SOLO (1:3 / 2:3 / 3:3) 1-3, the third into C, B_FINAL 1-4
#   lead     L_VERSE, L_VERSE2 (2:2), L_CHORUS (1:2 / 2:2)       passes 1-2 each; L_CHORUS in the final chorus 1-4
#            SOLO_L (1:3 / 2:3 / 3:3)   solo: passes 1-3, one line each
#   horns    H_GROOVE, H_VERSE, H_CHORUS (2:2)   passes 1-2; H_SOLO (2:3, 3:3)  1-3; H_FINAL (2:2)  1-4
#   high     HI_FINAL (2:2)             final chorus: passes 1-4, heard on 2 and 4
#   clav     C_BREAK (2:2)              passes 1-2

if __name__ == "__main__":
    song.main()
