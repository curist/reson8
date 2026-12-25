#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Dust: a lo-fi piece — h1's own sounds playing the parts a dusty sampler record is made of.

Lo-fi wants three things this palette can actually give: a warm sustained chord, a round bass under it and one
cracked, mid-fi voice on top. Here that is

  T3  TIDE moon       the chords: detuned and soft, its filter blooming a second and a half into every chord (the
                      preset's own attack), voiced without their roots because the bass has them — Fmaj9 over F, the
                      same four notes heard as Dm9 over D, and played around F3-E4 where a Rhodes sits
  T2  KNOT organ      the bass: additive partials at 2, 3, 4 and 6, which at the bottom of the instrument is a warm
                      organ bass rather than a sub; the release is cut so each note stops with the kick
  T4  PIP pulse       the melody, CRUNCH at 44: the one cracked voice, an octave-thin pulse with echo on it
  T5  PIP triad       the chord chops, CRUNCH at 56 — one note becomes the chord, SHAPE picking its quality
  T6  KNOT glass      a bell on the turnarounds, nothing more
  T8  KNOT void       the low pad that opens under the B section and closes the piece
  T1  the kit         Linen: short and dry, boom-bap with ghost notes, hats that tick rather than hiss

A lazy groove (the project's "lazy" type, 45 % on the drums): 2 and 4 laid back, which is the whole feel. F major with
the C major relative foreseen (Fmaj9 - Em7 - Dm9 - Cmaj9), Bb for the B section, 78 BPM. Writes dust.xy;
--check renders it with each paragraph's peaks. Run from anywhere: python3 tools/demos/dust.py [--check]"""
from songkit import BAR, Song, drums, held, line, notes

song = Song("dust", "Dust: lo-fi on h1's own sounds — PIP crunched over KNOT's organ and TIDE's pad", 78,
            project="dust", band="parlour",               # (its kit: Linen, short and dry)
            groove="lazy",
            about=["TIDE moon's chords, KNOT organ's bass, PIP crunch as the cracked voice, KNOT glass for the bells.",
                   "Lazy groove at 45 % on the drums: 2 and 4 laid back."])
kit = song.track(1, level=87)
bass = song.track(2, "knot_organ", "the organ bass, additive partials", params={"r": 54}, level=123, pan=64)
keys = song.track(3, "moon", "the chords, soft and bloomed", params={"r": 68}, level=94, pan=68, send1=30, send2=44)
lead = song.track(4, "pip_pulse", "the melody, CRUNCH 44", params={"camt": 44, "e1": 30}, level=114, pan=60,
                  send1=56, send2=40)
chops = song.track(5, "pip_triad", "the chord chops, CRUNCH 56", params={"camt": 56, "r": 60}, level=102, pan=44,
                   send1=48, send2=38)
bell = song.track(6, "glass", "a bell on the turnarounds", params={"r": 90}, level=96, pan=78, send1=52, send2=76)
deep = song.track(8, "void", "the low pad under the B section", params={"r": 74}, level=104, pan=64, send2=64)

# TRIAD's SHAPE locks the chord quality: 10 major, 34 minor
MAJOR, MINOR = 10, 34

# the chords, in the register they sound (a preset's octave is its own: a written C4 on moon sounds C4, measured), and
# without their roots — the bass has those, so F A C E over an F bass is Fmaj9, over a D bass Dm9
CH = {
    "F9": ("F3", "A3", "C4", "E4"), "Em7": ("E3", "G3", "B3", "D4"), "Dm9": ("F3", "A3", "C4", "E4"),
    "C9": ("E3", "G3", "B3", "D4"), "Bb9": ("D3", "F3", "A3", "C4"), "Am7": ("C3", "E3", "G3", "B3"),
    "G13": ("F3", "A3", "B3", "E4"), "Am9": ("G3", "B3", "C4", "E4"), "Em9": ("D3", "F3", "A3", "B3"),
}
A = [("F9", "F2", MAJOR), ("Em7", "E2", MINOR), ("Dm9", "D2", MINOR), ("C9", "C2", MAJOR)]
A2 = A[:3] + [("G13", "G1", MAJOR)]
B = [("Bb9", "Bb1", MAJOR), ("Am7", "A1", MINOR), ("Dm9", "D2", MINOR), ("G13", "G1", MAJOR)]
BR = [("Am9", "A1", MINOR), ("Em9", "E2", MINOR), ("F9", "F2", MAJOR), ("G13", "G1", MAJOR)]


def pad(chords, len_: float = 14.5, vel: int = 66) -> "object":
    """the chords held most of the bar, one a bar"""
    return held([CH[n] for n, _, _ in chords], every=1, len_=len_, vel=vel)


def chops_on(chords, steps=(6, 14), vel: int = 84, len_: float = 1.2) -> "object":
    """the chord chopped on these steps of each bar, TRIAD's SHAPE locked to the quality"""
    c = notes([(b, s, len_, vel if s == steps[0] else vel - 8, CH[n][0]) for b, (n, _, _) in enumerate(chords)
               for s in steps])
    for b, (_, _, q) in enumerate(chords):
        for s in steps:
            c = c.lock(b * BAR + s, "e1", q)
    return c


def low_pad(names, vel: int = 54) -> "object":
    """the low pad: two notes only (its root and the chord's upper note), held the bar"""
    return held([(CH[n][0], CH[n][2]) for n in names], every=1, len_=15.5, vel=vel)


def bells(*bars: "tuple[int, float, str, int]") -> "object":
    return notes([(b, s, ln, v, n) for b, bar in enumerate(bars) for s, ln, n, v in bar])


# ---- the bass: lazy, root on the one, a fifth to answer it, the octave at the end of the bar -----------------------
LAZY = [(0, 0, 2.9, 116), (5, 7, 1.4, 88), (8, 0, 2.4, 100), (13, 12, 1.9, 92)]
HALF = [(0, 0, 5.9, 116), (8, 7, 2.4, 92), (12, 0, 2.9, 100)]


def bass_line(chords, fig=LAZY) -> "object":
    return line((r, [(s, iv, ln, v, 0) for s, iv, ln, v in fig]) for _, r, _ in chords)


# ---- the melodies ------------------------------------------------------------------------------------------------
TUNE_A = [((2, 2, "A4", 96), (6, 3, "C5", 100), (12, 2, "E5", 92)),
          ((4, 4, "D5", 96), (10, 2, "B4", 88)),
          ((0, 3, "C5", 92), (5, 2, "A4", 88), (8, 4, "F4", 90)),
          ((2, 6, "G4", 92), (10, 2, "E4", 84))]

TUNE_A2 = [((2, 2, "A4", 96), (6, 3, "C5", 100), (12, 2, "D5", 94)),
           ((4, 4, "E5", 98), (10, 2, "D5", 88)),
           ((0, 3, "F5", 100), (5, 2, "E5", 90), (8, 4, "C5", 92)),
           ((2, 4, "D5", 94), (8, 2, "B4", 86), (12, 4, "G4", 88))]

TUNE_B = [((0, 3, "D5", 96), (4, 2, "F5", 98), (8, 4, "A5", 96)),
          ((2, 3, "E5", 92), (6, 2, "C5", 88), (10, 4, "A4", 90)),
          ((0, 4, "D5", 94), (6, 2, "F5", 96), (10, 2, "E5", 88)),
          ((0, 6, "D5", 92), (8, 2, "B4", 86), (12, 2, "G4", 84))]


def tune(bars) -> "object":
    return notes([(b, s, ln, v, n) for b, bar in enumerate(bars) for s, ln, n, v in bar])


BELLS_A = bells([(10, 3, "A5", 76)], [(6, 4, "G5", 70)], [(4, 3, "E5", 72)], [(10, 6, "C5", 68)])
BELLS_B = bells([(6, 4, "D6", 72)], [(10, 3, "C6", 70)], [(4, 4, "A5", 74)], [(10, 6, "G5", 68)])

# ---- the kit: Linen, boom-bap with the 2 and 4 laid back ---------------------------------------------------------
A_K = drums(4, s1="x......x..x.....", s2="....x.......x...", s3="x.o.x.o.x.o.x.o.", s5="......g.........",
            s8="..........g.....").pattern(1, 50, 45)
A_K2 = drums(4, s1="x......x..x.....", s2="....x.......x...", s3="x.o.x.o.x.o.x.o.", s4=".......x........",
             s5="......g.........", s8="..........g.....").pattern(1, 50, 45)
B_K = drums(4, s1="x.......x.......", s2="........x.......", s3="x.o.x.o.x.o.x.o.", s4="......x.........",
            s5=".......g........", s8="..g.........g...").pattern(1, 50, 45)
BR_K = drums(4, s3="x.o.x.o.x.o.x.o.", s8="....g.......g...", s5="............g...").pattern(1, 50, 45)
INTRO_K = drums(4, s9="g..g...g..g...g.", s8=".......g........").pattern(1, 50, 45)
END_K = drums(4, s1="x...............", s8="........g.......").pattern(1, 50, 45)

# ---- the paragraphs ----------------------------------------------------------------------------------------------
P = {}
P["intro"] = song.part("intro", 4, {kit: INTRO_K, keys: pad(A)}, mute=[bass, lead, chops, bell, deep],
                       about="the chords and the vinyl tick, nothing else")
P["A1"] = song.part("A", 4, {kit: A_K, bass: bass_line(A), keys: pad(A), lead: tune(TUNE_A)},
                    about="the loop: Fmaj9 - Em7 - Dm9 - Cmaj9, the melody over it")
P["A2"] = song.part("A", 4, {kit: A_K2, bass: bass_line(A), keys: pad(A), lead: tune(TUNE_A2),
                             bell: BELLS_A},
                    about="the answer, a bell on the turnarounds")
P["A3"] = song.part("A", 4, {kit: A_K2, bass: bass_line(A), keys: pad(A), lead: tune(TUNE_A),
                             chops: chops_on(A), bell: BELLS_A},
                    about="the chops in, CRUNCH on them")
P["bridge"] = song.part("bridge", 4, {kit: BR_K, bass: bass_line(BR), keys: pad(BR), lead: tune(TUNE_A)},
                        about="Am9 - Em9 - Fmaj9 - G13, the drums thinned to hats and rim")
P["B1"] = song.part("B", 4, {kit: B_K, bass: bass_line(B, HALF), keys: pad(B), lead: tune(TUNE_B),
                             deep: low_pad(["Bb9"] * 4)},
                      about="Bb, half-time drums, the low pad opening under it")
P["B2"] = song.part("B", 4, {kit: A_K, bass: bass_line(B), keys: pad(B), lead: tune(TUNE_B), chops: chops_on(B),
                             bell: BELLS_B, deep: low_pad(["Bb9"] * 4)},
                      about="the B section full: chops, bells, the pad")
P["break"] = song.part("break", 4, {keys: pad(A, len_=15.5, vel=60), lead: tune(TUNE_A2), bell: BELLS_A},
                       about="the drums out: the chords, the melody and a bell")
P["A4"] = song.part("A", 4, {kit: A_K, bass: bass_line(A), keys: pad(A), lead: tune(TUNE_A), chops: chops_on(A),
                             bell: BELLS_A},
                     about="the loop returns, everything in")
P["A5"] = song.part("A", 4, {kit: A_K2, bass: bass_line(A), keys: pad(A), lead: tune(TUNE_A2), chops: chops_on(A),
                             bell: BELLS_A},
                     about="the last pass of the loop")
P["outro"] = song.part("outro", 4, {kit: END_K, bass: bass_line([("F9", "F2", MAJOR)] * 4, HALF),
                                    keys: pad([("F9", "F2", MAJOR)] * 4, len_=15.5, vel=62), bell: BELLS_A,
                                    deep: low_pad(["F9"] * 4, vel=52)},
                     about="F held, the drums and the bells let go")

song.order(P["intro"], P["A1"], P["A2"], P["A3"], P["bridge"], P["B1"], P["B2"], P["break"], P["A4"], P["A5"],
           P["outro"])

if __name__ == "__main__":
    song.main()
