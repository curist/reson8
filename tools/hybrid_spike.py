# SPDX-License-Identifier: MPL-2.0
"""The hybrid engine's spike (docs/superpowers/specs/2026-11-12-hybrid-engine-design.md §9a), round 9: one recorded
root, its notes rendered through the FM-1's sample path (22050 Hz, pre-emphasis, int16, IMA ADPCM, linear
interpolation), against the real key's own recording through the same path. Each hybrid is the root's first ATTACK_MS,
then a computed tail taking over by an equal-gain crossfade of L source samples (PERIODS periods if longer: the attack
grows to fit it, 60 ms before it) ending at the attack's end:

  stretched  the root transposed, its whole decay with it (the hybrid's attack path: dsp/hybrid.c hyb_seg reads
             the one recorded root through dsp/sample.c smp_one, IMA ADPCM, linear interpolation)
  plain      up to RICH_K partials down to RICH_DB under the strongest, one frequency each, each under a piecewise
             decay through its level at the join and in three windows (the first stage its own rate, later stages a
             median of three neighbours, the middle one no slower than a stronger partial below it), no noise
  beat       plain, the N_BEAT strongest partials' level swinging at their measured beating rate and depth (no pitch
             change); round 8: the STRONG_OWN strongest keep their own decay rates
  tuned      round 9: beat, each partial at its measured peak where that is clearly the partial (PK_DB, PK_CENTS), the
             rest on a law refitted through those peaks unweighted: the level-weighted fit ran 9-35 cents flat of C5's
             5th to 10th partials (round 8 heard "slightly overtone high pitch")
  tuned4     tuned, with a fourth level window (WINS4), so the tail follows a decay that slows (withdrawn: worse below C5)
  fixed      round 12: tuned, the beating at its measured rate, not time-scaled with the key (scaled, a C5 root's 4-6 Hz
             beating played 5.4-8.5 Hz at F#5, a vibrato's rate; the real F#5 beats at 3.2-5.6 Hz)

Every tail's envelope (and, but in fixed, its beating) is time-scaled by the transposition, as stretching does. Rounds 1-3 also tried per-partial decay
fits through the unison's beating (a lone overtone left ringing), detuned pairs (pitch waving), a 300 ms join (no
better), a short loop of the attack's end (it flutters at the loop's rate), a plain modal tail (too clean) and a
level swing at the beating rate (inaudible) and a noise bed under the partials, either from the join's leftover
or matched to the real sustain's floor (heard as noise, disliked): see the design doc.

usage: hybrid_spike.py OUTDIR ROOT.wav:MIDI [TARGET.wav:MIDI ...]   (a target's semitones from the root's MIDI)
Writes OUTDIR/<note>-{real,stretched,plain,beat,tuned,tuned4,fixed}.wav and OUTDIR/report.json. Python + numpy only."""
import json
import math
import pathlib
import sys
import wave

import numpy as np

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import sampleio  # noqa: E402

SR = 22050                      # the attack's and the tail's rate
OUT = 44100                     # the voice's
ATTACK_MS = 80                  # the attack's length (source time): round 6 tried 150 and 250, no consistent gain
W_E, W_A, W_B = (0.1, 0.3), (0.3, 1.0), (1.5, 2.5)   # the level windows (s): early, after the prompt sound, late
WINS4 = [(0.1, 0.3), (0.3, 0.7), (0.7, 1.4), (1.5, 2.5)]   # round 9: one more, so the tail follows a decay that slows
                                                       # (one straight stage from 0.5 to 1.9 s left C5's upper partials
                                                       # 2-5 dB loud between)
PK_DB, PK_CENTS = 45.0, 60.0    # tuned: a peak within this of the strongest and this near the law is the partial's;
                                # the rest on the law refitted through those (unweighted: the upper partials count)
CAP = 1.5                       # a partial's amplitude at the join: at most this times its measured level
WEAK_DB = 30.0                  # partials this far under the strongest at the join are dropped
L = 441                         # the crossfade, source samples (20 ms) at least: it ends at the attack's end
PERIODS = 2.5                   # and at least this many periods of the root (a bass note's partials lie close)
K = 16                          # phasor slots
RICH_DB, RICH_K = 60.0, 24      # the rich tail's: partials down to this under the strongest, this many at most
BED_HZ = 3000.0                 # the bed decays as a partial here would
STRONG_OWN = 4                  # the strongest partials that keep their own decay rates in every stage
N_BEAT, BEAT_MAX = 6, 0.6       # the beating: on this many strongest partials, an AM index at most this
FMAX = 10000.0                  # partials kept below this
HOLD, REL_T60, TAIL = 3.0, 0.4, 0.6   # note held, release T60 (the same for every version), seconds after the off
NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]


def note_name(m):
    return f"{NAMES[m % 12]}{m // 12 - 1}"


def load(path, secs=8.0):
    """the device path: the file's onset on, resampled to SR, pre-emphasis, int16 at peak 30000, IMA ADPCM, decoded"""
    rate, x, _ = sampleio.read_any_wav(pathlib.Path(path))
    x = np.asarray(x, dtype=np.float64)
    i0 = max(0, int(np.argmax(np.abs(x) > 0.01 * np.abs(x).max())) - int(0.002 * rate))
    x = x[i0:i0 + int(secs * rate)]
    y = sampleio.to_int16(sampleio.emphasis(sampleio.resample(x.tolist(), rate, SR)))
    adp, _ = sampleio.ima_encode(y)
    return np.asarray(sampleio.ima_decode(adp, len(y)), dtype=np.float64) / 32768.0


def play(y, inc, n):
    """the attack's read on the device (dsp/hybrid.c hyb_seg, through sample.c's smp_one): n output samples stepping
    inc source samples, linear"""
    p = np.arange(n) * inc
    return np.interp(p, np.arange(len(y)), y, right=0.0)


def spectrum(y, t0, t1, pad=1 << 18):
    seg = y[int(t0 * SR):int(t1 * SR)]
    s = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), pad))
    return np.fft.rfftfreq(pad, 1.0 / SR), s


def fit_partials(y, midi):
    """f0, B and each partial's frequency (Hz) from peaks in 0.1..0.6 s, the law refitted as partials are added"""
    f, s = spectrum(y, 0.1, 0.6)
    db = 20 * np.log10(s + 1e-12)
    top = db.max()
    f0, b = 440.0 * 2 ** ((midi - 69) / 12), 0.0
    found = []
    n = 1
    while True:
        guess = n * f0 * math.sqrt(1 + b * n * n)
        if guess >= FMAX:
            break
        m = (f > guess * (1 - 0.02)) & (f < guess * (1 + 0.02))
        if m.any():
            k = int(np.argmax(np.where(m, db, -1e9)))
            if db[k] > top - 70 and 0 < k < len(db) - 1:
                a, c, e = db[k - 1], db[k], db[k + 1]
                d = 0.5 * (a - e) / (a - 2 * c + e) if (a - 2 * c + e) else 0.0
                found.append((n, (k + d) * (f[1] - f[0]), c))
                if len(found) >= 3:    # refit (f_n / n)^2 = f0^2 + f0^2 B n^2
                    nn = np.array([p[0] for p in found], float)
                    yy = np.array([(p[1] / p[0]) ** 2 for p in found])
                    w = np.array([10 ** (p[2] / 20) for p in found])
                    A = np.vstack([np.ones_like(nn), nn ** 2]).T * w[:, None]
                    sol = np.linalg.lstsq(A, yy * w, rcond=None)[0]
                    if sol[0] > 0:
                        f0, b = math.sqrt(sol[0]), max(sol[1] / sol[0], 0.0)
        n += 1
    return f0, b, found


def envelope(y, hz, f0, cplx=False):
    """a partial's level (dB) every 10 ms: heterodyned, smoothed over 4 periods of f0 (nulls on the neighbours);
    cplx: the complex envelope itself (2 z e^{i om t} is the partial)"""
    t = np.arange(len(y))
    z = y * np.exp(-2j * np.pi * hz / SR * t)
    m = max(8, int(round(4 * SR / f0)))
    zz = np.convolve(z, np.ones(m) / m, mode="same")
    hop = SR // 100
    if cplx:
        return np.arange(0, len(y), hop) / SR, 2 * zz[::hop]
    return np.arange(0, len(y), hop) / SR, 20 * np.log10(2 * np.abs(zz[::hop]) + 1e-12)


def rms_between(t, z, t0, t1):
    k = (t >= t0) & (t < t1)
    return float(np.sqrt(np.mean(np.abs(z[k]) ** 2))) if k.any() else 0.0


def centre(t, z, t0, t1):
    """the window's energy-weighted time: where an exponential's level equals its RMS over the window (the middle for a
    level that holds or beats; earlier for a fast decay, where the middle would sit under the average)"""
    k = (t >= t0) & (t < t1)
    e = np.abs(z[k]) ** 2
    return float(np.sum(t[k] * e) / np.sum(e)) if e.sum() > 0 else (t0 + t1) / 2


def stages(lv_j, tj, lvs, mids=None):
    """the decay rates between the join's level (at tj) and the three window levels (W_E, W_A, W_B, at mids: their
    energy-weighted times, else their middles): a piecewise exponential through the measured levels, the last rate
    held on. A window whose time the join has passed (a long attack) is skipped: its stage has no length and rate 0"""
    mids = mids or [sum(w) / 2 for w in (W_E, W_A, W_B)][:len(lvs)]
    pts = [(tj, lv_j)]
    for mid, v in zip(mids, lvs):
        pts.append((mid, v) if mid > pts[-1][0] + 0.02 else pts[-1])
    return [math.log(max(a[1], 1e-12) / max(b[1], 1e-12)) / (b[0] - a[0]) if b[0] > a[0] else 0.0
            for a, b in zip(pts, pts[1:])]


def piecewise(t, sig, tj, mids=None):
    """the level (1 at the join) at times t after it, the rates sig changing at the windows' times (mids, else middles)"""
    mids = mids or [sum(w) / 2 for w in (W_E, W_A, W_B)]
    edges = [max(m - tj, 0.0) for m in mids[:-1]]
    e = np.zeros_like(t)
    lo = 0.0
    for k, sg in enumerate(sig):
        hi = edges[k] if k < len(edges) else np.inf
        e += sg * (np.clip(t, lo, hi) - lo)
        lo = hi
    return np.exp(-e)


def beat(t, d):
    """a partial's beating: the strongest modulation of its level (dB) about a 250 ms smoothed line, 0.3..6 Hz, over
    0.1..3 s -> (rate Hz, swing as an amplitude-modulation index); (0, 0) under 1.5 dB of swing"""
    p = 10 ** (d / 10)
    sm = 10 * np.log10(np.convolve(p, np.ones(25) / 25, mode="same") + 1e-24)
    k = (t >= 0.1) & (t <= 3.0)
    r = (d - sm)[k]
    r = r - r.mean()
    if len(r) < 64 or r.std() < 1.5:
        return 0.0, 0.0
    spec = np.abs(np.fft.rfft(r * np.hanning(len(r)), 4096))
    fr = np.fft.rfftfreq(4096, 0.01)
    band = (fr >= 0.3) & (fr <= 6.0)
    # a sinusoidal swing of index m reads as about 8.686 m / sqrt(2) dB RMS
    return float(fr[band][np.argmax(spec[band])]), float(min(r.std() * math.sqrt(2) / 8.686, BEAT_MAX))


def analyse(y, midi, attack_ms, weak_db=WEAK_DB, k=K, own=False, late_free=False, order_rule=True, strong_own=0,
            peak=False, wins=None, tuned=False, lmin=None):
    """the modal tail's parameters at the root (round 3: no fit through the beating): each partial's level averaged in
    three windows; the decay rates between its level at the join and those, then for each stage a straight line in
    frequency through all partials (weighted by level), so no partial decays apart from its neighbours; one frequency a partial (no detuned pairs). The amplitudes
    and phases at the join by least squares over the crossfade window, each capped at CAP times its measured level
    there; partials weak_db under the strongest dropped, k at most (own: by the larger of the join's level and the first
    window's average, the first stage running from the join's level to that average, a rise if need be). own: each partial keeps its own window rates instead
    of the line: the first stage (the join to its first window) its own, as it only carries the level to that anchor;
    the later ones a median of three neighbours (by frequency), and none slower than a stronger partial below it
    (late_free: in the middle stage only; the late rate stays the median's; order_rule False: never). The strong_own
    strongest keep their own rates in every stage (their window levels are reliable; the median slowed them). For the bed: what the partials leave in the window;
    for the breath: the beating's rate of the N_BEAT strongest (the modulation of the level about its smoothed line)"""
    f0, B, found = fit_partials(y, midi)
    wins = wins or [W_E, W_A, W_B]
    span = len(y) / SR
    if span < wins[-1][1]:                    # a recording shorter than the late window scales all three to its own
        scale = span / wins[-1][1]            # length: the windows assume a piano's multi-second decay, and a plucked
        wins = [(a * scale, b * scale) for a, b in wins]   # string's is over inside about 1.5 s (a guitar's top:
                                              # 1.3 s; round 11's C6 crashed on an empty window). The piano's all run
                                              # 4 s or more, so this never moves the builtin's bytes.
    if tuned:                                 # the peaks that are clearly the partial's, the rest on a law through them
        top = max(d for _, _, d in found)
        law0 = lambda n: n * f0 * math.sqrt(1 + B * n * n)
        good = [(n, pk) for n, pk, d in found if d >= top - PK_DB and abs(1200 * math.log2(pk / law0(n))) <= PK_CENTS]
        nn = np.array([n for n, _ in good], float)
        sol = np.linalg.lstsq(np.vstack([np.ones_like(nn), nn ** 2]).T,
                              np.array([(pk / n) ** 2 for n, pk in good]), rcond=None)[0]
        f1, B1 = math.sqrt(sol[0]), max(sol[1] / sol[0], 0.0)
        gd = dict(good)
        found = [(n, gd.get(n, n * f1 * math.sqrt(1 + B1 * n * n)), d) for n, _, d in found]
        peak = True
    lw = max(L if lmin is None else lmin, int(round(PERIODS * SR / f0)))   # the crossfade: at least PERIODS periods
                                                     # (the partials apart in it) and at least lmin samples (the set's,
                                                     # tools/instruments.py: the piano's 20 ms, a plucked set's 10)
    attack_ms = max(attack_ms, 1000.0 * (lw + int(0.06 * SR)) / SR)   # the attack: the window and 60 ms before it
    tx = int(attack_ms * SR / 1000) - lw
    parts = []
    for n, pk, _ in found:
        hz = pk if peak else n * f0 * math.sqrt(1 + B * n * n)   # (peak, round 9: the law missed C5's upper partials
                                                                  # by up to 110 Hz)
        t, z = envelope(y, hz, f0, cplx=True)
        lv = [rms_between(t, z, *w) for w in wins]
        mids = [centre(t, z, *w) for w in wins] if own else None
        parts.append({"n": n, "hz": hz, "lv": lv, "mids": mids, "model": abs(z[int(round((tx + lw / 2) / SR * 100))]),
                      "beat": beat(t, 20 * np.log10(np.abs(z) + 1e-12))})
    w = y[tx:tx + lw]
    m = np.arange(lw)
    cols = []
    for p in parts:
        om = 2 * np.pi * p["hz"] / SR
        cols += [np.cos(om * m), -np.sin(om * m)]
    sol = np.linalg.lstsq(np.vstack(cols).T, w, rcond=None)[0]
    for i, p in enumerate(parts):
        c = complex(sol[2 * i], sol[2 * i + 1])
        cap = CAP * p["model"]
        p["c"] = c if abs(c) <= cap else c / abs(c) * cap
    strength = lambda p: max(abs(p["c"]), p["lv"][0]) if own else abs(p["c"])   # (own: a partial caught in a beating
    top = max(strength(p) for p in parts)                                    # notch at the join still counts)
    keep = sorted([p for p in parts if strength(p) >= top * 10 ** (-weak_db / 20)], key=lambda p: -strength(p))[:k]
    for p in keep:
        if abs(p["c"]) < 1e-9:
            p["c"] = 1e-9
    tj = (tx + lw / 2) / SR
    F = np.array([p["hz"] for p in keep])
    Wt = np.array([p["lv"][1] for p in keep])
    E = np.array([stages(abs(p["c"]) if own else p["model"], tj, p["lv"], p["mids"]) for p in keep])

    def law(col):                             # sigma = a + b f, level-weighted, b >= 0, a >= 0.02
        A = np.vstack([np.ones_like(F), F]).T * Wt[:, None]
        a, b = np.linalg.lstsq(A, E[:, col] * Wt, rcond=None)[0]
        if b < 0:
            a, b = float(np.sum(E[:, col] * Wt) / np.sum(Wt)), 0.0
        return max(float(a), 0.02), float(b)
    laws = [law(k) for k in range(len(wins))]
    order = sorted(range(len(keep)), key=lambda i: keep[i]["hz"])
    for i in range(len(keep)):
        if not own:
            keep[i]["sig"] = [a + b * keep[i]["hz"] for a, b in laws]
            continue
        pos = order.index(i)
        nb = [order[j] for j in range(max(0, pos - 1), min(len(order), pos + 2))]
        mine = i < strong_own                 # (keep is strongest first: these keep their own rates throughout)
        keep[i]["sig"] = [float(E[i][0]) if st == 0 else
                          max(float(E[i][st] if mine else np.median([E[j][st] for j in nb])), 0.02)
                          for st in range(len(wins))]         # (the first stage only carries the level to its anchor: its own,
                                                      # a rise too when the join caught it in a beating notch)
    if own and order_rule:
        for i in order:                       # none slower than a stronger partial below it (the strong_own exempt)
            if i < strong_own:
                continue
            for j in order:
                if keep[j]["hz"] < keep[i]["hz"] and abs(keep[j]["c"]) > abs(keep[i]["c"]):
                    keep[i]["sig"] = [max(a, b) if (st == 1 or (st == len(wins) - 1 and not late_free)) else a
                                      for st, (a, b) in enumerate(zip(keep[i]["sig"], keep[j]["sig"]))]
    fitk = np.zeros(lw)
    for p in keep:
        fitk += np.real(p["c"] * np.exp(2j * np.pi * p["hz"] / SR * m))
    resid = 10 * math.log10(max(np.sum((w - fitk) ** 2), 1e-20) / max(np.sum(w ** 2), 1e-20))
    return {"f0": f0, "B": B, "tx": tx, "lw": lw, "attack_ms": attack_ms, "tj": tj, "resid_db": resid, "keep": keep, "nfound": len(found), "laws": laws,
            "rwin": w - fitk, "floor": floor(y, f0, [n * f0 * math.sqrt(1 + B * n * n) for n, _, _ in found],
                                            wins)}


def floor(y, f0, partials, wins=None):
    """the sustain's floor between the partials: in each level window the spectrum with every partial's band (+-f0/4)
    taken out and bridged; its level (RMS) in each window, and its shape (1/3-octave smoothed) in the second"""
    wins = wins or (W_E, W_A, W_B)                # (analyse's: scaled to a recording shorter than the late window)
    out = {"lv": []}
    for i, w in enumerate(wins):
        seg = y[int(w[0] * SR):int(w[1] * SR)]
        X = np.abs(np.fft.rfft(seg * np.hanning(len(seg)))) ** 2
        fr = np.fft.rfftfreq(len(seg), 1.0 / SR)
        hole = np.zeros(len(fr), bool)
        for hz in partials + [0.0]:
            hole |= np.abs(fr - hz) < f0 / 4
        P = np.interp(fr, fr[~hole], X[~hole])
        out["lv"].append(float(np.sqrt(np.sum(P) / np.sum(X))) * float(np.sqrt(np.mean(seg ** 2))))
        if i == 1:
            lg = np.log2(np.maximum(fr, 20.0))
            out["shape"] = (fr, np.array([np.sqrt(np.mean(P[np.abs(lg - g) < 1 / 6])) for g in lg]))
    return out


def modal_tail(an, rho, n22, breath=False, n_beat=N_BEAT, beat_rho=True):
    """the modal tail at SR for a note rho times the root, from the join (source tx) on: each partial one phasor under a
    piecewise decay (the laws at the root's partial), the whole envelope time-scaled by rho as stretching scales it.
    breath: the N_BEAT strongest partials' level swings at their measured beating rate (times rho, unless not beat_rho)
    and depth, starting at the swing's middle at the join; the pitch stays"""
    jx = an["tx"] / rho
    j = np.arange(n22) - jx
    out = np.zeros(n22)
    on = j >= 0
    tt = j[on] / SR
    for i, p in enumerate(an["keep"]):
        hz = p["hz"] * rho
        if hz >= FMAX:
            continue
        env = piecewise(tt * rho, p["sig"], an["tj"], p["mids"])      # (the breakpoints move with the key, as stretching moves them)
        if breath and i < n_beat and p["beat"][0]:
            env = env * (1 + p["beat"][1] * np.sin(2 * np.pi * p["beat"][0] * (rho if beat_rho else 1.0) * tt))
        out[on] += np.real(p["c"] * np.exp(2j * np.pi * hz / SR * j[on])) * env
    return out


def bed(an, rho, n22):
    """the residual's bed at SR: noise shaped to the spectrum of what the partials leave in the join's window (1/3-octave
    smoothed, moved up by rho), at its level there, decaying by the laws at BED_HZ; from the join on"""
    r = an["rwin"] * np.hanning(len(an["rwin"]))
    R = np.abs(np.fft.rfft(r, 4096))
    fr = np.fft.rfftfreq(4096, 1.0 / SR)
    lg = np.log2(np.maximum(fr, 20.0))
    sm = np.array([np.sqrt(np.mean(R[np.abs(lg - g) < 1 / 6] ** 2)) for g in lg])
    rng = np.random.default_rng(7)
    N = np.fft.rfft(rng.standard_normal(n22))
    f = np.fft.rfftfreq(n22, 1.0 / SR)
    shaped = np.fft.irfft(N * np.interp(f / rho, fr, sm, right=0.0), n22)
    jx = an["tx"] / rho
    j = np.arange(n22) - jx
    on = j >= 0
    shaped *= np.sqrt(np.mean(an["rwin"] ** 2)) / (np.sqrt(np.mean(shaped ** 2)) + 1e-12)
    sig = [a + b * BED_HZ for a, b in an["laws"]]
    out = np.zeros(n22)
    out[on] = shaped[on] * piecewise(j[on] / SR * rho, sig, an["tj"])
    return out


def floor_bed(an, rho, n22):
    """the floor's bed at SR: noise in the floor's shape (moved up by rho), at its measured level in each window, its
    level piecewise through them (flat from the join to W_E), time-scaled by rho; from the join on"""
    fr, sm = an["floor"]["shape"]
    rng = np.random.default_rng(11)
    N = np.fft.rfft(rng.standard_normal(n22))
    f = np.fft.rfftfreq(n22, 1.0 / SR)
    x = np.fft.irfft(N * np.interp(f / rho, fr, sm, right=0.0), n22)
    x /= np.sqrt(np.mean(x ** 2)) + 1e-12
    lv = an["floor"]["lv"]
    sig = stages(lv[0], an["tj"], lv)
    sig[0] = 0.0                              # (flat from the join to W_E's middle: the window is what was measured)
    j = np.arange(n22) - an["tx"] / rho
    on = j >= 0
    out = np.zeros(n22)
    out[on] = x[on] * lv[0] * piecewise(j[on] / SR * rho, sig, an["tj"])
    return out


def render(root, an, rho, n_beat=N_BEAT, beat_rho=True, hold=HOLD):
    """the stretched sampler, the tuned tail (plain) and the same with its measured beating (beat: on the n_beat
    strongest); a note held hold seconds"""
    n = int((hold + TAIL) * OUT)
    n22 = n // 2 + 2
    inc = rho * SR / OUT
    t = np.arange(n) / OUT
    rel = np.where(t > hold, np.exp(-6.91 * (t - hold) / REL_T60), 1.0)
    up = lambda x: np.interp(np.arange(n) / 2.0, np.arange(n22), x)
    att = play(root[:an["tx"] + an["lw"]], inc, n)
    ox, oe = an["tx"] / inc, (an["tx"] + an["lw"]) / inc
    g = np.clip((np.arange(n) - ox) / (oe - ox), 0.0, 1.0)
    out = {"stretched": play(root, inc, n),
           "plain": att * (1 - g) + up(modal_tail(an, rho, n22)) * g,
           "beat": att * (1 - g) + up(modal_tail(an, rho, n22, breath=True, n_beat=n_beat, beat_rho=beat_rho)) * g}
    return {k: v * rel for k, v in out.items()}, rel


def write(path, x, gain):
    v = np.clip(np.round(x * gain * 32767), -32768, 32767).astype("<i2")
    fade = min(len(v), int(0.01 * OUT))
    v[-fade:] = (v[-fade:] * np.linspace(1, 0, fade)).astype("<i2")
    with wave.open(str(path), "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(OUT)
        f.writeframes(v.tobytes())


def main(argv):
    out = pathlib.Path(argv[1])
    out.mkdir(parents=True, exist_ok=True)
    rpath, rmidi = argv[2].rsplit(":", 1)
    rmidi = int(rmidi)
    root = load(rpath)
    an = analyse(root, rmidi, ATTACK_MS, RICH_DB, RICH_K, own=True, late_free=True, strong_own=STRONG_OWN)
    kw = dict(own=True, late_free=True, strong_own=STRONG_OWN, tuned=True)
    tuned = analyse(root, rmidi, ATTACK_MS, RICH_DB, RICH_K, **kw)                 # round 9: the partials retuned
    tuned4 = analyse(root, rmidi, ATTACK_MS, RICH_DB, RICH_K, wins=WINS4, **kw)    # and a fourth level window
    n = int((HOLD + TAIL) * OUT)
    report = {"root": note_name(rmidi), "f0": an["f0"], "B": an["B"], "partials_found": an["nfound"],
              "kept": len(an["keep"]), "join_residual_db": an["resid_db"], "attack_ms": an["attack_ms"],
              "crossfade_ms": 1000.0 * an["lw"] / SR,
              "beats": [{"n": p["n"], "hz": round(p["beat"][0], 2), "index": round(p["beat"][1], 3)}
                        for p in an["keep"][:N_BEAT]], "notes": []}
    renders = []
    for spec in [argv[2]] + argv[3:]:
        path, midi = spec.rsplit(":", 1)
        midi = int(midi)
        rho = 2 ** ((midi - rmidi) / 12)
        outs, rel = render(root, an, rho)
        outs["tuned"] = render(root, tuned, rho)[0]["beat"]
        outs["tuned4"] = render(root, tuned4, rho)[0]["beat"]
        outs["fixed"] = render(root, tuned, rho, beat_rho=False)[0]["beat"]   # round 12: the beating at its measured rate
        real = play(load(path), SR / OUT, n) * rel
        k = int(0.5 * OUT)
        real *= np.sqrt(np.mean(outs["stretched"][:k] ** 2)) / (np.sqrt(np.mean(real[:k] ** 2)) + 1e-12)
        nm = note_name(midi)
        renders.append((f"{nm}-real.wav", real))
        renders += [(f"{nm}-{v}.wav", x) for v, x in outs.items()]
        report["notes"].append({"note": nm, "semitones": midi - rmidi})
    gain = 0.89 / max(np.abs(x).max() for _, x in renders)
    for name, x in renders:
        write(out / name, x, gain)
    (out / "report.json").write_text(json.dumps(report, indent=1, default=str))
    print(json.dumps(report, indent=1, default=str))


if __name__ == "__main__":
    main(sys.argv)
