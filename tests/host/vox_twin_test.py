# SPDX-License-Identifier: MPL-2.0
"""The VOX float twin (tools/vox_twin.py): the C form's chunk-rate controls, the LCG's draws, the cheap smooth maximum
and the table source through the tilt and resonators in closed form, and every gesture in the causal timing (the
engine's) with the swell and velocity's EFFORT lift switchable. Needs numpy (run through uv):
  uv run --with numpy python -m unittest tests/host/vox_twin_test.py"""
import contextlib
import io
import math
import sys
import unittest
from pathlib import Path
from unittest import mock

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import gen_vox  # noqa: E402
import vox_twin as vt  # noqa: E402

SR_OUT = 44100
CH = 64
DT = CH / SR_OUT


def K(**kw):
    """the six knobs, 0..127 (defaults: the design's)"""
    d = dict(vowel=64, body=64, effort=64, vibrato=64, air=0, human=64)
    d.update(kw)
    return d


def chunk_of(t):
    return math.ceil(t / DT - 1e-9)


def click_ratio(x):
    """the VOX spike's click metric exactly as tools/vox_parity.py computes it: the largest second difference against
    its local 23.22 ms RMS, both sums divided by the full window (max(2, int(round(0.02322 * sr))) frames), over
    sounding frames whose window has full support (the incomplete first and last windows are left out, so a
    hard-ended causal render's edges cannot inflate the ratio); raises on non-finite, silent, too-short or
    unsounding input rather than letting an invalid ratio compare false"""
    w = max(2, int(round(0.02322 * SR_OUT)))
    x = np.asarray(x, dtype=np.float64)
    if not np.isfinite(x).all():
        raise ValueError("click_ratio: non-finite input")
    xx = x * x
    mx = float(np.max(xx)) if xx.size else 0.0
    if not mx > 0.0:
        raise ValueError("click_ratio: silent input")
    d = np.diff(x, 2)
    if d.size == 0 or w // 2 > d.size - 1 - (w - 1) // 2:
        raise ValueError("click_ratio: render shorter than one full window")
    k = np.ones(w) / w
    loc = np.sqrt(np.convolve(d * d, k, mode="same")) + 1e-9
    snd_win = np.convolve(xx, k, mode="same")[1:-1]
    full = np.zeros(d.size, dtype=bool)
    full[w // 2:d.size - (w - 1) // 2] = True     # both the second-difference and sounding windows complete
    snd = full & (snd_win > (1e-4 * mx))
    if not np.any(snd):
        raise ValueError("click_ratio: no sounding frames")
    r = np.abs(d[snd]) / loc[snd]
    if not np.isfinite(r).all():
        raise ValueError("click_ratio: non-finite ratio")
    return float(np.max(r))


def harmonic_amp(y, f, t0, t1):
    """the amplitude of a sinusoid at f over [t0, t1] with a Hann window"""
    a, b = int(t0 * SR_OUT), int(t1 * SR_OUT)
    seg = y[a:b].astype(float)
    t = np.arange(a, b) / SR_OUT
    w = np.hanning(len(seg))
    return float(2.0 * abs(np.sum(w * seg * np.exp(-2j * np.pi * f * t))) / np.sum(w))


def tilt_gain(f, fc):
    """the one-pole tilt's magnitude at f (the discrete form the C runs)"""
    w = 2 * np.pi * f / 22050.0
    a = math.exp(-2 * np.pi * fc / 22050.0)
    tc = 1.0 - a
    return tc / abs(1.0 - a * np.exp(-1j * w))


class Twin(unittest.TestCase):
    def test_chunk_rate(self):
        frames = SR_OUT // 4
        nch = math.ceil(frames / CH)
        ka = K(human=0, vibrato=0)
        kb = K(human=0, vibrato=0, vowel=np.full(nch, 64.0))
        kb["vowel"] = np.r_[np.full(5, 64.0), np.full(nch - 5, 127.0)]
        notes = [(0.0, 0.25, 57, 100, "fresh")]
        a = vt.render(notes, ka, 0.25, seed=3, timing="causal", swell=False, vel_effort=False)
        b = vt.render(notes, kb, 0.25, seed=3, timing="causal", swell=False, vel_effort=False)
        self.assertEqual(len(a), frames)
        self.assertTrue(np.array_equal(a[:5 * CH], b[:5 * CH]))
        self.assertFalse(np.array_equal(a[5 * CH:], b[5 * CH:]))
        # the trace is one control value a chunk: a helper called with per-chunk knobs changes on chunk boundaries alone
        tr = vt.chunk_trace(notes, kb, 0.25, seed=3, timing="causal", swell=False, vel_effort=False)
        self.assertEqual(len(tr["F2"]), nch)
        self.assertTrue(np.allclose(tr["F2"][:5], tr["F2"][0]))

    def test_lcg(self):
        seed = 12345
        r = vt.Lcg(seed * 2654435761 + 1)
        st = (seed * 2654435761 + 1) & 0xFFFFFFFF
        for _ in range(8):
            st = (st * 1664525 + 1013904223) & 0xFFFFFFFF
            signed = st - (1 << 32) if st >= (1 << 31) else st
            self.assertAlmostEqual(r.bip(), signed * (1.0 / 2147483648.0), places=15)
        self.assertAlmostEqual(vt.Lcg(0).uni(), 0.5 + 0.5 * (1013904223 / 2147483648.0), places=15)
        d = vt.note_draws(seed)
        st = (seed * 2654435761 + 1) & 0xFFFFFFFF
        vals = []
        for _ in range(5):
            st = (st * 1664525 + 1013904223) & 0xFFFFFFFF
            signed = st - (1 << 32) if st >= (1 << 31) else st
            vals.append(0.5 + 0.5 * (signed * (1.0 / 2147483648.0)))
        self.assertAlmostEqual(d["vdl"], 0.25 + 0.15 * vals[0], places=12)
        self.assertAlmostEqual(d["vfd"], 0.30 + 0.20 * vals[1], places=12)
        self.assertAlmostEqual(d["vph"], vals[2], places=12)
        self.assertAlmostEqual(d["sc"], 30.0 + 50.0 * vals[3], places=10)
        self.assertAlmostEqual(d["sd"], 0.05 + 0.05 * vals[4], places=12)
        self.assertEqual(d["crng0"], (seed * 2654435761 + 1) & 0xFFFFFFFF)
        self.assertEqual(d["crng"], st)               # the state after the five note draws, as vox_note leaves it
        self.assertEqual(d["nrng"], (seed * 40503 + 7777) & 0xFFFFFFFF)
        # the first chunk's eight draws continue from that state (not from the initial seed), and the next chunk
        # continues from there: /vox_twin's first two chunks against a manual LCG walk from state 5
        r2 = vt.Lcg(st)
        bs = [r2.bip() for _ in range(16)]
        jit = wan = shim = vdr = ddr = 0.0
        fw = [0.0, 0.0, 0.0]
        k = 0
        base = 1200.0 * vt.qm_log2(220.0) + vt.MIDI_CENTS_OFFSET
        want_cents = []
        for ch in range(2):
            jit += vt.K_JIT * (bs[k] - jit); k += 1
            wan += vt.K_WAN * (bs[k] - wan); k += 1
            shim += vt.K_SHIM * (bs[k] - shim); k += 1
            vdr += vt.K_DRIFT * (bs[k] - vdr); k += 1
            ddr += vt.K_DRIFT * (bs[k] - ddr); k += 1
            for j in range(3):
                fw[j] += vt.K_FWAN * (bs[k] - fw[j]); k += 1
            jit_c = max(-vt.G_JIT_CLIP, min(vt.G_JIT_CLIP, vt.G_JITTER * jit))
            scoop = vt.gesture("scoop", {"depth": d["sc"], "dur": d["sd"]}, ch * DT)
            want_cents.append(base + jit_c + vt.G_WANDER * wan + scoop)
        tr = vt.chunk_trace([(0.0, 1.0, 57, 100, "fresh")], K(vibrato=0, human=64), 0.003, seed=seed,
                            timing="causal", swell=False, vel_effort=False)
        for ch in range(2):
            self.assertAlmostEqual(tr["cents"][ch], want_cents[ch], places=7)
        for s in range(64):
            dd = vt.note_draws(s)
            self.assertTrue(vt.VIB_DELAY[0] <= dd["vdl"] <= vt.VIB_DELAY[1])
            self.assertTrue(vt.VIB_FADE[0] <= dd["vfd"] <= vt.VIB_FADE[1])
            self.assertTrue(0.0 <= dd["vph"] < 1.0)
            self.assertTrue(vt.SCOOP_DEPTH[0] <= dd["sc"] <= vt.SCOOP_DEPTH[1])
            self.assertTrue(vt.SCOOP_TIME[0] <= dd["sd"] <= vt.SCOOP_TIME[1])
            g = vt.glide_draw(s)
            self.assertTrue(vt.GLIDE_TIME[0] <= g <= vt.GLIDE_TIME[1])
            g2 = vt.glide_draw(s, index=1)
            self.assertTrue(vt.GLIDE_TIME[0] <= g2 <= vt.GLIDE_TIME[1])
            self.assertNotEqual(g, g2)

    def test_smooth_max(self):
        for a, b in ((3.0, 5.0), (121.0, 123.5), (2000.0, 1200.0), (-4.0, 2.0)):
            self.assertEqual(vt.smooth_max(a, b), 0.5 * (a + b + abs(a - b)))
            self.assertEqual(vt.smooth_max(a, b), max(a, b))
        # the F1 rule at chunk rate: a high note on "u" lifts F1 to 1.1 f0 exactly (not p=6's 2^(1/6) f0)
        notes = [(0.0, 0.4, 88, 100, "fresh")]
        tr = vt.chunk_trace(notes, K(vowel=0, human=0, vibrato=0), 0.4, seed=1, timing="causal",
                            swell=False, vel_effort=False)
        f1 = tr["F1"]
        self.assertTrue(np.all(f1 <= 9900.0 + 1e-6))
        self.assertGreater(f1[-1], 380.0)
        self.assertAlmostEqual(f1[-1], tr["f0"][-1] * 1.1, delta=0.05)
        # the vowel knob steps between chunks and the chunk's glide moves F before the target is reached (a mid
        # note, so F2 is not held by the F1 rule while the vowel starts to move)
        nch = math.ceil(int(0.4 * SR_OUT) / CH)
        kn = K(vowel=np.r_[np.full(4, 0.0), np.full(nch - 4, 127.0)], human=0, vibrato=0)
        tr2 = vt.chunk_trace([(0.0, 0.4, 57, 100, "fresh")], kn, 0.4, seed=1, timing="causal",
                             swell=False, vel_effort=False)
        self.assertTrue(np.allclose(tr2["F2"][:4], tr2["F2"][0]))
        self.assertGreater(tr2["F2"][4], tr2["F2"][0] + 1.0)
        self.assertLess(tr2["F2"][4], tr2["F2"][-1])
        self.assertGreater(tr2["F2"][-1], 1500.0)


    def test_qm_forms(self):
        xs = np.linspace(-20.0, 20.0, 20001)
        err = max(abs(vt.qm_exp2(x) - 2.0 ** x) / 2.0 ** x for x in xs)
        self.assertLess(err, 1.02e-4)
        self.assertEqual(vt.qm_exp2(0.0), 1.0)
        self.assertEqual(vt.qm_exp2(-200.0), 0.0)
        xs = np.logspace(-4.0, 5.0, 20001)
        self.assertLess(max(abs(vt.qm_log2(x) - math.log2(x)) for x in xs), 6e-6)
        self.assertEqual(vt.qm_log2(1.0), 0.0)
        ts = np.linspace(-3.0, 3.0, 20001)
        self.assertLess(max(abs(vt.qm_sin_turns(t) - math.sin(2 * math.pi * t)) for t in ts), 4.7e-7)
        self.assertLess(max(abs(vt.qm_res_cos(t) - math.cos(2 * math.pi * t)) for t in ts), 1.8e-6)
        xs = np.logspace(-3.0, 3.0, 5000)
        self.assertLess(max(abs(vt.qm_rsqrt(x) * math.sqrt(x) - 1.0) for x in xs), 6.6e-4)
        self.assertLess(max(abs(vt.qm_sqrt(x) / math.sqrt(x) - 1.0) for x in xs), 6.6e-4)
        self.assertEqual(vt.qm_sqrt(0.0), 0.0)
        for fn, exact, dev_fn in ((vt.qm_decay, lambda a: math.exp(-a), lambda a: 1.0 - math.exp(-a)),
                                  (vt.qm_coef, lambda a: 1 - math.exp(-a), lambda a: 1.0 - math.exp(-a))):
            worst = 0.0
            for a in np.linspace(1e-4, 10.0, 10000):
                want = exact(a)
                worst = max(worst, abs(fn(a) - want) / dev_fn(a))
            self.assertLess(worst, 3.5e-4)
        self.assertAlmostEqual(vt.qm_coef(0.0), 0.0)
        self.assertAlmostEqual(vt.qm_decay(0.0), 1.0)

    def test_table_source(self):
        # a held 220 Hz "a" at BODY 0.5 and EFFORT 63.5, no vibrato or HUMAN: the harmonics through the tilt and
        # the three resonators, against the closed form of the table source, the tilt and the resonator bank
        kn = K(vowel=64, body=63.5, effort=63.5, vibrato=0, air=0, human=0)
        y = vt.render([(0.0, 1.0, 57, 100, "fresh")], kn, 1.0, seed=7, timing="causal",
                      swell=False, vel_effort=False)
        # the engine's actual pitch: lf0 = qm_log2(220), f0 = qm_exp2(lf0), inc = int(f0 * 2^32 / SR)
        lf0 = vt.qm_log2(220.0)
        f0 = vt.qm_exp2(lf0)
        inc = int(f0 * (4294967296.0 / 22050.0))
        f_eff = inc * 22050.0 / 4294967296.0
        c = gen_vox.harmonics(64)
        lv_f = [x[0] for x in gen_vox.LEVELS]
        lv_n = [x[1] for x in gen_vox.LEVELS]
        octv = lf0 - 5.0
        lvl = int(octv)
        xw = octv - lvl

        def mean_interp(omega):
            # mean over f in [0,1] of ((1-f) + f e^{i omega}) e^{-i omega f}: linear interpolation's response
            a = -1j * omega
            ea = np.exp(a)
            i0 = (ea - 1.0) / a
            i1 = (ea * (a - 1.0) + 1.0) / (a * a)
            return i0 + (np.exp(1j * omega) - 1.0) * i1

        def bl(k, base):
            return min(max((10000.0 - k * base) / 1500.0, 0.0), 1.0)

        # the two table levels, their linear interpolation gain and their own band-limit roll-off
        scale = 0.82 + 0.36 * 0.5
        bw = [90.0 + 0.1 * f0, 100.0 + 0.1 * f0, 130.0 + 0.1 * f0]
        ff = [700.0 * scale, 1150.0 * scale, 2700.0 * scale]
        lev = [1.0, 10 ** (-5 / 20), 10 ** (-8 / 20)]
        fc = 3000.0
        for k in range(1, 14):
            fk = k * f_eff
            if fk >= 10000.0:
                break
            wa = 2 * np.pi * k / lv_n[lvl]
            wb = 2 * np.pi * k / lv_n[lvl + 1]
            src = ((1 - xw) * bl(k, lv_f[lvl]) * mean_interp(wa)
                   + xw * bl(k, lv_f[lvl + 1]) * mean_interp(wb)) * c[k]
            w = 2 * np.pi * fk / 22050.0
            # the resonator bank at frequency fk: signs +, -, +
            res = 0j
            for j in range(3):
                r = math.exp(-math.pi * bw[j] / 22050.0)
                th = 2 * math.pi * ff[j] / 22050.0
                g = (1 if j != 1 else -1) * lev[j] * (1 - r) * math.sqrt(1 - 2 * r * math.cos(2 * th) + r * r)
                res += g / (1 - 2 * r * math.cos(th) * np.exp(-1j * w) + r * r * np.exp(-2j * w))
            up = math.cos(math.pi * fk / SR_OUT) ** 2   # the linear half-sample x2's gain at fk
            exp_amp = abs(src) * tilt_gain(fk, fc) * abs(res) * 0.75 * up
            got = harmonic_amp(y, fk, 0.15, 0.95)
            db = 20 * np.log10(got / exp_amp)
            self.assertLess(abs(db), 0.1, f"harmonic {k} at {fk:.1f} Hz: {db:.3f} dB off")

    def test_causal(self):
        notes = [(0.0, 2.0, 57, 100, "fresh")]
        kn = K(vibrato=64, human=64)
        base = vt.chunk_trace(notes, kn, 2.0, seed=11, timing="causal")

        def same_before(tr, other, t_event):
            n = chunk_of(t_event)
            for key in ("cents", "vib_depth", "vib_phase", "swell_gain", "F1", "F2", "F3"):
                self.assertTrue(np.array_equal(tr[key][:n], other[key][:n]),
                                f"{key} moved before {t_event} s")
            self.assertFalse(np.array_equal(tr["cents"][n:], other["cents"][n:]) and
                             np.array_equal(tr["vib_depth"][n:], other["vib_depth"][n:]))

        # a legato change at 1 s: nothing before 1 s differs from a held note
        leg = vt.chunk_trace([(0.0, 1.0, 57, 100, "fresh"), (1.0, 2.0, 64, 100, "legato")], kn, 2.0,
                             seed=11, timing="causal")
        same_before(leg, base, 1.0)
        # a release (droop) at 1 s: nothing before 1 s differs from a longer note
        rel = vt.chunk_trace([(0.0, 1.0, 57, 100, "fresh")], kn, 2.0, seed=11, timing="causal")
        same_before(rel, base, 1.0)
        # a second fresh note at 1 s: nothing before 1 s differs
        fresh2 = vt.chunk_trace([(0.0, 1.0, 57, 100, "fresh"), (1.0, 2.0, 64, 100, "fresh")], kn, 2.0,
                                seed=11, timing="causal")
        same_before(fresh2, base, 1.0)
        # the audio is bit-identical before the event's chunk too
        a = vt.render(notes, kn, 2.0, seed=11, timing="causal")
        b = vt.render([(0.0, 1.0, 57, 100, "fresh"), (1.0, 2.0, 64, 100, "fresh")], kn, 2.0,
                      seed=11, timing="causal")
        self.assertTrue(np.array_equal(a[:chunk_of(1.0) * CH], b[:chunk_of(1.0) * CH]))
        # in score timing the gestures do see the future: the glide starts 30 ms early and the droop 50 ms early
        kn0 = K(vibrato=0, human=64)
        sc_base = vt.chunk_trace(notes, kn0, 2.0, seed=11, timing="score")
        sc_leg = vt.chunk_trace([(0.0, 1.0, 57, 100, "fresh"), (1.0, 2.0, 64, 100, "legato")], kn0, 2.0,
                                seed=11, timing="score")
        n0, n1 = chunk_of(1.0 - 0.03), chunk_of(1.0 + 1e-9)
        self.assertTrue(np.array_equal(sc_leg["cents"][:max(n0 - 1, 0)], sc_base["cents"][:max(n0 - 1, 0)]))
        self.assertFalse(np.array_equal(sc_leg["cents"][n0:n1], sc_base["cents"][n0:n1]))
        sc_rel = vt.chunk_trace([(0.0, 1.0, 57, 100, "fresh")], kn0, 2.0, seed=11, timing="score")
        m0, m1 = chunk_of(1.0 - 0.05), chunk_of(1.0 + 1e-9)
        self.assertFalse(np.array_equal(sc_rel["cents"][m0:m1], sc_base["cents"][m0:m1]))

    def test_legato(self):
        kn = K(vibrato=64, human=64)
        # a fresh note: scoops 30-80 cents over 50-100 ms, waits 250-400 ms before its vibrato
        tr = vt.chunk_trace([(0.0, 1.2, 57, 100, "fresh")], kn, 1.2, seed=5, timing="causal",
                            swell=False, vel_effort=False)
        d = vt.note_draws(5)
        self.assertTrue(30.0 <= d["sc"] <= 80.0)
        self.assertTrue(0.05 <= d["sd"] <= 0.10)
        self.assertTrue(0.25 <= d["vdl"] <= 0.40)
        t = tr["t"]
        early = t < 0.02
        later = (t > 0.18) & (t < d["vdl"])
        # mean pitch offset from 5700 cents: the scoop's depth at the start, gone before the vibrato starts
        self.assertGreater(np.mean(5700.0 - tr["cents"][early]), 20.0)
        self.assertLess(np.mean(5700.0 - tr["cents"][early]), 90.0)
        self.assertLess(abs(np.mean(5700.0 - tr["cents"][later])), 8.0)
        # half way through the scoop's time about half its depth is still to climb
        mid = (t > d["sd"] * 0.4) & (t < d["sd"] * 0.6)
        self.assertGreater(np.mean(5700.0 - tr["cents"][mid]), 0.25 * d["sc"])
        self.assertLess(np.mean(5700.0 - tr["cents"][mid]), 0.75 * d["sc"])
        self.assertAlmostEqual(vt.gesture("scoop", {"depth": d["sc"], "dur": d["sd"]}, 0.0), -d["sc"])
        self.assertAlmostEqual(vt.gesture("scoop", {"depth": d["sc"], "dur": d["sd"]}, d["sd"]), 0.0)
        # vibrato's depth is zero before its delay and rises to about the knob's 32 cents
        self.assertTrue(np.all(tr["vib_depth"][t < d["vdl"] - 1e-9] == 0.0))
        self.assertGreater(tr["vib_depth"][-1], 20.0)
        self.assertLess(tr["vib_depth"][-1], 50.0)
        # a legato note: no scoop, no phase restart, and the vibrato's depth dips along the spike's raised cosine
        # (half-width 0.45 s) with the curve's start at the change
        held = vt.chunk_trace([(0.0, 2.0, 57, 100, "fresh")], kn, 2.0, seed=5, timing="causal",
                              swell=False, vel_effort=False)
        leg = vt.chunk_trace([(0.0, 1.0, 57, 100, "fresh"), (1.0, 2.0, 57, 100, "legato")], kn, 2.0,
                             seed=5, timing="causal", swell=False, vel_effort=False)
        t = held["t"]
        self.assertTrue(np.array_equal(leg["vib_phase"], held["vib_phase"]))
        dip = vt.gesture("vibrato_dip", {"half": 0.45}, t - 1.0)
        want = held["vib_depth"] * dip
        self.assertLess(np.max(np.abs(leg["vib_depth"] - want)), 1e-6)
        self.assertTrue(np.all(leg["vib_depth"][t < 1.0] == held["vib_depth"][t < 1.0]))
        self.assertTrue(np.array_equal(leg["cents"][t < 1.0], held["cents"][t < 1.0]))
        # no scoop at the change: with no vibrato, the legato note's pitch is the held note's, whole (nothing added)
        kn0 = K(vibrato=0, human=64)
        held0 = vt.chunk_trace([(0.0, 2.0, 57, 100, "fresh")], kn0, 2.0, seed=5, timing="causal",
                               swell=False, vel_effort=False)
        leg0 = vt.chunk_trace([(0.0, 1.0, 57, 100, "fresh"), (1.0, 2.0, 57, 100, "legato")], kn0, 2.0,
                              seed=5, timing="causal", swell=False, vel_effort=False)
        self.assertTrue(np.array_equal(leg0["cents"], held0["cents"]))

    def test_restrike(self):
        kn = K(vibrato=64, human=64)
        notes = [(0.0, 0.5, 60, 100, "fresh"), (1.0, 2.0, 64, 100, "restrike")]
        both = vt.render(notes, kn, 2.0, seed=21, timing="causal")
        fresh = vt.render([(1.0, 2.0, 64, 100, "fresh")], kn, 2.0, seed=22, timing="causal")
        k = chunk_of(1.0) * CH
        # the re-strike restarts the draws and gestures: its post-event trace equals a fresh note of its seed
        tr_both = vt.chunk_trace(notes, kn, 2.0, seed=21, timing="causal")
        tr_fresh = vt.chunk_trace([(1.0, 2.0, 64, 100, "fresh")], kn, 2.0, seed=22, timing="causal")
        c0 = chunk_of(1.0)
        for key in ("cents", "vib_depth", "vib_phase", "swell_gain", "F1", "F2", "F3"):
            self.assertTrue(np.array_equal(tr_both[key][c0:], tr_fresh[key][c0:]), key)
        # but the audio keeps the old note's filter and phase state: it is not a fresh voice from silence
        self.assertFalse(np.array_equal(both[k:], fresh[k:]))
        # and the event has no click: the largest sample-to-sample step across it stays near the steady signal's
        steady = float(np.max(np.abs(np.diff(both[k - 50 * CH:k]))))
        event = float(np.max(np.abs(np.diff(both[k - 1:k + 4 * CH]))))
        self.assertGreater(steady, 0.0)
        self.assertLessEqual(event, 1.5 * steady, f"re-strike step {event:.4f} vs steady {steady:.4f}")
        # the knob glide state is kept: a VOWEL step at the re-strike glides from the old value, not a fresh snap
        nch = math.ceil(2.0 * SR_OUT / CH)
        kn_step = K(vibrato=0, human=0, vowel=np.r_[np.full(c0, 64.0), np.full(nch - c0, 127.0)])
        tr_rs = vt.chunk_trace(notes, kn_step, 2.0, seed=21, timing="causal")
        tr_fr = vt.chunk_trace([(1.0, 2.0, 64, 100, "fresh")], kn_step, 2.0, seed=22, timing="causal")
        self.assertGreater(tr_rs["F2"][c0], tr_rs["F2"][c0 - 1])
        self.assertLess(tr_rs["F2"][c0], tr_fr["F2"][c0])

    def test_droop(self):
        kn = K(vibrato=0, human=64)
        a = vt.chunk_trace([(0.0, 1.0, 57, 100, "fresh")], kn, 1.6, seed=8, timing="causal",
                           swell=False, vel_effort=False)
        b = vt.chunk_trace([(0.0, 1.6, 57, 100, "fresh")], kn, 1.6, seed=8, timing="causal",
                           swell=False, vel_effort=False)
        t = a["t"]
        self.assertTrue(np.array_equal(a["cents"][t < 1.0], b["cents"][t < 1.0]))
        done = t > 1.0 + vt.DROOP_TIME
        self.assertGreater(vt.DROOP_TIME, 0.0)
        self.assertLess(abs(np.mean(a["cents"][done] - b["cents"][done]) + 15.0), 0.5)
        # the droop curve is the shared smoothstep
        cur = vt.gesture("droop", {"depth": 15.0, "dur": vt.DROOP_TIME}, t - 1.0)
        sel = slice(chunk_of(1.0), len(t))
        got = a["cents"][sel] - b["cents"][sel]
        self.assertLess(np.max(np.abs(got - cur[sel])), 0.5)

    def test_swell(self):
        kn = K(vibrato=0, human=0)
        notes = [(0.0, 1.8, 57, 100, "fresh")]
        tr = vt.chunk_trace(notes, kn, 1.8, seed=9, timing="causal", swell=True, vel_effort=False)
        t = tr["t"]
        g = tr["swell_gain"]
        self.assertAlmostEqual(g[0], 10 ** (-1.5 / 20), places=6)
        self.assertAlmostEqual(g[t > vt.SWELL_RISE][-1], 1.0, places=6)
        want = 10 ** ((vt.gesture("swell", {"depth": 1.5, "rise": vt.SWELL_RISE}, t) - 1.5) / 20)
        self.assertLess(np.max(np.abs(20 * np.log10(g / want))), 0.05)
        self.assertAlmostEqual(20 * np.log10(g[-1] / g[0]), 1.5, delta=0.05)
        off = vt.chunk_trace(notes, kn, 1.8, seed=9, timing="causal", swell=False, vel_effort=False)
        self.assertTrue(np.all(off["swell_gain"] == 1.0))
        # score timing: the swell's rise is the note's own length (for notes longer than 1 s), over the spike's
        # window [n0 - 0.05, n1 - 0.05)
        def score_db(ns, t):
            t = np.asarray(t, dtype=float)
            db = np.zeros_like(t)
            for n in ns:
                L = n[1] - n[0]
                if L > 1.0:
                    m = (t >= n[0] - vt.SWELL_EDGE) & (t < n[1] - vt.SWELL_EDGE)
                    db = db + np.where(m, vt.gesture("swell", {"depth": 1.5, "rise": max(L, 0.2)}, t - n[0]) - 1.5,
                                       0.0)
            return db

        sc = vt.chunk_trace(notes, kn, 1.8, seed=9, timing="score", swell=True, vel_effort=False)
        ts = sc["t"]
        want_s = 10 ** (score_db(notes, ts) / 20)
        self.assertLess(np.max(np.abs(20 * np.log10(sc["swell_gain"] / want_s))), 0.05)
        after = ts >= 1.8 - vt.SWELL_EDGE
        self.assertTrue(np.all(sc["swell_gain"][after] == 1.0))      # the window ends 50 ms before the note
        self.assertTrue(np.any(ts < 1.8 - vt.SWELL_EDGE))
        # a tied pair of long notes: at the 50 ms before the change the first note's window ends and the second's
        # begins, so the gain is the 1.5 dB attenuation there
        tied = [(0.0, 1.2, 57, 100, "fresh"), (1.2, 2.4, 60, 100, "legato")]
        sc2 = vt.chunk_trace(tied, kn, 2.4, seed=9, timing="score", swell=True, vel_effort=False)
        ts2 = sc2["t"]
        want2 = 10 ** (score_db(tied, ts2) / 20)
        self.assertLess(np.max(np.abs(20 * np.log10(sc2["swell_gain"] / want2))), 0.05)
        idx = int(np.searchsorted(ts2, 1.2 - vt.SWELL_EDGE - 1e-9))
        self.assertLess(ts2[idx - 1], 1.2 - vt.SWELL_EDGE)
        self.assertGreaterEqual(ts2[idx], 1.2 - vt.SWELL_EDGE)
        self.assertAlmostEqual(sc2["swell_gain"][idx], 10 ** (-1.5 / 20), places=6)
        self.assertGreater(sc2["swell_gain"][idx - 1], 10 ** (-0.05 / 20))
        # the window's own start and end around a long tied note's two edges (voice already sounding)
        pair = [(0.0, 0.8, 57, 100, "fresh"), (0.8, 2.2, 60, 100, "legato")]
        sc3 = vt.chunk_trace(pair, kn, 2.2, seed=9, timing="score", swell=True, vel_effort=False)
        ts3 = sc3["t"]
        want3 = 10 ** (score_db(pair, ts3) / 20)
        self.assertLess(np.max(np.abs(20 * np.log10(sc3["swell_gain"] / want3))), 0.05)
        i0 = int(np.searchsorted(ts3, 0.8 - vt.SWELL_EDGE - 1e-9))
        self.assertGreater(sc3["swell_gain"][i0 - 1], 0.999)
        self.assertAlmostEqual(sc3["swell_gain"][i0], 10 ** (-1.5 / 20), places=6)
        i1 = int(np.searchsorted(ts3, 2.2 - vt.SWELL_EDGE - 1e-9))
        self.assertLess(sc3["swell_gain"][i1 - 1], 0.9999)
        self.assertAlmostEqual(sc3["swell_gain"][i1], 1.0, places=6)

    def test_velocity(self):
        self.assertEqual(vt.VOX_VEL_EFFORT, 8.0)
        kn = K(vowel=64, body=63.5, effort=63.5, vibrato=0, human=0)
        a = vt.render([(0.0, 1.0, 57, 127, "fresh")], kn, 1.0, seed=4, timing="causal",
                      swell=False, vel_effort=True)
        b = vt.render([(0.0, 1.0, 57, 64, "fresh")], kn, 1.0, seed=4, timing="causal",
                      swell=False, vel_effort=True)
        c = vt.render([(0.0, 1.0, 57, 127, "fresh")], kn, 1.0, seed=4, timing="causal",
                      swell=False, vel_effort=False)
        self.assertFalse(np.array_equal(a, b))
        self.assertTrue(np.array_equal(b, c))        # at 64 the lift is zero, and off it is absent for any velocity
        lf0 = vt.qm_log2(220.0)
        f0 = vt.qm_exp2(lf0)
        inc = int(f0 * (4294967296.0 / 22050.0))
        f_eff = inc * 22050.0 / 4294967296.0
        fk = 16 * f_eff
        delta = vt.VOX_VEL_EFFORT / 127.0
        fc_lo = 3000.0
        fc_hi = 3000.0 * 2 ** (2 * delta)
        want = tilt_gain(fk, fc_hi) / tilt_gain(fk, fc_lo)
        got = harmonic_amp(a, fk, 0.2, 0.9) / harmonic_amp(b, fk, 0.2, 0.9)
        self.assertAlmostEqual(20 * np.log10(got / want), 0.0, delta=0.02)

    def test_glide_knobs(self):
        # VOWEL stepped 0 -> 127 between chunks moves F1..F3 over the chunk's glide
        notes = [(0.0, 0.5, 57, 100, "fresh")]
        nch = math.ceil(int(0.5 * SR_OUT) / CH)
        kn = K(vowel=np.r_[np.full(5, 0.0), np.full(nch - 5, 127.0)], human=0, vibrato=0)
        tr = vt.chunk_trace(notes, kn, 0.5, seed=2, timing="causal", swell=False, vel_effort=False)
        self.assertTrue(np.allclose(tr["F2"][:5], tr["F2"][0]))
        self.assertGreater(tr["F2"][5], tr["F2"][0] + 1.0)
        self.assertLess(tr["F2"][5], 0.5 * (tr["F2"][0] + tr["F2"][-1]))
        self.assertGreater(tr["F2"][-1], 1500.0)
        # fast motion at parity's exact 23.22 ms metric (1,024 frames at 44,100 Hz, both windows divided by the full
        # length and only full-support frames evaluated): a full-depth LFO on VOWEL, BODY and EFFORT; a lock every
        # chunk on VOWEL alone; a held 43-chunk lock (a 32nd note at 120 BPM) on VOWEL, BODY and EFFORT; and a 30 ms
        # mod envelope on VOWEL, all within the spike's 5.7 upper bound with VOX's knob glide
        t = np.arange(nch) * DT
        lfo = 63.5 + 63.5 * np.sin(2 * np.pi * 5.0 * t)
        lock = np.where(np.arange(nch) % 2 == 0, 0.0, 127.0)
        held = np.where((np.arange(nch) // 43) % 2 == 0, 0.0, 127.0)
        # the 30 ms mod envelope's VOWEL target at the chunk rate: synth's attack/decay coefficients (the same as
        # tests/host/vox_test.c's env30: attack until 1, then decay at exp(-6.9 * CH / (0.030 * SR_OUT)))
        ar = 1.0 - math.exp(-CH / (0.030 * SR_OUT))
        dc = math.exp(-6.9 * CH / (0.030 * SR_OUT))
        lvl, stage, env30 = 0.0, 0, np.zeros(nch)
        for c in range(nch):
            if stage == 0:
                lvl += ar
                if lvl >= 1.0:
                    lvl, stage = 1.0, 1
            elif stage == 1:
                lvl *= dc
                if lvl <= 1e-4:
                    lvl, stage = 0.0, 2
            env30[c] = float(int(lvl * 127.0 + 0.5))
        self.assertEqual((float(env30.min()), float(env30.max())), (0.0, 127.0))
        base = K(vowel=0, body=63.5, effort=63.5, human=64, vibrato=64, air=0)   # VOWEL 0 matches the C fixture
        cases = (("vowel lfo", "vowel", lfo), ("vowel lock/chunk", "vowel", lock),
                 ("vowel lock/43", "vowel", held), ("body lfo", "body", lfo),
                 ("effort lfo", "effort", lfo), ("body lock/43", "body", held),
                 ("effort lock/43", "effort", held), ("vowel mod-env 30 ms", "vowel", env30))
        for name, knob, arr in cases:
            y = vt.render(notes, dict(base, **{knob: arr}), 0.5, seed=33, timing="causal", swell=False,
                          vel_effort=False)
            r = click_ratio(y)
            self.assertTrue(math.isfinite(r) and r > 0.0, f"{name}: invalid click ratio {r}")
            self.assertLessEqual(r, 5.7, f"{name}: click ratio {r} past 5.7")
        # invalid input fails loudly rather than comparing false
        with self.assertRaises(ValueError):
            click_ratio(np.r_[np.zeros(2048), np.nan])
        with self.assertRaises(ValueError):
            click_ratio(np.zeros(4096))
        with self.assertRaises(ValueError):
            click_ratio(np.ones(1024))

    def test_portamento(self):
        # causal legato changes: the caller's voice-path portamento (none by default, or a chosen duration)
        notes = [(0.0, 1.0, 57, 100, "fresh"), (1.0, 2.0, 69, 100, "legato")]
        kn = K(vibrato=0, human=0)
        base = 1200.0 * vt.qm_log2(220.0) + vt.MIDI_CENTS_OFFSET
        target = 1200.0 * vt.qm_log2(440.0) + vt.MIDI_CENTS_OFFSET
        c0 = chunk_of(1.0)
        for porta in (None, 0.0):
            tr = vt.chunk_trace(notes, kn, 2.0, seed=17, timing="causal", swell=False, vel_effort=False,
                                porta=porta)
            self.assertAlmostEqual(tr["cents"][c0 - 1], base, delta=0.05)
            self.assertAlmostEqual(tr["cents"][c0], target, delta=0.05)      # immediate: the change's chunk
            self.assertAlmostEqual(tr["cents"][-1], target, delta=0.05)
        dur = 0.08
        gk = vt.qm_coef(DT / dur)
        tr = vt.chunk_trace(notes, kn, 2.0, seed=17, timing="causal", swell=False, vel_effort=False, porta=dur)
        self.assertAlmostEqual(tr["cents"][c0 - 1], base, delta=0.05)
        self.assertAlmostEqual(tr["cents"][c0], base + (target - base) * gk, delta=0.05)
        self.assertAlmostEqual(tr["cents"][c0 + 1], base + (target - base) * (1.0 - (1.0 - gk) ** 2), delta=0.05)
        self.assertLess(abs(tr["cents"][-1] - target), 0.5)
        slow = vt.chunk_trace(notes, kn, 2.0, seed=17, timing="causal", swell=False, vel_effort=False,
                              porta=0.25)
        self.assertGreater(tr["cents"][c0], slow["cents"][c0])
        # the spike-style drawn duration, asked for by the caller
        gk_drawn = vt.qm_coef(DT / vt.glide_draw(17))
        trd = vt.chunk_trace(notes, kn, 2.0, seed=17, timing="causal", swell=False, vel_effort=False,
                             porta="drawn")
        self.assertAlmostEqual(trd["cents"][c0], base + (target - base) * gk_drawn, delta=0.05)
        # a per-transition sequence (one value here)
        trs = vt.chunk_trace(notes, kn, 2.0, seed=17, timing="causal", swell=False, vel_effort=False,
                             porta=[0.05])
        self.assertAlmostEqual(trs["cents"][c0],
                               base + (target - base) * vt.qm_coef(DT / 0.05), delta=0.05)
        with self.assertRaises(ValueError):
            vt.chunk_trace(notes, kn, 2.0, seed=17, timing="score", swell=False, vel_effort=False, porta=dur)

    def test_causal_prefix(self):
        # a later legato event still in the input does not crash a truncated render; causal is prefix-exact and
        # score keeps its 30 ms glide anticipation of the future change inside the prefix
        notes = [(0.0, 1.0, 57, 100, "fresh"), (1.0, 2.0, 64, 100, "legato")]
        kn = K(vibrato=64, human=64)
        n = SR_OUT                                   # 1 s
        full = vt.render(notes, kn, 2.0, seed=13, timing="causal", porta=None)
        cut = vt.render(notes, kn, 1.0, seed=13, timing="causal", porta=None)
        self.assertEqual(len(cut), n)
        self.assertTrue(np.array_equal(cut, full[:n]))
        full_tr = vt.chunk_trace(notes, kn, 2.0, seed=13, timing="causal", porta=None)
        cut_tr = vt.chunk_trace(notes, kn, 1.0, seed=13, timing="causal", porta=None)
        nc = len(cut_tr["t"])
        for key in ("cents", "vib_depth", "vib_phase", "swell_gain", "F1", "F2", "F3"):
            self.assertTrue(np.array_equal(cut_tr[key], full_tr[key][:nc]), key)
        full_s = vt.render(notes, kn, 2.0, seed=13, timing="score")
        cut_s = vt.render(notes, kn, 1.0, seed=13, timing="score")
        self.assertTrue(np.array_equal(cut_s, full_s[:n]))
        fs = vt.chunk_trace(notes, kn, 2.0, seed=13, timing="score")
        cs = vt.chunk_trace(notes, kn, 1.0, seed=13, timing="score")
        for key in ("cents", "F1", "F2", "F3"):
            self.assertTrue(np.array_equal(cs[key], fs[key][:nc]), key)
        self.assertGreater(abs(cs["cents"][-1] - (1200.0 * vt.qm_log2(220.0) + vt.MIDI_CENTS_OFFSET)), 50.0)

    def test_alias_line(self):
        # a held "a" (VIBRATO and HUMAN 0) at every semitone MIDI 33-84: its strongest non-harmonic line under
        # 11 kHz (the VOX spike's measure, tools/vox_twin.py alias_line) is at or under -60 dBc, full precision
        bad = []
        for m in range(33, 85):
            dbc, hz = vt.alias_line(vt.steady_render(m), m)
            if dbc > vt.ALIAS_GATE_DBC:
                bad.append((m, dbc, hz))
        if bad:
            worst = max(bad, key=lambda bx: bx[1])
            self.fail(f"{len(bad)} notes over {vt.ALIAS_GATE_DBC} dBc; worst {worst[1]!r} dBc at MIDI "
                      f"{worst[0]} ({worst[2]!r} Hz)")

    def test_alias_line_non_finite(self):
        # a non-finite render cannot be measured: alias_line rejects it loudly rather than letting a NaN compare
        # false against the gate
        y = vt.steady_render(57)
        y[int(2.5 * vt.ALIAS_SR)] = np.nan
        with self.assertRaises(ValueError):
            vt.alias_line(y, 57)
        y = vt.steady_render(57)
        y[-1] = np.inf
        with self.assertRaises(ValueError):
            vt.alias_line(y, 57)

    def test_alias_confirm_gates_winner(self):
        # the CLI announces/accepts a winner only after the full-sweep confirmation of the winner it selected; a
        # candidate differing from gen_vox's configured table is confirmed as selected, and a failure rejects it
        cfg_lens = tuple(n for _, n in gen_vox.LEVELS)
        cfg_ceils = tuple(gen_vox.CEILINGS)
        cand_lens = (1024, 512, 256, 256, 128, 128, 128)
        cand_ceils = (100, 50, 30, 20, 8, 8, 3)
        levels = [dict(n=n, kmax=k, mult=1, frac=(1, 1)) for n, k in zip(cand_lens, cand_ceils)]
        self.assertNotEqual((cand_lens, cand_ceils), (cfg_lens, cfg_ceils))

        def cand(read):
            guards = gen_vox.GUARDS[read]
            return dict(read=read, path=[0] * 7, within=True,
                        bytes=2 * (sum(cand_lens) + len(cand_lens) * guards), levels=levels,
                        worst=-65.1258, worst_midi=44, worst_hz=697.0)

        for argv, read in ((["--alias", "--read", "cubic"], "cubic"), (["--alias"], "linear")):
            calls = []

            def fail_confirm(r=None, lens=None, ceils=None, midi_range=None, log=None):
                calls.append((r, tuple(lens) if lens is not None else None,
                              tuple(ceils) if ceils is not None else None))
                return [(45, -50.0, 709.0)], -50.0, 45, 709.0

            out = io.StringIO()
            with mock.patch.object(vt, "alias_search", lambda reads, log=None: {read: cand(read)}), \
                    mock.patch.object(vt, "alias_confirm", fail_confirm), \
                    contextlib.redirect_stdout(out):
                rc = vt._main(argv)
            self.assertNotEqual(rc, 0, argv)
            self.assertNotIn("winner", out.getvalue(), argv)
            self.assertEqual(calls, [(read, cand_lens, cand_ceils)], argv)

        # an unconfirmed result (confirmation raises) also never announces a winner
        def boom_confirm(*a, **kw):
            raise RuntimeError("confirm failed")
        out = io.StringIO()
        with mock.patch.object(vt, "alias_search", lambda reads, log=None: {"cubic": cand("cubic")}), \
                mock.patch.object(vt, "alias_confirm", boom_confirm):
            with self.assertRaises(RuntimeError):
                with contextlib.redirect_stdout(out):
                    vt._main(["--alias", "--read", "cubic"])
        self.assertNotIn("winner", out.getvalue())

        # a passing confirmation names the selected winner
        calls = []

        def ok_confirm(r=None, lens=None, ceils=None, midi_range=None, log=None):
            calls.append((r, tuple(lens), tuple(ceils)))
            return [], -60.1938, 38, 781.0

        out = io.StringIO()
        with mock.patch.object(vt, "alias_search", lambda reads, log=None: {"cubic": cand("cubic")}), \
                mock.patch.object(vt, "alias_confirm", ok_confirm), \
                contextlib.redirect_stdout(out):
            rc = vt._main(["--alias", "--read", "cubic"])
        self.assertEqual(rc, 0)
        self.assertIn("winner", out.getvalue())
        self.assertIn("cubic", out.getvalue())
        self.assertEqual(calls, [("cubic", cand_lens, cand_ceils)])

    def test_alias_confirm_candidate(self):
        # alias_confirm renders the selected candidate at its production Q15 scale through steady_render and checks
        # every note of the sweep
        lens = (256, 128, 128, 64, 64, 64, 64)
        ceils = (30, 15, 10, 8, 4, 4, 2)
        spec = ("cubic", lens, ceils)
        self.assertNotEqual(spec, (gen_vox.READ, tuple(n for _, n in gen_vox.LEVELS), tuple(gen_vox.CEILINGS)))
        blocks, bits, gain, flow, read = vt._table(*spec)
        tab = gen_vox.make_table(read="cubic", lens=lens, ceils=ceils)
        self.assertEqual(read, "cubic")
        self.assertEqual(gain, tab["gain"])                  # production scale, not the search's fixed Q
        self.assertEqual(bits, tuple(tab["bits"]))
        # the candidate table is threaded through steady_render into render
        y_def = vt.steady_render(45, secs=0.2)
        y_cand = vt.steady_render(45, secs=0.2, table=spec)
        self.assertFalse(np.array_equal(y_def, y_cand))
        self.assertTrue(np.isfinite(y_cand).all())
        # alias_confirm passes the candidate to every note's full render and counts every failure
        seen = []

        def fake_render(midi, seed=12345, secs=4.0, table=None):
            seen.append((midi, table))
            return np.zeros(int(vt.ALIAS_SR * (vt.ALIAS_T0 + vt.ALIAS_SECS)))

        msgs = []
        with mock.patch.object(vt, "steady_render", fake_render):
            bad, worst_dbc, worst_midi, worst_hz = vt.alias_confirm("cubic", lens, ceils, log=msgs.append)
        self.assertEqual([m for m, _ in seen], list(vt.ALIAS_MIDI))
        self.assertEqual(len(seen), 52)
        self.assertTrue(all(t == spec for _, t in seen))
        self.assertEqual(len(bad), 52)
        self.assertTrue(all(dbc > vt.ALIAS_GATE_DBC and hz > 40.0 for _, dbc, hz in bad))
        self.assertEqual(worst_dbc, 0.0)
        self.assertEqual(worst_midi, 33)
        self.assertTrue(math.isfinite(worst_hz))
        nbytes = 2 * (sum(lens) + len(lens) * gen_vox.GUARDS["cubic"])
        self.assertEqual(len(msgs), 1)
        self.assertIn(f"cubic, levels {list(lens)}, ceilings {list(ceils)}, {nbytes} B", msgs[0])
        self.assertIn("52 failing notes", msgs[0])

    def test_read_scalar_vector_wrap(self):
        # the scalar read_level and vectorized _read_seq agree exactly on both reads across every level's wrap
        tab = gen_vox.make_table()
        for read in ("linear", "cubic"):
            list_blocks = vt._blocks(tab["raw"], read)
            np_blocks = [vt._guarded_np(lv, read) for lv in tab["raw"]]
            for lv, bits, lb, nb in zip(tab["raw"], tab["bits"], list_blocks, np_blocks):
                n = len(lv)
                sa = 32 - bits
                phases = []
                for ia in (0, 1, n - 2, n - 1):
                    for frac in (0, 1, 16384, 32767):
                        phases.append((ia << sa) | (frac << (sa - 15)))
                vec = vt._read_seq(nb, bits, np.array(phases, dtype=np.int64), read)
                for j, p in enumerate(phases):
                    ia = p >> sa
                    frac = (p >> (sa - 15)) & 0x7FFF
                    self.assertEqual(vt.read_level(lb, ia, frac, read), int(vec[j]),
                                     f"{read} level {n}/{bits} ia {ia} frac {frac}")

    def test_air_toggle(self):
        notes = [(0.0, 1.0, 57, 100, "fresh")]
        nch = math.ceil(int(1.0 * SR_OUT) / CH)
        on, off = 200, 450
        air = np.zeros(nch)
        air[on:off] = 64.0
        base = K(vowel=64, body=63.5, effort=63.5, vibrato=0, human=0)
        y0 = vt.render(notes, base, 1.0, seed=6, timing="causal", swell=False, vel_effort=False)
        y1 = vt.render(notes, dict(base, air=air), 1.0, seed=6, timing="causal", swell=False,
                       vel_effort=False)
        diff = y1 - y0
        self.assertTrue(np.isfinite(y1).all())
        # the breath adds sound only while AIR > 0 (the tracker runs throughout but makes no sound)
        self.assertTrue(np.all(diff[:on * CH] == 0.0))
        sel = slice(on * CH, (off + 6) * CH)
        self.assertGreater(np.sqrt(np.mean(diff[sel] ** 2)), 0.0)
        self.assertLess(off * CH + 1, len(diff))
        # the incremental discontinuity across each boundary, using samples on both sides of it and relative to
        # the dry reference's local (one-chunk) RMS
        def local_dry(b):
            return float(np.sqrt(np.mean(y0[b - CH:b + CH] ** 2)))
        step_on = abs(diff[on * CH] - diff[on * CH - 1])
        step_off = abs(diff[off * CH] - diff[off * CH - 1])
        self.assertLess(20 * np.log10(step_on / local_dry(on * CH)), -40.0)
        self.assertLess(20 * np.log10(step_off / local_dry(off * CH)), -40.0)
        # the tracker is valid at the first breath sample: the first breath chunk is already at the tracked level
        def rms(a, b):
            return float(np.sqrt(np.mean(diff[int(a * SR_OUT):int(b * SR_OUT)] ** 2)))
        first = rms(on * CH / SR_OUT, (on + 1) * CH / SR_OUT)
        later = np.median([rms(c * CH / SR_OUT, (c + 1) * CH / SR_OUT) for c in range(on + 60, off - 20, 8)])
        self.assertGreater(first, 0.2 * later)
        self.assertLess(first, 2.5 * later)
        # after the breath switches off its tail decays to silence
        self.assertLess(np.max(np.abs(diff[(off + 80) * CH:])), 1e-6)


if __name__ == "__main__":
    unittest.main()
