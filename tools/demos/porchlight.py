#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Porchlight: boom bap at 90, C minor, swung — the hybrid's instruments where the samples were.

Upstream LOOM's hip hop demo is a funky-drummer break cut into slices, a Rhodes, a horn stab and a scratched "ah". Here
the break is played by Linen's kit with the ghost notes written in, the electric piano is the hybrid's EP200 (a recorded
Wurlitzer, since 2026-12-09; PM's e-piano before it), the horn is the hybrid's
trumpet and the scratch is lofi's noise percussion with the bend trick. The upright bass and the flute are the hybrid
sets — instruments this tree has and upstream's LOOM does not.

  T1  Linen kit        boom bap: kick, snare, ghost rim (8) and clap (5), ticking hats, a fill into the hook; swung
  T2  bass (felt)      the upright: pizz, mono, root-fifth-root-octave, the next bar's root to lead in
  T3  ep200 (felt)     the Wurlitzer comping rootless voicings, a push on the and of two
  T4  flute (felt)     the hook, and an answer a bar in the verse
  T5  trumpet (felt)   the horn stabs on the hook, a long note to close
  T6  glass keys       a sparkle on the turnarounds
  T7  noise perc (lofi)  the scratch: short ticks with the bend trick

Cm9 - Fm9 - Bb9 - Ebmaj9, two bars each in the verse and one in the hook. Song: intro 4, verse 8, hook 4, verse 4,
hook 4, hook (with the glass) 4, outro 4 — 32 bars. Writes porchlight.xy; --check renders it with each
paragraph's peaks.
Run from anywhere: python3 tools/demos/porchlight.py [--check]"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import gen_kits  # noqa: E402
from songkit import FX1, FX2, Clip, Song, drums, midi, name, notes  # noqa: E402


def kit_knobs(kit: str) -> dict[str, int]:
    return {k: int(v) for _, _, k, v in (ln.split() for ln in gen_kits.xy(kit).splitlines())}


song = Song("porchlight", "Porchlight: boom bap at 90 on the hybrid's instruments, C minor", 90, project="porchlight",
            band="parlour",                               # (its kit: Linen, kept)
            groove="swing",
            master={"lo": 68, "hi": 62, "comp": 34, "level": 108},
            about=["The break on the kit, the Wurlitzer, the horn and the flute on the hybrid's sets, the scratch on",
                   "lofi's noise: Cm9 - Fm9 - Bb9 - Ebmaj9, swung, 90 BPM."])

# ---- the sounds -----------------------------------------------------------------------------------------------------
kit = song.track(1, None, "Linen, short and dry", **{
    "engine": "kit", **kit_knobs("Linen"), "level": 120, "ctype": "drive", "camt": 26, "ctone": 58, "cmix": 100,
    "d2.volume": 80, "d5.volume": 66, "d8.volume": 62, "d9.volume": 54, "send2": 6})
# (the factory bass preset carries the role's octave -2: the keys' own octave is what this score writes, so the
# track's offset is set back to neutral, 2; written C2 sounds C2)
bass = song.track(2, "bass", "the upright: pizz, mono, written where it sounds", params={"oct": 2},
                  **{"vmode": "mono", "r": 34, "level": 116, "pan": 64, "send2": 8})
keys = song.track(3, "ep200", "the Wurlitzer", **{"r": 52, "level": 92, "pan": 56, "send1": 18, "send2": 34})
lead = song.track(4, "flute", "the hook", **{"vmode": "mono", "r": 40, "level": 104, "pan": 70, "send1": 30,
                                             "send2": 44})
horn = song.track(5, "trumpet", "the horn stabs", **{"level": 120, "pan": 44, "send1": 20, "send2": 38})
glass = song.track(6, "glass keys", "the sparkle", **{"level": 127, "pan": 88, "send1": 36, "send2": 52})
scratch = song.track(7, "noise perc", "the scratch", **{"level": 127, "pan": 36, "send1": 22, "send2": 20})
song.track(FX1, engine="delay", e1=64, e2=64, e3=36, e4=54)      # a short quarter echo, dark
song.track(FX2, engine="room", e1=72, e2=64, e3=48, e4=66)       # a small room

# ---- the harmony ----------------------------------------------------------------------------------------------------
CH = {
    "Cm9": ("C2", ("Eb3", "G3", "Bb3", "D4"), ("Bb3", "D4", "Eb4")),
    "Fm9": ("F2", ("Ab3", "C4", "Eb4", "G4"), ("C4", "Eb4", "G4")),
    "Bb9": ("Bb1", ("D4", "F4", "Ab4", "C5"), ("F4", "Ab4", "C5")),
    "Ebmaj9": ("Eb2", ("G3", "Bb3", "D4", "F4"), ("Bb3", "D4", "F4")),
}
VERSE = ["Cm9", "Cm9", "Fm9", "Fm9", "Bb9", "Bb9", "Ebmaj9", "Ebmaj9"]
HOOK = ["Cm9", "Fm9", "Bb9", "Ebmaj9"]
INTRO = ["Cm9", "Fm9", "Bb9", "Ebmaj9"]
OUTRO = ["Cm9", "Fm9", "Bb9", "Cm9"]


def comp(chords) -> Clip:
    """the Wurlitzer: the voicing on the one, a push on the and of two, the top three again on three"""
    cells = []
    for b, n in enumerate(chords):
        v = CH[n][1]
        cells += [(b, 0, 5.4, 84, v), (b, 6, 1.4, 68, v[1:]), (b, 8, 4.4, 76, v[1:]), (b, 14, 1.0, 62, v[2:])]
    return notes(cells, len(chords))


def bass_line(chords, vel: int = 112) -> Clip:
    """root on the one, the fifth at the end of two, the root on three, the octave on four, the next bar's root on the
    last step"""
    cells = []
    for b, n in enumerate(chords):
        root = midi(CH[n][0])
        nxt = midi(CH[chords[(b + 1) % len(chords)]][0])
        cells += [(b, 0, 3.4, vel, name(root)), (b, 6, 1.4, vel - 14, name(root + 7)),
                  (b, 8, 3.4, vel - 6, name(root)), (b, 12, 1.4, vel - 10, name(root + 12)),
                  (b, 14, 1.8, vel - 8, name(nxt))]
    return notes(cells, len(chords))


def held(chords, len_: float = 15.0, vel: int = 64, top: int = 0) -> Clip:
    return notes([(b, 0, len_, vel, CH[n][1][top:]) for b, n in enumerate(chords)])


def stabs(chords, at=(6, 14), vel=96) -> Clip:
    return notes([(b, s, 0.8, vel if s == at[0] else vel - 14, CH[n][2]) for b, n in enumerate(chords) for s in at])


HOOK_L = notes([(0, 0, 3.0, 96, "G4"), (0, 3, 2.5, 92, "Bb4"), (0, 8, 6.0, 104, "C5"),
                (1, 0, 3.5, 98, "Ab4"), (1, 6, 2.0, 88, "G4"), (1, 8, 7.0, 100, "F4"),
                (2, 0, 3.0, 96, "D5"), (2, 4, 2.0, 92, "C5"), (2, 6, 3.0, 98, "Bb4"), (2, 10, 5.0, 94, "F4"),
                (3, 0, 6.0, 104, "Eb5"), (3, 8, 3.5, 96, "D5"), (3, 12, 3.0, 92, "Bb4")])
ANSWER = notes([(0, 12, 3.0, 88, "Eb5")], 4)
ANSWER2 = notes([(0, 12, 3.0, 86, "C5"), (1, 10, 5.0, 90, "Ab4"), (2, 12, 3.0, 88, "D5"), (3, 12, 3.0, 84, "F4")], 4)
FINAL = notes([(0, 0, 3.0, 92, "G4"), (0, 6, 6.0, 100, "C5"), (1, 0, 15.0, 96, "Eb5")], 2)
HORN_END = notes([(1, 0, 15.0, 88, "Eb4")], 2)
SPARKLE = notes([(1, 10, 3.0, 70, "Eb5"), (3, 6, 3.0, 66, "Bb4")], 4)
SCRATCH = (notes([(b, s, 0.4, 74 if s % 4 else 82, "C3") for b, s in ((0, 3), (0, 7), (1, 11), (1, 15),
                                                                    (2, 3), (2, 7), (3, 15))], 4)
           .trick(3, "bend", 4).trick(7, "bend", 6))          # (the record speeds up under the hand)

# ---- the kit --------------------------------------------------------------------------------------------------------
def bars(*b: str) -> str:
    s = "".join(b)
    assert len(s) == len(b) * 16
    return s


VERSE_K = drums(4, s1="x......x..x.....", s2="....x.......x...", s3="5.3.5.3.5.3.5.3.", s5="....g.......g...",
                s8=".........g....g.").pattern(1, 50, 40)
HOOK_K = drums(4, s1="x......x..x.x...", s2="....x.......x...", s3="5.3.5.3.5.3.5.3.", s4="......o.......o.",
               s5="....g.......g...", s8=".........g....g.").pattern(1, 50, 44)
FILL_K = drums(4, **{"s1": bars("x......x..x.....", "x......x..x.....", "x......x..x.....", "x......x........"),
                     "s2": bars("....x.......x...", "....x.......x...", "....x.......x...", "....x.......xxxx"),
                     "s3": bars("5.3.5.3.5.3.5.3.", "5.3.5.3.5.3.5.3.", "5.3.5.3.5.3.5.3.", "5.3.5.3........."),
                     "s5": bars("....g.......g...", "....g.......g...", "....g.......g...", "....g..........."),
                     "s6": bars("................", "................", "................", "........x.x....."),
                     "s7": bars("................", "................", "................", "....x.x........."),
                     "s8": bars(".........g....g.", ".........g....g.", ".........g....g.", "................")
                     }).pattern(1, 50, 40)
INTRO_K = drums(4, s3="5.3.5.3.5.3.5.3.", s8=".........g....g.", s2="................").pattern(1, 50, 40)
OUTRO_K = drums(4, s1="x...............", s2="....x...........", s3="5.3.5.3.........", s8=".........g......"
                ).pattern(1, 50, 40)


# ---- the paragraphs -------------------------------------------------------------------------------------------------
intro = song.part("intro", 4, {kit: INTRO_K, keys: held(INTRO, len_=14.0, vel=72), glass: SPARKLE,
                               scratch: SCRATCH},
                  about="the Wurlitzer and the needles, the hook's first note before the kit")
verse1 = song.part("verse", 4, {kit: VERSE_K, bass: bass_line(VERSE[:4]), keys: comp(VERSE[:4]), lead: ANSWER},
                   about="Cm9 - Fm9, the upright and the Wurlitzer, the flute answering at the end of the bar")
verse2 = song.part("verse", 4, {kit: FILL_K, bass: bass_line(VERSE[4:]), keys: comp(VERSE[4:]), lead: ANSWER2,
                                glass: SPARKLE},
                   about="Bb9 - Ebmaj9, a fill into the hook")
hook1 = song.part("hook", 4, {kit: HOOK_K, bass: bass_line(HOOK), keys: comp(HOOK), lead: HOOK_L, horn: stabs(HOOK),
                              scratch: SCRATCH},
                  about="the hook: the horn on the pushes, the flute on top")
verse3 = song.part("verse", 4, {kit: VERSE_K, bass: bass_line(VERSE[:4]), keys: comp(VERSE[:4]), lead: ANSWER,
                                scratch: SCRATCH},
                   about="the second verse, the scratch back")
hook2 = song.part("hook", 4, {kit: HOOK_K, bass: bass_line(HOOK), keys: comp(HOOK), lead: HOOK_L, horn: stabs(HOOK),
                              glass: SPARKLE, scratch: SCRATCH},
                  about="the hook again, the glass answering")
outro = song.part("outro", 4, {kit: OUTRO_K, bass: bass_line(OUTRO), keys: held(OUTRO, len_=15.0, vel=70),
                               lead: FINAL, horn: HORN_END},
                  about="the kit lets go; the horn and the flute hold from the second bar")

song.order(intro, verse1, verse2, hook1, verse3, hook1, hook2, outro)

if __name__ == "__main__":
    song.main()
