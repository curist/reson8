#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Underpass: jungle at 170, A minor — the break played by a kit, not chopped from a sample.

Upstream LOOM's jungle demo is the amen and the think break cut into slices. This tree has neither a slice engine nor a
sample bank, so the break is written into the kit instead: the syncopation, the ghost snare on Burlap's key 5, hats that
sit a few ticks late, and a `multiply` roll into the drop. What the break carried is here; the timbre of a '94 amen is
not, and is not imitated.

  T1  Burlap kit        the break: kick, snare, ghost snare (5), hats (3, the open one choked), the shaker (9) in
                        eighths in the intro and in drop B
  T2  pure (KNOT)       the sub: A1 F1 D2 E1, a long note a bar, mono, no sends
  T3  supersaw (pulse)  the reese: five saws, legato, the track's wave LFO on the filter
  T4  vowel pad         the pad under the drops: four notes, wide, into the hall
  T5  pulse stab        the dub stabs between the drums, into the dotted echo
  T6  aurora (TIDE)     the siren: legato and the porta, its cutoff wandering on the preset's own LFO

Harmony: Am9 - Fmaj9 - Dm9 - Em7, a bar each; the sub plays the roots. Song: intro 8 (pad, sub and siren, then the
break), build 4 (stabs in, a roll into the drop), drop A 8, change 4 (the break half-time, the sub alone under the
stabs), drop B 8 (ride and siren), outro 4. Writes underpass.xy; --check renders it with each paragraph's
peaks. Run from anywhere: python3 tools/demos/underpass.py [--check]"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import gen_kits  # noqa: E402
from songkit import BAR, FX1, FX2, Clip, Song, notes  # noqa: E402


def kit_knobs(kit: str) -> dict[str, int]:
    """a factory kit's keys as knob lines (tools/gen_kits.py --xy)"""
    return {k: int(v) for _, _, k, v in (ln.split() for ln in gen_kits.xy(kit).splitlines())}


song = Song("underpass", "Underpass: jungle at 170 on the kit, A minor", 170, project="underpass",
            band="strings",                               # (its kit: Burlap, kept and driven)
            master={"lo": 72, "hi": 74, "comp": 36, "level": 96},
            about=["The break written into Burlap (this tree has no slices and no sample bank): the syncopation, the",
                   "ghost snare and the roll are played, the '94 timbre is not claimed. Am9 - Fmaj9 - Dm9 - Em7."])

# ---- the sounds -----------------------------------------------------------------------------------------------------
kit = song.track(1, None, "Burlap, driven: the break", **{
    "engine": "kit", **kit_knobs("Burlap"), "level": 122, "ctype": "drive", "camt": 42, "ctone": 62, "cmix": 100,
    "d2.volume": 77, "d5.volume": 68, "d8.volume": 60, "d9.volume": 58, "d10.volume": 52, "d3.pan": 56, "d4.pan": 74,
    "send2": 8})
sub = song.track(2, "pure", "the sub, mono, dry", **{"vmode": "mono", "r": 58, "level": 120, "send1": 0,
                                                     "send2": 0})
reese = song.track(3, "supersaw", "the reese: five saws, legato", **{
    "e2": 104, "e3": "5", "e4": 84, "vmode": "legato", "porta": 10, "cut": 44, "res": 30,
    "ltype": "wave", "lspeed": 30, "lamt": 52, "ldest": "filter", "level": 106, "pan": 64, "send1": 24, "send2": 18})
pad = song.track(4, "vowel pad", "the pad", **{"level": 80, "pan": 40, "send1": 8, "send2": 62})
stab = song.track(5, "pulse stab", "the dub stabs", **{"r": 34, "level": 102, "pan": 82, "send1": 52, "send2": 28})
siren = song.track(6, "aurora", "the siren: TIDE, legato and the porta", **{
    "vmode": "mono", "porta": 26, "r": 70, "level": 96, "pan": 30, "send1": 40, "send2": 46})
song.track(FX1, engine="delay", e1=78, e2=64, e3=52, e4=68)      # a dotted echo, dark
song.track(FX2, engine="hall", e1=100, e2=66, e3=44, e4=70)      # a long hall

# ---- the harmony: a bar a chord ------------------------------------------------------------------------------------
PAD = [(0, ("C4", "E4", "G4", "B4")),                # Am9
       (0, ("E4", "G4", "A4", "C5")),                # Fmaj9
       (0, ("F4", "A4", "C5", "E5")),                # Dm9
       (0, ("D4", "G4", "B4", "D5"))]                # Em7
ROOT = ["A1", "F1", "D2", "E1"]
STAB = [("E4", "G4", "B4"), ("E4", "A4", "C5"), ("F4", "A4", "C5"), ("D4", "G4", "B4")]


def held_bars(chords, len_: float = 15.0, vel: int = 70) -> Clip:
    """each chord held nearly its whole bar"""
    return notes([(b, 0, len_, vel, ch) for b, ch in enumerate(chords)])


def sub_line(vel: int = 118) -> Clip:
    """a long root and its answer halfway through the bar"""
    return notes([(b, s, ln, vel if s == 0 else vel - 12, r)
                  for b, r in enumerate(ROOT) for s, ln in ((0, 7.4), (8, 7.0))])


def reese_line(vel: int = 100) -> Clip:
    """the root held, sliding into the next bar (the porta trick arrives at the note's own pitch, so the glide is the
    track's: legato with porta 10)"""
    return notes([(b, 0, 15.5, vel, r) for b, r in enumerate(ROOT)])


def stabs_line(at=(6, 11, 14), vel: int = 96) -> Clip:
    return notes([(b, s, 0.8, vel if s == at[0] else vel - 16, STAB[b]) for b in range(4) for s in at])


SIREN_A = notes([(0, 0, 30.5, 84, "E5")], 2)          # (two bars, one held call)
SIREN_B = notes([(0, 0, 7.5, 88, "A5"), (1, 0, 7.0, 84, "E5"), (2, 0, 4.5, 82, "C5"), (2, 8, 7.0, 86, "E5")], 4)


# ---- the break -----------------------------------------------------------------------------------------------------
def bars(*b: str) -> str:
    s = "".join(b)
    assert len(s) == len(b) * 16, (len(s), b)
    return s


KICK_A = bars("x..x......x.....", "x..x..x...x.....", "x..x......x..x..", "x..x......x.....")
SNARE_A = bars("....x.......x...", "....x.......x...", "....x.......x.x.", "....x.......x...")
GHOST_A = bars(".......g......g.", "..g....g..g...g.", ".......g......g.", "..g..g..g..g..g.")
HATS_A = bars("6.2.6.2.6.2.6.2.", "6.2.6.2.6.2.6.2.", "6.2.6.2.6.2.6.2.", "6.2.6.2.6.2.6.6.")
OPEN_A = bars("...........o....", "...........o....", "...........o....", "...........o....")

KICK_B = bars("x..x......x.....", "x..x..x...x.....", "x..x......x..x..", "x..x......x.....")
SNARE_B = bars("....x.......x...", "....x.......x...", "....x.......x...", "....x...x...x.x.")
GHOST_B = bars("..g....g..g...g.", ".......g......g.", "..g..g..g..g..g.", ".......g......g.")
HATS_B = bars("6.2.6.2.6.2.6.2.", "6.2.6.2.6.2.6.2.", "6.2.6.2.6.2.6.6.", "6.2.6.2.6.2.6.2.")
SHAKER_B = bars("o.o.o.o.o.o.o.o.", "o.o.o.o.o.o.o.o.", "o.o.o.o.o.o.o.o.", "o.o.o.o.o.o.o.o.")
SHAKER_IN = bars("g.g.g.g.g.g.g.g.", "g.g.g.g.g.g.g.g.", "g.g.g.g.g.g.g.g.", "g.g.g.g.g.g.g.g.")

KICK_C = bars("x.........x.....", "x.........x.....", "x.........x.....", "x.........x.....")   # the change: half-time
SNARE_C = bars("........x.......", "........x.......", "........x.......", "........x.......")
GHOST_C = bars("....g.......g...", "....g.......g...", "....g.......g...", "....g.......g...")
HATS_C = bars("6.2.6.2.6.2.6.2.", "6.2.6.2.6.2.6.2.", "6.2.6.2.6.2.6.2.", "6.2.6.2.6.2.6.2.")

HATS_IN = bars("2.......2.......", "2.......2.......", "2.......2.......", "2.......2.......")
TICK_IN = bars(".......g........", ".......g........", ".......g........", ".......g........")
GHOST_OUT = bars("................", "................", "................", "................")
KICK_IN = bars("................", "................", "x...x...x.......", "x...x...x.......")
SNARE_IN = bars("................", "................", "....x.......x...", "....x.......x...")

KICK_OUT = bars("x.......x.......", "x.......x.......", "x.......x.......", "x...............")
HATS_OUT = bars("6.2.6.2.6.2.6.2.", "6.2.6.2.6.2.6.2.", "6.2.6.2.6.2.6.2.", "6.2.............")


def breakk(kick: str, snare: str, ghost: str, hats: str, open_: str | None = None,
           shaker: str | None = None) -> Clip:
    """the break's keys: 1 kick, 2 snare, 3 and 4 the choked hats, 5 the ghost snare, 9 the shaker (Burlap's 8 and 10
    are a tom and an fm string in the slot map every kit shares, so neither is a ghost or a ride here)"""
    hits = {1: kick, 2: snare, 3: hats, 5: ghost}
    if open_:
        hits[4] = open_
    if shaker:
        hits[9] = shaker
    return Clip(4, hits=hits)


# the nudges sit on hat-only steps (2 and 6): a shade late, the looseness a chopped break has
BREAK_A = breakk(KICK_A, SNARE_A, GHOST_A, HATS_A, OPEN_A).nudge(2, 4).nudge(6, 3)
BREAK_B = breakk(KICK_B, SNARE_B, GHOST_B, HATS_B, OPEN_A, SHAKER_B).nudge(2, 4).nudge(6, 3)
BREAK_C = breakk(KICK_C, SNARE_C, GHOST_C, HATS_C).nudge(10, 5)
BREAK_IN = breakk(KICK_IN, SNARE_IN, TICK_IN, HATS_IN, shaker=SHAKER_IN)
BREAK_OUT = breakk(KICK_OUT, SNARE_C.replace("x", "."), GHOST_OUT, HATS_OUT)
# the roll into the drop: the bar's last snare multiplied into a stutter
ROLL = BREAK_A.trick(60, "multiply", 3).trick(62, "multiply", 6)

# ---- the paragraphs -------------------------------------------------------------------------------------------------
introA = song.part("intro", 4, {kit: breakk(bars(*["................"] * 4), bars(*["................"] * 4),
                                               TICK_IN, HATS_IN),
                                sub: sub_line(), pad: held_bars([c for _, c in PAD], vel=66),
                                siren: SIREN_A},
                   about="the pad, the sub and a held call over rim and ticks")
introB = song.part("intro", 4, {kit: breakk(KICK_IN, SNARE_IN, TICK_IN, HATS_IN), sub: sub_line(),
                                pad: held_bars([c for _, c in PAD], vel=62), siren: SIREN_A},
                   about="the break arrives under the pad")
build = song.part("build", 4, {kit: ROLL, sub: sub_line(), reese: reese_line(), stab: stabs_line(),
                               siren: SIREN_B},
                  about="the stabs in, the reese, a stutter into the drop")
dropA1 = song.part("drop A", 4, {kit: BREAK_A, sub: sub_line(), reese: reese_line(), pad: held_bars([c for _, c in PAD], vel=64),
                                 stab: stabs_line()}, about="the drop: the break, the sub, the reese, four notes of pad")
dropA2 = song.part("drop A", 4, {kit: BREAK_B, sub: sub_line(vel=122), reese: reese_line(vel=104),
                                 pad: held_bars([c for _, c in PAD], vel=66), stab: stabs_line(at=(3, 6, 11)),
                                 siren: SIREN_A},
                   about="the second half of the drop: the ghost fills, the call back")
change = song.part("change", 4, {kit: BREAK_C, sub: sub_line(vel=126), stab: stabs_line(at=(0, 7), vel=104)},
                   about="half-time, the sub alone under the stabs")
dropB1 = song.part("drop B", 4, {kit: BREAK_B, sub: sub_line(), reese: reese_line(),
                                 pad: held_bars([c for _, c in PAD], vel=64), stab: stabs_line(), siren: SIREN_B},
                   about="the shaker's eighths in, the siren climbing")
dropB2 = song.part("drop B", 4, {kit: ROLL, sub: sub_line(vel=122), reese: reese_line(vel=104),
                                 pad: held_bars([c for _, c in PAD], vel=68), stab: stabs_line(at=(3, 6, 11)),
                                 siren: SIREN_B},
                   about="the last drop: the roll again, everything still in")
outro = song.part("outro", 4, {kit: BREAK_OUT, sub: sub_line(vel=112),
                               pad: held_bars([c for _, c in PAD], len_=15.5, vel=58),
                               stab: stabs_line(at=(6, 14), vel=88)},
                  about="the kick and the ticks let go, the sub and the pad close it")

song.order(introA, introB, build, dropA1, dropA2, change, dropB1, dropB2, outro)

if __name__ == "__main__":
    song.main()
