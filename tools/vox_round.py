#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Reproduce the VOX measurements in record 94 with the current C voice and float twin.

    uv run --with numpy python tools/vox_round.py [--stab]

render_par.sh builds the renderer once. The settings shared by the dry vowel probes override
the pad recipe so preset levelling cannot move the comparison. --stab checks the factory
stab against its own static "a" and "o" controls. All captures are in build/vox-rounds.
"""
import argparse
from pathlib import Path
import subprocess

import numpy as np

import gen_vox
import vox_twin as vt

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build/vox-rounds"
SR = 44100


def render(prog, label, preset="aah pad", event="0:57:100:3100", **settings):
    path = OUT / (label + ".f32")
    args = [prog, path, "--preset", preset]
    for key, value in settings.items():
        args.extend(["--set", f"{key}={value}"])
    run = subprocess.run([*args, event], cwd=ROOT, check=True, capture_output=True, text=True)
    if run.stderr:
        raise RuntimeError(run.stderr)
    y = np.fromfile(path, "<f4").astype(float)
    if not np.isfinite(y).all() or not y.any():
        raise ValueError(f"{label}: silent or invalid render")
    return y


def db(x):
    if not np.isfinite(x) or x <= 0:
        raise ValueError(f"invalid amplitude {x}")
    return 20 * np.log10(x)


def vowels(prog):
    # One second after the swell. A harmonic nearest each nominal formant, relative to the loudest peak.
    settings = dict(e2=64, e3=64, e4=0, x1=0, x2=0, volume=100, cut=127, ltype=0)
    for value, (name, formants, _, _) in zip((0, 32, 64, 96, 127), gen_vox.VOWELS):
        rows = []
        for midi in (45, 57, 69):
            f0 = 440 * 2 ** ((midi - 69) / 12)
            y = render(prog, f"{name}-{midi}", event=f"0:{midi}:100:3100", e1=value, **settings)
            x = y[2 * SR:3 * SR]
            spec = abs(np.fft.rfft(np.blackman(SR) * x))
            levels = []
            for f in formants[1:]:
                k = round(round(f / f0) * f0)
                levels.append(db(spec[k - 9:k + 10].max() / spec.max()))
            rows.append(levels)
        print(name, "F2/F3 dBc at MIDI 45, 57, 69", np.round(rows, 1).tolist())
    dry = render(prog, "dry", **settings)[2 * SR:3 * SR]
    for air in (64, 127):
        wet = render(prog, f"air-{air}", **dict(settings, x1=air))[2 * SR:3 * SR]
        print(f"AIR {air} residual {db(np.linalg.norm(wet - dry) / np.linalg.norm(dry)):.2f} dB")


def ranges():
    # Inspect one control at a time, with no pitch motion from the others.
    for knob in ("body", "vibrato", "human"):
        for value in (0, 64, 127):
            kn = dict(body=64, vowel=64, effort=64, vibrato=0, human=0, air=0)
            kn[knob] = value
            t = vt.chunk_trace([(0, 3, 57, 100, "fresh")], kn, 3, seed=33, timing="causal")
            tail = t["t"] >= 1
            print(f"{knob} {value}: F1 {t['F1'][0]:.1f} Hz, median vibrato depth "
                  f"{np.median(t['vib_depth'][tail]):.1f} cents, pitch SD {t['cents'][tail].std():.2f} cents")


def stab(prog):
    # At C4 the harmonic closest to F1 moves from H3 to H2. Compare within the note,
    # before and around the first trough of the 120 BPM quarter-note sine.
    def ratio(x, ms):
        w = x[round((ms - 15) * SR / 1000):round((ms + 15) * SR / 1000)]
        t = np.arange(len(w)) / SR
        h2, h3 = [abs(np.dot(w * np.hanning(len(w)), np.exp(-2j * np.pi * k * 261.626 * t))) for k in (2, 3)]
        return db(h3 / h2)

    rows = []
    for label, sets in (("a", dict(ltype=0, e1=64)), ("moving", {}), ("o", dict(ltype=0, e1=32))):
        y = render(prog, "stab-" + label, "vox stab", "0:60:100:250", **sets)
        rows.append([ratio(y, ms) for ms in (17, 135)])
    a, moving, o = np.array(rows)
    print("stab H3/H2 dB at 17 and 135 ms (a, moving, o)", np.round(rows, 2).tolist())
    if not (np.all(a > o) and moving[0] > (a[0] + o[0]) / 2 and moving[1] < (a[1] + o[1]) / 2):
        raise SystemExit("vox stab did not move from the open to the closed vowel")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stab", action="store_true")
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    render(ROOT / "tools/render_par.sh", "pad")
    renderer = ROOT / "build/host/render_par"
    vowels(renderer)
    ranges()
    if args.stab:
        stab(renderer)
