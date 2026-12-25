#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Tirta: gamelan-style minimalism on KOI — interlocking parts of different lengths drifting against each other.

Tirta is holy water in Bali. The piece is a gamelan cycle heard through water: KOI's own instruments in every part,
a gong cycle of four bars, a kotekan split between two players, and two marimbas phasing the way Reich's pianos do.

  T4  KOI gamelan     the polos: the on-beat half of the kotekan, panned left
  T5  KOI gamelan     the sangsih: the off-beat half, panned right; together they are one line of sixteenths
  T3  KOI handpan     the hook: the balungan, the core melody the kotekan elaborates, a beat a note
  T6  KOI marimba     marimba I: a twelve-step figure on Clapping Music's rhythm, three beats against the bar's four
  T7  KOI marimba     marimba II: the same figure in thirteen steps, so it slips a sixteenth behind marimba I every
                      time round; at the peak it changes to twelve and the two lock together
  T1  KOI kalimba     a twenty-step figure (five beats) high up, built a note at a time and taken away the same way
  T2  KOI bowl        the gong: D2 at the top of every four-bar cycle, A2 (the kempur) half way; Bb1 and F2 in the B
                      section
  T8  KOI drops       water: scattered drops on chance conditions, opening and closing the piece
  FX I a quarter echo, dark; FX II the hall

D pelog in 12-TET: D Eb F A Bb (pelog selisir's 1 2 3 5 6), 112 BPM. KOI suits the kotekan because each voice keeps
its own SINK: the two gamelans each have a free sine LFO on SINK at their own slow rate (10 s and 8.7 s), so the water
drifts over the two halves of one line out of step, a phasing of colour over the phasing of notes; the marimbas' figure
carries its colour in locks (two notes under the water, one struck hard), so as the two marimbas slip apart the dark
and bright notes of one land against the other's; the handpan's gong tones sink a little at the end of every line, and
all the way at the end of the piece. The MOD track pulls the kotekan under the water in the last section.

The arc: drops on the surface, the marimba's pulse, the second marimba phasing, the hook, the polos alone (half a
kotekan), the whole kotekan, the B section on Bb with the kalimba built up note by note, the peak (the marimbas in
unison, the mallets harder), then the parts taken away while the kotekan sinks (marimba II, then marimba I and most of
the kalimba, the hook back to half speed), and the pond again: the hook's last line twice, its last D going under with
the last gong.

Patterns that are not a whole number of bars: songkit writes bar lengths, so cycle() marks a clip's own length and
Tirta.score() writes it (the sequencer loops each track at its own length, and keeps its place across a scene change
while its pattern stays the same). The water is written out as drops (KOI's DROPS, each
at its own depth and chance) rather than a held koi rain, so where each one falls is the score's.

Writes tirta.xy; --check renders it with each paragraph's peaks. Run from anywhere:
python3 tools/demos/tirta.py [--check]"""
import re

from songkit import BAR, FX1, FX2, Clip, Slot, Song, lane, mod_pat, notes

# ---- patterns that are not a whole number of bars ------------------------------------------------------------------
CYCLE: dict[int, int] = {}                                         # (by the clip itself: marimba II's
                                                                  # clip equals marimba I's but for its length)


def cycle(c: Clip, steps: int) -> Clip:
    """the clip looped every `steps` sixteenths (its notes and marks all inside them)"""
    if any(e.step >= steps for e in c.notes) or any(m.step >= steps for m in c.marks) or steps > c.bars * BAR:
        raise ValueError(f"tirta: a clip of {steps} steps with a note or a mark past them")
    CYCLE[id(c)] = steps
    return c


class Tirta(Song):
    def score(self, stats_each: bool = False) -> str:
        """songkit's score, with each cycle()'s pattern written at its own length"""
        text = super().score(stats_each)
        pats, _ = self._patterns()
        for t, clips in pats.items():
            for i, c in enumerate(clips, 1):
                n = CYCLE.get(id(c))
                if n:
                    text, k = re.subn(rf"^pat {t} {i} {c.bars * BAR}\b", f"pat {t} {i} {n}", text, flags=re.M)
                    if k != 1:
                        raise RuntimeError(f"tirta: T{t} pattern {i}'s length line not found once")
        return text


song = Tirta("tirta", "Tirta: gamelan minimalism on KOI, D pelog", 112, project="tirta", band="parlour",
             about=["KOI throughout: a kotekan on two gamelans, two marimbas phasing 12 against 13, a handpan's hook,",
                    "a bowl for the gong, kalimba built note by note, drops of water. D pelog, 112 BPM."],
             master={"lo": 66, "hi": 63, "comp": 30, "level": 116})

# SINK on a free LFO (ldest 4, "synth free": it runs on between notes, so each note takes the water where it is; lx 3
# the engine's fourth knob, SINK; a sine, lx2 1); lspeed 8 is 0.1 Hz, 10 the polos's 10 s against the sangsih's 8.7 s
WATER = dict(ltype="wave", ldest=4, lx=3, lx2=1, lamt=78)
kal = song.track(1, "kalimba", "the kalimba, built a note at a time", params={"r": 70}, e4=16,
                 level=114, pan=88, send1=40, send2=70)
bowl = song.track(2, "koi_bowl", "the gong", params={"r": 100}, e3=105, level=120, pan=64, send1=0, send2=50)
hook = song.track(3, "handpan", "the hook, the balungan", params={"r": 84}, level=104, pan=58, send1=16, send2=56)
polos = song.track(4, "gamelan", "the polos, on the beat", params={"r": 56}, e3=50, e4=22, level=112, pan=30,
                   send1=12, send2=50, lspeed=8, **WATER)
sangsih = song.track(5, "gamelan", "the sangsih, off the beat", params={"r": 56}, e3=50, e4=22, level=112, pan=98,
                     send1=12, send2=50, lspeed=10, **WATER)
mar1 = song.track(6, "marimba", "marimba I, twelve steps", params={"r": 50}, level=94, pan=44, send1=6, send2=36)
mar2 = song.track(7, "marimba", "marimba II, thirteen steps", params={"r": 50}, level=94, pan=84, send1=6, send2=36)
drops = song.track(8, "koi_drops", "water", params={"r": 70}, e3=88, level=118, pan=64, send1=44, send2=72)
song.track(FX1, None, "FX I: a quarter echo, dark", fx=Slot("delay", 64, 50, 34, mix=58))
song.track(FX2, None, "FX II: the hall", fx=Slot("hall", 100, 66, 44, mix=82))

# ---- the scale: D pelog, five tones an octave; a degree counts up from D4 -----------------------------------------
SC = ["D", "Eb", "F", "A", "Bb"]


def deg(i: int, octave: int = 4) -> str:
    return f"{SC[i % 5]}{octave + i // 5}"


# ---- the balungan: sixteen beats a cycle, the last on the gong tone ------------------------------------------------
BAL_A = [2, 1, 2, 3, 4, 3, 2, 1, 2, 3, 4, 5, 4, 3, 2, 0]          # F Eb F A | Bb A F Eb | F A Bb D' | Bb A F D
BAL_B = [3, 4, 3, 2, 1, 2, 3, 4, 5, 4, 3, 2, 1, 0, 1, -1]         # A Bb A F | Eb F A Bb | D' Bb A F | Eb D Eb Bb,


def balungan(bal, vel=96, every=1, sink_end=36) -> Clip:
    """a beat a note (or every second beat), the fourth of each line leaned on; the line's last note sinks a little"""
    cells = [(k // 4, (k % 4) * 4, 3.5 if k % 4 == 3 else 2.5, vel + (10 if k % 4 == 3 else 0) - (6 if k % 2 else 0),
              deg(d)) for k, d in enumerate(bal) if k % every == every - 1 or every == 1]
    return notes(cells, 4).lock(at(3, 12), "e4", sink_end)


def at(bar: int, step: int = 0) -> int:
    return bar * BAR + step


HOOK_A = balungan(BAL_A)
HOOK_HALF = balungan(BAL_A, vel=90, every=2)                     # (nibani: every second beat, the hook's entry)
HOOK_B = balungan(BAL_B, sink_end=40)
HOOK_PEAK = balungan(BAL_A, vel=106)
HOOK_END = (notes([(0, 0, 3.5, 92, deg(2)), (0, 8, 3.5, 92, deg(3)), (1, 0, 3.5, 94, deg(4)),
                   (1, 8, 3.5, 92, deg(2)), (2, 0, 3.5, 90, deg(1)), (3, 0, 7, 96, deg(0)),
                   (4, 8, 3.5, 78, deg(3)), (5, 8, 3.5, 74, deg(2)), (6, 0, 3.5, 76, deg(1)), (7, 0, 7, 88, deg(0))], 8)
            .lock(at(3), "e4", 40)
            .lock(at(7), "e4", 80))                               # (the last D goes under: darker, and bending down)


# ---- the kotekan: one line of sixteenths split between two players ------------------------------------------------
def kotekan(bal, style: str):
    """the composite line around each beat's balungan note (the second half of a beat already on the next one, as a
    kotekan anticipates), split: the polos takes the even sixteenths, the sangsih the odd. norot: the note and the one
    above it in turn; telu: a turn through three (the note, above, below, above)"""
    po, sa = [], []
    n = len(bal)
    for s in range(n * 4):
        k, j = divmod(s, 4)
        t = (bal[(k + 1) % n] if j >= 2 else bal[k]) + 5          # (an octave over the hook)
        if style == "norot":
            p = t + (j % 2)
        else:
            p = t + (0, 1, -1, 1)[j]
        vel = (100 if j == 0 else 86) if s % 2 == 0 else (92 if j == 1 else 82)
        (po if s % 2 == 0 else sa).append((s // 16, s % 16, 1.25, vel, deg(p)))
    return notes(po, 4), notes(sa, 4)


PO_N, SA_N = kotekan(BAL_A, "norot")
PO_A, SA_A = kotekan(BAL_A, "telu")
PO_B, SA_B = kotekan(BAL_B, "telu")


# ---- the marimbas: Clapping Music's rhythm on the scale, 12 steps; the second at 13 ----------------------------------
CLAP = (0, 1, 2, 4, 5, 7, 9, 10)                                  # x x x . x x . x . x x .
FIG = ("D3", "A3", "F3", "Bb3", "A3", "D4", "F3", "Eb4")


def marimba(steps: int) -> Clip:
    c = notes([(0, s, 1, 104 if i == 0 else 88, n) for i, (s, n) in enumerate(zip(CLAP, FIG))], 1)
    c = c.lock(0, "e1", 100)                                      # (the first struck hard: the figure's downbeat)
    c = c.lock(5, "e4", 44).lock(5, "e1", 30)                     # (two notes under the water, soft mallet)
    c = c.lock(9, "e4", 40).lock(9, "e1", 34)
    return cycle(c, steps)


MAR_12 = marimba(12)
MAR_13 = marimba(13)
MAR_PEAK = cycle(marimba(12).lock(10, "e4", 10), 12)              # (the peak's unison: a pattern of its own on both,
                                                                  # so the two start together at the bar line)


# ---- the kalimba: twenty steps (five beats), built a note at a time -----------------------------------------------
KAL = [(0, "A5"), (3, "D6"), (6, "Bb5"), (8, "F5"), (10, "A5"), (13, "Eb6"), (14, "D6"), (17, "Bb5")]
STAGES = [(0, 6), (0, 6, 10, 14), (0, 3, 6, 10, 13, 14), tuple(s for s, _ in KAL)]


def kalimba(stage: int) -> Clip:
    keep = STAGES[stage]
    return cycle(notes([(s // 16, s % 16, 1.5, 96 if s == 0 else 82, n) for s, n in KAL if s in keep], 2), 20)


KAL_S = [kalimba(i) for i in range(4)]


# ---- the gong and the water --------------------------------------------------------------------------------------
GONG_A = notes([(0, 0, 7, 112, "D2"), (2, 0, 7, 84, "A2")], 4)
GONG_B = notes([(0, 0, 7, 112, "Bb1"), (2, 0, 7, 84, "F2")], 4)


def ringing(c: Clip) -> Clip:
    """the bowl let ring: each note's release locked long (the intro and the end, where the voices are few)"""
    for e in c.notes:
        c = c.lock(e.step, "r", 124)
    return c


GONG_SURF = ringing(GONG_A + notes([(1, 0, 7, 58, "A3"), (3, 0, 7, 54, "D4")], 4))   # (singing-bowl rings between)
GONG_END = ringing(notes([(0, 0, 7, 112, "D2"), (1, 0, 7, 56, "A3"), (2, 0, 7, 76, "A2"), (3, 0, 7, 50, "D4"),
                          (4, 0, 7, 96, "D2"), (5, 0, 7, 50, "A3"), (7, 0, 7, 104, "D2")], 8))   # (the last gong
                                                                  # with the hook's last D)

# drops: scattered on chance conditions, each at its own depth (SINK) — a step's lock goes with its own voice
DROP = [(0, 3, "A5", 50, 20), (0, 8, "F5", 35, 50), (0, 11, "D6", 40, 70), (1, 2, "Bb4", 30, 30),
        (1, 6, "F5", 50, 40), (1, 11, "D5", 45, 25), (1, 14, "Bb5", 35, 10), (2, 1, "D5", 50, 60), (2, 6, "A4", 30, 90),
        (2, 9, "Eb6", 40, 30), (3, 0, "D6", 35, 45), (3, 4, "A5", 45, 80), (3, 12, "F6", 30, 15)]


def water(density: int = 0) -> Clip:
    """the drops: each plays its own chance, raised by `density`"""
    c = notes([(b, s, 2, 84, n) for b, s, n, _, _ in DROP], 4)
    for b, s, _, ch, sink in DROP:
        c = c.lock(at(b, s), "e4", sink)
        if ch + density < 100:                                    # (100 is no condition: the host reads a
            c = c.chance(at(b, s), ch + density)                  # chance of 100 as the first A:B, 1:2)
    return c


DROPS_IN = water(40)
DROPS_THIN = water(0)
DROPS_OUT = water(50)

# ---- the MOD track: the kotekan going under, a bar a step ---------------------------------------------------------
BRIGHT = mod_pat(8, 16,                                           # (the peak: the mallets harder, then back)
                 lane(polos, "e1", "smooth", bars={0: 64, 4: 96, 7: 72}),
                 lane(sangsih, "e1", "smooth", bars={0: 64, 4: 96, 7: 72}),
                 lane(hook, "e1", "smooth", bars={0: 64, 4: 90, 7: 70}))
UNDER = mod_pat(16, 16,
                lane(polos, "e4", "slow_start", bars={0: 22, 15: 60}),
                lane(sangsih, "e4", "slow_start", bars={0: 22, 15: 60}),
                lane(polos, "level", "slow_start", bars={0: 112, 15: 88}),
                lane(sangsih, "level", "slow_start", bars={0: 112, 15: 88}))

# ---- the paragraphs ------------------------------------------------------------------------------------------------
P = {}
P["surface"] = song.part("surface", 8, {drops: DROPS_IN, bowl: GONG_SURF},
                         about="drops on the surface, the gong under them")
P["pulse"] = song.part("pulse", 8, {drops: DROPS_THIN, bowl: GONG_SURF, mar1: MAR_12},
                       about="marimba I: twelve steps, three beats against the bar's four")
P["phase"] = song.part("phase", 8, {bowl: GONG_A, mar1: MAR_12, mar2: MAR_13},
                       about="marimba II in thirteen steps: a sixteenth further behind every time round")
P["hook"] = song.part("hook", 8, {bowl: GONG_A, mar1: MAR_12, mar2: MAR_13, hook: HOOK_HALF},
                      about="the hook enters at half speed, the marimbas still drifting")
P["polos"] = song.part("polos", 8, {bowl: GONG_A, mar1: MAR_12, mar2: MAR_13, hook: HOOK_A, polos: PO_N},
                       about="the polos alone: half a kotekan, the off-beats empty")
P["kotekan"] = song.part("kotekan", 16, {bowl: GONG_A, mar1: MAR_12, mar2: MAR_13, hook: HOOK_A, polos: PO_A,
                                         sangsih: SA_A},
                         about="the sangsih fills the gaps: one line of sixteenths, the water drifting over each half")
P["b1"] = song.part("ngembat", 8, {bowl: GONG_B, mar1: MAR_12, mar2: MAR_13, hook: HOOK_B, polos: PO_B,
                                   sangsih: SA_B, kal: KAL_S[0]},
                    about="the B section on Bb; the kalimba's first two notes")
P["b2"] = song.part("ngembat2", 8, {bowl: GONG_B, mar1: MAR_12, mar2: MAR_13, hook: HOOK_B, polos: PO_B,
                                    sangsih: SA_B, kal: KAL_S[1]},
                    about="the kalimba grows to four notes")
P["peak"] = song.part("peak", 8, {bowl: GONG_A, mar1: MAR_PEAK, mar2: MAR_PEAK, hook: HOOK_PEAK, polos: PO_A,
                                  sangsih: SA_A, kal: KAL_S[3]}, mod=BRIGHT,
                      about="back to D: the marimbas lock in unison, the kalimba whole")
P["sink"] = song.part("sink", 8, {bowl: GONG_A, mar1: MAR_PEAK, hook: HOOK_A, polos: PO_N, sangsih: SA_N,
                                  kal: KAL_S[2]}, mod=UNDER,
                      about="taken away: marimba II gone, the kalimba down to six notes; the kotekan starts to sink")
P["deep"] = song.part("deep", 8, {bowl: GONG_A, hook: HOOK_HALF, polos: PO_N, sangsih: SA_N, kal: KAL_S[0]},
                      mod=UNDER, about="marimba I gone, the hook at half speed, two kalimba notes; the kotekan under")
P["pond"] = song.part("pond", 8, {bowl: GONG_END, hook: HOOK_END, drops: DROPS_OUT},
                      about="the pond: the hook's last line, the last D sinking, drops")

song.order(*P.values())

if __name__ == "__main__":
    song.main()
