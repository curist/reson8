#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""NEW PROJECT's bands (tools/bands.py) to listen to and to balance: each drawn band plays four bars written for it, twice,
in the host simulator.

  uv run --with numpy --with scipy python tools/render_bands.py [-o OUT] [--host HOST] [--stems] [BAND ...]

OUT/<band>.wav is the mix (default OUT build/bands). For each band: its loudness, its voices and the modelled load
(the simulator's model, not the FM-1's). --stems also plays each track alone and prints its loudness against the kit's,
beside the target of its part, and the level that would put it there.
Needs make host, and ffmpeg for the loudness."""
import argparse
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tools/demos")]
import analyze  # noqa: E402
import gen_bands  # noqa: E402

# a part's loudness against the kit's, dB
TARGET = {"bass": -4, "comp": -3, "lead": -3, "chords": -6, "pluck": -6, "pad": -6, "stab": -7, "bell": -8, "fx": -11}


def row(trk, notes):
    """notes: "step length velocity NOTE NOTE.. | ..", steps from 1 over the four bars' 64"""
    return [f"notes {trk} 1 " + " ".join(n.split()) for n in notes.split("|")]


def bars(*per_bar):
    """each bar's notes, their steps from 1 to 16, as one row"""
    out = []
    for b, part in enumerate(per_bar):
        for n in filter(None, (x.split() for x in part.split("|"))):
            out.append(" ".join([str(float(n[0]) + 16 * b).removesuffix(".0"), *n[1:]]))
    return " | ".join(out)


def each(shape, *chords):
    """shape "step length velocity a b c | .." with the letters a, b, c.. a bar's chord notes"""
    return bars(*(" | ".join(" ".join(c.split()[ord(w) - 97] if re.fullmatch("[a-h]", w) else w for w in n.split())
                             for n in shape.split("|")) for c in chords))


# band: tempo, the kit's hits (sound: a bar of 16), then T2..T8's (part, notes)
SONGS = {
    "reson": (92, {1: "x.....x...x.....", 2: "....x.......x...", 3: "x.x.x.x.x.x.x.x."}, [
        ("comp", each("1 6 88 a b c | 7 4 70 b c d | 11 6 78 b c d", "D3 A3 C4 F4", "Bb2 A3 D4 F4", "F3 A3 C4 E4", "C3 G3 D4 E4")),
        ("bass", each("1 5 104 a | 7 3 90 a | 11 4 98 b", "D4 A3", "Bb3 F4", "F3 C4", "C4 G3")),
        ("pluck", each("3 2 76 a | 5 2 70 b | 9 2 78 c | 13 2 72 b | 15 2 66 a", "A4 D5 F5", "F4 Bb4 D5", "A4 C5 E5", "G4 C5 D5")),
        ("pad", each("1 16 84 a b c", "D4 F4 A4", "D4 F4 Bb4", "C4 F4 A4", "C4 E4 G4")),
        ("lead", bars("1 10 96 A4 | 11 6 88 C5", "1 12 98 D5 | 13 4 84 C5", "1 10 94 A4 | 11 6 90 G4", "1 16 92 E4")),
        ("lead", bars("", "9 4 88 F5 | 13 4 90 G5", "1 8 94 A5 | 9 8 88 E5", "3 12 90 D5")),
        ("bell", bars("1 4 84 A5", "1 4 80 D6", "1 4 82 C6", "9 4 78 G5 | 13 4 74 E6"))]),
    "late": (118, {1: "x...x...x...x...", 5: "....x.......x...", 3: "..x...x...x...x.", 9: "x.xxx.xxx.xxx.xx"}, [
        ("comp", each("1 3 84 a b c d | 7 3 76 a b c d | 12 4 80 a b c d", "C4 Eb4 G4 Bb4", "Bb3 D4 F4 Ab4", "Ab3 C4 Eb4 G4", "G3 Bb3 D4 F4")),
        ("bass", each("3 2 104 a | 6 1 88 a | 8 2 96 b | 11 2 104 a | 14 2 92 b", "C4 G4", "G3 Bb3", "Ab3 Eb4", "G3 D4")),
        ("chords", each("4 1.5 82 a b c | 14 1.5 74 a b c", "C4 Eb4 G4", "Bb3 D4 F4", "Ab3 C4 Eb4", "G3 Bb3 D4")),
        ("pad", each("1 16 80 a b c", "Eb4 G4 Bb4", "D4 F4 Bb4", "C4 Eb4 G4", "D4 F4 G4")),
        ("lead", bars("5 4 92 G4 | 9 6 96 Bb4", "3 10 94 F4", "5 4 92 Eb4 | 9 3 90 G4 | 12 5 96 C5", "1 12 92 Bb4")),
        ("stab", bars("11 2 90 G4 Bb4", "", "11 2 90 Eb4 G4", "7 2 84 D4 F4")),
        ("pluck", each("1 1 78 a | 4 1 70 b | 7 1 74 c | 10 1 70 b | 13 1 76 a", "C5 Eb5 G5", "Bb4 D5 F5", "C5 Eb5 G5", "D5 F5 Bb5"))]),
    "drift": (72, {1: "x.........x.....", 9: "..x...x...x...x.", 8: "......x......x.."}, [
        ("comp", each("1 6 80 a c | 7 5 70 d | 12 5 74 b e", "E3 G3 B3 F#4 G4", "C3 G3 B3 E4 G4", "A2 E3 C4 E4 B4", "B2 F#3 A3 D4 F#4")),
        ("bass", each("1 16 96 a", "E2", "C2", "A1", "B1")),
        ("pad", each("1 16 84 a b c", "E4 G4 B4", "E4 G4 C5", "C4 E4 A4", "D4 F#4 A4")),
        ("pad", each("1 16 80 a b", "B4 E5", "B4 G5", "A4 E5", "A4 D5")),
        ("lead", bars("", "5 12 90 B4", "1 8 92 C5 | 9 8 90 E5", "1 14 88 D5")),
        ("fx", bars("9 4 76 E5", "3 4 72 B5", "11 4 76 G5", "5 4 72 F#5")),
        ("bell", bars("5 4 84 B5", "13 4 78 G5", "5 4 82 E6", "11 4 78 A5"))]),
    "porch": (104, {1: "x.......x.x.....", 2: "....x.......x...", 9: "x.x.x.x.x.x.x.x."}, [
        ("comp", each("1 2 92 a | 3 2 74 c | 5 2 84 b | 7 2 76 d | 9 2 88 a | 11 2 74 c | 13 2 82 b | 15 2 76 d", "G3 D4 G4 B4", "C3 G3 E4 G4", "E3 B3 E4 G4", "D3 A3 D4 F#4")),
        ("bass", each("1 6 102 a | 9 6 94 b", "G3 D4", "C4 G3", "E3 B3", "D4 A3")),
        ("chords", each("5 3 78 a b c | 13 3 74 a b c", "B3 D4 G4", "C4 E4 G4", "B3 E4 G4", "A3 D4 F#4")),
        ("pad", each("1 16 78 a b", "D4 B4", "E4 C5", "E4 B4", "D4 A4")),
        ("lead", bars("1 6 92 D5 | 7 4 88 B4 | 11 6 92 G4", "1 10 94 E5 | 11 6 88 D5", "1 6 90 B4 | 7 10 94 G5", "1 14 92 F#5")),
        ("lead", bars("13 4 86 B4", "", "11 6 90 E4", "1 12 88 F#4")),
        ("pluck", each("3 1 76 b | 6 1 70 c | 11 1 76 a | 14 1 72 c", "D5 G5 B5", "E5 G5 C6", "E5 G5 B5", "D5 F#5 A5"))]),
    "arcade": (128, {1: "x...x...x...x...", 2: "....x.......x...", 3: "x.x.x.x.x.x.x.x.", 4: "......x.......x."}, [
        ("comp", each("1 2 88 a | 4 2 80 b | 7 2 84 c | 11 2 84 d | 14 2 78 c", "A3 E4 A4 C5", "F3 C4 A4 C5", "C4 G4 C5 E5", "G3 D4 G4 B4")),
        ("bass", each("1 1.5 104 a | 3 1 88 a | 5 1.5 96 a | 7 1 88 b | 9 1.5 104 a | 11 1 88 a | 13 1.5 96 b | 15 1 90 a", "A3 A4", "F3 F4", "C4 G3", "G3 G4")),
        ("stab", bars("3 1.5 92 A3 | 9 1.5 84 A3", "3 1.5 90 F3", "3 1.5 92 C4 | 9 1.5 84 C4", "3 1.5 90 G3")),
        ("pad", each("1 16 78 a b c", "C4 E4 A4", "C4 F4 A4", "C4 E4 G4", "B3 D4 G4")),
        ("lead", bars("1 4 94 E5 | 5 2 88 D5 | 7 6 96 C5", "3 4 92 A4 | 7 6 94 C5", "1 4 94 G5 | 5 2 90 E5 | 7 6 96 D5", "1 12 94 B4")),
        ("pluck", each("1 1 80 a | 2 1 70 b | 3 1 74 c | 5 1 78 a | 6 1 70 b | 7 1 74 c | 9 1 80 a | 10 1 70 b | 11 1 74 c | 13 1 78 a | 14 1 70 b | 15 1 74 c", "A4 C5 E5", "A4 C5 F5", "G4 C5 E5", "G4 B4 D5")),
        ("bell", bars("9 2 84 A5", "13 2 80 C6", "9 2 84 G5", "5 2 80 D6 | 13 2 78 B5"))]),
    "dusk": (84, {1: "x......x..x.....", 2: "....x.......x...", 3: "x.xxx.x.x.xxx.x.", 8: "...x......x....."}, [
        ("comp", each("1 3 86 a | 4 3 74 c | 7 3 80 b | 11 3 78 d | 14 3 72 c", "F3 C4 Ab4 C5", "Db3 Ab3 F4 C5", "Bb2 F3 Db4 Ab4", "C3 G3 Eb4 Bb4")),
        ("bass", each("1 5 100 a | 8 2 88 a | 11 5 96 b", "F3 C4", "Db4 Ab3", "Bb3 F3", "C4 G3")),
        ("chords", each("5 3 82 a b c | 13 3 76 a b c", "Ab3 C4 Eb4", "Ab3 C4 F4", "Ab3 Db4 F4", "G3 Bb3 Eb4")),
        ("pad", each("1 16 78 a b", "C4 Ab4", "C4 F4", "Db4 F4", "Bb3 Eb4")),
        ("lead", bars("5 4 92 C5 | 9 8 94 Ab4", "1 10 92 F4", "5 4 90 Ab4 | 9 8 94 Bb4", "1 14 92 G4")),
        ("stab", bars("", "11 3 88 F4 Ab4", "", "11 3 88 Eb4 G4")),
        ("bell", bars("1 3 82 Eb5", "", "1 3 82 Db5", "9 3 78 Bb5"))]),
}


def script(band):
    bpm, kit, parts = SONGS[band]
    x = ["wait 300", f"bandnew {band}", "load 0", f"bpm {bpm}", *(f"pat {t} 1 64" for t in range(1, 9))]
    x += [f"hits 1 1 {k} {h * 4}" for k, h in kit.items()]
    for t, (_part, notes) in enumerate(parts, 2):
        x += row(t, notes)
    ms = int(8 * 4 * 60000 / bpm)
    return "\n".join([*x, "wait 50", "stats reset", "wav band.wav", "tap PLAY", f"meter {ms}", "tap PLAY", "wait 2500",
                      "wavstop", "stats", ""])


def play(a, band, name, solo=None):
    d = a.out / f".{band}-{name}"
    d.mkdir(parents=True, exist_ok=True)
    (d / "s.xy").write_text(script(band))
    env = dict(os.environ, LOOM_LOAD="0", **(dict(LOOM_SOLO=f"{solo},fx1,fx2", LOOM_MST="raw") if solo else {}))
    r = subprocess.run([str(a.host), str(d / "s.xy"), str(d)], cwd=ROOT, env=env, capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(f"{band}: {r.stdout[-600:]}{r.stderr[-300:]}")
    return d / "band.wav", r.stdout


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-o", dest="out", type=Path, default=ROOT / "build/bands")
    ap.add_argument("--host", type=Path, default=ROOT / "build/app/host/reson8_host")
    ap.add_argument("--stems", action="store_true")
    ap.add_argument("bands", nargs="*", default=list(SONGS))
    a = ap.parse_args()
    a.out, a.host = a.out.resolve(), a.host.resolve()
    recipe, ps = {b["name"]: b for b in gen_bands.build(gen_bands.RECIPE)}, gen_bands.presets()
    jobs = [(b, "mix", None) for b in a.bands] + [(b, f"T{t}", t) for b in a.bands if a.stems for t in range(1, 9)]
    with ThreadPoolExecutor(4) as ex:
        wavs = dict(zip([j[:2] for j in jobs], ex.map(lambda j: play(a, *j), jobs)))
        loud = dict(zip(wavs, ex.map(lambda w: analyze.lufs(str(w[0])), wavs.values())))
    for b in a.bands:
        wav, log = wavs[b, "mix"]
        subprocess.run([sys.executable, str(ROOT / "tools/demos/analyze.py"), "--master", str(wav), str(a.out / f"{b}.wav")],
                       check=True, stdout=subprocess.DEVNULL)
        print(f"{b}: {loud[b, 'mix'] + 6:.1f} LUFS; " + " ".join(re.findall(r"^(?:stats|meter|model).*", log, re.M)))
        for t in range(1, 9) if a.stems else ():
            name = "kit" if t == 1 else ps[recipe[b]["pre"][t - 2]]["name"]
            part = "kit" if t == 1 else SONGS[b][2][t - 2][0]
            at = loud[b, f"T{t}"] - loud[b, "T1"]
            now = recipe[b]["level"][t - 1]
            now = 100 if now == gen_bands.UNSET else now
            want = now * 10 ** ((TARGET.get(part, 0) - at) / 60)          # (the level knob is cubic)
            print(f"  T{t} {name:12} {part:7} {at:+6.1f} dB, target {TARGET.get(part, 0):+3}, level {now} -> {want:.0f}")


if __name__ == "__main__":
    main()
