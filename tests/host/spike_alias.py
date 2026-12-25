#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Where the engine spikes' aliasing falls (spec docs/superpowers/specs/2026-11-17-next-engines-design.md §2.4a, §9;
plan docs/superpowers/plans/2026-11-17-engine-spikes.md Tasks 2-3).

`build/host/spike_test --tone RUNG HZ E1 E2 E3 OUT.f32 [--nocaps]` writes 16,384 samples after one settling chunk;
here a Hann window and the power spectrum give the aliasing: 1 - (the power in the legitimate lines) / (all of it), in
dB. The legitimate lines are every multiple of the tone's own grid g — the carrier and its sidebands at hz +- n*ratio*hz
sit on g = hz for a whole ratio, and on g = hz/2 for a half-integer one (0.5, 3.5) — summed within +-3 bins.

The caps are the spike's own (control rate): a feedback and an index that keep the highest sideband below Nyquist. A
case whose caps leave the index at 0 is a carrier sine, and the run says so beside its figure: the caps' collapse at
the top of the range is a finding about the caps, not a pass. `--nocaps` runs the same case with them off, which is how
the measurement is shown to see aliasing at all.

The pulses' cases are here too: three rungs of one pulse, and the naive one at the top of the range is what the
band-limiting buys; their sweep is a stepped one (16 stationary tones), because a chirp's frames measure its smear.

  tests/host/spike_alias.py            (needs numpy; tests/host/spike_test.sh runs it through uv)"""
import subprocess
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / "build/host/spike_test"
TMP = ROOT / "build/spike-alias"
SR = 44100.0
BINS = 4                          # a Hann-windowed line's own skirt (measured: +-3 bins left -44 dB of leakage
                                  # in "alias" with nothing else in the signal, which would read as a pass at -40 dB)


def tone(rung, hz, e1, e2, e3):
    """the rung's samples, and what it says it did (its ratio, its capped index)"""
    TMP.mkdir(parents=True, exist_ok=True)
    out = TMP / ("%s-%.1f-%.2f-%.2f-%.2f.f32" % (rung.replace("/", "_"), hz, e1, e2, e3))
    if out.exists():
        out.unlink()
    info = run_tone(rung, hz, e1, e2, e3, out, caps=True)
    return np.fromfile(out, dtype="<f4"), info


def run_tone(rung, hz, e1, e2, e3, out, caps):
    cmd = [str(EXE), "--tone", rung, "%.4f" % hz, "%.4f" % e1, "%.4f" % e2, "%.4f" % e3, str(out)]
    if not caps:
        cmd.append("--nocaps")
    p = subprocess.run(cmd, capture_output=True, text=True)
    if p.returncode != 0:
        raise SystemExit("spike_test --tone %s: %s" % (" ".join(cmd[2:]), p.stderr.strip()))
    return p.stdout.strip()


def alias_db(x, hz, ratio):
    n = len(x)
    p = np.abs(np.fft.rfft(x * np.hanning(n))) ** 2
    freqs = np.fft.rfftfreq(n, 1.0 / SR)
    g = hz * 0.5 if abs(ratio - round(ratio)) > 1e-9 else hz
    legit = np.zeros(n // 2 + 1, dtype=bool)
    k = 1
    while k * g < SR / 2.0:
        legit |= np.abs(freqs - k * g) <= BINS * SR / n
        k += 1
    total = p.sum()
    if total <= 0.0:
        return -200.0
    return 10.0 * np.log10(max(total - p[legit].sum(), 1e-30) / total) if (total - p[legit].sum()) > 0 else -200.0


RATIOS = (0.5, 1.0, 2.0, 3.0, 3.5, 4.0, 5.0, 7.0)


def e2_of(ratio):
    """the E2 knob that lands on a ratio (pm.h's eight, (k + 0.5) / 8)"""
    k = min(range(len(RATIOS)), key=lambda j: abs(RATIOS[j] - ratio))
    if abs(RATIOS[k] - ratio) > 1e-9:
        raise SystemExit("spike_alias: %g is not one of E2's ratios %s" % (ratio, RATIOS))
    return (k + 0.5) / 8.0


def pm_cases():
    """(hz, ratio, bright, edge) — the extremes, then the mid register where the caps still leave an index"""
    return [
        (2093.0, 3.5, 1.0, 1.0),
        (4186.0, 1.0, 1.0, 1.0),
        (1046.5, 7.0, 1.0, 1.0),
        (261.63, 1.0, 1.0, 1.0),
        (523.25, 2.0, 1.0, 1.0),
        (440.0, 3.5, 1.0, 1.0),
        (261.63, 1.0, 0.5, 0.0),
        (523.25, 2.0, 0.5, 0.0),
        (440.0, 3.5, 0.5, 0.0),
    ]


def sweep_db(rung, hz0, hz1, w, steps=16):
    """the sweep as steps: 16 geometric frequencies from hz0 to hz1, each a stationary tone (one settling chunk, then
    16,384 samples) measured against its own lines. A chirp has no stationary lines - a frame of one smears every
    harmonic across dozens of bins, and that smear, not the aliasing, is what a chirp's frames measured (naive and
    band-limited came out within 0.8 dB of each other) - so the steps are what the sweep answers. Returns the mean, the
    worst step, and the top step's figure."""
    e1 = (0.5 - w) / 0.45
    vals = []
    for k in range(steps):
        hz = hz0 * (hz1 / hz0) ** (k / (steps - 1.0))
        x, _ = tone(rung, hz, e1, 0.0, 0.0)
        vals.append(alias_db(x, hz, 1.0))
    v = np.array(vals)
    return float(v.mean()), float(v.max()), float(v[-1])


def pulse():
    print("PULSE: hz, width, alias dB a rung")
    ok = True
    for hz, w in ((3520.0, 0.5), (2093.0, 0.05)):
        row = {}
        e1 = (0.5 - w) / 0.45
        for rung in ("pulse/ref", "pulse/int", "pulse/naive"):
            x, info = tone(rung, hz, e1, 0.0, 0.0)
            row[rung] = alias_db(x, hz, 1.0)
            print("  %8.2f Hz  width %.2f  %-12s %7.1f dB" % (hz, w, rung, row[rung]))
        ok = ok and row["pulse/int"] <= row["pulse/ref"] + 1.0
        if hz == 3520.0:
            worst_band = max(row["pulse/ref"], row["pulse/int"])
            print("    the naive pulse against the band-limited two at 3,520 Hz: %.1f dB" % (row["pulse/naive"] - worst_band))
            ok = ok and row["pulse/naive"] >= worst_band + 10.0
    print("  the sweep 220 -> 3,520 Hz in 16 steps, width 0.4: the mean, the worst step and the top")
    mean, top = {}, {}
    for rung in ("pulse/ref", "pulse/int", "pulse/naive"):
        m, worst, t = sweep_db(rung, 220.0, 3520.0, 0.4)
        mean[rung], top[rung] = m, t
        print("    %-12s mean %7.1f dB   worst step %7.1f dB   at 3,520 Hz %7.1f dB" % (rung, m, worst, t))
    sw_ok = mean["pulse/int"] <= mean["pulse/ref"] + 1.0
    print("  the sweep's pulse/int against pulse/ref: %s" % ("ok" if sw_ok else "FAIL"))
    sep = top["pulse/naive"] >= max(top["pulse/ref"], top["pulse/int"]) + 10.0
    print("  the sweep sees the band-limiting (naive 10 dB worse at its top step): %s" % ("ok" if sep else "FAIL"))
    ok = ok and sw_ok and sep
    return ok


def pm():
    print("PM (pm/int, the caps on): hz, ratio, bright, edge, the index it reached, alias dB")
    worst = -200.0
    for hz, ratio, bright, edge in pm_cases():
        x, info = tone("pm/int", hz, bright, e2_of(ratio), edge)
        db = alias_db(x, hz, ratio)
        worst = max(worst, db)
        print("  %8.2f Hz  ratio %-3g  bright %-3g edge %-3g  %-28s %7.1f dB" % (hz, ratio, bright, edge, info, db))
    ok = worst <= -40.0
    print("  the worst with the caps: %.1f dB (the gate is -40 dB) %s" % (worst, "ok" if ok else "FAIL"))

    seen = False
    for hz, ratio, bright, edge in [(523.25, 2.0, 1.0, 1.0), (1046.5, 7.0, 1.0, 1.0)]:
        out = TMP / "nocaps.f32"
        run_tone("pm/int", hz, bright, e2_of(ratio), edge, out, caps=False)
        db = alias_db(np.fromfile(out, dtype="<f4"), hz, ratio)
        print("  --nocaps %8.2f Hz ratio %-3g: %7.1f dB" % (hz, ratio, db))
        seen = seen or db >= -30.0
    print("  the measurement sees aliasing without the caps: %s" % ("ok" if seen else "FAIL"))
    return ok and seen


def main():
    if not EXE.exists():
        raise SystemExit("spike_alias: build it first: sh tests/host/spike_test.sh")
    ok = pm()
    ok = pulse() and ok
    print("%s" % ("all spike alias checks passed" if ok else "SPIKE ALIAS CHECKS FAILED"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
