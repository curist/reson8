#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""How far a change moved the sound, case by case (cheap-maths spec 8.2): the drift metric.

Two dumps of the same cases -- two dsp_hash dumps (DSP_HASH_DUMP: a .f32, its .idx of "count<TAB>name" lines and its
.lay of "name<TAB>len,len,..." lines, the case's streams a block at a time: L R, or L R S1 S2), or any two .f32 files
with those sidecars -- compared over windows of each stream (4,096 samples, hop 2,048, Hann), so a pitch's phase
drift does not read as a difference the ear would hear. A case whose samples are the same in both is not reported.
For each moved case, its worst window over its streams:

  level     the window's RMS through the Hann window, new against base, in dB
  resid     the difference's RMS under the base's, unweighted, in dB (-inf where the samples are the same; a phase
            drift makes it large while the sound is the same, which is why the rest exist)
  band      the largest change of a third-octave band's level, in dB, over the bands within 30 dB of the window's
            loudest (a log-spectrum distance)
  pitch     the base's strongest spectral peak, each window less its mean, where it is a local maximum 30 dB over
            the window's median and within 60 dB of its strongest bin (a stable pitch), against the new's own peak
            near it (the largest within 2 bins, else within 8), each interpolated, in cents; inf where the new has
            no such peak there (gone, or moved further) or the reading is not a number; '-' where the base has no
            stable pitch in any window. Read twice, the worse kept: from 108 Hz up in these windows, and from 19 Hz
            to 110 Hz in 16,384-sample ones (hop 8,192), where a low peak sits far enough from DC that its image
            does not move the reading with its phase
  new dB    the difference's level over the base's in a third-octave band, over 1,024-sample windows (hop 256) and
            the bands where the difference is within 60 dB of the base's loudest band: sound the base did not have
            (a click, a dropout, a gap). A new that is the base moved in level or phase stands at most about 6 dB
            over it, since |b - a| <= |a| + |b|. Both are read through a second difference (+12 dB an octave): a
            window of under two cycles of a tone has skirts that move with its phase, which breaks that bound, and
            the filter puts such a tone under the 60 dB floor (-95 dB at 30 Hz, -81 dB at 65 Hz); a click, a dropout
            and a gap are broadband and stay

Every sample is in a window (the windows hop from the first sample, and one more ends on the last). Windows quieter
than 60 dB under the stream's loudest in either dump are skipped: a change there is under the budgets' own floor.
A window under -120 dBFS on both sides is silence, and a case silent throughout is inside. A stream silent in the
base and sounding in the new is outside (its level and difference are inf). A case is inside the budgets (spec 4.3)
when its difference is 60 dB under the signal in every window (the shaper's and the sine's standard: nothing audible
moved), or when its level is within --level dB, its bands within --band dB, its pitch within --cents and its new
sound under 10 dB in every window (the sound moved in phase, not in what is heard). Exits 1 when a case is outside,
or a case is missing or changed length.

Limits: every window is a Hann window, whose weight falls to 0 at a stream's first sample and its last: a change
confined to a stream's first or last 64 samples (1.5 ms) shows in resid alone, so a click there is inside. A tone
under about 25 Hz holds under two cycles of a level window, so its phase reads as a level of a few hundredths of a
dB (20 Hz moved 1.5 rad: 0.017 dB). New sound under about 100 Hz is not read (the second difference takes it).

    uv run --no-project --with numpy python tools/drift.py BASE.f32 NEW.f32 [--level 0.05] [--band 0.1] [--cents 0.2]
        [--top N] [--match GLOB]
"""
import argparse
import fnmatch
import sys
from pathlib import Path

import numpy as np

SR = 44100.0
W, HOP = 4096, 2048                                  # every figure's windows
FLOOR_DB = -60.0                                     # windows this far under the stream's loudest are skipped
RESID_OK = -60.0
NEW_DB = 10.0                                        # the difference over the base in a band past this is new sound
PEAK = 10 ** (30 / 20)                               # a stable pitch's peak over its window's median magnitude
SEEK = 8                                             # bins either side of the base's peak the new's is looked for
LOW = 4                                              # a stable pitch's peak at least this many bins from either end
LW, LHOP = 16384, 8192                               # the low pitches' windows
SPLIT = 40                                           # their bin of 108 Hz (bin 10 of W): pitch under it is read in LW
LLOW = 7                                             # 19 Hz, the lowest pitch read
SILENT = 1e-6                                        # a window's RMS under this (-120 dBFS) is silence


def read_dump(f32):
    """{name: (offset, count)} in the dump's order, and {name: [len, ...]} from its .lay (if any)"""
    data = np.memmap(f32, dtype="<f4", mode="r")
    cases, off = {}, 0
    for ln in Path(str(f32) + ".idx").read_text().splitlines():
        n, name = ln.split("\t", 1)
        cases[name] = (off, int(n))
        off += int(n)
    if off != data.size:
        raise SystemExit(f"drift: {f32}: the .idx counts {off} samples, the dump holds {data.size}")
    lay = {}
    lp = Path(str(f32) + ".lay")
    if lp.exists():
        for ln in lp.read_text().splitlines():
            name, ls = ln.split("\t", 1)
            lay[name] = [int(x) for x in ls.split(",") if x]
    return data, cases, lay


def streams(x, layout, name=""):
    """the case's samples split into its streams (a block at a time: L R S1 S2), or one stream (said on stderr where a
    layout was given and does not fit: a case with no repeating period, whose streams would be its single calls)"""
    if not layout:
        return [x]
    if x.size % sum(layout) or len(layout) > 8:
        print(f"drift: {name}: its layout ({len(layout)} calls a period) does not split it; read as one stream",
              file=sys.stderr)
        return [x]
    per = x.reshape(-1, sum(layout))
    out, at = [], 0
    for n in layout:
        out.append(per[:, at:at + n].reshape(-1))
        at += n
    return out


def frames(x, w, hop):
    """windows of w, hop apart from the first sample, and one more ending on the last: every sample is in a window
    (a stream shorter than w is padded with zeros after it)"""
    if x.size < w:
        x = np.pad(x, (0, w - x.size))
    starts = list(range(0, x.size - w + 1, hop))
    if starts[-1] != x.size - w:
        starts.append(x.size - w)
    return x[np.asarray(starts)[:, None] + np.arange(w)]


def bands_of(n):
    """third-octave bands' bin edges for an n-sample window, 40 Hz .. 20 kHz, the lowest taking everything under it
    but DC (a sub-bass's few cycles a window move its energy between bins as its phase moves)"""
    centres = 1000.0 * 2.0 ** (np.arange(-14, 14) / 3.0)
    centres = centres[(centres >= 40) & (centres <= 20000)]
    lo, hi = centres * 2 ** (-1 / 6), centres * 2 ** (1 / 6)
    hz = np.fft.rfftfreq(n, 1 / SR)
    lo[0] = hz[1]
    return [(np.searchsorted(hz, a), max(np.searchsorted(hz, b), np.searchsorted(hz, a) + 1)) for a, b in zip(lo, hi)]


BANDS = bands_of(W)
NW = 1024                                            # the new-sound check's windows
NBANDS = bands_of(NW)
NHANN = np.hanning(NW)
HANN = np.hanning(W)
LHANN = np.hanning(LW)


def most(x, y):
    """the worse of two figures, None where there is none; a NaN is the worst, never dropped"""
    if x is None:
        return y
    if y is None:
        return x
    return np.inf if np.isnan(x) or np.isnan(y) else max(x, y)


def long_windows(a, b, top):
    """(base, new) Hann-weighted and raw LW windows of a stream, the loud ones (by the same floor as the W windows)"""
    fa, fb = frames(a, LW, LHOP), frames(b, LW, LHOP)
    wa, wb = fa * LHANN, fb * LHANN
    ra, rb = np.sqrt(np.mean(wa * wa, axis=1)), np.sqrt(np.mean(wb * wb, axis=1))
    r = np.maximum(ra, rb)
    loud = (r >= SILENT) & (r >= top * 10 ** (FLOOR_DB / 20))
    return wa[loud], wb[loud], fa[loud], fb[loud]


def stream_pitch(wa, wb, fa, fb, hann, lo, hi):
    """the worst pitch move in cents over the windows (Hann-weighted wa, wb; raw fa, fb), the base's peak sought in
    bins lo .. hi (None: LOW under the top); None where the base has no stable pitch there in any window.
    Each window less its mean (no DC to leak into the low bins), the base's strongest peak where it is a local maximum
    standing PEAK over the window's median and within 60 dB of its strongest bin (a stable pitch), and the new's own peak near it -- the largest within 2
    bins, or failing a peak there within SEEK (so a bass's next partial is not taken for it), each interpolated. A move
    past a bin is read; a peak gone or moved past SEEK, or a reading that is not a number, is inf"""
    if not len(wa):
        return None
    ca, cb = wa - fa.mean(axis=1, keepdims=True) * hann, wb - fb.mean(axis=1, keepdims=True) * hann
    ma, mb = np.abs(np.fft.rfft(ca, axis=1)), np.abs(np.fft.rfft(cb, axis=1))
    rows = np.arange(ma.shape[0])
    nb = ma.shape[1]
    hi = nb - LOW if hi is None else hi + 1
    ka = np.argmax(ma[:, lo:hi], axis=1) + lo
    mx = (ma[rows, ka] >= ma[rows, ka - 1]) & (ma[rows, ka] >= ma[rows, ka + 1])
    stable = mx & (ma[rows, ka] >= PEAK * np.maximum(np.median(ma, axis=1), 1e-30)) & \
        (ma[rows, ka] >= ma.max(axis=1) * 10 ** (FLOOR_DB / 20))
    if not stable.any():
        return None
    medb = np.maximum(np.median(mb, axis=1), 1e-30)
    kb = np.empty_like(ka)
    edge = np.zeros(ka.shape, dtype=bool)
    for r in rows:
        for reach in (2, SEEK):
            a, b = max(ka[r] - reach, 1), min(ka[r] + reach, nb - 2)
            k = a + int(np.argmax(mb[r, a:b + 1]))
            kb[r] = k
            edge[r] = (k == ka[r] - reach) or (k == ka[r] + reach)
            if mb[r, k] >= PEAK * medb[r] and not edge[r]:
                break
    there = mb[rows, kb] >= PEAK * medb

    def peak(m, k):
        la, lb, lc = (np.log(np.maximum(m[rows, k + d], 1e-30)) for d in (-1, 0, 1))
        den = la - 2 * lb + lc
        return k + np.where(den != 0, 0.5 * (la - lc) / np.where(den != 0, den, 1), 0.0)
    with np.errstate(divide="ignore", invalid="ignore"):
        c = np.abs(1200 * np.log2(peak(mb, kb) / peak(ma, ka)))
    c = np.where(there & ~edge & np.isfinite(c), c, np.inf)
    return float(np.max(c[stable]))


def stream_drift(a, b):
    """(level dB, resid dB or None, band dB, pitch cents or None) worst over a stream's loud windows; resid None where
    every window of both is silence (under SILENT)"""
    a = np.asarray(a, dtype=np.float64)
    b = np.asarray(b, dtype=np.float64)
    fa, fb = frames(a, W, HOP), frames(b, W, HOP)
    # (each window's RMS through a Hann window: a plain one reads a sine's phase as a level, a part cycle at its ends;
    # 4,096 samples hold enough cycles of a 40 Hz bass that its phase does not read as one either)
    wa, wb = fa * HANN, fb * HANN
    ra = np.sqrt(np.mean(wa * wa, axis=1))
    rb = np.sqrt(np.mean(wb * wb, axis=1))
    # (the difference against the base unweighted, so a change at a window's edge is read at full weight)
    rd = np.sqrt(np.mean((fb - fa) ** 2, axis=1)) * (ra / np.maximum(np.sqrt(np.mean(fa * fa, axis=1)), 1e-30))
    quiet = np.maximum(ra, rb) < SILENT              # (silence decided on both sides at once)
    ra, rb = np.where(quiet, 0.0, ra), np.where(quiet, 0.0, rb)
    top = max(ra.max(), rb.max())                    # (both: a change that sounds where the base was silent counts)
    if top <= 0:
        return 0.0, None, 0.0, None, -np.inf
    loud = np.maximum(ra, rb) >= top * 10 ** (FLOOR_DB / 20)
    with np.errstate(divide="ignore"):
        silent = ra[loud] == 0                       # (the base silent where the new sounds: inf, not a big number)
        level = np.max(np.where(silent, np.inf, np.abs(20 * np.log10(np.maximum(rb[loud], 1e-30) /
                                                                     np.maximum(ra[loud], 1e-30)))))
        resid = np.max(np.where(silent, np.inf, 20 * np.log10(rd[loud] / np.maximum(ra[loud], 1e-30))))
    sa = np.abs(np.fft.rfft(wa[loud], axis=1)) ** 2
    sb = np.abs(np.fft.rfft(wb[loud], axis=1)) ** 2
    ba = np.stack([sa[:, i:j].sum(axis=1) for i, j in BANDS], axis=1)
    bb = np.stack([sb[:, i:j].sum(axis=1) for i, j in BANDS], axis=1)
    near = np.maximum(ba, bb) >= np.maximum(ba, bb).max(axis=1, keepdims=True) * 10 ** (-30 / 10)
    with np.errstate(divide="ignore", invalid="ignore"):
        dband = np.abs(10 * np.log10(np.maximum(bb, 1e-30) / np.maximum(ba, 1e-30)))
    band = float(np.max(np.where(near, dband, 0.0)))
    # pitch: from 108 Hz up in these windows, under it in 16,384-sample ones (a 50 Hz peak sits 4.6 bins up a 4,096
    # window, where its image across DC moves the reading with the phase; 30 Hz is under 3 bins), the worse of the two
    pitch = most(stream_pitch(wa[loud], wb[loud], fa[loud], fb[loud], HANN, SPLIT // 4, None),
                 stream_pitch(*long_windows(a, b, top), LHANN, LLOW, SPLIT + 1))
    # new content (a click, a dropout, a gap): the difference's level over the base's in a third-octave band, over the
    # bands where the difference is within 60 dB of the base's loudest band. A new that is the base moved in level or
    # phase has |b - a| <= |a| + |b| in every bin, so its difference stands at most about 6 dB over the base in any
    # band; more is sound the base did not have.
    # Both are read through a second difference (+12 dB an octave): a window holding under two cycles of a tone has
    # skirts that move with its phase, so the bound fails for them, and the filter puts such a tone (-95 dB at 30 Hz,
    # -81 at 65) under the floor. A band of the base's own sound passes the filter's gain there on both sides, so its
    # ratio holds; a band holding only a lower tone's skirt reads the base lower still. A click, a dropout and a gap
    # are broadband and pass
    # (over short windows, NW samples hop NW / 4, so a stream's first and last few dozen samples are the only ones a
    # window weighs near 0; the base's loud windows by the long windows' floor, its loudest band unfiltered)
    ua = frames(a, NW, NW // 4) * NHANN
    nl = np.sqrt(np.mean(ua * ua, axis=1)) >= top * 10 ** (FLOOR_DB / 20) * np.sqrt(np.mean(NHANN ** 2) /
                                                                                     np.mean(HANN ** 2))
    if not nl.any():
        nl[:] = True
    na = frames(np.diff(a, 2, prepend=(0.0, 0.0)), NW, NW // 4)[nl] * NHANN
    nb_ = frames(np.diff(b, 2, prepend=(0.0, 0.0)), NW, NW // 4)[nl] * NHANN
    su = np.abs(np.fft.rfft(ua[nl], axis=1)) ** 2
    sd = np.abs(np.fft.rfft(nb_ - na, axis=1)) ** 2
    sr = np.abs(np.fft.rfft(na, axis=1)) ** 2
    bd = np.stack([sd[:, i:j].sum(axis=1) for i, j in NBANDS], axis=1)
    br = np.stack([sr[:, i:j].sum(axis=1) for i, j in NBANDS], axis=1)
    loudest = np.stack([su[:, i:j].sum(axis=1) for i, j in NBANDS], axis=1).max(axis=1, keepdims=True)
    heard = bd >= loudest * 10 ** (FLOOR_DB / 10)
    with np.errstate(divide="ignore", invalid="ignore"):
        over = 10 * np.log10(np.maximum(bd, 1e-300) / np.maximum(br, 1e-300))
    new = float(np.max(np.where(heard, over, -np.inf)))
    return float(level), float(resid), band, pitch, new


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("base")
    ap.add_argument("new")
    ap.add_argument("--level", type=float, default=0.05, help="dB (spec 4.3: a gain)")
    ap.add_argument("--band", type=float, default=0.1, help="dB, a third-octave band's change")
    ap.add_argument("--cents", type=float, default=0.2, help="cents (spec 4.3: a sustained oscillator's pitch)")
    ap.add_argument("--top", type=int, default=0, help="list only the N worst moved cases (0: all)")
    ap.add_argument("--match", default="*", help="only the cases whose name matches this glob")
    a = ap.parse_args()
    da, ca, la = read_dump(a.base)
    db, cb, lb = read_dump(a.new)
    lay = lb or la
    bad, rows, same = [], [], 0
    for name, (oa, na) in ca.items():
        if not fnmatch.fnmatchcase(name, a.match):
            continue
        if name not in cb:
            bad.append(f"{name}: gone from the new dump")
            continue
        ob, nb = cb[name]
        if na != nb:
            bad.append(f"{name}: {na} samples, now {nb}")
            continue
        xa, xb = da[oa:oa + na], db[ob:ob + nb]
        if np.array_equal(xa.view(np.uint32), xb.view(np.uint32)):
            same += 1
            continue
        if not (np.isfinite(xa).all() and np.isfinite(xb).all()):
            bad.append(f"{name}: a non-finite sample")
            continue
        worst = [0.0, None, 0.0, None, -np.inf]

        for sa, sb in zip(streams(xa, lay.get(name), name), streams(xb, lay.get(name))):
            for k, v in enumerate(stream_drift(sa, sb)):
                worst[k] = most(worst[k], v)
        lv, rs, bd, pc, ck = worst
        if rs is None:                               # (every window of every stream under -120 dBFS on both sides)
            rows.append((name, lv, -np.inf, bd, pc, ck, True))
            continue
        inside = rs <= RESID_OK or (lv <= a.level and bd <= a.band and (pc is None or pc <= a.cents) and ck <= NEW_DB)
        rows.append((name, lv, rs, bd, pc, ck, inside))
    for name in cb:
        if name not in ca and fnmatch.fnmatchcase(name, a.match):
            print(f"new: {name}")
    rows.sort(key=lambda r: (r[6], -r[1], -r[2]))
    shown = rows if a.top <= 0 else rows[:a.top]
    print(f"{'case':40s} {'level dB':>9s} {'resid dB':>9s} {'band dB':>8s} {'pitch c':>8s} {'new dB':>7s}")
    for name, lv, rs, bd, pc, ck, inside in shown:
        ps = "-" if pc is None else f"{pc:.4f}"
        print(f"{name:40s} {lv:9.4f} {rs:9.1f} {bd:8.4f} {ps:>8s} {ck:7.1f}{'' if inside else '  OUTSIDE'}")
    out = [r for r in rows if not r[6]]
    print(f"drift: {len(rows)} moved, {same} the same; {len(out)} outside the budgets "
          f"(level {a.level} dB, band {a.band} dB, pitch {a.cents} cents, new sound {NEW_DB:.0f} dB, "
          f"or the difference {-RESID_OK:.0f} dB under)")
    for m in bad:
        print(f"drift: {m}")
    return 1 if out or bad else 0


if __name__ == "__main__":
    sys.exit(main())
