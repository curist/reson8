#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/drift.py on dumps made here: a phase drift and a sub-budget change pass, a gain, a pitch (a fraction of a bin
and many bins), a band and a sound where the base was silent fail, a case of the same samples is not reported, a gone
case or a changed length fails, and the layout splits a case into its streams (a change on one stream alone, which the
two streams read as one would hide, is found); a click, a dropout or a gap is new sound, a low tone's phase is not, and a
sub-bass's pitch is read."""
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
SR = 44100.0
N = 44100                                            # a second a case


def tone(hz, phase=0.0, gain=1.0, n=N):
    t = np.arange(n) / SR
    return (0.5 * gain * np.sin(2 * np.pi * hz * t + phase)).astype("<f4")


def write(path, cases, lay=None):
    """cases: [(name, samples)]; lay: {name: [len, ...]}"""
    with open(path, "wb") as f:
        for _, x in cases:
            f.write(np.asarray(x, dtype="<f4").tobytes())
    Path(str(path) + ".idx").write_text("".join(f"{len(x)}\t{n}\n" for n, x in cases))
    if lay is not None:
        Path(str(path) + ".lay").write_text("".join(f"{n}\t{','.join(map(str, lay.get(n, [])))}\n" for n, _ in cases))


def edit(x, f):
    """a copy of x, changed by f"""
    y = np.array(x, dtype="<f4")
    f(y)
    return y


def pair(lstream, rstream, blk=256):
    """a case's L and R a block at a time, as dsp_hash hashes them"""
    out = []
    for i in range(0, len(lstream), blk):
        out += [lstream[i:i + blk], rstream[i:i + blk]]
    return np.concatenate(out)


def run(base, new, *extra):
    p = subprocess.run([sys.executable, str(ROOT / "tools/drift.py"), str(base), str(new), *extra],
                       capture_output=True, text=True)
    return p.returncode, p.stdout + p.stderr


def row(out, name):
    for ln in out.splitlines():
        if ln.startswith(name + " ") or ln.startswith(name + "\t"):
            return ln
    return None


bad = 0


def check(what, ok):
    global bad
    print(f"{what:100s} {'ok' if ok else 'FAIL'}")
    if not ok:
        bad += 1


def main():
    n = (N // 256) * 256
    a440 = tone(440.0, n=n)
    with tempfile.TemporaryDirectory() as d:
        d = Path(d)
        a1k = tone(1000.0, n=n)
        base = [("same", a440), ("phase", a440), ("gain", a440), ("pitch", a440), ("tiny", a440),
                ("band", (a440 + tone(3000.0, gain=0.3, n=n)).astype("<f4")),
                ("stereo r", pair(a440, a440)), ("far pitch", a1k),
                ("silent", np.zeros(n, dtype="<f4")),
                ("dc", (0.4 + tone(440.0, gain=0.2, n=n)).astype("<f4")),
                ("tail", a440),
                ("bass gain", tone(50.0, n=n)), ("bass phase", tone(50.0, n=n)), ("bass pitch", tone(80.0, n=n)),
                ("pair low pitch", pair(a440, tone(80.0, n=n))),
                ("click", a440), ("clicks", a440), ("dropouts", a440), ("gap", a440), ("head click", a440),
                ("sub phase", tone(30.0, n=n)), ("click 100", a440), ("end click", a440),
                ("sub shift", tone(30.0, n=n)), ("low shift", tone(50.0, n=n)), ("sub pitch", tone(30.0, n=n))]
        new = [("same", a440),
               ("phase", tone(440.0, phase=0.5, n=n)),             # the same sound, its samples far apart
               ("gain", tone(440.0, gain=10 ** (0.2 / 20), n=n)),  # +0.2 dB
               ("pitch", tone(440.0 * 2 ** (2 / 1200), n=n)),      # +2 cents
               ("tiny", (a440 + 1e-5 * tone(1000.0, n=n)).astype("<f4")),   # a difference 100 dB under
               ("band", (a440 + tone(3000.0, gain=0.3 * 10 ** (1 / 20), n=n)).astype("<f4")),   # a band +1 dB
               ("stereo r", pair(a440, tone(440.0, gain=10 ** (0.08 / 20), n=n))),  # R alone +0.08 dB: 0.04 as one
               ("far pitch", tone(1000.0 * 2 ** (50 / 1200), n=n)),                 # +50 cents: 4.6 bins of 4,096
               ("silent", (0.3 * np.random.default_rng(1).standard_normal(n)).astype("<f4")),   # sound from silence
               ("dc", (0.4 + tone(440.0, gain=0.2 * 10 ** (0.02 / 20), n=n)).astype("<f4")),   # +0.02 dB, a DC under
               ("tail", np.concatenate([a440[:-200], np.zeros(200, dtype="<f4")])),   # its last 200 samples cut
               ("bass gain", tone(50.0, gain=10 ** (0.02 / 20), n=n)),            # 50 Hz +0.02 dB
               ("bass phase", tone(50.0, phase=0.5, n=n)),                         # 50 Hz, its phase moved
               ("bass pitch", tone(80.0 * 2 ** (1 / 1200), n=n)),                  # 80 Hz +1 cent
               ("pair low pitch", pair(tone(440.0, phase=0.5, n=n), tone(80.0 * 2 ** (1 / 1200), n=n))),
               ("click", edit(a440, lambda x: x.__setitem__(n // 2, x[n // 2] + 0.5))),          # one click mid-stream
               ("clicks", edit(a440, lambda x: x.__setitem__(slice(None, None, 2048), x[::2048] + 0.3))),   # a tick
               ("dropouts", edit(a440, lambda x: x.__setitem__(slice(None, None, 512), 0.0))),    # a sample every 512
               ("gap", edit(a440, lambda x: x.__setitem__(slice(20000, 20016), 0.0))),           # 16 samples gone
               ("head click", edit(a440, lambda x: x.__setitem__(80, x[80] + 0.5))),             # the attack's 2 ms
               ("sub phase", tone(30.0, phase=0.5, n=n)),                                        # 30 Hz, its phase
               ("click 100", edit(a440, lambda x: x.__setitem__(100, x[100] + 0.5))),            # 100 samples in
               ("end click", edit(a440, lambda x: x.__setitem__(n - 100, x[n - 100] + 0.5))),    # 100 from the end
               ("sub shift", tone(30.0, phase=1.5, gain=10 ** (0.04 / 20), n=n)),   # 30 Hz, 1.5 rad, +0.04 dB
               ("low shift", tone(50.0, phase=1.5, gain=10 ** (0.04 / 20), n=n)),   # 50 Hz, 1.5 rad, +0.04 dB
               ("sub pitch", tone(30.0 * 2 ** (2 / 1200), n=n))]                         # 30 Hz +2 cents
        lay = {"stereo r": [256, 256], "pair low pitch": [256, 256]}
        write(d / "a.f32", base, lay)
        write(d / "b.f32", new, lay)
        rc, out = run(d / "a.f32", d / "b.f32")
        print(out)
        check("a case of the same samples is not reported", row(out, "same") is None and "25 moved, 1 the same" in out)
        check("a phase drift is inside (level, bands, pitch unmoved; the difference large)",
              row(out, "phase") is not None and "OUTSIDE" not in row(out, "phase"))
        check("a difference 100 dB under is inside", row(out, "tiny") is not None and "OUTSIDE" not in row(out, "tiny"))
        check("+0.2 dB is outside (the gain budget 0.05)", "OUTSIDE" in (row(out, "gain") or ""))
        check("+2 cents is outside (a sustained pitch's 0.2)", "OUTSIDE" in (row(out, "pitch") or ""))
        p = row(out, "pitch")
        check("and the pitch column reads it (1.5 .. 2.5 cents)", p is not None and 1.5 <= float(p.split()[4]) <= 2.5)
        check("a third-octave band +1 dB is outside", "OUTSIDE" in (row(out, "band") or ""))
        check("one stream of a pair moved is found (the layout splits L and R)",
              "OUTSIDE" in (row(out, "stereo r") or ""))
        f = row(out, "far pitch")
        check("+50 cents (past a bin) is outside, and read as such (40 .. 60 cents)",
              f is not None and "OUTSIDE" in f and 40 <= float(f.split()[5]) <= 60)
        check("a sound where the base was silent is outside", "OUTSIDE" in (row(out, "silent") or ""))
        check("a tone over a DC offset, +0.02 dB, is inside (DC's leakage is no pitch)",
              row(out, "dc") is not None and "OUTSIDE" not in row(out, "dc"))
        check("a change in the last 200 samples alone is found (every sample is in a window)",
              "OUTSIDE" in (row(out, "tail") or ""))
        check("50 Hz +0.02 dB is inside (a bass's pitch read off its own peak)",
              row(out, "bass gain") is not None and "OUTSIDE" not in row(out, "bass gain"))
        check("50 Hz with its phase moved is inside (a window holds enough cycles)",
              row(out, "bass phase") is not None and "OUTSIDE" not in row(out, "bass phase"))
        b = row(out, "bass pitch")
        check("80 Hz +1 cent is outside, read as 0.5 .. 1.5 cents",
              b is not None and "OUTSIDE" in b and 0.5 <= float(b.split()[5]) <= 1.5)
        check("80 Hz +1 cent on a pair's second stream, the first a phase drift, is outside (no figure dropped)",
              "OUTSIDE" in (row(out, "pair low pitch") or ""))
        for c, what in (("click", "one click mid-stream"), ("clicks", "a click every 2,048 samples"),
                        ("dropouts", "a sample zeroed every 512"), ("gap", "16 samples gone"),
                        ("head click", "a click 80 samples in (an attack's)"),
                        ("click 100", "a click 100 samples in"), ("end click", "a click 100 samples from the end")):
            check(f"{what} is outside (new sound; level, bands and pitch barely move)",
                  "OUTSIDE" in (row(out, c) or ""))
        check("30 Hz with its phase moved is inside (no new sound under the second difference)",
              row(out, "sub phase") is not None and "OUTSIDE" not in row(out, "sub phase"))
        check("30 Hz, its phase moved 1.5 rad and +0.04 dB, is inside (no new sound read in a window of under a cycle)",
              row(out, "sub shift") is not None and "OUTSIDE" not in row(out, "sub shift"))
        check("50 Hz, its phase moved 1.5 rad and +0.04 dB, is inside (its pitch reading does not move with phase)",
              row(out, "low shift") is not None and "OUTSIDE" not in row(out, "low shift"))
        s = row(out, "sub pitch")
        check("30 Hz +2 cents is outside, read as 1.5 .. 2.5 cents (a sub-bass's pitch is measured)",
              s is not None and "OUTSIDE" in s and s.split()[5] != "-" and 1.5 <= float(s.split()[5]) <= 2.5)
        check("a case outside fails the run", rc == 1)
        Path(str(d / "b.f32") + ".lay").unlink()
        Path(str(d / "a.f32") + ".lay").rename(d / "a.lay.kept")
        _, outn = run(d / "a.f32", d / "b.f32", "--match", "stereo r")
        check("the control: without the layout the pair's change is hidden (inside)",
              row(outn, "stereo r") is not None and "OUTSIDE" not in row(outn, "stereo r"))
        (d / "a.lay.kept").rename(str(d / "a.f32") + ".lay")
        write(d / "q.f32", [("hush", np.zeros(n, dtype="<f4"))])
        write(d / "r.f32", [("hush", (1e-7 * tone(440.0, n=n)).astype("<f4"))])
        rcq, outq = run(d / "q.f32", d / "r.f32")
        check("a difference under -120 dBFS in silence is inside (silence on both sides)", rcq == 0)
        rc2, _ = run(d / "a.f32", d / "a.f32")
        check("a dump against itself passes", rc2 == 0)
        write(d / "c.f32", base[:-1], lay)
        rc3, out3 = run(d / "a.f32", d / "c.f32", "--match", "same")
        check("a filter that leaves the gone case out passes", rc3 == 0)
        rc3, out3 = run(d / "a.f32", d / "c.f32")
        check("a gone case fails", rc3 == 1 and "gone" in out3)
        write(d / "e.f32", [(nm, x[:-256]) if nm == "same" else (nm, x) for nm, x in base], lay)
        rc4, out4 = run(d / "a.f32", d / "e.f32", "--match", "same")
        check("a changed length fails", rc4 == 1 and "samples, now" in out4)
    print("drift_test: ok" if not bad else f"drift_test: {bad} FAILED")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
