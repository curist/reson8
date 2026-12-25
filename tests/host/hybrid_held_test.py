#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The held family's reference model (tools/hybrid_held.py, from the 2026-11-18 spike; design:
docs/superpowers/specs/2026-11-18-hybrid-held-instruments-design.md §4) and the Iowa scale cutter (tools/iowa_cut.py),
on synthetic signals at the tail's rate: the heterodyne's pitch and held levels on a steady tone, the vibrato's rate,
depth and flicker on a moving one, a straight tone's depth, which harmonics stand over the noise floor (a tone's
against broadband noise's, a noiseless C7's), and the cutter's notes, numbering and pitch refusal.
  uv run --with numpy python tests/host/hybrid_held_test.py      (tests/run_tests.sh runs it)"""
import sys
import tempfile
import wave
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import hybrid_held as hh  # noqa: E402
import hybrid_spike as hs  # noqa: E402
import iowa_cut as ic  # noqa: E402

bad = 0
SR = hs.SR
F0 = 440.0
LEVELS = [-6, -12, -18, -24, -30]       # dB, harmonics 1..5


def check(what, ok):
    global bad
    print(f"{what:<96} {'ok' if ok else 'FAIL'}")
    bad += not ok


def tone(vib_hz=0.0, vib_c=0.0, flick=None, secs=3.0):
    """five harmonics of 440 Hz at LEVELS; a vibrato of vib_c cents at vib_hz, harmonic 3's level following the pitch at
    `flick` dB per cent"""
    t = np.arange(int(secs * SR)) / SR
    cents = vib_c * np.sin(2 * np.pi * vib_hz * t)
    phase = 2 * np.pi * np.cumsum(F0 * 2 ** (cents / 1200)) / SR
    y = np.zeros_like(t)
    for n, db in enumerate(LEVELS, 1):
        d = db + (flick * cents if flick is not None and n == 3 else 0.0)
        y += 10 ** (d / 20) * np.sin(n * phase)
    return y, cents


def test_track_steady():
    y, _ = tone()
    tr = hh.track(y, 69)
    check(f"track: f0 of a steady 440 Hz tone, {tr['f0']:.3f} Hz", abs(tr["f0"] - F0) < 0.1)
    a = hh.held_levels(tr)
    db = 20 * np.log10(a[:5])                    # the RMS over the window of each harmonic's amplitude
    err = db - np.array(LEVELS)
    check(f"held_levels: five harmonics within 0.5 dB, worst {np.abs(err).max():.2f}", np.abs(err).max() < 0.5)
    check("track: the window is the spike's (0.6 s, 2.2 s of a 3 s note)", tr["w"] == (0.6, 2.2))
    check(f"track: amps is [nmax, n], nmax {tr['nmax']}", tr["amps"].shape == (tr["nmax"], len(y)))


def test_floor():
    """the noise floor and the keep rule: five harmonics with broadband noise at -40 dB of the fundamental, steady or
    under a 20 cent vibrato: harmonics 1-5 at their levels and far over their floor, harmonics 6 up (noise alone) within
    1.5 dB of it, so over_floor keeps 1-5 alone; and het (a fractional two-period triangle) is the amps row"""
    rng = np.random.default_rng(5)
    for vib in (0.0, 20.0):
        y, _ = tone(5.5, vib)
        y = y + rng.standard_normal(len(y)) * 10 ** (LEVELS[0] / 20) / np.sqrt(2) * 0.01
        tr = hh.track(y, 69)
        z = hh.het(y, tr, 3)
        check("het: harmonic 3's heterodyne, 2|het| is its amps row",
              np.iscomplexobj(z) and np.allclose(2 * np.abs(z), tr["amps"][2]))
        over = 20 * np.log10(hh.held_levels(tr) / hh.floor(y, tr))
        check(f"floor, vibrato {vib:.0f} cents: harmonics 1-5 {over[:5].min():.0f} dB or more over their floor",
              over[:5].min() > 30)
        check(f"floor, vibrato {vib:.0f} cents: the noise's bands 6-{tr['nmax']} within 1.5 dB of theirs "
              f"({over[5:].min():+.2f} to {over[5:].max():+.2f})", np.abs(over[5:]).max() < 1.5)
        ok = hh.over_floor(y, tr)
        check(f"over_floor: harmonics 1-5 and nothing else ({[int(n) for n in np.flatnonzero(ok) + 1]})",
              [int(n) for n in np.flatnonzero(ok) + 1] == [1, 2, 3, 4, 5])


def test_high_pitch():
    """a noiseless C7 (2093 Hz) and A5 (1760 Hz), harmonics 2-4 at -40, -43 and -46 dB under the fundamental: the
    heterodyne reads each within 1 dB (the integer-period box read harmonics 2-4 at -27 to -31 dB: the fundamental's leak)
    and over_floor keeps all four"""
    for midi in (93, 96):
        f0 = 440.0 * 2 ** ((midi - 69) / 12)
        t = np.arange(int(3.0 * SR)) / SR
        lv = [-6.0, -46.0, -49.0, -52.0]
        y = sum(10 ** (d / 20) * np.cos(2 * np.pi * (n + 1) * f0 * t + n) for n, d in enumerate(lv))
        tr = hh.track(y, midi)
        got = 20 * np.log10(hh.held_levels(tr))
        check(f"high pitch, MIDI {midi}: held levels {np.round(got[:4], 2).tolist()} within 1 dB of {lv}",
              np.abs(got[:4] - lv).max() < 1.0)
        check(f"high pitch, MIDI {midi}: an empty harmonic 5 (if under 10 kHz) reads under -60 dB "
              f"({np.round(got[4:], 1).tolist()}: the kernel's leak at this pitch)", (got[4:] < -60).all())
        check(f"high pitch, MIDI {midi}: over_floor keeps all four", hh.over_floor(y, tr)[:4].all())


def test_motion_vibrato():
    y, _ = tone(5.5, 20.0, 0.3)
    m = hh.motion(hh.track(y, 69))
    check(f"motion: vibrato rate {m['rate']:.2f} Hz", abs(m["rate"] - 5.5) < 0.2)
    check(f"motion: vibrato depth {m['depth']:.1f} cents", abs(m["depth"] - 20.0) < 2.0)
    check(f"motion: harmonic 3 follows the pitch, g {m['g'][2]:.3f}", abs(m["g"][2] - 0.3) < 0.05)
    check(f"motion: harmonic 1 does not, g {m['g'][0]:.3f}", abs(m["g"][0]) < 0.05)
    check(f"motion: the spike's uncorrected depth, {m['depth_spike']:.1f} cents, runs 1.1 to 1.2 times over",
          1.1 < m["depth_spike"] / 20.0 < 1.2)
    check("motion: keys are rate, depth, g, slow_c, slow_db",
          {"rate", "depth", "g", "slow_c", "slow_db"} <= set(m))


def test_motion_straight():
    y, _ = tone()
    m = hh.motion(hh.track(y, 69))
    check(f"motion: a straight tone's depth {m['depth']:.2f} cents", m["depth"] < 1.0)


def test_constants():
    check("the spike's constants", (hh.GLIDE, hh.ONSET, hh.FULL, hh.FLICK_MAX_DB, hh.WANDER, hh.LP_HZ, hh.SLOW_C_MAX,
                                    hh.SLOW_DB) == (0.30, 0.25, 0.60, 6.0, (0.05, 0.2), (0.7, 0.5, 0.4, 0.6), 5.0,
                                                    (0.4, 1.5)))


def write(path, parts, rate=SR):
    t = lambda f, s: 0.5 * np.sin(2 * np.pi * f * np.arange(int(s * rate)) / rate)
    x = np.concatenate([np.concatenate([t(f, 1.5), np.zeros(int(0.6 * rate))]) for f in parts])
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes((x * 32767).astype("<i2").tobytes())


def test_cut_scale():
    with tempfile.TemporaryDirectory() as d:
        d = Path(d)
        src = d / "Violin.arco.mf.sulA.C5D5.mono.wav"
        write(src, [523.25, 554.37, 587.33])
        out = ic.cut(src, d / "out")
        check(f"cut: three notes numbered 72, 73, 74: {[m for m, _ in out]}", [m for m, _ in out] == [72, 73, 74])
        names = [p.name for _, p in out]
        check(f"cut: names {names[0]}", names[0] == "Violin.sulA.C5D5.00_C5_72.wav" and names[1].endswith("01_C#5_73.wav"))
        with wave.open(str(out[0][1])) as w:
            raw = np.frombuffer(w.readframes(w.getnframes()), "<i2")
            ok = (w.getnchannels(), w.getsampwidth(), w.getframerate()) == (1, 2, SR)
        check(f"cut: 16-bit mono at the file's rate, peak {raw.max() / 32767:.2f}", ok and abs(raw.max() / 32767 - 0.9) < 0.01)
        bad_src = d / "Violin.arco.mf.sulA.C5D5.mono.wav"
        write(bad_src, [523.25, 554.37 + 30, 587.33])
        try:
            ic.cut(bad_src, d / "out2")
            check("cut: a second tone 30 Hz off raises", False)
        except ValueError as e:
            check(f"cut: a second tone 30 Hz off raises, naming it ({e})", "73" in str(e) or "C#5" in str(e))


test_track_steady()
test_motion_vibrato()
test_motion_straight()
test_floor()
test_high_pitch()
test_constants()
test_cut_scale()
print("hybrid held:", "all ok" if not bad else f"{bad} FAILED")
sys.exit(1 if bad else 0)
