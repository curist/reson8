#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""VOX parity: the float twin (tools/vox_twin.py) against record 94's source-filter spike (build/vox-round/voice.py
and eng_sf.py in the main checkout, git-ignored).

  uv run --with numpy --with scipy python tools/vox_parity.py

It checks the gesture curves in isolation and the drawn parameters' ranges, then the score-timing renders against
record 94 §3's measures (formant placement, F2/F3 under the strongest harmonic, the soprano's per-note spread, the
click ratio), and writes the same-sound round page build/vox-parity/index.html: on mid, soprano and choir, twin
(score) against spike, twin (causal) against twin (score), plus the page's control.
"""
import math
import os
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import vox_twin as vt  # noqa: E402
import round_page as rp  # noqa: E402

SPIKE = None
if os.environ.get("VOX_SPIKE"):
    SPIKE = Path(os.environ["VOX_SPIKE"])
else:
    p = ROOT
    while True:
        if (p / "build/vox-round/voice.py").exists():
            SPIKE = p / "build/vox-round"
            break
        if p == p.parent:
            break
        p = p.parent
if SPIKE is None:
    sys.exit("vox_parity: no build/vox-round/voice.py found (set VOX_SPIKE)")
sys.path.insert(0, str(SPIKE))
import voice as sv  # noqa: E402
import eng_sf as spike_sf  # noqa: E402
from scipy.signal import lfilter, resample_poly  # noqa: E402

SR = sv.SR
OUT = ROOT / "build/vox-parity"
VOWEL_KNOB = {"u": 0.0, "o": 32.0, "a": 64.0, "e": 96.0, "i": 127.0}
bad = []


def check(what, ok, detail=""):
    print(f" {what:<78} {'ok' if ok else 'FAIL'} {detail}")
    if not ok:
        bad.append(what)


def ss(x):
    x = np.clip(x, 0.0, 1.0)
    return x * x * (3.0 - 2.0 * x)


# ---------------------------------------------------------------- record 94's score and materials ---
PHRASE = [(0.5, 50, "u", True), (0.5, 57, "u", True), (1.5, 62, "u", True), (0.5, 64, "u>a", True),
          (2.0, 66, "a", False), (0.5, None),
          (1.0, 69, "a", True), (0.5, 67, "a", True), (0.5, 66, "a", True), (1.0, 64, "a>o", True),
          (2.5, 62, "o>u", False)]
SOPRANO = [(1.0, 72, "a", True), (1.0, 77, "a", True), (1.0, 81, "a", True), (2.5, 84, "a", False), (0.5, None),
           (0.5, 82, "e", True), (0.5, 81, "e>a", True), (1.0, 79, "a", True), (2.5, 77, "a>o", False)]
CHOIR = [((50, 47), "male"), ((57, 55), 0.3), ((66, 67), 0.8), ((69, 71), "female")]


def tr(items, d):
    return [(it[0], None) if it[1] is None else (it[0], it[1] + d) + tuple(it[2:]) for it in items]


def materials():
    m = {}
    m["mid"] = [sv.controls(PHRASE, 84, "mid", seed=11)]
    m["male"] = [sv.controls(tr(PHRASE, -5), 84, "male", seed=12)]
    m["female"] = [sv.controls(tr(PHRASE, 7), 84, "female", seed=13)]
    m["soprano"] = [sv.controls(SOPRANO, 76, "female", seed=14)]
    rng = np.random.default_rng(15)
    m["choir"] = []
    for j, ((m1, m2), body) in enumerate(CHOIR):
        items = [(2.5, m1, "a", True), (2.6, m2, "a", False)]
        m["choir"].append(sv.controls(items, 60, body, seed=20 + j, detune=rng.uniform(-7, 7),
                                      vib_depth=22.0, vib_rate=rng.uniform(5.0, 6.0),
                                      start_off=rng.uniform(0.0, 0.05), vel=0.8))
    return m


BREATH_DB = -30.0
BURST_DB = -16.0


def follow(x, tau=0.06):
    a = np.exp(-1.0 / (tau * SR))
    return np.sqrt(np.maximum(lfilter([1 - a], [1, -a], x * x), 0.0))


def spike_voice_breath(c):
    v, b, _ = spike_sf.render(c)
    fv, fb = follow(v), follow(b) + 1e-9
    sus = 10 ** ((BREATH_DB + c["lift_db"]) / 20) * fv / fb * b
    on = fv > 0.1 * fv.max()
    burst = 10 ** (BURST_DB / 20) * np.median(fv[on]) / np.median(fb[on]) * c["burst"] * b
    return v, sus + burst


def dc_block(y):
    a = np.exp(-2 * np.pi * 20.0 / SR)
    return lfilter([(1 + a) / 2, -(1 + a) / 2], [1, -a], y)


def spike_render(ctls, breath=True, chorus=True):
    n = max(c["N"] for c in ctls)
    vs, bs = np.zeros(n), np.zeros(n)
    for c in ctls:
        v, b = spike_voice_breath(c)
        vs[:c["N"]] += v
        bs[:c["N"]] += b
    y = vs + bs if breath else vs
    if chorus and len(ctls) > 1:
        y = sv.chorus(y)
    return dc_block(y)


# ---------------------------------------------------------------- twin's score from the spike's controls ---
def seg_notes(ctl, detune=0.0, vel=100):
    notes = []
    for seg in ctl["segs"]:
        for k, n in enumerate(seg):
            notes.append((n[0], n[1], n[2] + detune / 100.0, vel, "fresh" if k == 0 else "legato"))
    return notes


def vowel_knob_track(ctl, nchunks):
    keys = []
    for seg in ctl["segs"]:
        for n in seg:
            vs = n[3].split(">")
            keys.append((n[0] + 0.06, VOWEL_KNOB[vs[0]]))
            keys.append((max(n[1] - 0.06, n[0] + 0.07), VOWEL_KNOB[vs[-1]]))
    t = np.arange(nchunks) * vt.DT
    out = np.full(nchunks, keys[0][1])
    for (ta, va), (tb, vb) in zip(keys, keys[1:]):
        ia = int(np.searchsorted(t, ta, side="left"))
        ib = int(np.searchsorted(t, tb, side="left"))
        out[ia:] = va
        if ib > ia and va != vb:
            out[ia:ib] = va + (vb - va) * ss((t[ia:ib] - ta) / (tb - ta))
    ia = int(np.searchsorted(t, keys[-1][0], side="left"))
    out[ia:] = keys[-1][1]
    return out


def twin_for_ctl(ctl, body, vib_depth, detune=0.0, secs=None, timing="score", vel=100, swell=True,
                 vel_effort=False, porta=None):
    nchunks = int(math.ceil(round(secs * vt.OUT_SR) / vt.CHUNK) )
    b = sv.BODY.get(body, body) if isinstance(body, str) else body
    notes = seg_notes(ctl, detune=detune, vel=vel)
    knobs = dict(vowel=vowel_knob_track(ctl, nchunks), body=b * 127.0, effort=63.5,
                 vibrato=vib_depth * 127.0 / 63.5, air=0.0, human=64.0)
    return (vt.render(notes, knobs, secs, seed=ctl["seed"], timing=timing, swell=swell,
                      vel_effort=vel_effort, porta=porta), notes, knobs)


def twin_section(ctls, bodies, vib_depths, detunes, seed=None, timing="score", caller_envelope=False,
                 nsecs=None, porta=None):
    n = max(c["N"] for c in ctls)
    secs = (2 * n) / vt.OUT_SR if nsecs is None else nsecs
    y = np.zeros(int(round(secs * vt.OUT_SR)))
    for j, c in enumerate(ctls):
        yj, notes, _kn = twin_for_ctl(c, bodies[j], vib_depths[j], detune=detunes[j], secs=secs, timing=timing,
                                      porta=porta)
        if timing == "causal" and caller_envelope:
            yj = yj * vt.envelope(notes, secs)
        y += yj
    return y.astype(np.float32)


# ---------------------------------------------------------------- record 94's measures ---
def harm_peaks_record(x, f0, F, sr):
    """record 94 §3's single-bin measure (checks.py harm_peaks) for confirming its figures"""
    seg = x[int(0.8 * sr):int(0.8 * sr) + int(1.5 * sr)]
    seg = seg * np.hanning(len(seg))
    S = np.abs(np.fft.rfft(seg, 1 << 17))
    fr = np.fft.rfftfreq(1 << 17, 1 / sr)
    ks = np.arange(1, int(5000 / f0))
    h = np.array([S[np.argmin(np.abs(fr - k * f0))] for k in ks])
    hd = 20 * np.log10(h / h.max() + 1e-12)
    res = []
    for f in F:
        m = (ks * f0 > 0.75 * f) & (ks * f0 < 1.25 * f)
        j = np.argmax(np.where(m, hd, -999))
        res.append((ks[j] * f0, hd[j], int(ks[j])))
    return res


def harm_peaks(x, f0, F, sr):
    """the strongest harmonic near each formant on a held note: the spectral peak around k*f0 (within +-5 cents,
    at least two FFT bins) relative to the strongest harmonic, so independent jitter/wander trajectories do not
    decide the bin (record 94's single-bin measure moves several dB between spike seeds)"""
    seg = x[int(0.8 * sr):int(0.8 * sr) + int(1.5 * sr)]
    seg = seg * np.hanning(len(seg))
    N = 1 << 17
    S = np.abs(np.fft.rfft(seg, N))
    fr = np.fft.rfftfreq(N, 1 / sr)
    ks = np.arange(1, int(5000 / f0))
    h = []
    for k in ks:
        center = k * f0
        tol = max(2.0 * sr / N, center * (2.0 ** (5.0 / 1200.0) - 1.0))
        m = np.abs(fr - center) <= tol
        h.append(float(S[m].max()))
    h = np.array(h)
    hd = 20 * np.log10(h / h.max() + 1e-12)
    res = []
    for f in F:
        m = (ks * f0 > 0.75 * f) & (ks * f0 < 1.25 * f)
        j = np.argmax(np.where(m, hd, -999))
        res.append((ks[j] * f0, hd[j], int(ks[j])))
    return res


def click_ratio(x, sr):
    """record 94's click metric: the largest second difference against its local (23 ms) RMS, over sounding frames"""
    w = max(2, int(round(0.02322 * sr)))
    d = np.diff(x, 2)
    k = np.ones(w) / w
    loc = np.sqrt(np.convolve(d * d, k, mode="same")) + 1e-9
    snd = np.convolve(x * x, k, mode="same")[1:-1] > (1e-4 * np.max(x * x))
    return float(np.max(np.abs(d[snd]) / loc[snd]))


def controls_fixed(*args, **kwargs):
    """voice.controls with the cheap smooth maximum and the random HUMAN gestures neutralized (snoise = 0): the
    held-note harmonic gate compares the core, and independent jitter/wander/formant-wander draws otherwise decide
    which harmonic sits nearest a formant"""
    orig_smax, orig_snoise = sv.smax, sv.snoise
    sv.smax = lambda a, b, p=6.0: 0.5 * (a + b + np.abs(a - b))
    sv.snoise = lambda rng, n, fc: np.zeros(n)
    try:
        return sv.controls(*args, **kwargs)
    finally:
        sv.smax, sv.snoise = orig_smax, orig_snoise


def choir_dets():
    """the choir voices' detunes from make.py's rng (consuming its rate and start-off draws too)"""
    rng = np.random.default_rng(15)
    out = []
    for _ in range(4):
        out.append(rng.uniform(-7, 7))
        rng.uniform(5.0, 6.0)
        rng.uniform(0.0, 0.05)
    return out


# ---------------------------------------------------------------- the curves and ranges ---
def curves():
    print("\n== gesture curves in isolation: twin gesture() against the spike's own expression ==")
    tt = np.arange(-0.1, 1.5, 0.0005)
    # glide
    q, p, q0, gl = 2, 5, 0.9, 0.09
    spike = (q - p) * 100.0 * ss((tt - (q0 - 0.03)) / gl)
    twin = vt.gesture("glide", {"cents": (q - p) * 100.0, "dur": gl}, tt - (q0 - 0.03))
    check("glide (smoothstep, start -30 ms)", np.max(np.abs(twin - spike)) < 0.5,
          f"{np.max(np.abs(twin - spike)):.3g} cents")
    # scoop
    sc, sd, s = 55.0, 0.075, 0.3
    spike = -sc * (1.0 - ss((tt - s) / sd))
    twin = vt.gesture("scoop", {"depth": sc, "dur": sd}, tt - s)
    check("scoop", np.max(np.abs(twin - spike)) < 0.5, f"{np.max(np.abs(twin - spike)):.3g} cents")
    # vibrato delay and fade-in (depth 32 cents)
    dl, fd = 0.33, 0.42
    spike = 32.0 * ss((tt - s - dl) / fd)
    twin = 32.0 * vt.gesture("vibrato", {"delay": dl, "fade": fd}, tt - s)
    check("vibrato delay and fade-in", np.max(np.abs(twin - spike)) < 0.5,
          f"{np.max(np.abs(twin - spike)):.3g} cents")
    # vibrato dip (half-width 0.45 s, centred on the change; the gesture's start is change - 0.45)
    half = 0.45
    u = (tt - q0) / half
    spike = 32.0 * (1.0 - 0.5 * np.where(np.abs(u) < 1.0, 0.5 * (1.0 + np.cos(np.pi * u)), 0.0))
    twin = 32.0 * vt.gesture("vibrato_dip", {"half": half}, tt - (q0 - half))
    check("vibrato dip (0.45 s raised cosine)", np.max(np.abs(twin - spike)) < 0.5,
          f"{np.max(np.abs(twin - spike)):.3g} cents")
    # droop
    rel = 0.18
    spike = -15.0 * ss((tt - (1.0 - 0.05)) / (rel + 0.05))
    twin = vt.gesture("droop", {"depth": 15.0, "dur": rel + 0.05}, tt - (1.0 - 0.05))
    check("droop", np.max(np.abs(twin - spike)) < 0.5, f"{np.max(np.abs(twin - spike)):.3g} cents")
    # swell (dB)
    n0, L = 0.3, 1.5
    spike = 1.5 * ss((tt - n0) / max(L, 0.2))
    twin = vt.gesture("swell", {"depth": 1.5, "rise": max(L, 0.2)}, tt - n0)
    check("swell", np.max(np.abs(twin - spike)) < 0.05, f"{np.max(np.abs(twin - spike)):.3g} dB")
    lead = (vt.GLIDE_LEAD, vt.DROOP_LEAD, vt.DIP_HALF, vt.SWELL_EDGE)
    check("renderer score placements match the spike's (0.03, 0.05, 0.45, 0.05)", lead == (0.03, 0.05, 0.45, 0.05),
          str(lead))


def ranges():
    print("\n== drawn parameters' ranges against the spike's stated ranges ==")
    seeds = range(2048)
    draws = [vt.note_draws(s) for s in seeds]
    sc = np.array([d["sc"] for d in draws])
    sd = np.array([d["sd"] for d in draws])
    dl = np.array([d["vdl"] for d in draws])
    fd = np.array([d["vfd"] for d in draws])
    gl = np.array([vt.glide_draw(s) for s in seeds])
    # the renderer's own range constants, against the spike's stated ranges, and the draws against them
    rows = (("scoop depth (cents)", (30.0, 80.0), vt.SCOOP_DEPTH, sc),
            ("scoop time (s)", (0.05, 0.10), vt.SCOOP_TIME, sd),
            ("glide time (s)", (0.07, 0.11), vt.GLIDE_TIME, gl),
            ("vibrato delay (s)", (0.25, 0.40), vt.VIB_DELAY, dl),
            ("vibrato fade-in (s)", (0.30, 0.50), vt.VIB_FADE, fd))
    for name, stated, span, arr in rows:
        check(f"{name}: renderer's range equals the spike's {stated[0]}..{stated[1]}", span == stated,
              f"renderer {span[0]}..{span[1]}")
        lo, hi = span
        ok = arr.min() >= lo - 1e-6 and arr.max() <= hi + 1e-6 and (arr.max() - arr.min()) > 0.85 * (hi - lo)
        check(f"{name}: drawn in {lo}..{hi}", ok, f"drawn {arr.min():.3f}..{arr.max():.3f}")
    rms_u = math.sqrt(1.0 / 3.0)

    def noise_rms(K, scale):
        return scale * rms_u * math.sqrt(K / (2.0 - K))

    # the renderer's own gains and filter coefficients: the drift, jitter, wander, shimmer and formant numbers
    # the C and the twin actually run
    checks = [("vibrato rate drift (rms, 5.5 Hz +-5 %)", noise_rms(vt.K_DRIFT, vt.G_VIB_RATE), 0.05),
              ("vibrato depth drift (rms, +-15 %)", noise_rms(vt.K_DRIFT, vt.G_VIB_DEPTH), 0.15),
              ("jitter (cents rms, 4)", noise_rms(vt.K_JIT, vt.G_JITTER), 4.0),
              ("pitch wander (cents rms, 5)", noise_rms(vt.K_WAN, vt.G_WANDER), 5.0),
              ("shimmer (linear rms, 0.35 dB)", noise_rms(vt.K_SHIM, vt.G_SHIMMER), 10 ** (0.35 / 20) - 1.0),
              ("formant wander (log2 rms, 1.2 %)", noise_rms(vt.K_FWAN, vt.G_FWANDER), math.log2(1.012))]
    for name, got, want in checks:
        check(name, abs(got / want - 1.0) < 0.03, f"{got:.4f} vs {want:.4f}")


# ---------------------------------------------------------------- renders: record 94 §3's measures ---
def held_measures():
    print("\n== held notes, no vibrato, mid BODY: strongest harmonic near each formant (table -> found, dB) ==")
    cases = ((45, "a"), (45, "i"), (45, "u"), (57, "a"), (57, "e"), (57, "o"))
    # (a) confirmation of record 94 §3: the original spike (p = 6 soft maximum) with its single-bin measure
    print(" record 94 §3 confirmation (original spike, p = 6 soft maximum, checks.py's single-bin measure):")
    orig_rows = []
    for f0m, v in cases:
        ctl = sv.controls([(3.0, f0m, v, False)], 60, "mid", seed=5, vib_depth=0.0)
        mid = int(1.5 * SR)
        Ft = ctl["F"][:, mid]
        f0s = ctl["f0"][int(0.8 * SR):int(2.3 * SR)].mean()
        vo, _, _ = spike_sf.render(ctl)
        pks = harm_peaks_record(vo, f0s, Ft, SR)
        orig_rows.append((v, f0m, pks))
        st = "  ".join(f"F{i + 1} k{a[2]} {a[1]:5.1f}" for i, a in enumerate(pks))
        print(f"   {v} {f0m}: {st}")
    f2o = [r[2][1][1] for r in orig_rows]
    f3o = [r[2][2][1] for r in orig_rows]
    print(f"   F2 {min(f2o):.1f}..{max(f2o):.1f} dB, F3 {min(f3o):.1f}..{max(f3o):.1f} dB under the strongest")
    # (b) the gate: the twin against the spike core with the same cheap-max F1 rule, random HUMAN gestures
    # neutralized on both sides (so the independent jitter/wander/formant-wander trajectories do not decide the
    # harmonic), and the spectral peak +-5 cents at each k*f0
    print("\n twin against the spike core with the same cheap-max F1 rule, HUMAN's random gestures neutralized on "
          "both sides (peak +-5 cents; 1 dB gate):")
    same_harm = 18
    f23_diffs = []
    ranges_f2, ranges_f3 = [], []
    for f0m, v in cases:
        ctl = controls_fixed([(3.0, f0m, v, False)], 60, "mid", seed=5, vib_depth=0.0)
        mid = int(1.5 * SR)
        Ft = ctl["F"][:, mid]
        f0s = ctl["f0"][int(0.8 * SR):int(2.3 * SR)].mean()
        vo, _, _ = spike_sf.render(ctl)
        pks = harm_peaks(vo, f0s, Ft, SR)
        secs = ctl["N"] / SR
        kn = dict(vowel=VOWEL_KNOB[v], body=63.5, effort=63.5, vibrato=0.0, air=0.0, human=0.0)
        y = vt.render([(0.30, 3.30, f0m, 100, "fresh")], kn, secs, seed=5, timing="score",
                      swell=True, vel_effort=False)
        tr = vt.chunk_trace([(0.30, 3.30, f0m, 100, "fresh")], kn, secs, seed=5, timing="score",
                            swell=True, vel_effort=False)
        sel = (tr["t"] >= 0.8) & (tr["t"] < 2.3)
        f0t = float(np.mean(tr["f0"][sel]))
        Ftt = np.array([float(np.mean(tr[k][sel])) for k in ("F1", "F2", "F3")])
        pkt = harm_peaks(y, f0t, Ftt, vt.OUT_SR)
        same_k = all(a[2] == b[2] for a, b in zip(pks, pkt))
        same_harm -= sum(1 for a, b in zip(pks, pkt) if a[2] != b[2])
        ds = [0.0 if a[2] != b[2] else b[1] - a[1] for a, b in zip(pks, pkt)]
        f23_diffs.extend(ds[1:])
        ranges_f2.append((pks[1][1], pkt[1][1]))
        ranges_f3.append((pks[2][1], pkt[2][1]))
        st = "  ".join(f"F{i + 1} k{a[2]}/{b[2]} {a[1]:5.1f}/{b[1]:5.1f}" for i, (a, b) in enumerate(zip(pks, pkt)))
        print(f"   {v} f0 {f0s:5.1f} spike/twin {st}")
        if not same_k:
            check(f"same harmonic {v} at {f0m}", False)
    check("formant placement: same harmonic in all 18 cases", same_harm == 18, f"{same_harm}/18")
    worst = max(abs(d) for d in f23_diffs)
    check("F2 and F3 under the strongest harmonic within 1 dB", worst <= 1.0, f"worst {worst:.2f} dB")
    f2s = [b for _a, b in ranges_f2]
    f3s = [b for _a, b in ranges_f3]
    print(f"   same-rule spike F2 {min(a for a,_ in ranges_f2):.1f}..{max(a for a,_ in ranges_f2):.1f} dB, "
          f"F3 {min(a for a,_ in ranges_f3):.1f}..{max(a for a,_ in ranges_f3):.1f} dB")
    print(f"   twin            F2 {min(f2s):.1f}..{max(f2s):.1f} dB, F3 {min(f3s):.1f}..{max(f3s):.1f} dB")


def section_measures(mats):
    print("\n== sections in score timing: twin against spike ==")
    # record 94 §3's spike figures, its own render path (breath on, choir chorus), at 22,050 Hz
    print(" record 94 §3 confirmation (original spike, breath on, choir chorus, 22,050 Hz):")
    for sec, ctls in mats.items():
        y = spike_render(ctls, breath=True, chorus=True)
        print(f"   {sec:8s} click {click_ratio(y, SR):5.2f}")
    # the twin's score renders (voice only, AIR 0) and the spike's voice-only renders for like-for-like
    spikes = {}
    twins = {}
    bodies = {"mid": ["mid"], "male": ["male"], "female": ["female"], "soprano": ["female"],
              "choir": [b for _n, b in CHOIR]}
    vibs = {"mid": [32.0], "male": [32.0], "female": [32.0], "soprano": [32.0], "choir": [22.0] * 4}
    dets = {"choir": choir_dets()}
    for sec, ctls in mats.items():
        spikes[sec] = spike_render(ctls, breath=False, chorus=False)
        n = max(c["N"] for c in ctls)
        secs = (2 * n) / vt.OUT_SR
        twins[sec] = twin_section(ctls, bodies[sec], vibs[sec], dets.get(sec, [0.0] * len(ctls)),
                                  timing="score", nsecs=secs)
    print("\n click ratios at 44,100 Hz (23 ms window; twin and spike voice-only, both AIR off):")
    for sec in mats:
        up = resample_poly(spikes[sec], 2, 1)
        cr_s = click_ratio(up, vt.OUT_SR)
        cr_t = click_ratio(twins[sec], vt.OUT_SR)
        print(f"   {sec:8s} spike {cr_s:5.2f}  twin {cr_t:5.2f}")
        check(f"click ratio {sec}: twin within the spike's 3.5..5.7 (upper bound 5.7)", cr_t <= 5.7,
              f"{cr_t:.2f}")
    # soprano per-note level spread (the gate; per-note values printed as diagnostics)
    ctl = mats["soprano"][0]
    notes = [n for seg in ctl["segs"] for n in seg]

    def note_levels(y, sr):
        lv = []
        for n in notes:
            s = y[int((n[0] + 0.1) * sr):int((n[1] - 0.05) * sr)]
            lv.append(10 * np.log10(np.mean(s ** 2) + 1e-20))
        lv = np.array(lv) - max(lv)
        return lv

    ys = resample_poly(spikes["soprano"], 2, 1)
    yt = twins["soprano"]
    ls = note_levels(ys, vt.OUT_SR)
    lt = note_levels(yt, vt.OUT_SR)
    spread_s, spread_t = -ls.min(), -lt.min()
    print("\n soprano per-note levels (dB re loudest; diagnostics):")
    print("  spike " + " ".join(f"{n[2]}:{l:5.1f}" for n, l in zip(notes, ls)) + f"  spread {spread_s:.2f}")
    print("  twin  " + " ".join(f"{n[2]}:{l:5.1f}" for n, l in zip(notes, lt)) + f"  spread {spread_t:.2f}")
    check("soprano per-note level spread within 1 dB", abs(spread_s - spread_t) <= 1.0,
          f"{spread_t:.2f} vs {spread_s:.2f}")
    return spikes, twins


# ---------------------------------------------------------------- the round page ---
def write_page(mats, spikes, twins):
    bodies = {"mid": ["mid"], "soprano": ["female"], "choir": [b for _n, b in CHOIR]}
    vibs = {"mid": [32.0], "soprano": [32.0], "choir": [22.0] * 4}
    dets = {"choir": choir_dets()}
    rows = []
    for sec in ("mid", "soprano", "choir"):
        ctls = mats[sec]
        n = max(c["N"] for c in ctls)
        secs = (2 * n) / vt.OUT_SR
        spike_up = np.asarray(resample_poly(spikes[sec], 2, 1), dtype=float)
        score = np.asarray(twins[sec], dtype=float)
        causal = np.asarray(twin_section(ctls, bodies[sec], vibs[sec], dets.get(sec, [0.0] * len(ctls)),
                                         timing="causal", caller_envelope=True, nsecs=secs,
                                         porta="drawn"), dtype=float)
        label = sec + (" (dry)" if sec == "choir" else "")
        for la, lb, a, b in (("twin, score timing", "spike, source-filter", score, spike_up),
                             ("twin, causal timing", "twin, score timing", causal, score)):
            x, y, g = rp.pair(a, b)
            r = {"section": label, "question": "Different? Keep?", "A": la, "B": lb, "a": x, "b": y,
                 "gain": g}
            rp.check_row(r, x, y, f"{sec} {la} / {lb}")
            rows.append(r)
    rp.page({"out": OUT, "store": "ppl-draft:vox-parity:v1",
             "eyebrow": "RESON-8 · VOX · 2026-12-20",
             "title": "VOX: the float twin against the spike",
             "lede": "The twin's score timing against the spike, and the causal timing against the score timing. "
                     "Is there a difference, and which would you keep (none, A, B, both)?",
             "rows": rows, "rng": "vox-parity"})
    print(f" page: {OUT / 'index.html'} ({len(rows)} rows plus a control)")


def main():
    curves()
    ranges()
    held_measures()
    mats = materials()
    spikes, twins = section_measures(mats)
    write_page(mats, spikes, twins)
    if bad:
        print("\nFAILED: " + "; ".join(bad))
        return 1
    print("\nparity: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
