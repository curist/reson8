#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Whale: a deep-water piece — the call, the answer, and the water under both.

The whale's call is a glide, so this score uses the one thing in the palette that glides: a TIDE pad in `legato` with the
track's PORTA at 110 (about 1.5 s), its notes overlapping so each one slides into the next instead of being struck, and
a slow WOBBLE on top — the vibrato arriving after a moment, the way a moan does. Two voices answer each other a fourth
apart.

  T2  TIDE abyss      the bed: dark (its cutoff 0.8 of an octave down), three notes a bar held two
  T3  TIDE eclipse    the air above: the lp+bp filter, band-passed, so only the chord's middle is left
  T4  KNOT void       the sub: one note a paragraph, the half-ratio partial under it heard as pressure more than pitch
  T5  KNOT gong       the swell: its partials arrive late (the algorithm's own swell), which is the nearest thing here
                      to a groan from somewhere further off
  T6  TIDE moon       the call: legato, porta 110, glide chains that rise a fourth and fall back
  T7  TIDE aurora     the answer: the same, a fourth up, its cutoff wandering as it sings
  T8  KNOT glass      the pings: a high bell now and then, tiny against the bed
  T1  the kit         water: a noise tick and a rim under the deep section, nothing else

Landing 6/6b (2026-12-05): one MOD pattern spans the 40 bars (the mix opens out of the dark, goes under for the deep and
closes; the bed's cutoff, the calls' sends and the bed's and sub's level ride with it), and the mod envelopes move each note
(the bed's cutoff swells open, the call opens as it rises and the two drift apart in the stereo field, a ping's cutoff
falls as it rings). The call and the answer now take turns, and the climax is a longer cry with the answer in canon.

56 BPM (a bar is 4.3 s, so a glide of a second and a half is a slow one), D minor with the Dorian sixth: Dm9 - Bbmaj9 -
Gm9 - A7sus. Writes whale.xy; --check renders it with each paragraph's peaks. Run from anywhere:
python3 tools/demos/whale.py [--check]"""
from songkit import BAR, Song, drums, held, lane, mod_pat, notes

song = Song("whale", "Whale: a deep-water call on h1's TIDE and KNOT, D minor", 56, project="whale",
            band="dusty",                                # (its kit: Velvet)
            about=["TIDE in legato with porta 110 glides the call; KNOT's gong swells under it, void is the pressure.",
                   "Two calls answer each other a fourth apart; nothing here is struck twice in a hurry."])
kit = song.track(1, level=118, send2=90)
# the mod envelopes (6b), per note: env 1 and 2 as (target, attack, decay, sustain, release, amount, loop); targets 10 = the
# cutoff, 14 = pan (every synth engine takes both); amount 64 = none. The times are the knob's own 0..127 (127 ~ 10 s)
def menv(k: int, tgt: int, a: int, d: int, s: int, r: int, amt: int, loop: int = 0) -> dict:
    return {f"m{k}tgt": tgt, f"m{k}a": a, f"m{k}d": d, f"m{k}s": s, f"m{k}r": r, f"m{k}amt": amt, f"m{k}loop": loop}


bed = song.track(2, "abyss", "the bed, dark: each chord's cutoff swells open and settles",
                 params={"r": 70, **menv(1, 10, 112, 64, 110, 64, 98)}, level=110, pan=64, send2=70)
air = song.track(3, "eclipse", "the air above it, band-passed", params={"r": 62}, level=112, pan=86, send1=28,
                 send2=84)
sub = song.track(4, "void", "the sub", params={"r": 80}, level=127, pan=64, send2=56)
gong = song.track(5, "gong", "the swell, its partials late", params={"r": 104}, level=127, pan=48, send1=44, send2=92)
call = song.track(6, "moon", "the call: legato, porta 110, a slow wobble", params={"r": 88, "vmode": 2, "porta": 110, **menv(1, 10, 98, 64, 96, 64, 96),
                                         **menv(2, 14, 108, 64, 127, 64, 46)},
                  level=127, pan=58, send1=52, send2=88,
                  ltype="wobble", lspeed=50, lamt=58, ldest=64, lx=40)   # (ldest 64: the vibrato alone, no tremolo)
answer = song.track(7, "aurora", "the answer, an octave up", params={"r": 88, "vmode": 2, "porta": 110, **menv(1, 10, 98, 64, 96, 64, 94),
                                           **menv(2, 14, 108, 64, 127, 64, 82)},
                    level=124, pan=74, send1=52, send2=88,
                    ltype="wobble", lspeed=50, lamt=54, ldest=64, lx=40)
ping = song.track(8, "glass", "the pings", params={"r": 92, **menv(1, 10, 0, 96, 0, 64, 100)}, level=127, pan=36, send1=50,
                  send2=94)

CH = {                                              # the bed's voicing, then the air's, over the middle of it
    "Dm9": (("D2", "F2", "A2"), ("C4", "E4", "A4")),
    "Bb9": (("Bb1", "D2", "F2"), ("A3", "C4", "F4")),
    "Gm9": (("G1", "Bb1", "D2"), ("F3", "A3", "D4")),
    "A7s": (("A1", "D2", "E2"), ("G3", "A3", "D4")),
    "Eb9": (("Eb2", "G2", "Bb2"), ("D4", "F4", "Bb4")),   # (the deep's new colour: a flat second over the G pedal)
}
HOME = ["Dm9", "Bb9", "Gm9", "A7s"]                  # i - VI - iv - V(sus)
HOME2 = ["Dm9", "Bb9", "Gm9", "Dm9"]                 # the same, settling home
DEEPC = ["Gm9", "Eb9", "Bb9", "A7s"]                 # the deep section moves down, under the G, and leans on the V
DEEPC2 = ["Gm9", "Eb9", "Dm9", "Dm9"]                # ... and then lets it go home


def bed_of(names, lower: int = 0) -> "object":
    """a chord a bar, held: the bed's three notes, or the air's two over the middle (a bar is 4.3 s at 56 BPM)"""
    vs = [CH[n][lower][:2] if lower else CH[n][lower] for n in names]
    return held(vs, every=1, len_=15.5, vel=60 if lower else 72)


def sub_note(root: str) -> "object":
    return notes([(0, 0, 63.5, 92, root)], bars=4)   # (one note across the whole paragraph)


def swell(root: str, vel: int = 84) -> "object":
    return notes([(0, 0, 63.5, vel, root)], bars=4)  # (one swell: the gong's partials arrive late)


def call_line(*bars: "tuple[int, float, str, int]") -> "object":
    """the call: overlapping notes, so each one glides into the next (legato and PORTA do the rest)"""
    return notes([(b, s, ln, v, n) for b, bar in enumerate(bars) for s, ln, n, v in bar], 4)


def ping_line(*pings: "tuple[int, int, str, int]") -> "object":
    """the pings: (bar, step, note, velocity), each a bell that rings four steps and then its own tail"""
    return notes([(b, s, 4, v, n) for b, s, n, v in pings], bars=4)


# the calls: rise a fourth, hold, fall home — the notes overlap, which is what makes them one sound rather than three.
# Written where they sound (a preset's octave is its own: a written C4 on moon sounds C4, measured): the call around
# A2-D3, the answer an octave over it. The call takes the first two bars of a paragraph and the answer the last two:
# they take turns, the way two animals do (the first version played them on top of each other).
CALL_1 = call_line([(0, 7, "A2", 96), (4, 9, "D3", 104)],
                   [(0, 6, "F3", 100), (5, 10, "D3", 96)],
                   [], [])
ANS_1 = call_line([], [],
                  [(0, 7, "A3", 96), (4, 9, "D4", 104)],
                  [(0, 6, "G4", 100), (5, 10, "D4", 96)])
CALL_3 = call_line([(0, 8, "A2", 92), (5, 11, "D3", 98)], [], [], [])
CALL_4 = call_line([(0, 7, "G3", 94), (4, 9, "D3", 100)],
                   [(0, 6, "F3", 96), (5, 10, "D3", 92)],
                   [], [])
# the cry (the climax): a longer reach, A up to the A above, held a moment, then down over the next bar
CALL_5 = call_line([(0, 5, "A2", 96), (4, 6, "D3", 100), (8, 9, "F3", 104)],
                   [(0, 9, "A3", 112), (8, 8, "F3", 100)],
                   [(0, 14, "D3", 90)],
                   [])
# the answer to the cry, a fourth up, a bar behind: the whales in canon
ANS_5 = call_line([], [(0, 7, "D4", 92), (4, 9, "G4", 102)],
                  [(0, 8, "A4", 104), (6, 10, "D4", 94)],
                  [])
ANS_D = call_line([], [],                              # (the deep's answer: lower, and later)
                  [(0, 8, "D3", 94), (5, 11, "A3", 98)],
                  [(0, 12, "D3", 90)])

PING_A = ping_line((0, 10, "A5", 80))
PING_B = ping_line((0, 14, "G5", 76), (2, 6, "D5", 70))
PING_C = ping_line((0, 2, "A5", 78), (1, 10, "G5", 72), (3, 2, "D5", 68))    # (the way back: three, falling)
WATER = drums(4, s9="....g.......g...", s8="........x.......")
SONAR = drums(4, s8="." * 32 + "x" + "." * 31)                               # (once, on the third bar's downbeat)

# the one MOD pattern under the whole piece: 40 steps of a bar (the piece is 40 bars, so every paragraph carries on from
# the one before). The mix rises out of the dark, holds open for the calls, goes under for the deep, and closes at the
# end; the bed's cutoff and the calls' and pings' sends move with it.
ARC = mod_pat(40, BAR,
              lane("mst", "mfilt", "smooth", bars={0: 30, 7: 56, 9: 64, 22: 64, 25: 42, 31: 46, 33: 64, 36: 64, 39: 26}),
              lane(bed, "cut", "smooth", bars={0: 30, 8: 36, 16: 42, 22: 56, 25: 30, 31: 32, 33: 40, 39: 28}),
              lane(call, "send2", "smooth", bars={0: 88, 22: 96, 25: 120, 32: 96}),
              lane(answer, "send2", "smooth", bars={0: 88, 22: 96, 25: 120, 32: 96}),
              lane(bed, "level", "smooth", bars={0: 100, 8: 104, 16: 108, 22: 114, 26: 102, 32: 104, 39: 90}),
              lane(sub, "level", "smooth", bars={0: 108, 16: 112, 21: 127, 27: 112, 32: 108, 39: 96}),
              lane(ping, "send1", "smooth", bars={0: 50, 16: 62, 25: 90, 33: 66}))

# ---- the paragraphs, four bars each: the piece moves when a sound enters, not when a bar count is reached --------
P = {}


def para(name: str, plays: dict, about: str, chords=None, root: str = "D2"):
    """a paragraph: the bed, the air and the sub every time, what the arrangement adds, and the one MOD pattern"""
    plays = {bed: bed_of(chords), air: bed_of(chords, 1), sub: sub_note(root), **plays}
    return song.part(name, 4, plays, about=about, mod=ARC)


P["surface"] = para("surface", {ping: PING_A}, "the bed, the air and the pressure under them, the mix coming up out of "
                    "the dark; one ping", HOME)
P["still"] = para("still", {}, "the bed alone, settling home", HOME2)
P["first"] = para("first", {gong: swell("A2", 80), call: CALL_1}, "the first call: up a fourth, hold, back home; the "
                  "gong under it", HOME)
P["first2"] = para("first2", {gong: swell("F2", 74), call: CALL_3}, "a short call while the gong answers", HOME2)
P["answer"] = para("answer", {gong: swell("F2", 86), call: CALL_1, answer: ANS_1}, "the call, and the answer an "
                   "octave up in the bars after it", HOME)
P["answer2"] = para("answer2", {gong: swell("A2", 92), call: CALL_5, answer: ANS_5, ping: PING_B}, "the cry, and the "
                    "answer in canon behind it: the climax", HOME2)
P["deep"] = para("deep", {kit: SONAR, gong: swell("G1", 90), call: CALL_4, answer: ANS_D, ping: PING_B},
                 "down: the bed settles on G and Eb, the calls lower, one sonar tick", DEEPC, "G2")
P["deep2"] = para("deep2", {kit: WATER, gong: swell("G1", 84), call: CALL_4, ping: PING_B},
                  "the deep section again, the water ticks, the answer gone", DEEPC2, "G2")
P["back"] = para("back", {call: CALL_3, ping: PING_C}, "up again: one rising call, the pings falling", HOME)
P["back2"] = para("back2", {}, "the bed alone, left ringing, the mix closing over it", HOME2)

song.order(P["surface"], P["still"], P["first"], P["first2"], P["answer"], P["answer2"], P["deep"], P["deep2"],
           P["back"], P["back2"])

if __name__ == "__main__":
    song.main()
