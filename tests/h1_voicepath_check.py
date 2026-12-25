#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""h1.xy's voice path (tests/scenarios/h1.xy): the held chord through the filter, then the Character, then the LFO on
the cutoff. Each stage's recording must sound, hold only finite samples, and differ from the stage before it — the
stage reached the h1 voice.

    tests/h1_voicepath_check.py DIR      (DIR: the scenario's output, h1_cut.wav, h1_crush.wav, h1_lfo.wav)"""
import math
import struct
import sys
import wave

STAGES = ["h1_cut.wav", "h1_crush.wav", "h1_lfo.wav"]


def samples(path):
    with wave.open(path, "rb") as w:
        assert w.getsampwidth() == 2, f"{path}: 16-bit expected"
        raw = w.readframes(w.getnframes())
    return struct.unpack(f"<{len(raw) // 2}h", raw)


def main(d):
    bad = 0
    prev = None
    for name in STAGES:
        x = samples(f"{d}/{name}")
        rms = math.sqrt(sum(v * v for v in x) / max(1, len(x))) / 32768.0
        ok = len(x) > 0 and rms > 1e-4
        if prev is not None:
            n = min(len(x), len(prev))
            diff = math.sqrt(sum((a - b) ** 2 for a, b in zip(x[:n], prev[:n])) / max(1, n)) / 32768.0
            ok = ok and diff > 1e-4
            print(f"  {'ok  ' if ok else 'FAIL'} {name}: rms {rms:.4f}, differs from the stage before by {diff:.4f}")
        else:
            print(f"  {'ok  ' if ok else 'FAIL'} {name}: rms {rms:.4f}")
        bad += not ok
        prev = x
    return 1 if bad else 0


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    sys.exit(main(sys.argv[1]))
