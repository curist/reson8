#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Glass tide: an ambient piece on h1's other two instruments — KNOT's bells over TIDE's pads.

Ambient is where this pair belongs, and the score is written the way an ambient session is: one chord a bar, nothing
hurrying, a sound entering every eight bars and leaving again.

  T2  TIDE aurora     the pad: its cutoff wanders on the track's own wave LFO (the preset's), so the chords breathe
  T3  TIDE eclipse    the air above it: the lp+bp filter type, band-passed, so only the chord's middle survives
  T4  TIDE abyss      the drone: one note under each paragraph, dark (cutoff 0.8 of an octave down)
  T5  KNOT glass      the bells: the melody, inharmonic partials that ring on after the note
  T6  KNOT chime      the shimmer: a high bell on the offbeat, the same figure under everything
  T7  KNOT box        the far bells: high, thin, only in the middle section
  T8  TIDE comet      the sweeps: the void opening and closing the piece
  T1  the kit         soft: a shaker and a rim, only where the piece needs a pulse

D minor with a lydian cast (Dm9 - Bbmaj9 - Gm9 - A7sus), then F and C for the middle, Bb and F for the top. 64 BPM, so
a bar is 3.75 s and a held chord has time to bloom: TIDE's filter envelope opens over a second and a half after each
note, which is the whole point of writing it slowly. Writes glass_tide.xy; --check renders it with each
paragraph's peaks. Run from anywhere: python3 tools/demos/glass_tide.py [--check]"""
from songkit import BAR, Song, drums, held, notes

song = Song("glass_tide", "Glass tide: an ambient piece on KNOT's bells and TIDE's pads, D minor", 64,
            project="glass", band="dusty",               # (its kit: Velvet, round and dusty)
            about=["KNOT and TIDE: the bells over the pads, a drone under them, the sea in the filter.",
                   "One chord a bar at 64 BPM; each sound enters on a paragraph and leaves again."])
kit = song.track(1)
pad = song.track(2, "aurora", "the pad, its cutoff wandering", params={"r": 58}, level=104, pan=64, send1=30,
                 send2=74)
air = song.track(3, "eclipse", "the air above it, band-passed", params={"r": 50}, level=105, pan=88, send1=24,
                 send2=82)
drone = song.track(4, "abyss", "the drone, dark", params={"r": 68}, level=127, pan=64, send2=60)
glass = song.track(5, "glass", "the bells, the melody", params={"r": 84}, level=121, pan=52, send1=52, send2=86)
chime = song.track(6, "chime", "the shimmer, high on the offbeat", params={"r": 72}, level=96, pan=76,
                   send1=46, send2=90)
box = song.track(7, "box", "the far bells", params={"r": 84}, level=88, pan=34, send1=54, send2=88)
comet = song.track(8, "comet", "the sweeps", params={"r": 86}, level=106, pan=70, send2=94)

# a chord voiced twice: the pad's three notes low, the air's three an octave over the middle (maj9, min9, sus)
CH = {
    "Dm9": (("D3", "F3", "A3"), ("C4", "E4", "A4")),
    "Bb9": (("Bb2", "D3", "F3"), ("A3", "C4", "F4")),
    "Gm9": (("G2", "Bb2", "D3"), ("F3", "A3", "D4")),
    "A7s": (("A2", "D3", "E3"), ("G3", "A3", "D4")),
    "F9": (("F2", "A2", "C3"), ("E3", "G3", "C4")),
    "C9": (("C3", "E3", "G3"), ("B3", "D4", "G4")),
    "Am9": (("A2", "C3", "E3"), ("G3", "B3", "E4")),
    "Bb_F": (("A2", "C3", "F3"), ("E3", "A3", "C4")),
}
A = ["Dm9", "Bb9", "Gm9", "A7s"]                             # the piece's home: i - VI - iv - V(sus)
B = ["F9", "C9", "Dm9", "Dm9"]                              # the middle, brighter
T = ["Bb9", "Bb_F", "Gm9", "A7s"]                           # the top, opening out
DRONE = {"A": "D2", "B": "F2", "T": "Bb1", "C": "D2"}       # the drone's note for each progression


def pads(names, lower: int = 0) -> "object":
    """one chord a bar, held: the pad's three notes, or the air's three an octave up (lower 1)"""
    return held([CH[n][lower][:2] if lower else CH[n][lower] for n in names], every=1, len_=14.5,
                vel=60 if lower else 72)


def drone_note(root: str) -> "object":
    """two notes to the clip: one under each pair of bars (a four-bar clip, so the drone never falls silent)"""
    return notes([(0, 0, 31.5, 88, root), (2, 0, 31.5, 84, root)], bars=4)


def bells(*bars: "tuple[int, float, str, int]", bars_: int = 4) -> "object":
    return notes([(b, s, ln, v, n) for b, bar in enumerate(bars) for s, ln, n, v in bar], bars_)


def shimmer(names) -> "object":
    """one high note a bar, barely there"""
    return notes([(b, 6, 3, 60, n) for b, n in enumerate(names)], 4)


# ---- the melodies -----------------------------------------------------------------------------------------------
GLASS_A = bells([(0, 6, "D5", 84), (8, 4, "A4", 74)],
                [(2, 5, "F5", 82), (10, 4, "D5", 72)],
                [(0, 6, "G5", 86), (9, 4, "Bb4", 72)],
                [(0, 8, "A4", 82), (11, 4, "E5", 76)])

GLASS_B = bells([(0, 6, "A5", 88), (8, 4, "G5", 76)],
                [(0, 6, "E5", 84), (8, 4, "G5", 74)],
                [(2, 8, "D5", 84), (12, 4, "F5", 74)],
                [(0, 12, "A4", 80)])

GLASS_T = bells([(0, 6, "F5", 88), (7, 4, "Bb5", 82)],
                [(0, 6, "A5", 90), (8, 4, "C6", 78)],
                [(0, 6, "Bb5", 86), (8, 4, "D6", 76)],
                [(2, 10, "E5", 82)])

GLASS_END = bells([(0, 12, "D5", 78)], bars_=4)

SH_A = shimmer(["A5", "D6", "F5", "E5"])                     # the shimmer's four notes, the piece's own
SH_T = shimmer(["D6", "F6", "Bb5", "C6"])

BOX_B = bells([(0, 8, "D6", 62)], [(6, 6, "A5", 58)], [(0, 8, "F6", 60)], [(6, 6, "C6", 56)])

SWEEP_IN = notes([(0, 0, 15.5, 84, "D3"), (1, 8, 15.5, 78, "A2")], bars=4)
SWEEP_TOP = notes([(0, 0, 31.5, 82, "D2")], bars=4)

SOFT = drums(4, s9="..o...o...o...o.", s8="........x.......", s5="....g.......g...")

# ---- the paragraphs ----------------------------------------------------------------------------------------------
P = {}
P["still"] = song.part("still", 8, {pad: pads(A), air: pads(A, 1), drone: drone_note(DRONE["A"]),
                                    comet: SWEEP_IN},
                       about="the pad, the air, the drone; nothing else yet")
P["glass"] = song.part("glass", 8, {pad: pads(A), air: pads(A, 1), drone: drone_note(DRONE["A"]),
                                    glass: GLASS_A},
                       about="the bells enter on the melody")
P["swell"] = song.part("swell", 8, {kit: SOFT, pad: pads(A), air: pads(A, 1), drone: drone_note(DRONE["A"]),
                                    glass: GLASS_A, chime: SH_A, comet: SWEEP_IN},
                       about="the shimmer and a soft pulse, the sea's swell")
P["deep"] = song.part("deep", 8, {kit: SOFT, pad: pads(B), air: pads(B, 1), drone: drone_note(DRONE["B"]),
                                  glass: GLASS_B, box: BOX_B, chime: SH_A},
                      about="F and C; the far bells arrive, thin and high")
P["lift"] = song.part("lift", 8, {kit: SOFT, pad: pads(T), air: pads(T, 1), drone: drone_note(DRONE["T"]),
                                  glass: GLASS_T, box: BOX_B, chime: SH_T, comet: SWEEP_TOP},
                      about="the top: Bb opening to F, the sweeps at their widest")
P["return"] = song.part("return", 8, {pad: pads(A), air: pads(A, 1), drone: drone_note(DRONE["A"]),
                                      glass: GLASS_B, comet: SWEEP_IN},
                        about="back to D, the bells answering")
P["coda"] = song.part("coda", 8, {pad: pads(["Dm9"] * 4), air: pads(["Dm9"] * 4, 1),
                                    drone: drone_note(DRONE["C"]), glass: GLASS_END},
                      about="the air alone on D, one bell, the drone under it")

song.order(P["still"], P["glass"], P["swell"], P["deep"], P["lift"], P["return"], P["coda"])

if __name__ == "__main__":
    song.main()
