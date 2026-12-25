"""Phrases and chords through the hybrid spike (design: docs/superpowers/specs/2026-11-12-hybrid-engine-design.md §9a).

Three versions of each phrase, every note through the FM-1's sample path (hybrid_spike.load):
  dense      the reference: every note from the nearest VCSL Kawai v3 sustain (about every 3 semitones, at most 2 away)
  zones      the builtin's sampler: 8 roots (§6.2), each stretched over its zone (-6..+6)
  hybrid     the same 8 roots, attack + modal tail, recipe `tuned` with the beating at its measured rate (round 12)
Each version is matched to the dense one's RMS. Notes are v3 at one level, released with the spike's fixed T60.

usage: hybrid_phrases.py OUTDIR KAWAI_SUSTAINS_DIR
Writes OUTDIR/<phrase>-{dense,zones,hybrid}.wav. Python + numpy only."""
import pathlib
import re
import sys

import numpy as np

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import hybrid_spike as hs  # noqa: E402

PC = {"C": 0, "C#": 1, "D": 2, "D#": 3, "E": 4, "F": 5, "F#": 6, "G": 7, "G#": 8, "A": 9, "A#": 10, "B": 11}
ROOTS = [27, 36, 48, 60, 70, 80, 90, 102]      # §6.2's targets 26..103, at the nearest VCSL sustain
B = 60 / 90                                     # a beat at 90 bpm


def sounding(name):
    """VCSL Kawai file names run an octave low; "A#-1" plays A0"""
    m = re.search(r"sus_([A-G]#?)(-?\d)_", name)
    if (m.group(1), m.group(2)) == ("A#", "-1"):
        return 21
    return 12 * (int(m.group(2)) + 1) + PC[m.group(1)] + 12


def zone(midi):
    """the root whose zone holds midi: boundaries halfway between roots, a tie to the lower"""
    best = ROOTS[0]
    for r in ROOTS:
        if abs(midi - r) < abs(midi - best):
            best = r
    return best


def chords(seq):
    """[(notes, beats)] -> notes held for their chord's length, struck together"""
    out, t = [], 0.0
    for notes, beats in seq:
        out += [(m, t, beats * B * 0.95) for m in notes]
        t += beats * B
    return out


def line(seq, t0=0.0, legato=0.92):
    out, t = [], t0
    for m, beats in seq:
        if m:
            out.append((m, t, beats * B * legato))
        t += beats * B
    return out


PHRASES = {
    # four-voice chords in the middle (C3..C5): the zones at 48, 60, 70
    "chords": chords([((48, 55, 64, 72), 2), ((45, 57, 64, 72), 2), ((41, 53, 60, 69), 2), ((43, 55, 62, 71), 2),
                      ((48, 55, 64, 72), 4)]),
    # a melody around F#5 (the zone at 70 up to +5, the one at 80 from -6) over octaves in the bass (C1..G2)
    "melody": line([(31, 4), (28, 4), (24, 4), (26, 4)], legato=0.97) + line([(43, 4), (40, 4), (36, 4), (38, 4)], legato=0.97)
              + line([(74, 1), (78, 1), (79, 1), (81, 1), (79, 1), (78, 1), (76, 2), (72, 1), (76, 1), (78, 1), (79, 1),
                      (78, 2), (74, 2)]),
    # chords in the bass (A0..B2): the zones at 27 and 36, 48
    "bass": chords([((21, 33, 40), 2), ((24, 36, 43), 2), ((28, 40, 47), 2), ((26, 38, 45), 2), ((21, 28, 33, 40), 4)]),
    # a C major 7 broken up the keyboard (C2..C8), every note held to the end: every zone, overlapping
    "sweep": [(m, i * 0.2, 6.6 - i * 0.2) for i, m in enumerate([36, 43, 48, 52, 55, 59, 60, 64, 67, 71, 72, 76, 79,
                                                                   83, 84, 88, 91, 95, 96, 100, 103, 107, 108])],
    # the top (C6..C7): short notes, then a held chord
    "high": line([(84, 0.5), (88, 0.5), (91, 0.5), (96, 0.5), (95, 0.5), (91, 0.5), (88, 0.5), (86, 0.5), (84, 1),
                  (None, 0.5)], legato=0.6) + [(m, 5 * B, 4 * B) for m in (84, 88, 91, 96)],
}


def main(argv):
    out = pathlib.Path(argv[1])
    out.mkdir(parents=True, exist_ok=True)
    src = {sounding(p.name): p for p in pathlib.Path(argv[2]).glob("GPiano_sus_*_v3_rr1_Player.wav")}
    data, an = {}, {}
    for r in ROOTS:
        data[r] = hs.load(src[r])
        an[r] = hs.analyse(data[r], r, hs.ATTACK_MS, hs.RICH_DB, hs.RICH_K, own=True, late_free=True,
                           strong_own=hs.STRONG_OWN, tuned=True)
    dense = {}
    for name, notes in PHRASES.items():
        n = int((max(t + h for _, t, h in notes) + hs.TAIL) * hs.OUT)
        mix = {v: np.zeros(n) for v in ("dense", "zones", "hybrid")}
        for m, t, h in notes:
            i = int(t * hs.OUT)
            r = zone(m)
            outs, rel = hs.render(data[r], an[r], 2 ** ((m - r) / 12), beat_rho=False, hold=h)
            d = min(src, key=lambda k: (abs(k - m), k))
            if d not in dense:
                dense[d] = hs.load(src[d])
            ref = hs.play(dense[d], 2 ** ((m - d) / 12) * hs.SR / hs.OUT, len(rel)) * rel
            for v, x in (("dense", ref), ("zones", outs["stretched"]), ("hybrid", outs["beat"])):
                k = min(len(x), n - i)
                mix[v][i:i + k] += x[:k]
        rms = lambda x: np.sqrt(np.mean(x ** 2))
        for v in ("zones", "hybrid"):
            mix[v] *= rms(mix["dense"]) / rms(mix[v])
        gain = 0.89 / max(np.abs(x).max() for x in mix.values())
        for v, x in mix.items():
            hs.write(out / f"{name}-{v}.wav", x, gain)
        print(name, f"{n / hs.OUT:.1f} s", len(notes), "notes, zones used", sorted({zone(m) for m, _, _ in notes}),
              "max stretch", max(abs(m - zone(m)) for m, _, _ in notes))


if __name__ == "__main__":
    main(sys.argv)
