#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The pulse pad's saw, naive and band-limited (the plan's Task 5; spec §7.2): tools/render_par.c renders X4 127 at one
voice, no filter, at C4 and C6, without and with --saw-blep (the host's switch: the integer PolyBLEP at the saw's wrap);
spike_alias.py's measure (a Hann window, the power off the harmonic lines) gives each one's aliasing. The band-limited
saw must alias less than the naive at C6, where it matters, by 6 dB or more; which one ships is the owner's ear.
  uv run --no-project --with numpy python tests/host/pad_alias.py"""
import subprocess
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests/host"))
from spike_alias import alias_db  # noqa: E402

EXE = ROOT / "build/host/render_par"
TMP = ROOT / "build/pad-alias"


def render(note, blep):
    TMP.mkdir(parents=True, exist_ok=True)
    out = TMP / f"saw-{note}-{'blep' if blep else 'naive'}.f32"
    cmd = [str(EXE), str(out), "--preset", "reed", "--set", "x4=127", "--set", "ftype=5", "--set", "ltype=0",
           "--set", "oct=2", "--set", "s=127", "--set", "a=0"] + (["--saw-blep"] if blep else []) + [f"0:{note}:100:1000"]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(f"render_par: {r.stderr.strip()}")
    x = np.fromfile(out, dtype="<f4")
    return x[8192:8192 + 16384]


def main():
    subprocess.run(["sh", "tools/render_par.sh"], cwd=ROOT, capture_output=True)
    ok = True
    for note in (60, 84):
        hz = 440.0 * 2.0 ** ((note - 69) / 12.0)
        a, b = alias_db(render(note, False), hz, 1.0), alias_db(render(note, True), hz, 1.0)
        good = b <= a - 6.0 if note == 84 else b <= a + 0.5
        ok &= good
        print(f"  {'ok  ' if good else 'FAIL'} pad saw at {hz:.1f} Hz: naive {a:.1f} dB, band-limited {b:.1f} dB")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
