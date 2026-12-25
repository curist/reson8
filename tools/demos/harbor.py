#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Harbor: a city pop song — night drive along the bay, F major, 104 BPM.

City pop is h1's TURBO at home: the DX-style tine keys, a slap bass, three saws for the strings and the brass, a glass
bell over a soft saw. Around them a tight Burlap kit with its ghost snare on the backbeat's edges, and a plucked
guitar cutting sixteenths.

  T1  Burlap kit      tight kick, cracking snare, the ghost snare (key 5), shaker (9) in the choruses, toms in fills
  T2  turbo slap      the bass, mono: octave pops and dead notes around the root
  T3  turbo keys      the electric piano, comping rootless voicings
  T4  wide pad        the string pad under the choruses and the bridge (the pulse engine: TURBO's saws cost more)
  T5  cruise, BRASS   (X2 3) the horn section: swells into the chorus, stabs on its pushes
  T6  pm pluck        the guitar: muted sixteenths, a note at a time
  T7  turbo lead      the voice, mono: verse, pre-chorus, the hook, a solo over the bridge
  T8  turbo night     the bell: the intro's sparkle, a counter-line in the choruses, the outro

The harmony is city pop's own: the verse is IVmaj7 - III7 - vi7 - v7 I7 (Bbmaj7 A7 Dm7 Cm7 F7), the pre-chorus climbs
ii - iii - IV - V, the chorus is IV - V - iii - vi, ii - V - I, and the bridge borrows bVI - bVII (Dbmaj7 Ebmaj7) before
landing on F. Notes are written where they sound (a preset's octave is not applied to sequenced notes).
Writes harbor.xy; --check renders it with each paragraph's peaks. Run from anywhere:
python3 tools/demos/harbor.py [--check]"""
from songkit import BAR, Clip, Song, drums, midi, name, notes

song = Song("harbor", "Harbor: a city pop night drive, F major, on h1's TURBO", 104, project="harbor",
            band="strings",                              # (its kit: Burlap, the ghost snare on key 5)
            about=["TURBO's keys, slap and brass with a Burlap kit; the verse IVmaj7 - III7 - vi7 - v7 I7.",
                   "intro, verse, pre, chorus, verse, pre, chorus, bridge (the solo), chorus twice, outro."])
kit = song.track(1, level=118)
bass = song.track(2, "turbo slap", "the bass", params={"r": 40, "vmode": 1}, level=120, pan=64, send1=0, send2=8)
keys = song.track(3, "turbo keys", "the electric piano", params={"r": 50}, level=100, pan=52, send1=18, send2=40)
pad = song.track(4, "wide pad", "the string pad", params={"a": 80, "r": 58}, level=80, pan=76, send1=10, send2=60)
horn = song.track(5, "cruise", "the horns: TURBO's BRASS", params={"x2": 3, "r": 50}, level=92, pan=44,
                  send1=12, send2=40)
gtr = song.track(6, "pm pluck", "the guitar, muted sixteenths", params={"r": 30, "d": 50, "s": 0}, level=84,
                 pan=90, send1=20, send2=24)
lead = song.track(7, "turbo lead", "the voice", params={"r": 60, "vmode": 1}, level=104, pan=64, send1=40, send2=50)
bell = song.track(8, "turbo night", "the bell", params={"r": 72}, level=82, pan=34, send1=50, send2=70)

# ---- the harmony: a chord's root (the bass's) and its rootless voicing (the keys', the pad's, the horns') -------------
CH = {
    "Bbmaj7": ("Bb1", ("D4", "F4", "A4", "C5")),
    "A7":     ("A1", ("G3", "C#4", "F4", "A4")),       # (A7 b13: the F holds into Dm7)
    "Dm7":    ("D2", ("F3", "A3", "C4", "E4")),
    "Cm7":    ("C2", ("Eb3", "G3", "Bb3", "D4")),
    "F7":     ("F1", ("Eb3", "G3", "A3", "D4")),       # (F13: Cm9's voicing with Bb down to A)
    "Gm7":    ("G1", ("F3", "A3", "Bb3", "D4")),
    "Am7":    ("A1", ("G3", "C4", "E4", "G4")),
    "C7":     ("C2", ("Bb3", "D4", "E4", "A4")),       # (C13)
    "C7sus":  ("C2", ("Bb3", "D4", "F4", "G4")),
    "Fmaj7":  ("F1", ("A3", "C4", "E4", "G4")),        # (Fmaj9)
    "Dbmaj7": ("Db2", ("F3", "Ab3", "C4", "Eb4")),
    "Ebmaj7": ("Eb2", ("G3", "Bb3", "D4", "F4")),
}
# a bar holds one chord, or two (a pair: the first for half a bar)
VERSE = ["Bbmaj7", "A7", "Dm7", ("Cm7", "F7")]
PRE = ["Gm7", "Am7", "Bbmaj7", ("C7sus", "C7")]
CHA = ["Bbmaj7", "C7", "Am7", "Dm7"]
CHB = ["Gm7", "C7", "Fmaj7", "F7"]
BRA = ["Dbmaj7", "Ebmaj7", "Fmaj7", "Fmaj7"]
BRB = ["Dbmaj7", "Ebmaj7", "Gm7", ("C7sus", "C7")]
OUTRO = ["Bbmaj7", "C7sus", "Fmaj7", "Fmaj7"]


def halves(bar):
    """a bar's chords with the step each starts on"""
    return [(0, bar)] if isinstance(bar, str) else [(0, bar[0]), (8, bar[1])]


def written(*bars, n: int | None = None) -> Clip:
    """a line bar by bar, each (step, length, note, velocity)"""
    return notes([(b, s, ln, v, nn) for b, bar in enumerate(bars) for s, ln, nn, v in bar], n)


# ---- the bass: slap and pop -----------------------------------------------------------------------------------------
# a figure: (step, semitones over the root, length, velocity); the octave is the pop, the soft notes the thumb's dead
# ones. SLAP and SLAP2 are the halves of a bar that holds two chords
SLAP = [(0, 0, 1.5, 118), (3, 12, 0.5, 100), (4, 0, 0.5, 64), (6, 12, 0.5, 96), (7, 10, 0.5, 80)]
SLAP2 = [(0, 0, 1.0, 116), (2, 0, 0.5, 62), (3, 7, 0.5, 92), (4, 12, 0.5, 104), (6, 10, 1.0, 88)]
WHOLE = [(0, 0, 3.0, 118), (3, 12, 0.5, 100), (6, 0, 0.5, 70), (8, 0, 1.0, 112), (10, 12, 0.5, 100),
         (11, 10, 0.5, 84), (12, 7, 1.5, 96), (14, 12, 0.5, 98), (15, 0, 0.5, 70)]


def bassline(chords, fig=WHOLE) -> Clip:
    cells = []
    for b, bar in enumerate(chords):
        hs = halves(bar)
        for i, (st, ch) in enumerate(hs):
            root = midi(CH[ch][0])
            figure = fig if len(hs) == 1 else (SLAP if i == 0 else SLAP2)
            for s, iv, ln, v in figure:
                if len(hs) == 2 and s >= 8:
                    continue
                cells.append((b, st + s, ln, v, name(root + iv)))
    return notes(cells, len(chords))


def bass_held(chords, vel: int = 100) -> Clip:
    """the outro's: a root a chord, held"""
    return notes([(b, st, 15.5 if st == 0 and len(halves(bar)) == 1 else 7.5, vel, CH[ch][0])
                  for b, bar in enumerate(chords) for st, ch in halves(bar)], len(chords))


# ---- the keys: comping --------------------------------------------------------------------------------------------
def comp(chords, vel: int = 84) -> Clip:
    """the electric piano, the voicing's top three: the chord on the one, pushed on the and of two, and again on four"""
    cells = []
    for b, bar in enumerate(chords):
        hs = halves(bar)
        if len(hs) == 1:
            hits = [(0, 5.5, vel), (6, 1.5, vel - 16), (10, 4.5, vel - 8)]
            cells += [(b, s, ln, v, CH[hs[0][1]][1][1:]) for s, ln, v in hits]
        else:
            a, c = CH[hs[0][1]][1][1:], CH[hs[1][1]][1][1:]
            cells += [(b, 0, 3.5, vel, a), (b, 6, 1.5, vel - 16, a), (b, 8, 3.5, vel - 4, c), (b, 14, 1.5, vel - 16, c)]
    return notes(cells, len(chords))


def held_chords(chords, vel: int = 70, low: int = 1) -> Clip:
    """a chord held for its whole length from its `low`-th note up (the keys in the intro and outro from the second,
    the pad its top two)"""
    gap = 0.5 if low < 2 else 2                 # (the pad lets go two steps early: its release and the next chord's
                                                # attack would otherwise sound together with the keys', 15 voices)
    return notes([(b, st, (16 if len(halves(bar)) == 1 else 8) - gap, vel, CH[ch][1][low:])
                  for b, bar in enumerate(chords) for st, ch in halves(bar)], len(chords))


# ---- the horns ----------------------------------------------------------------------------------------------------
def swells(chords, vel: int = 78) -> Clip:
    """the pre-chorus: the chord's top two held a bar, the last bar's two halves pushed"""
    return notes([(b, st, (16 if len(halves(bar)) == 1 else 8) - 1, vel + 6 * b, CH[ch][1][2:])
                  for b, bar in enumerate(chords) for st, ch in halves(bar)], len(chords))


def stabs(chords, at=(0, 7, 10), vel: int = 100) -> Clip:
    """the chorus's hits, the chord's top two: short, the first loudest"""
    return notes([(b, s, 0.75, vel - (0 if i == 0 else 14), CH[bar if isinstance(bar, str) else bar[0]][1][2:])
                  for b, bar in enumerate(chords) for i, s in enumerate(at)], len(chords))


# ---- the guitar: muted sixteenths, a note of the chord at a time ----------------------------------------------------
CUT = [0, 2, 3, 6, 8, 10, 11, 14]


def cutting(chords, vel: int = 80) -> Clip:
    cells = []
    for b, bar in enumerate(chords):
        hs = halves(bar)
        for s in CUT:
            ch = hs[-1][1] if s >= 8 and len(hs) == 2 else hs[0][1]
            v = CH[ch][1]
            nn = midi(v[(s // 2) % 2 + 2]) + 12 if s % 4 != 0 else midi(v[1]) + 12
            cells.append((b, s, 0.4, vel if s % 4 == 2 else vel - 18, name(nn)))
    return notes(cells, len(chords))


# ---- the voice ----------------------------------------------------------------------------------------------------
V1 = written([(2, 1, "A4", 92), (4, 1, "C5", 96), (6, 2, "D5", 104), (9, 1, "C5", 90), (10, 4, "A4", 96)],
             [(0, 1, "G4", 88), (2, 1, "A4", 92), (4, 2, "C#5", 102), (7, 1, "E5", 96), (8, 6, "F5", 104)],
             [(2, 1, "F5", 96), (4, 1, "E5", 92), (6, 1, "D5", 92), (8, 2, "C5", 98), (11, 1, "A4", 88),
              (12, 3, "C5", 96)],
             [(0, 2, "Bb4", 94), (3, 1, "C5", 90), (4, 2, "D5", 100), (8, 1, "Eb5", 98), (10, 1, "D5", 92),
              (12, 3, "C5", 96)])
V2 = written([(2, 1, "A4", 92), (4, 1, "C5", 96), (6, 2, "D5", 104), (9, 1, "F5", 98), (10, 4, "E5", 104)],
             [(0, 2, "E5", 98), (3, 1, "F5", 94), (4, 2, "E5", 98), (7, 1, "C#5", 92), (8, 4, "A4", 96)],
             [(0, 1, "D5", 92), (2, 1, "E5", 94), (4, 2, "F5", 102), (7, 1, "A5", 104), (8, 4, "G5", 100),
              (13, 2, "F5", 94)],
             [(0, 4, "Eb5", 100), (5, 1, "D5", 92), (6, 2, "C5", 94), (10, 2, "A4", 90), (12, 4, "C5", 96)])
PRE_L = written([(0, 2, "Bb4", 92), (2, 2, "D5", 96), (4, 4, "F5", 104), (10, 2, "E5", 94), (12, 4, "D5", 98)],
                [(0, 2, "C5", 94), (2, 2, "E5", 98), (4, 4, "G5", 106), (10, 2, "F5", 96), (12, 4, "E5", 100)],
                [(0, 2, "D5", 96), (2, 2, "F5", 100), (4, 4, "A5", 110), (10, 2, "G5", 98), (12, 4, "F5", 102)],
                [(0, 8, "G5", 108), (8, 2, "F5", 98), (10, 2, "G5", 102), (12, 4, "Bb5", 112)])
CHA_L = written([(0, 3, "A5", 112), (3, 1, "G5", 98), (4, 2, "F5", 100), (6, 2, "G5", 104), (8, 6, "A5", 110),
                 (14, 2, "C6", 108)],
                [(0, 4, "Bb5", 112), (4, 2, "A5", 102), (6, 2, "G5", 100), (8, 6, "E5", 104)],
                [(0, 2, "C5", 96), (2, 2, "E5", 100), (4, 2, "G5", 104), (6, 4, "A5", 110), (11, 1, "G5", 98),
                 (12, 4, "E5", 100)],
                [(0, 6, "F5", 106), (6, 2, "E5", 98), (8, 2, "D5", 98), (10, 5, "A4", 96)])
CHB_L = written([(0, 3, "A5", 112), (3, 1, "G5", 98), (4, 2, "F5", 100), (6, 2, "G5", 104), (8, 6, "Bb5", 112)],
                [(0, 4, "A5", 110), (4, 2, "G5", 100), (6, 2, "E5", 98), (8, 4, "G5", 104), (12, 2, "A5", 102),
                 (14, 2, "G5", 98)],
                [(0, 10, "F5", 108), (12, 2, "E5", 96), (14, 2, "F5", 100)],
                [(0, 6, "A5", 108), (8, 2, "G5", 98), (10, 2, "F5", 96), (12, 4, "Eb5", 100)])
SOLO_A = written([(0, 1, "Ab4", 96), (1, 1, "C5", 98), (2, 1, "Eb5", 100), (3, 1, "F5", 102), (4, 4, "Ab5", 112),
                  (10, 1, "G5", 98), (11, 1, "F5", 96), (12, 4, "Eb5", 102)],
                 [(0, 1, "Bb4", 96), (1, 1, "D5", 98), (2, 1, "F5", 100), (3, 1, "G5", 102), (4, 4, "Bb5", 114),
                  (10, 1, "A5", 98), (11, 1, "G5", 96), (12, 4, "F5", 102)],
                 [(0, 6, "A5", 110), (6, 1, "G5", 96), (7, 1, "A5", 100), (8, 2, "C6", 112), (10, 2, "A5", 102),
                  (12, 2, "G5", 98), (14, 2, "E5", 96)],
                 [(0, 8, "F5", 104), (10, 1, "E5", 94), (11, 1, "F5", 96), (12, 1, "G5", 100), (13, 1, "A5", 104),
                  (14, 2, "C6", 110)])
SOLO_B = written([(0, 4, "C6", 112), (4, 1, "Bb5", 100), (5, 1, "Ab5", 98), (6, 2, "F5", 100), (8, 2, "Ab5", 104),
                  (10, 2, "F5", 98), (12, 4, "Eb5", 100)],
                 [(0, 4, "Bb5", 110), (4, 1, "A5", 100), (5, 1, "G5", 98), (6, 2, "F5", 100), (8, 2, "G5", 104),
                  (10, 2, "Bb5", 106), (12, 4, "D5", 98)],
                 [(0, 2, "D5", 98), (2, 2, "F5", 100), (4, 2, "A5", 106), (6, 2, "Bb5", 108), (8, 4, "A5", 106),
                  (12, 4, "F5", 100)],
                 [(0, 12, "G5", 108), (12, 1, "A5", 100), (13, 1, "Bb5", 104), (14, 2, "C6", 112)])

# ---- the bell -----------------------------------------------------------------------------------------------------
SPARKLE = written([(0, 2, "A5", 84), (3, 2, "C6", 80), (6, 4, "F5", 78)],
                  [(0, 2, "G5", 82), (3, 2, "A5", 80), (6, 4, "E5", 78)],
                  [(0, 2, "F5", 84), (3, 2, "A5", 80), (6, 4, "C6", 82)],
                  [(0, 2, "Bb5", 82), (3, 2, "G5", 80), (8, 2, "A5", 78), (11, 2, "F5", 76)])
COUNTER_A = written([(8, 2, "C6", 76), (11, 2, "A5", 72)], [(8, 2, "Bb5", 76), (11, 2, "G5", 72)],
                    [(8, 2, "E5", 74), (11, 2, "G5", 72)], [(8, 2, "A5", 76), (11, 2, "F5", 72)])
COUNTER_B = written([(8, 2, "D5", 74), (11, 2, "F5", 72)], [(8, 2, "E5", 74), (11, 2, "G5", 72)],
                    [(4, 2, "A5", 78), (8, 2, "C6", 80), (12, 2, "E5", 74)], [(8, 4, "Eb5", 76)])
LAST = written([(0, 2, "D5", 80), (4, 2, "F5", 78), (8, 4, "A5", 80)], [(0, 2, "E5", 78), (6, 4, "G5", 76)],
               [(0, 2, "A5", 84), (3, 2, "C6", 80), (6, 2, "E5", 76), (10, 6, "F5", 80)], [], n=4)

# ---- the kit ------------------------------------------------------------------------------------------------------
GROOVE = dict(s1="x.....x...x.....", s2="....x.......x...", s3="xgogxgogxgogxgog", s5="......g......g.g")
VERSE_K = drums(4, **GROOVE)
CHORUS_K = drums(4, s9="g.x.g.x.g.x.g.x.", **GROOVE)
FILL_K = drums(4, **{                                 # (the chorus's groove, a fill in its last bar)
    "s1": "x.....x...x....." * 3 + "x.....x.........",
    "s2": "....x.......x..." * 3 + "....x.......xxxx",
    "s3": "xgogxgogxgogxgog" * 3 + "xgogxgog........",
    "s5": "......g......g.g" * 3 + "......g.........",
    "s6": "................" * 3 + "........x.x.....",
    "s7": "................" * 3 + "....x.x.........",
    "s9": "g.x.g.x.g.x.g.x." * 4})
INTRO_K = drums(4, s9="g.o.g.o.g.o.g.o.", s3="................" * 3 + "........x.x.x.x.",
                s2="................" * 3 + "............x.x.")
BRIDGE_K = drums(4, s1="x.........x.....", s3="x.o.x.o.x.o.x.o.", s2="....x.......x...", s8="..g.....g..g....",
                 s9="g.x.g.x.g.x.g.x.")
OUTRO_K = drums(4, s1="x...............", s3="x.o.x.o.x.o.x.o.", s9="g.o.g.o.g.o.g.o.", s5="......g.........")

# ---- the paragraphs -----------------------------------------------------------------------------------------------
intro = song.part("intro", 4, {kit: INTRO_K, keys: held_chords(VERSE, vel=72), bell: SPARKLE},
                  about="the keys hold the verse's chords, the bell sparkles, the shaker counts in")
verse1 = song.part("verse", 4, {kit: VERSE_K, bass: bassline(VERSE), keys: comp(VERSE), gtr: cutting(VERSE),
                                lead: V1}, about="IVmaj7 - III7 - vi7 - v7 I7, the voice's first line")
verse2 = song.part("verse", 4, {kit: VERSE_K, bass: bassline(VERSE), keys: comp(VERSE), gtr: cutting(VERSE),
                                lead: V2}, about="its answer, climbing")
pre = song.part("pre", 4, {kit: FILL_K, bass: bassline(PRE), keys: comp(PRE), horn: swells(PRE),
                           pad: held_chords(PRE, vel=64, low=2), lead: PRE_L},
                about="ii - iii - IV - V climbing, the horns swelling, a fill into the chorus")
chA = song.part("chorus", 4, {kit: CHORUS_K, bass: bassline(CHA), keys: comp(CHA), gtr: cutting(CHA),
                              pad: held_chords(CHA, low=2), horn: stabs(CHA), lead: CHA_L, bell: COUNTER_A},
                about="the hook: IV - V - iii - vi, horns on the pushes")
chB = song.part("chorus", 4, {kit: FILL_K, bass: bassline(CHB), keys: comp(CHB), gtr: cutting(CHB),
                              pad: held_chords(CHB, low=2), horn: stabs(CHB, at=(0, 7)), lead: CHB_L, bell: COUNTER_B},
                about="ii - V - I, F7 turning back to Bb")
brA = song.part("bridge", 4, {kit: BRIDGE_K, bass: bassline(BRA), keys: comp(BRA), pad: held_chords(BRA, low=2),
                              lead: SOLO_A}, about="bVI - bVII - I: the solo over Dbmaj7 and Ebmaj7")
brB = song.part("bridge", 4, {kit: FILL_K, bass: bassline(BRB), keys: comp(BRB), pad: held_chords(BRB, low=2),
                              horn: swells(BRB), lead: SOLO_B}, about="the solo climbing out, the horns back for the chorus")
outro = song.part("outro", 4, {kit: OUTRO_K, bass: bass_held(OUTRO), keys: held_chords(OUTRO, vel=74),
                               pad: held_chords(OUTRO, vel=60, low=2), bell: LAST},
                  about="IV - V - I and F held: the bell takes the last word")

song.order(intro, verse1, verse2, pre, chA, chB, verse1, verse2, pre, chA, chB, brA, brB, chA, chB, chA, chB, outro)

if __name__ == "__main__":
    song.main()
