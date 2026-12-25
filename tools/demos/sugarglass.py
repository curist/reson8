#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Sugarglass: hyperpop at 160, A minor (F G Am Em) — the 808, the supersaw and the toy arp without a sample bank.

Upstream LOOM's hyperpop demo leans on a sung bar cut into slices and an 808 as a sample. This tree has no slice engine
and no sample bank, so the two are played by sounds that will carry them: the 808 is KNOT's `pure` partials, mono and
gliding; the topline is TURBO's LEAD where the chopped voice was; the toy arp is PIP's pulse with the arp written out a
note at a time. The metallic hats and the fm hit are the kit's own.

  T1  Wire kit         the kit: kick, clap over snare, metallic hats with `multiply` rolls, the fm hit (11) as the
                       bright accent; the bus driven
  T2  pure (KNOT)      the 808: long, mono, legato, gliding between the roots
  T3  supersaw (pulse) the chords: seven saws, wide, ducked by the master's pump on the kick
  T4  pip pulse (h1)   the toy arp: sixteenths through the chord, two octaves, a note at a time
  T5  bell (pm)        the sparkles in the intro and the break
  T6  turbo lead (h1)  the topline over the last drop

Song: intro 4 (bells and the pad's harmonics), build 4 (a snare roll, the arp in), drop 8, break 4 (808, bells, no
kick), drop 2 8 (arp and topline), outro 4. Writes sugarglass.xy; --check renders it with each paragraph's
peaks. Run from anywhere: python3 tools/demos/sugarglass.py [--check]"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import gen_kits  # noqa: E402
from songkit import BAR, FX1, FX2, Clip, Song, notes  # noqa: E402


def kit_knobs(kit: str) -> dict[str, int]:
    return {k: int(v) for _, _, k, v in (ln.split() for ln in gen_kits.xy(kit).splitlines())}


song = Song("sugarglass", "Sugarglass: hyperpop at 160 on the kit, the 808 and seven saws", 160, project="sugarglass",
            band="chip",                                  # (its kit: Wire, kept and driven)
            master={"lo": 66, "hi": 72, "comp": 38, "pump": 38, "pumpby": "kick", "release": 46, "level": 100},
            about=["The 808 as KNOT's pure partials and the topline on TURBO's LEAD: this tree has no 808 sample and no",
                   "chopped voice. The chords are the pulse's seven saws, the pump is the master's, keyed by the kick."])

# ---- the sounds -----------------------------------------------------------------------------------------------------
kit = song.track(1, None, "Wire, driven: hard and metallic", **{
    "engine": "kit", **kit_knobs("Wire"), "level": 120, "ctype": "drive", "camt": 56, "ctone": 70, "cmix": 100,
    "d2.volume": 74, "d3.volume": 80, "d4.volume": 70, "d5.volume": 76, "d11.volume": 58, "d3.pan": 58, "d4.pan": 74,
    "send2": 6})
sub = song.track(2, "pure", "the 808: mono, legato, gliding", **{
    "vmode": "legato", "porta": 28, "a": 0, "d": 90, "s": 127, "r": 44, "level": 122, "send2": 0})
saw = song.track(3, "supersaw", "the chords: seven saws, wide", **{
    "e1": 0, "e2": 100, "e3": "7", "e4": 108, "cut": 104, "res": 12, "a": 6, "r": 40, "level": 86, "pan": 64,
    "send1": 16, "send2": 40})
arp = song.track(4, "pip pulse", "the toy arp", **{"e1": 30, "level": 100, "pan": 44, "send1": 34, "send2": 34})
bell = song.track(5, "bell", "the sparkles", **{"r": 86, "level": 92, "pan": 80, "send1": 40, "send2": 68})
lead = song.track(6, "turbo lead", "the topline", **{"vmode": "mono", "porta": 8, "level": 112, "pan": 64,
                                                    "send1": 44, "send2": 48})
song.track(FX1, engine="delay", e1=60, e2=64, e3=44, e4=72)      # an eighth echo, bright
song.track(FX2, engine="hall", e1=88, e2=58, e3=52, e4=62)       # a short bright hall

# ---- the harmony: a bar a chord ------------------------------------------------------------------------------------
SAW = [("A4", "C5", "E5"),                           # F
       ("B4", "D5", "F5"),                           # G
       ("C5", "E5", "G5"),                           # Am
       ("B4", "D5", "G5")]                           # Em
ARP = [("A4", "C5", "E5", "A5", "C6"),               # (the tones an arp climbs through, two octaves at the top)
       ("B4", "D5", "F5", "B5", "D6"),
       ("C5", "E5", "G5", "C6", "E6"),
       ("B4", "D5", "G5", "B5", "D6")]
ROOT = ["F1", "G1", "A1", "E1"]


def saw_bars(vel: int = 88) -> Clip:
    """the chord restruck halfway through the bar, as the pump swallows the downbeat"""
    return notes([(b, s, 7.4, vel if s == 0 else vel - 10, ch) for b, ch in enumerate(SAW) for s in (0, 8)])


def eight_o_eight(vel: int = 118) -> Clip:
    """the 808: the root long, a pickup before the next bar (the glides are the legato track's)"""
    return notes([(b, 0, 6.0, vel, r) for b, r in enumerate(ROOT)] +
                 [(b, 10, 5.0, vel - 14, r) for b, r in enumerate(ROOT)])


def eight_o_eight_busy(vel: int = 120) -> Clip:
    """the last drop: sixteenth pickups under the long note"""
    return notes([(b, 0, 4.0, vel, r) for b, r in enumerate(ROOT)] +
                 [(b, s, 0.9, vel - 22, r) for b, r in enumerate(ROOT) for s in (6, 7)] +
                 [(b, 10, 5.0, vel - 8, r) for b, r in enumerate(ROOT)])


def arp_bar(step: int = 1, vel: int = 84) -> Clip:
    """the toy arp: a note every `step` steps through the bar's tones, climbing two octaves and back"""
    cells = []
    for b, tones in enumerate(ARP):
        for s in range(0, 16, step):
            seq = tones + tones[:3]
            n = seq[(s // step) % len(seq)]
            cells.append((b, s, step * 0.8, vel if s % 4 == 0 else vel - 18, n))
    return notes(cells)


def bell_bars(vel: int = 80) -> Clip:
    return notes([(0, 0, 2.0, vel, "A5"), (0, 3, 2.0, vel - 6, "C6"), (0, 6, 4.0, vel - 10, "E6"),
                  (1, 2, 2.0, vel - 4, "B5"), (1, 6, 3.0, vel - 8, "D6"),
                  (2, 0, 2.0, vel - 6, "C6"), (2, 6, 4.0, vel - 10, "G5"),
                  (3, 2, 2.0, vel - 4, "B5"), (3, 8, 6.0, vel - 12, "E5")])


TOP = notes([(0, 0, 3.0, 104, "C5"), (0, 4, 2.0, 100, "E5"), (0, 7, 4.0, 110, "A5"), (0, 12, 3.5, 98, "G5"),
             (1, 0, 2.0, 102, "B4"), (1, 3, 3.0, 104, "D5"), (1, 8, 6.5, 108, "F5"),
             (2, 0, 4.0, 106, "E5"), (2, 5, 2.0, 100, "C5"), (2, 8, 7.0, 104, "A4"),
             (3, 0, 6.0, 106, "B4"), (3, 8, 2.0, 100, "D5"), (3, 11, 4.5, 108, "E5")])

# ---- the kit -------------------------------------------------------------------------------------------------------
def bars(*b: str) -> str:
    s = "".join(b)
    assert len(s) == len(b) * 16
    return s


DROP = dict(s1=bars("x.......x.......", "x.......x.......", "x.......x.......", "x.......x......."),
            s2=bars("....2.......2...", "....2.......2...", "....2.......2...", "....2.......2.2."),
            s5=bars("....X.......X...", "....X.......X...", "....X.......X...", "....X.......X..."),
            s3=bars("6.4.6.4.6.4.6.4.", "6.4.6.4.6.4.6.6.", "6.4.6.4.6.4.6.4.", "6.4.6.4.6.4.6.6."),
            s4=bars("......o.......o.", "......o.......o.", "......o.......o.", "......o.......o."),
            s11=bars("..............g.", "..............g.", "..............g.", "..............g."))
DROP2 = dict(DROP)
DROP2["s2"] = bars("....2.......2...", "....2.......2...", "....2.......2...", "....2.......2.2.")
DROP2["s3"] = bars("6.4.6.4.6.4.6.6.", "6.4.6.4.6.4.6.4.", "6.4.6.4.6.4.6.6.", "6.4.6.4.6.4.6.4.")
BUILD = dict(s1=bars("x.......x.......", "................", "................", "................"),
             s2=bars("....2.......2...", "....2.......2...", "....2.......2...", "....2...2...2..."),
             s5=bars("....X.......X...", "....X.......X...", "....X.......X...", "....X...X...X..."),
             s3=bars("6.4.6.4.6.4.6.4.", "6.4.6.4.6.4.6.4.", "6.4.6.4.6.4.6.4.", "6.4.6.4.6.4.6.4."))
BREAK_K = dict(s3=bars("4...4...4...4...", "4...4...4...4...", "4...4...4...4...", "4...4...4...4..."),
               s11=bars("..............g.", "..............g.", "..............g.", "..............g."))
OUTRO = dict(s1=bars("x.......x.......", "x.......x.......", "x.......x.......", "x..............."),
             s5=bars("....X.......X...", "....X.......X...", "....X.......X...", "....X..........."),
             s3=bars("6.4.6.4.6.4.6.4.", "6.4.6.4.6.4.6.4.", "6.4.6.4.6.4.6.4.", "6.4............."),
             s11=bars("..............g.", "..............g.", "..............g.", "................"))
INTRO_K = dict(s3=bars("4...4...4...4...", "4...4...4...4...", "4...4...4...4...", "4...4...4...4..."),
               s11=bars("..............g.", "..............g.", "..............g.", "..............g."))


def kit4(hits: dict[str, str]) -> Clip:
    return Clip(4, hits={int(k.lstrip("s")): v for k, v in hits.items()})

# ---- the paragraphs -------------------------------------------------------------------------------------------------
intro = song.part("intro", 4, {kit: kit4(INTRO_K), sub: eight_o_eight(vel=112), saw: saw_bars(vel=74), bell: bell_bars()},
                  about="the bell line over the saws, the 808 long on the one, hat ticks")
build = song.part("build", 4, {kit: kit4(BUILD).trick(60, "multiply", 4), sub: eight_o_eight(), saw: saw_bars(),
                               arp: arp_bar(2, vel=80)},
                  about="a snare roll and the arp in eighths")
drop1 = song.part("drop 1", 4, {kit: kit4(DROP).trick(62, "multiply", 3), sub: eight_o_eight(), saw: saw_bars(vel=92),
                                arp: arp_bar(1, vel=82)},
                  about="the drop: the arp in sixteenths, the pump on every kick")
drop1b = song.part("drop 1", 4, {kit: kit4(DROP).trick(30, "multiply", 3), sub: eight_o_eight(vel=122),
                                 saw: saw_bars(vel=92), arp: arp_bar(1, vel=86), bell: bell_bars(vel=72)},
                   about="the same, the bells answering")
brk = song.part("break", 4, {kit: kit4(BREAK_K), sub: eight_o_eight_busy(vel=118), saw: saw_bars(vel=76),
                               bell: bell_bars(vel=88)},
                  about="the kick out: the 808, the bells and the saws")
drop2 = song.part("drop 2", 4, {kit: kit4(DROP2).trick(62, "multiply", 6), sub: eight_o_eight_busy(),
                                saw: saw_bars(vel=92), arp: arp_bar(1, vel=86)},
                  about="everything again with the 808's sixteenth pickups")
drop2b = song.part("drop 2", 4, {kit: kit4(DROP2).trick(30, "multiply", 3), sub: eight_o_eight_busy(vel=122),
                                 saw: saw_bars(vel=94), arp: arp_bar(1, vel=84), lead: TOP},
                   about="the topline arrives")
outro = song.part("outro", 4, {kit: kit4(OUTRO), sub: eight_o_eight(vel=112), saw: saw_bars(vel=70),
                               bell: bell_bars(vel=70)},
                  about="the kit lets go, the 808 and the bells hold the last bar")

song.order(intro, build, drop1, drop1b, brk, drop2, drop2b, outro)

if __name__ == "__main__":
    song.main()
