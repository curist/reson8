#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""ramp_compare: two renders of tools/demos/ramps.py, class by class.

    uv run --with numpy --with scipy python tools/ramp_compare.py PARENT.wav CHANGE.wav --map build/ramps/ramps.json
        [--lag-model]     (landing 3 only: chunk -> once a block; see lag_model_db below)

For each ramp in the map (the score's paragraph, its first second) it reports two figures, upstream LOOM's 072cca2
criteria (docs/reson8/61-lock-ramps.md):
  click   both renders high-passed at 8 kHz, the loudest 2 ms window's RMS in dB, change minus parent. Pass <= 0.6 dB
          (no zipper or click that the parent did not have).
  timing  10 log10( sum (change - parent)^2 / sum parent^2 ) over the window. Pass <= -40 dB where the map says the
          class is judged (it glides, ramps a chunk or is read once a block); reported only for a step or a choice,
          which takes the new value up to three chunks later by design.
  lag_model_db  (a judged row's own figure in the map, for a target whose taper makes the designed once-a-block lag
          bigger than -40 dB). USED ONLY WITH --lag-model: it is landing 3's allowance (chunk -> once a block; record 61
          §2.1: the owner accepted S5's lag, 2026-12-01; B1 was placed under it by the controller as the same mechanism), and a later
          comparison of two once-a-block builds (MOD's lanes, landing 6) must not inherit it, so without the flag every judged
          row is held to -40 dB. With the flag the timing passes at no more than that figure + 3 dB. The model: the change delays the ramp by 256 samples (a block's one put, held
          across its stretch) where the parent delayed it by 64 (a chunk's), a net 192 samples, and the figure is
          10 log10( sum (G(v(t - 192)) - G(v(t)))^2 / sum G(v(t))^2 ) over the window (20 ms trimmed), G the target's
          gain law of the ramp's value v (10 to 110 over 1 s): S5 (v/100)^3 -36.9 dB. B1 is the same
          mechanism, the BRAIN amount read a block later (0.63 block on average, engine.c glfo_kits before the k 0 put): the
          key's volume law (drumline.c volume_lin) at 100 + LFO x amount, integer rounded, the amount read 0.63 block late:
          -30.5 dB. (S5's measured -34.4 is 2.5 dB over its model; that gap is unexplained.)
The render starts a little before the score's PLAY: the lead-in is the parent's first sample above -60 dBFS, added to
every window, and 20 ms are trimmed from both ends of each window.
Three guards keep a row from passing on nothing:
  silent  the parent's window is below -80 dBFS RMS: the ramp was not heard. Fails.
  floor   the parent's loudest 2 ms of the 8 kHz band is within 10 dB of the 16-bit WAV's own noise (about -101 dB: a
          level
          under -91 dB is "floor"): the click figure is noise. Fails where judged.
  static  the parent's own sound does not change across the window: the largest change of level between the window's
          two halves' loudest 100 ms, or first and last 100 ms, over three bands (all, above 2 kHz, above 8 kHz; a band
          under -90 dB at both ends is not counted), is under 3 dB. A ramp that moves nothing cannot show a timing
          difference. Fails where judged. (S4 and S5 move 40 dB or more, S2 about 10.)
The timing of a kit row (the map names its hits) is taken hit by hit, each hit's span (to the next hit) with the change
shifted by the lag within +-SEQ_SHIFT samples (8, the sequencer's SEQ_NEAR, app/seq/seq.c:44) that makes the difference
least: the sequencer fires an event up to SEQ_NEAR samples early when a stretch ends that close to it, so where the
stretches are cut moves a hit's onset by up to 7 samples, and a hit is a transient that a few samples decorrelates (record 61
§2). The click figure is not aligned.
A kit row (the map names its hits) is measured hit against the same hit, per channel, over each band: the first two hits
of the window against the last two (--selftest shows a hits-only signal static and the same with a pan ramp not).
A not-judged row that reads static is printed NO EVIDENCE (not a failure) and counted in the summary line: a class
whose ramp the render does not hear is not a class the render has decided.
Exit 1 when a judged row fails either criterion or a guard, or any row fails the click or is silent."""
import argparse
import json
import sys

import numpy as np
from scipy.io import wavfile
from scipy.signal import butter, sosfilt

FS = 44100
TRIM_S = 0.020
WIN = int(0.002 * FS)
CLICK_DB, TIMING_DB, SILENT_DB = 0.6, -40.0, -80.0
FLOOR_DB = -101.0 + 10.0                      # a 16-bit WAV's noise in the 8 kHz band, and the margin
STATIC_DB = 3.0                               # the least movement of the parent across a window
EDGE = int(0.1 * FS)
SEQ_SHIFT = 8                                 # a hit may start up to this many samples earlier or later (SEQ_NEAR)
HIT_S = 0.06                                  # a hit's frame, seconds from its onset


def load(path: str) -> np.ndarray:
    rate, x = wavfile.read(path)
    if rate != FS:
        sys.exit(f"ramp_compare: {path} is {rate} Hz, not {FS}")
    if x.dtype.kind == "i":
        x = x.astype(np.float64) / float(np.iinfo(x.dtype).max + 1)
    else:
        x = x.astype(np.float64)
    return x.reshape(len(x), -1)


def db(x: float) -> float:
    return -np.inf if x <= 0 else 10.0 * np.log10(x)


def loudest_2ms(h: np.ndarray) -> float:
    """the loudest 2 ms window's mean square over the channels, the windows stepping a millisecond"""
    e = (h * h).sum(axis=1) / h.shape[1]
    if len(e) < WIN:
        return float(e.mean()) if len(e) else 0.0
    c = np.concatenate(([0.0], np.cumsum(e)))
    return float(((c[WIN:] - c[:-WIN])[:: WIN // 2] / WIN).max())


def lvl(x: float) -> float:
    """a mean square in dB, nothing lower than -120"""
    return db(max(x, 1e-12))


def movement(w: np.ndarray, w2: np.ndarray, w8: np.ndarray) -> float:
    """a held note's movement: the largest change in level (dB), over the three bands and each channel on its own (a
    pan moves one side against the other), of the window's two halves' loudest 100 ms and of its first and last
    100 ms"""
    best = 0.0
    for b in (w, w2, w8):
        for ch in range(b.shape[1]):
            e = b[:, ch] ** 2
            c = np.concatenate(([0.0], np.cumsum(e)))
            m = ((c[EDGE:] - c[:-EDGE])[:: EDGE // 4] / EDGE) if len(e) > EDGE else np.array([float(e.mean())])
            h = max(len(m) // 2, 1)
            for x0, x1 in ((lvl(float(m[:h].max())), lvl(float(m[h:].max() if len(m) > h else m[-1]))),
                           (lvl(float(e[:EDGE].mean())), lvl(float(e[-EDGE:].mean())))):
                if max(x0, x1) > -90.0:
                    best = max(best, abs(x1 - x0))
    return best


def hit_movement(bands, lo: int, hi: int, hits: list[int]) -> float:
    """a kit's movement, hit against the same hit: each band's level on each channel over HIT_S from every hit
    inside the window [lo, hi) (sample indices; hits: their onsets), the window's first two hits against its last two.
    A hit and a gap are never compared; the sum of the channels is never taken, so a pan counts"""
    hl = int(HIT_S * FS)
    h = [t for t in hits if lo <= t and t + hl <= hi]
    if len(h) < 2:
        return 0.0
    k = max(len(h) // 2, 1) if len(h) < 4 else 2
    best = 0.0
    for b in bands:
        lv = np.array([(b[t:t + hl] ** 2).mean(axis=0) for t in h])      # (hits, channels)
        for ch in range(lv.shape[1]):
            x0, x1 = lvl(float(lv[:k, ch].mean())), lvl(float(lv[-k:, ch].mean()))
            if max(x0, x1) > -90.0:
                best = max(best, abs(x1 - x0))
    return best


def selftest() -> int:
    """the movement measures on synthetic signals: hits alone are static, the same hits with a pan ramp are not"""
    rng = np.random.default_rng(1)
    n = 2 * FS
    hits_t = [int(t * FS) for t in (0.25, 0.5, 0.75, 1.0, 1.25, 1.5)]
    burst = rng.standard_normal(int(0.2 * FS)) * np.exp(-np.arange(int(0.2 * FS)) / (0.03 * FS)) * 0.2
    base, pan = np.zeros((n, 2)), np.zeros((n, 2))
    for i, t in enumerate(hits_t):
        base[t:t + len(burst)] += burst[:, None] * 0.7
        g = i / (len(hits_t) - 1)                                  # a pan from left to right, constant power
        pan[t:t + len(burst)] += burst[:, None] * np.array([np.cos(g * np.pi / 2), np.sin(g * np.pi / 2)]) * 0.7
    out = []
    for name, x in (("hits, no change", base), ("hits, a pan ramp", pan)):
        bands = [x, sosfilt(butter(4, 2000, "highpass", fs=FS, output="sos"), x, axis=0),
                 sosfilt(butter(4, 8000, "highpass", fs=FS, output="sos"), x, axis=0)]
        out.append((name, hit_movement(bands, int(0.2 * FS), int(1.7 * FS), hits_t)))
    for name, v in out:
        print(f"selftest: {name}: movement {v:.1f} dB ({'static' if v < STATIC_DB else 'moves'})")
    return 0 if out[0][1] < STATIC_DB and out[1][1] >= STATIC_DB else 1


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("parent", nargs="?")
    ap.add_argument("change", nargs="?")
    ap.add_argument("--map")
    ap.add_argument("--lag-model", action="store_true",
                    help="landing 3 (chunk -> once a block): a row's lag_model_db + 3 dB is its timing limit")
    ap.add_argument("--selftest", action="store_true", help="the movement measures on synthetic hits, then exit")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if not (a.parent and a.change and a.map):
        ap.error("PARENT, CHANGE and --map are needed")
    p, c = load(a.parent), load(a.change)
    n = min(len(p), len(c))
    if abs(len(p) - len(c)) > FS:
        print(f"ramp_compare: lengths differ by {abs(len(p) - len(c)) / FS:.2f} s", file=sys.stderr)
    p, c = p[:n], c[:n]
    loud = np.nonzero(np.abs(p).max(axis=1) > 10 ** (-60 / 20))[0]
    if not len(loud):
        sys.exit("ramp_compare: the parent render is silent")
    lead = int(loud[0])
    sos = butter(4, 8000, "highpass", fs=FS, output="sos")
    hp, hc = sosfilt(sos, p, axis=0), sosfilt(sos, c, axis=0)
    h2 = sosfilt(butter(4, 2000, "highpass", fs=FS, output="sos"), p, axis=0)
    ramps = json.load(open(a.map))["ramps"]
    print(f"lead-in {lead / FS * 1000:.1f} ms; click: change - parent, loudest 2 ms of the 8 kHz high-pass "
          f"(pass <= {CLICK_DB} dB); timing: difference energy / parent energy "
          f"(pass <= {TIMING_DB:.0f} dB where judged)")
    print(f"{'class':5} {'what':26} {'judged':6} {'click dB':>9} {'timing dB':>10} {'limit':>6} {'8k dB':>7} {'move dB':>8}  result")
    bad = noev = 0
    for r in ramps:
        name = r["what"][len(r["class"]) + 1:][:26]
        i0 = lead + int((r["start"] + TRIM_S) * FS)
        i1 = min(n, lead + int((r["end"] + r.get("tail", 0.0) - TRIM_S) * FS))
        wp, wc = p[i0:i1], c[i0:i1]
        rms = db(float((wp * wp).mean()))
        if rms < SILENT_DB:
            print(f"{r['class']:5} {name:26} {str(r['judged']):6} {'':>9} {'':>10} {'':>7} {'':>8}  "
                  f"FAIL silent ({rms:.0f} dBFS)")
            bad += 1
            continue
        hp_db = db(loudest_2ms(hp[i0:i1]))
        click = db(loudest_2ms(hc[i0:i1])) - hp_db
        if r.get("hits"):
            move = hit_movement((p, h2, hp), i0, i1, [lead + int((r["start"] + t) * FS) for t in r["hits"]])
        else:
            move = movement(wp, h2[i0:i1], hp[i0:i1])
        if r.get("hits"):
            num = 0.0
            cuts = [lead + int((r["start"] + t) * FS) for t in r["hits"]]
            cuts = [i0] + [x for x in cuts if i0 < x < i1] + [i1]
            for a0, b0 in zip(cuts, cuts[1:]):
                num += min(float(((c[a0 + sh:b0 + sh] - p[a0:b0]) ** 2).sum())
                           for sh in range(-SEQ_SHIFT, SEQ_SHIFT + 1) if a0 + sh >= 0 and b0 + sh <= n)
            den = float((wp * wp).sum())
        else:
            num, den = float(((wc - wp) ** 2).sum()), float((wp * wp).sum())
        tim = db(num / den)
        fails = []
        if click > CLICK_DB:
            fails.append("click")
        lim = r["lag_model_db"] + 3.0 if a.lag_model and "lag_model_db" in r else TIMING_DB
        if r["judged"] and tim > lim:
            fails.append("timing")
        notes = []
        if hp_db < FLOOR_DB:
            notes.append("floor")
        if move < STATIC_DB:
            notes.append("static")
        if r["judged"]:
            fails += notes
        bad += bool(fails)
        noev += (not r["judged"]) and "static" in notes
        t = "-inf" if tim == -np.inf else f"{tim:.1f}"
        print(f"{r['class']:5} {name:26} {str(r['judged']):6} {click:9.2f} {t:>10} {(f'{lim:.1f}' if r['judged'] else ''):>6} {hp_db:7.1f} {move:8.1f}  "
              f"{'FAIL ' + ' '.join(fails) if fails else 'pass' if r['judged'] else 'ok (reported)'}"
              f"{' [' + ' '.join(notes) + ']' if notes and not r['judged'] else ''}"
              f"{' NO EVIDENCE' if (not r['judged']) and 'static' in notes else ''}")
    print(f"{len(ramps) - bad} of {len(ramps)} rows pass; {noev} not-judged rows read static: no evidence either way")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
