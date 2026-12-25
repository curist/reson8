# SPDX-License-Identifier: MPL-2.0
"""The half-band round: the top octave of the delay and the lush reverbs, upstream's fix against ours.

Upstream LOOM 1b7661f0 ("Delay and reverbs without the grit up top") takes lush, lush S, shimmer and the delay to
22.05 kHz and back through a 15-tap half-band (HB15), and low-passes the delay's return at 10 kHz; the pair mean and
the line between two it replaces let the top octave fold down and left images up top. Each row is one source through
one effect, rendered by this tree's fx.c (B's side: the branch) and by main's (A's side: the tree before the change),
the same input and the same knobs, then one loudness a pair and peaks at -1 dBFS (tools/round_page.py). Two rows
are controls (a real row's render twice). The marks are the page's: Different? then Keep none / A / B / both.

The renders: tools/hb15_fx.c (a send in, the effect's return at 0.7 beside it, as tests/host/fx_render.c) built against
each tree's app/dsp/fx.c, for the synthetic rows (bright band-limited sources, made here); the two demo passages are the
host simulator's own mixdowns (tools/demos/render.sh run in each tree: build/demos/run_<song>/mix_<song>.wav).
Rows are mono mixes: the question is the top octave, which both channels carry.
    uv run --no-project --with numpy python tools/hb15_round.py --main-tree DIR [--out DIR] [--check]
    --main-tree  a checkout of main (before the change), with the demos' mixdowns rendered in it
    --check      renders and verifies the rows, writes no page
"""
import argparse, subprocess, sys, wave
from pathlib import Path
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import round_page as rp  # noqa: E402

R = Path(__file__).resolve().parents[1]
SR = 44100
FXT_DELAY, FXT_REVERB = 1, 4
RV_LUSH, RV_SHIMMER, RV_LUSH_S = 10, 11, 12            # fx.h's modes; a pick is FXT_REVERB + mode
BPM = 120

LEDE = ("<b>Fourteen rows</b>, each the same sound through the same effect twice, and the question is only the top of "
        "it: the delay's and the lush reverbs' (lush, lush S, shimmer) highest octave, where a bright sound can come "
        "back with an inharmonic grit. One side runs upstream's half-band fix (a 15-tap filter on the way into and out "
        "of the effect's half-rate line), the other the effect as it was. A and B are in a random order, and two rows "
        "are the same file twice. Switch between A and B while it plays; the position carries over. For each row "
        "answer <b>Different?</b>, and only on yes, <b>Keep</b>: none, A, B or both. Then press <b>Show my marks</b> "
        "and paste the line into the chat. Reveal only after that.")


# ---- sources: band-limited and bright, so the top octave is there to be folded -----------------------------------
def env(n, a=0.004, d=0.35):
    t = np.arange(n) / SR
    return np.minimum(t / a, 1.0) * np.exp(-t / d)


def saw(f, n, harm_to=20000.0):
    t = np.arange(n) / SR
    y = np.zeros(n)
    k = 1
    while k * f < harm_to:
        y += np.sin(2 * np.pi * k * f * t) / k
        k += 1
    return y * (2 / np.pi)


def lead():
    """a bright saw lead around 1 kHz, a line of eight notes (every harmonic up to 20 kHz)"""
    notes = [880, 988, 1047, 1175, 1047, 988, 880, 784]
    out = np.zeros(int(6.4 * SR))
    for i, f in enumerate(notes):
        n = int(0.55 * SR)
        s = saw(f, n) * env(n, 0.006, 0.28)
        o = int(i * 0.6 * SR)
        out[o:o + n] += s[:len(out) - o][:n]
    return 0.5 * out / np.abs(out).max()


def bell():
    """a high bell / pluck line: inharmonic partials (1, 2.76, 5.4, 8.93, 13.3) from 1.6-3.2 kHz, quick attack"""
    notes = [2093, 2637, 3136, 2637, 2349, 3136, 3520, 2637, 3136, 2093, 2637, 3951]
    out = np.zeros(int(6.4 * SR))
    t = np.arange(int(0.7 * SR)) / SR
    for i, f in enumerate(notes):
        s = sum(a * np.sin(2 * np.pi * f * r * t) * np.exp(-t / d)
                for r, a, d in ((1, 1.0, 0.30), (2.76, 0.7, 0.18), (5.4, 0.5, 0.10), (8.93, 0.35, 0.06),
                                (13.3, 0.2, 0.04)) if f * r < 20000)
        o = int(i * 0.5 * SR)
        s = s[:len(out) - o]
        out[o:o + len(s)] += s
    return 0.5 * out / np.abs(out).max()


def noise_burst(n, d, seed, lo=6000.0):
    rng = np.random.default_rng(seed)
    x = rng.standard_normal(n)
    X = np.fft.rfft(x)
    X[np.fft.rfftfreq(n, 1 / SR) < lo] = 0
    return np.fft.irfft(X, n) * np.exp(-np.arange(n) / SR / d)


def hats():
    """closed hats on eighths, an open hat on the offbeats now and then, a crash at the start"""
    out = np.zeros(int(6.4 * SR))
    for i in range(24):
        o = int(i * 0.25 * SR)
        if o + int(0.6 * SR) > len(out):
            break
        if i % 8 == 6:
            b = noise_burst(int(0.4 * SR), 0.11, i) * 0.8
        else:
            b = noise_burst(int(0.12 * SR), 0.018, i) * (0.9 if i % 2 == 0 else 0.55)
        out[o:o + len(b)] += b
    cr = noise_burst(int(2.0 * SR), 0.5, 99, 4000.0) * 0.6
    out[:len(cr)] += cr
    return 0.5 * out / np.abs(out).max()


def pad():
    """a bright pad: three detuned saws a note, a chord a bar-and-a-half (Am7, Fmaj7, C, G), slow attack"""
    chords = [(220.0, 261.6, 329.6, 392.0), (174.6, 220.0, 261.6, 329.6), (261.6, 329.6, 392.0, 523.3),
              (196.0, 246.9, 293.7, 392.0)]
    out = np.zeros(int(6.4 * SR))
    for i, ch in enumerate(chords):
        n = int(1.9 * SR)
        t = np.arange(n) / SR
        e = np.minimum(t / 0.25, 1.0) * np.minimum((1.9 - t) / 0.4, 1.0)
        s = sum(saw(f * (1 + c), n, 18000.0) for f in ch for c in (-0.004, 0.0, 0.004)) * e
        o = int(i * 1.6 * SR)
        s = s[:len(out) - o]
        out[o:o + len(s)] += s
    return 0.5 * out / np.abs(out).max()


def drums():
    """a drum loop with hats: kick, snare, eighth hats (two bars at 120)"""
    out = np.zeros(int(6.4 * SR))
    t = np.arange(int(0.4 * SR)) / SR
    kick = np.sin(2 * np.pi * (45 * t + 90 * (1 - np.exp(-t * 30)) / 30)) * np.exp(-t / 0.12)
    sn = noise_burst(int(0.25 * SR), 0.07, 5, 1500.0) * 0.5 + np.sin(2 * np.pi * 190 * t[:int(0.25 * SR)]) * 0.4 * np.exp(-t[:int(0.25 * SR)] / 0.06)
    for bar in range(3):
        for beat in range(4):
            o = int((bar * 2.0 + beat * 0.5) * SR)
            if o + len(kick) > len(out):
                continue
            if beat in (0, 2):
                out[o:o + len(kick)] += kick
            else:
                out[o:o + len(sn)] += sn
        for e in range(8):
            o = int((bar * 2.0 + e * 0.25) * SR)
            if o + int(0.1 * SR) > len(out):
                continue
            b = noise_burst(int(0.1 * SR), 0.02 if e % 4 != 3 else 0.07, 40 + bar * 8 + e) * (0.7 if e % 2 else 1.0)
            out[o:o + len(b)] += b
    return 0.6 * out / np.abs(out).max()


# ---- rows: (section, question, source, effect pick, knobs, wobble, smear) -----------------------------------------
# the delay: 1/8 at 120 BPM, repeats 56 (its default), tone 127 (the repeats keep their top; the default's 4 kHz would
# hide what the round asks about); the reverbs at their defaults, tone 64 (flat)
DL = (FXT_DELAY, (83, 64, 56, 127))
ROWS = [
    ("delay", "a bright saw lead through the delay", lead, DL, 0, 0),
    ("delay", "a high bell line through the delay, with wobble and smear", bell, DL, 64, 64),
    ("delay", "hi-hats and a crash through the delay", hats, DL, 0, 0),
    ("lush", "a bright saw lead through lush", lead, (FXT_REVERB + RV_LUSH, (64, 64, 64, 48)), 0, 0),
    ("lush", "a bright pad through lush", pad, (FXT_REVERB + RV_LUSH, (64, 64, 64, 48)), 0, 0),
    ("lush S", "a bright saw lead through lush S", lead, (FXT_REVERB + RV_LUSH_S, (64, 64, 64, 48)), 0, 0),
    ("lush S", "a bright pad through lush S", pad, (FXT_REVERB + RV_LUSH_S, (64, 64, 64, 48)), 0, 0),
    ("lush S", "a drum loop with hats through lush S", drums, (FXT_REVERB + RV_LUSH_S, (64, 64, 64, 48)), 0, 0),
    ("shimmer", "a bright saw lead through shimmer", lead, (FXT_REVERB + RV_SHIMMER, (64, 64, 64, 64)), 0, 0),
    ("shimmer", "a bright pad through shimmer", pad, (FXT_REVERB + RV_SHIMMER, (64, 64, 64, 64)), 0, 0),
]
DEMOS = [("sugarglass", 13.0, "a demo passage: Sugarglass's first drop (the delay on FX I)"),
         ("dusk_dub", 58.0, "a demo passage: Dusk Dub's dub drop (the dub delay)")]
TAIL = 3.0                                              # seconds of silence after a source, for the tails


def build_fx(tree, out):
    out.parent.mkdir(parents=True, exist_ok=True)
    r = subprocess.run(["cc", "-O2", "-ffp-contract=off", "-std=c99", "-Wall", "-Wextra", "-DPLAT_HOST",
                        f"-I{tree}/app/dsp", f"-I{tree}/base/include", "-o", str(out), str(R / "tools/hb15_fx.c"),
                        str(tree / "app/dsp/fx.c"), "-lm"], capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"hb15_round: {tree}: {r.stderr.strip()}")


def render(binary, work, src, pick, knobs, wob, smear):
    """one send through one tree's fx.c -> mono (the two channels' mean)"""
    x = np.concatenate([src, np.zeros(int(TAIL * SR))]).astype("<f4")
    i, o = work / "in.f32", work / "out.f32"
    x.tofile(i)
    r = subprocess.run([str(binary), str(i), str(o), str(pick), *map(str, knobs), str(wob), str(smear), str(BPM)],
                       capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"hb15_round: {binary.name}: {r.stderr.strip()}")
    return np.fromfile(o, dtype="<f4").reshape(-1, 2).mean(axis=1).astype(float)


def demo(tree, song, at, secs=10.0):
    with wave.open(str(tree / f"build/demos/run_{song}/mix_{song}.wav")) as w:
        if w.getsampwidth() != 2 or w.getframerate() != SR:
            sys.exit(f"hb15_round: {song}: not 16-bit 44.1 kHz")
        x = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").reshape(-1, w.getnchannels())
    x = x.mean(axis=1) / 32768.0
    a = int(at * SR)
    y = x[a:a + int(secs * SR)].copy()
    fade = int(0.02 * SR)
    y[:fade] *= np.linspace(0, 1, fade)
    y[-fade:] *= np.linspace(1, 0, fade)
    return y


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("--main-tree", required=True, type=Path)
    ap.add_argument("--out", type=Path, default=R / "build/hb15-round")
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args(argv)
    work = args.out / "work"
    work.mkdir(parents=True, exist_ok=True)
    bins = {"a": work / "fx_main", "b": work / "fx_branch"}
    build_fx(args.main_tree.resolve(), bins["a"])
    build_fx(R, bins["b"])
    rows = []
    for section, question, make, (pick, knobs), wob, smear in ROWS:
        x = make()
        a = render(bins["a"], work, x, pick, knobs, wob, smear)
        b = render(bins["b"], work, x, pick, knobs, wob, smear)
        pa, pb, gain = rp.pair(a, b)
        rows.append({"code": None, "section": section, "question": question, "A": "main (before)", "B": "half-band",
                     "a": pa, "b": pb, "gain": gain})
        if args.check:
            rp.check_row(rows[-1], a, b, question)
    for song, at, question in DEMOS:
        a, b = demo(args.main_tree.resolve(), song, at), demo(R, song, at)
        pa, pb, gain = rp.pair(a, b)
        rows.append({"code": None, "section": "demo", "question": question, "A": "main (before)", "B": "half-band",
                     "a": pa, "b": pb, "gain": gain})
        if args.check:
            rp.check_row(rows[-1], a, b, question)
    rows.append(rp.control_row(rows[3]))                 # (the page adds the first row's: two controls in all)
    if args.check:
        print(f"{len(rows) + 1} rows check out")
        return
    rp.page({"out": args.out, "store": "ppl-draft:hb15-round:v1", "title": "The top octave by ear",
             "eyebrow": "RESON-8 · delay and lush reverbs · half-band against as it was", "lede": LEDE, "rows": rows,
             "rng": "hb15-round"})


if __name__ == "__main__":
    main(sys.argv[1:])
