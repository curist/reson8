# SPDX-License-Identifier: MPL-2.0
"""The ORBIT and URCHIN round (docs/reson8/46-h1-engines.md §8: "a second round on their other six sounds each"): for
each of the twelve sounds the first round did not play, h1's own render against the closest imitation our engines were
fitted to, one loudness, A and B shuffled, one A = B control (tools/round_page.py). Different? then Keep (none, A, B,
both). The rule stated before the marks (46 §5): an instrument whose h1 side is heard as different and kept is beyond
our engines.

Its inputs are the first round's, under build/xset-20261125T050204Z/: h1's renders (h1-v2/NNN-inst-name.wav, h1
c7734d9, dry, mono), the fit's recipes (reach-h1/reach.jsonl: per target and engine, `start` the preset the fit began
from, `par` the sound bytes it set, `dist` its distance; the row of least distance is the imitation) and the presets as
they were (reson8/NN-engine-name.xy, its `param 2 K V` lines). Ours is rendered dry, as the fit measured it: those
bytes, then the recipe's, through tools/render_par.sh on the phrase both sides played (tools/h1_round.py's).
    uv run --no-project --with numpy python tools/h1_reach_round.py        (build/h1-reach-round/)"""
import json, re, subprocess, sys, tempfile, wave
from pathlib import Path
import numpy as np

R = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(R / "tools"))
import round_page  # noqa: E402
from h1_round import PHRASE  # noqa: E402

X = R / "build/xset-20261125T050204Z"
SOUNDS = [("orbit", n) for n in ("nebula", "pulsar", "comet", "quasar", "radio", "warp")] + \
         [("urchin", n) for n in ("keys", "bell", "bass", "organ", "glass", "metal")]
ENGINE = {2: "hybrid", 3: "pm", 4: "pulse", 5: "lofi", 6: "frames"}


def h1_wav(p):
    with wave.open(str(p)) as w:
        if w.getsampwidth() != 2 or w.getframerate() != round_page.SR:
            sys.exit(f"h1_reach_round: {p}: not 16-bit at 44.1 kHz")
        a = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").astype(float) / 32768.0
        return a.reshape(-1, w.getnchannels()).mean(axis=1)


def preset_bytes(start):
    """the start preset's sound bytes as the fit had them: its scenario's `param 2 K V` lines"""
    xy = sorted(X.glob(f"reson8/{start + 1:02d}-*.xy"))
    if len(xy) != 1:
        sys.exit(f"h1_reach_round: no single scenario for preset {start}")
    return xy[0].stem, [(int(k), int(v)) for k, v in re.findall(r"^param 2 (\d+) (\d+)$", xy[0].read_text(), re.M)]


def imitation(row):
    name, base = preset_bytes(row["start"])
    sets = [f"{k}={v}" for k, v in base] + [f"{k}={v}" for k, v in row["par"].items()]
    with tempfile.NamedTemporaryFile(suffix=".f32") as f:
        r = subprocess.run([str(R / "tools/render_par.sh"), f.name, *sum((["--set", s] for s in sets), []), PHRASE],
                           capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit(f"h1_reach_round: render_par {name}: {r.stderr.strip()}")
        return name, np.fromfile(f.name, dtype="<f4").astype(float)


def main():
    rows = [json.loads(ln) for ln in open(X / "reach-h1/reach.jsonl")]
    built = []
    for inst, snd in SOUNDS:
        wavs = sorted(X.glob(f"h1-v2/*-{inst}-{snd}.wav"))
        if len(wavs) != 1:
            sys.exit(f"h1_reach_round: no single h1 render for {inst} {snd}")
        tag = wavs[0].stem
        fits = [r for r in rows if r["target"] == tag]
        if not fits:
            sys.exit(f"h1_reach_round: no fit for {tag}")
        best = min(fits, key=lambda r: r["dist"])
        start, b = imitation(best)
        x, y, g = round_page.pair(h1_wav(wavs[0]), b)
        r = {"section": inst.upper(), "question": f"{inst.upper()} {snd}", "A": f"h1 {tag}",
             "B": f"{ENGINE.get(best['engine'], best['engine'])} from {start}, fit {best['dist']:.2f} dB",
             "a": x, "b": y, "gain": g}
        round_page.check_row(r, x, y, tag)
        built.append(r)
    round_page.page({"out": R / "build/h1-reach-round", "store": "ppl-draft:h1-reach-round:v1",
                     "rng": "h1-reach-round-2026-11-25", "eyebrow": "h1 · record 46 §8",
                     "title": "ORBIT and URCHIN",
                     "lede": "h1's ORBIT and URCHIN, the six sounds of each the first round did not play, against the "
                             "closest imitation our engines were fitted to. Mark whether you hear a difference and which "
                             "you would keep.",
                     "rows": built})


if __name__ == "__main__":
    main()
