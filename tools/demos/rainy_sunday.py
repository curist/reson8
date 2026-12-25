#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Rainy Sunday: chillhop at 80 in D major, a kalimba's tune over a swung kit that sits back, rain on the window.

KOI (h1's X1 5) is the star, on two tracks only: the kalimba carries the tune, and koi rain is the weather. Every
chord is held by another engine, so KOI's voices go to the notes that are heard as KOI.

  T1  Velvet kit      a round, long kick and dusty hats: boom bap, swung, the snare a hair behind the beat; its
                      shaker (9) is the record's tick in the intro and at the end
  T2  e-bass          the round bass, mono, tape on Insert 1 for the overtones: the root long, a fifth answering on
                      the "and", a semitone leading into the next root
  T3  ep200           the Wurlitzer, rootless 9ths and 13ths (the bass has the roots), each bar's first chord a
                      little late, juno chorus on Insert 2
  T4  kalimba (KOI)   the tune. SINK (the voice's own water) is locked note by note: the phrase's peaks bright, the
                      notes it falls back to sunk, the B section further under than the A, the last note deepest
  T5  koi rain (KOI)  the rain on the window: two keys held, so it strikes for as long as they are, here and octaves
                      up; SINK 80, so it is heard through the glass, and it bends the held G#6 and B6 two semitones
                      down to F#6 and A6, which are in every chord of the song; RIPPLE up, for more drops
  FX I a dark quarter echo (the tune, the rain); FX II a plate (the keys, the tune, the rain)
  Master              tape's wow on the whole mix, the top rolled off, a little compression

The A section is IV - iii - ii - V and never lands (Gmaj9 - F#m11 - Em9 - A13), the B section vi - II - IV - V (Bm9 -
E9 - Gmaj9 - A13), and the tonic (Dmaj9) is heard once, as the last chord. Song: rain 4 (the rain, the tick, the chords
held), A 8 (the kit, the bass, the tune's hook and its answer; the rain stops), A' 8 (the same, a ghost conga), B 8
(half time, the tune sunk lower, the rain back), break 4 (the kit and the bass out: the hook over the keys and the
rain), A'' 8 (all in, the open hat), home 4 (the kit out but its tick, so no kick lands on the crowded downbeat;
long roots, the keys held, the rain, the hook's first phrase falling to D). 44 bars, 2:12.
Writes rainy_sunday.xy; --check renders it with each paragraph's peaks.
Run from anywhere: python3 tools/demos/rainy_sunday.py [--check]"""
from songkit import BAR, FX1, FX2, Clip, Master, Slot, Song, drums, held, line, midi, notes

song = Song("rainy_sunday", "Rainy Sunday: chillhop at 80, a kalimba tune and rain on the window, D major", 80,
            project="rainysunday", band="dusty",            # (its kit: Velvet, round and dusty)
            groove="swing",
            master=Master(eq=(70, 64, 54), clip=40, comp=36, fx=Slot("tape", 45, 64, mix=60)),
            about=["KOI's kalimba plays the tune and koi rain the weather; the e-bass, the EP200's 9ths and a swung "
                   "Velvet kit around them.",
                   "Gmaj9 - F#m11 - Em9 - A13 never landing, Bm9 - E9 - Gmaj9 - A13 for the B; Dmaj9 only at the end."])

# ---- the sounds -----------------------------------------------------------------------------------------------------
song.track(FX1, None, "FX I: a dark quarter echo", fx=Slot("delay", 64, 64, 34, mix=54))
song.track(FX2, None, "FX II: the plate", fx=Slot("plate", 84, 66, 40, mix=80))
kit = song.track(1, None, "Velvet, swung", level=104, params={"d2.send2": 30, "d8.send2": 40})
# (the factory bass preset carries the role's octave -2: oct 2 is neutral, so a written G2 sounds G2)
bass = song.track(2, "e-bass", "the round bass, mono", params={"oct": 2}, vmode="mono", r=40, level=108, pan=64,
                  send1=0, send2=4, insert1=Slot("tape", 44, 52, mix=100))
keys = song.track(3, "ep200", "the Wurlitzer's 9ths", r=40, level=100, pan=52, send1=12, send2=40,
                  insert2=Slot("juno", 58, 80, mix=70))
# (the release, 100 against the preset's 120, is the voice budget: at 120 the tune held 15 voices, here 5)
tune = song.track(4, "kalimba", "the tune, SINK by the note", r=100, level=124, pan=70, send1=34, send2=48)
# (the name with its underscore: the host's `preset` reads one word, and "koi" alone finds koi drops first)
rain = song.track(5, "koi_rain", "the rain on the window", e2=70, e4=80, r=90, level=110, pan=40, send1=40, send2=70)

SW = 56                                            # the groove amount (swing): upbeats ~0.28 of a step late

# ---- the harmony: the bass's root and the keys' rootless voicing (around B3-A4, where a Rhodes sits) -----------------
CH = {
    "Gmaj9": ("G2", ("B3", "D4", "F#4", "A4")),
    "F#m11": ("F#2", ("A3", "C#4", "E4", "B4")),
    "Em9": ("E2", ("G3", "B3", "D4", "F#4")),
    "A13": ("A2", ("G3", "B3", "C#4", "F#4")),
    "Bm9": ("B2", ("A3", "C#4", "D4", "F#4")),
    "E9": ("E2", ("G#3", "B3", "D4", "F#4")),
    "Dmaj9": ("D2", ("F#3", "A3", "C#4", "E4")),
}
A = ["Gmaj9", "F#m11", "Em9", "A13"]
B = ["Bm9", "E9", "Gmaj9", "A13"]
HOME = ["Gmaj9", "F#m11", "Em9", "Dmaj9"]


# ---- the keys: the voicing on the one (4 ticks late), a push on the "and" of two, the top three again on four ------
def comp(chords, vel: int = 80) -> Clip:
    cells = []
    for b, c in enumerate(chords):
        v = CH[c][1]
        cells += [(b, 0, 5.5, vel, v), (b, 6, 1.5, vel - 16, v[1:]), (b, 12, 3.5, vel - 10, v[1:])]
    c = notes(cells, len(chords))
    for b in range(len(chords)):
        c = c.nudge(b * BAR, 4)
    return c.pattern(1, 50, SW)


def pads(chords, vel: int = 70) -> Clip:
    """the chords held the bar: the intro, the break and home"""
    return held([CH[c][1] for c in chords], every=1, len_=15.5, vel=vel)


# ---- the bass: cells (step, semitones over the root, len, vel); 99 the approach, a semitone from the side the next
# root comes from (F#2 to E2 through F2, E2 to A2 through G#2; the root's octave when the next is the same) ----------
WALK = [(0, 0, 5.0, 116), (7, 7, 1.5, 88), (10, 0, 2.5, 104), (14, 99, 1.5, 90)]
HALF = [(0, 0, 9.0, 116), (11, 7, 1.5, 90), (14, 99, 1.5, 92)]
LONG = [(0, 0, 15.0, 104)]


def approach(c: str, nxt: str) -> int:
    d = midi(CH[nxt][0]) - midi(CH[c][0])
    return 12 if d == 0 else d + (1 if d < 0 else -1)


def bassline(chords, fig=WALK, then: str | None = None) -> Clip:
    """fig over each chord's root; the last bar leads into `then` (default the first chord: the loop goes round)"""
    nxt = [*chords[1:], then or chords[0]]
    return line((CH[c][0], [(s, approach(c, nxt[b]) if iv == 99 else iv, ln, v, 0)
                            for s, iv, ln, v in fig]) for b, c in enumerate(chords)).pattern(1, 50, SW)


# ---- the tune: (bar, step, len, vel, note, sink); sink None leaves the track's own (the preset's 10, bright) --------
# SINK is a low-pass and a bend: the note falls sink^2 x 5 semitones flat as it rings (app/dsp/h1/koi.c), so a lock
# of 32 bends it a third of a semitone, 44 three fifths, 56 nearly one. The A section keeps its sunk notes at 40 or
# under (a tape's wobble, never a wrong note); the B goes to 50; only the song's last two notes go under for good.
HOOK = [(0, 2, 2, 92, "A4", None), (0, 4, 2, 96, "B4", None), (0, 6, 4, 104, "D5", None),
        (0, 11, 1, 90, "E5", None), (0, 12, 4, 108, "F#5", None),
        (1, 0, 3, 100, "E5", None), (1, 4, 2, 92, "C#5", 24), (1, 6, 6, 96, "A4", 36),
        (2, 2, 2, 92, "B4", None), (2, 4, 2, 96, "D5", None), (2, 6, 2, 104, "F#5", None),
        (2, 8, 2, 98, "E5", None), (2, 10, 4, 100, "D5", 20), (2, 14, 2, 86, "B4", 32),
        (3, 0, 6, 100, "C#5", 20), (3, 8, 2, 90, "A4", 28), (3, 10, 2, 88, "B4", 32), (3, 12, 4, 92, "F#4", 40)]
ANSWER = HOOK[:5] + [
    (1, 0, 3, 100, "E5", None), (1, 4, 2, 98, "F#5", None), (1, 6, 5, 108, "A5", None),
    (1, 12, 2, 94, "F#5", 20), (1, 14, 2, 90, "E5", 28),
    (2, 0, 4, 100, "D5", None), (2, 6, 2, 90, "B4", 28), (2, 8, 2, 94, "D5", None), (2, 10, 6, 100, "E5", 20),
    (3, 0, 2, 96, "C#5", 28), (3, 2, 2, 90, "B4", 32), (3, 4, 8, 96, "A4", 40)]
# the B section: lower and sparser, every note under the water
LOW = [(0, 0, 4, 96, "F#4", 48), (0, 6, 2, 88, "A4", 46), (0, 8, 6, 100, "C#5", 42),
       (1, 2, 2, 90, "B4", 46), (1, 4, 4, 94, "G#4", 48), (1, 10, 4, 88, "F#4", 50),
       (2, 0, 2, 92, "A4", 44), (2, 2, 2, 94, "B4", 44), (2, 4, 6, 104, "D5", 38), (2, 12, 4, 96, "F#5", 34),
       (3, 0, 6, 100, "E5", 36), (3, 8, 4, 92, "C#5", 42), (3, 14, 2, 84, "A4", 46)]
LOW2 = [(0, 0, 4, 100, "F#5", 36), (0, 6, 2, 90, "E5", 40), (0, 8, 6, 98, "C#5", 42),
        (1, 2, 2, 92, "D5", 42), (1, 4, 4, 96, "B4", 44), (1, 10, 4, 88, "G#4", 48),
        (2, 0, 2, 92, "A4", 44), (2, 4, 2, 94, "B4", 42), (2, 6, 6, 104, "D5", 36),
        (3, 0, 4, 100, "E5", 30), (3, 6, 2, 96, "F#5", 24), (3, 8, 8, 100, "E5", 28)]
# home: the hook's first phrase, then down to D, each note deeper, the last one going under
LAST = HOOK[:8] + [(2, 2, 2, 88, "B4", 36), (2, 4, 4, 90, "D5", 42), (2, 10, 4, 86, "C#5", 48),
                   (3, 2, 14, 92, "D5", 60)]


def tune_clip(*phrases) -> Clip:
    """the phrases one after another, four bars each; a note's sink a lock on its step"""
    cells, locks = [], []
    for i, ph in enumerate(phrases):
        for b, s, ln, v, n, sk in ph:
            cells.append((4 * i + b, s, ln, v, n))
            if sk is not None:
                locks.append(((4 * i + b) * BAR + s, sk))
    c = notes(cells, 4 * len(phrases))
    for st, sk in locks:
        c = c.lock(st, "e4", sk)
    return c.pattern(1, 50, SW)


# ---- the rain: two keys held, G#6 and B6, that SINK 80 bends down to F#6 and A6 ((80 / 127)^2 x 5 = 1.98 semitones,
# within half a second of the key) --------------------------------------------------------------------------------
def rain_held(bars: int, vel: int = 80, at: int = 0) -> Clip:
    """the two keys held from step `at` to the clip's end (a later `at` keeps their attack off a crowded downbeat)"""
    return notes([(0, at, bars * BAR - at - 0.5, vel, ("G#6", "B6"))], bars)


# ---- the kit (Velvet: 1 kick, 2 snare, 3 hat, 4 open hat, 8 conga, 9 shaker), a bar at a time -------------------
A1 = dict(s1="x......x..x.....", s2="....x.......x...", s3="x.o.x.ogx.o.x.o.", s4="..............g.")
A2 = dict(s1="x.......xo....g.", s2="....x.......x...", s3="x.o.x.o.x.ogx.o.")
G1 = dict(A1, s8="...........g....")                                 # (A': a ghost conga)
G2 = dict(A2, s8="...g.......g....", s4="......g.........")
O1 = dict(G1, s4="..............o.")                                 # (A'': the open hat up)
O2 = dict(G2, s4="......g.......o.")
B1 = dict(s1="x.........x.....", s2="........x.......", s3="x...x.o.x...x.o.", s8="......g.......g.")
B2 = dict(s1="x.......x.......", s2="........x.......", s3="x...x.o.x...x.og", s8="..g...g.......g.")
FILL = dict(s1="x......x..x.....", s2="....x.......x.gg", s3="x.o.x.ogx.o.....", s8="..........g.g...")
TICK = dict(s9="g..g...g..g..g..")                                  # (the shaker as the record's tick)


def kit_bars(*bars: dict) -> Clip:
    """the bars one after another, swung; a snare on 2 or 4 a hair behind (3 ticks late)"""
    out = None
    for hits in bars:
        c = drums(1, **hits)
        for s in (4, 12):
            if hits.get("s2", "." * BAR)[s] != ".":
                c = c.nudge(s, 3)
        out = c if out is None else out.then(c)
    return out.pattern(1, 50, SW)


A_K = kit_bars(A1, A2, A1, A2, A1, A2, A1, FILL)
A2_K = kit_bars(G1, G2, G1, G2, G1, G2, G1, FILL)
A3_K = kit_bars(O1, O2, O1, O2, O1, O2, O1, FILL)
B_K = kit_bars(B1, B2, B1, B2, B1, B2, B1, FILL)
TICK_K = kit_bars(TICK)

# ---- the paragraphs -----------------------------------------------------------------------------------------------
P = {}
P["rain"] = song.part("rain", 4, {kit: TICK_K, keys: pads(A, 66), rain: rain_held(4, 88)},
                      mute=[bass, tune], about="the rain on the window, the record's tick and the chords held")
P["A"] = song.part("A", 8, {kit: A_K, bass: bassline(A + A), keys: comp(A + A), tune: tune_clip(HOOK, ANSWER)},
                   about="the kit, the bass, the tune: the hook and its answer; the rain has stopped")
P["A'"] = song.part("A'", 8, {kit: A2_K, bass: bassline(A + A, then="Bm9"), keys: comp(A + A),
                              tune: tune_clip(HOOK, ANSWER)},
                    about="the tune again, a ghost conga")
P["B"] = song.part("B", 8, {kit: B_K, bass: bassline(B + B, HALF, then="Gmaj9"), keys: comp(B + B, 74),
                            tune: tune_clip(LOW, LOW2), rain: rain_held(8, 88)},
                   about="Bm9 - E9 - Gmaj9 - A13, half time, the tune sunk under the water and the rain back")
P["break"] = song.part("break", 4, {keys: pads(A, 64), tune: tune_clip(HOOK), rain: rain_held(4, 84)},
                       mute=[bass], about="the kit and the bass out: the hook alone over the keys and the rain")
P["A''"] = song.part("A''", 8, {kit: A3_K, bass: bassline(A + A, then="Gmaj9"), keys: comp(A + A, 84),
                                tune: tune_clip(HOOK, ANSWER)},
                     about="all in, the open hat up")
P["home"] = song.part("home", 4, {kit: TICK_K, bass: bassline(HOME, LONG), keys: pads(HOME, 62),
                                  tune: tune_clip(LAST), rain: rain_held(4, 90, at=6)},
                      about="the kit out but its tick, long roots, the hook's first phrase falling to D; Dmaj9 at last")

song.order(P["rain"], P["A"], P["A'"], P["B"], P["break"], P["A''"], P["home"])

if __name__ == "__main__":
    song.main()
