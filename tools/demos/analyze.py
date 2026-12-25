#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A listening check by numbers for the demo mixdowns:
  tools/demos/analyze.py WAV ...                 the numbers
  tools/demos/analyze.py --master IN.wav OUT.wav  the simulator's output made a mixdown: +6 dB (the FM-1's codec
                                                  keeps 6 dB of headroom, Felucca's -6 dBFS ceiling: the host writes
                                                  what the codec gets, so LOOM-8's full scale is at -6 dBFS there)
  tools/demos/analyze.py --levels SPEC.json       each paragraph's gaps and each stem's level under the mix, as JSON
                                                  (songkit's --check; SPEC: levels()'s)

Per file: length, peak (dBFS), samples at full scale (clipping), integrated loudness (LUFS, by ffmpeg's ebur128
when it is there; else an unweighted RMS), the share of the time the master limiter is at work (the output
within 0.5 dB of its ceiling, -1.9 dBFS: LOOM-8's limiter holds peaks at 0.8), and gaps: stretches of 250 ms or
more under -50 dBFS (the silence a song did not mean to have; the tail after the end is reported apart).
Needs numpy and scipy.
"""
import json
import re
import shutil
import subprocess
import sys

import numpy as np
import scipy.io.wavfile as wf

CEIL = 0.8                                           # app/dsp/fx.c: the limiter's ceiling (in a mixdown, after +6 dB)
HEADROOM_DB = 6.0206                                 # engine.c: a mix of 1.0 is 2^22 of the 24-bit codec
HOP = 0.01                                           # s: the blocks levels are read in
QUIET_DB = -50.0                                     # a block whose peak is under this (in a mixdown) is silence
GAP = 25                                             # blocks: a gap is 250 ms or more of silence
TAIL = 150                                           # blocks: the last 1.5 s of sound are the tails fading, no gap
SOUNDS_DB = 30.0                                     # levels(): a stem sounds within this of its loudest block (a
                                                     # tail further under is reverb and release, not the part)


def lufs(path):
    if not shutil.which("ffmpeg"):
        return None
    r = subprocess.run(["ffmpeg", "-nostats", "-i", path, "-af", "ebur128", "-f", "null", "-"],
                       capture_output=True, text=True)
    m = re.findall(r"I:\s+(-?[\d.]+) LUFS", r.stderr)
    return float(m[-1]) if m else None


def read(path, gain_db=0.0):
    """the samples as floats (full scale 1.0), raised by gain_db"""
    sr, x = wf.read(path)
    return sr, x.astype(np.float64) / 32768.0 * 10 ** (gain_db / 20)


def blocks(x, sr):
    """the 10 ms blocks' peaks and mean squares (all channels)"""
    hop = int(sr * HOP)
    b = x[: len(x) // hop * hop].reshape(len(x) // hop, -1)
    return np.abs(b).max(axis=1), (b ** 2).mean(axis=1)


def quiet(peaks):
    return peaks < 10 ** (QUIET_DB / 20)


def gaps(q, upto):
    """the gaps among the first `upto` blocks: (first block, blocks) of each run of GAP or more quiet ones"""
    out, run = [], 0
    for i, v in enumerate(q[:upto]):
        if v:
            run += 1
            continue
        if run >= GAP:
            out.append((i - run, run))
        run = 0
    if run >= GAP:
        out.append((min(len(q), upto) - run, run))
    return out


def sound_end(q):
    """the block after the last loud one"""
    loud = np.flatnonzero(~q)
    return int(loud[-1]) + 1 if len(loud) else 0


def db(power):
    return float(10 * np.log10(power + 1e-20))


def check(path):
    sr, x = read(path)
    a = np.abs(x).max(axis=1)
    n = len(a)
    peak = a.max()
    clip = int((a >= 0.999).sum())
    pk, _ = blocks(x, sr)
    q = quiet(pk)
    end = sound_end(q)
    gp = [g for g, _ in gaps(q, max(0, end - TAIL))]
    lim = float((pk[:end] > CEIL * 10 ** (-0.5 / 20)).mean()) if end else 0.0
    rms = 20 * np.log10(np.sqrt((x[: end * int(sr * HOP)] ** 2).mean()) + 1e-12)
    L = lufs(path)
    print(f"{path}: {n / sr:.1f} s (sound to {end / 100:.1f} s), peak {20 * np.log10(peak + 1e-12):.1f} dBFS, "
          f"{clip} clipped, {'%.1f LUFS' % L if L is not None else 'LUFS n/a'}, RMS {rms:.1f} dBFS, "
          f"limiter at work {lim * 100:.0f} % of the time, "
          + (f"gaps at {', '.join('%.2f s' % (g / 100) for g in gp)}" if gp else "no gaps"))
    return L


def levels(spec):
    """the song heard paragraph by paragraph, from spec: {"mix": the render, "marks": the paragraphs' starts and the
    song's end (s), "stems": {name: a stem}, "plays": [each paragraph's stems that play], "held": [each paragraph's
    {name: [[from, to] s, ...]}, the spans its notes are held]}. Each paragraph: `gaps`, the mix's gaps that begin
    in it ([start s, length s], as check() finds them), and per stem that plays in it, `under`: how far its RMS sits
    under the mix's over the blocks it sounds in (within SOUNDS_DB of its own loudest block in the song: a fader
    moves a stem's level, not when it sounds), dB, the mix being the stems' sum (the host's stems add up to the
    master's input, which the master moves alike); `held` (a stem with held spans): the share of the spans' blocks in
    which it sounds within SOUNDS_DB of its loudest block in them (a sound that dies away under its own held notes).
    The host writes 6 dB under a mixdown: everything is read +6 dB, as --master"""
    sr, x = read(spec["mix"], HEADROOM_DB)
    q = quiet(blocks(x, sr)[0])
    end = sound_end(q)
    st, acc = {}, None
    for name, path in spec["stems"].items():
        _, y = read(path, HEADROOM_DB)
        st[name] = blocks(y, sr)
        acc = y if acc is None else acc[: min(len(acc), len(y))] + y[: min(len(acc), len(y))]
    total = blocks(acc, sr)[1] if acc is not None else np.zeros(0)
    top = {name: pk.max() for name, (pk, _) in st.items()}
    gp = gaps(q, max(0, end - TAIL))
    bm = [int(round(m / HOP)) for m in spec["marks"]]
    out = []
    for i, (a, b) in enumerate(zip(bm, bm[1:])):
        para = {"gaps": [[round(s * HOP, 2), round(n * HOP, 2)] for s, n in gp if a <= s < b], "tracks": {}}
        for name in spec["plays"][i]:
            pk, ms = st[name]
            b_ = min(b, len(pk), len(total))
            on = pk[a:b_] >= top[name] * 10 ** (-SOUNDS_DB / 20)
            if b_ <= a or not on.any() or top[name] <= 0:
                continue
            t = {"under": round(db(total[a:b_][on].mean()) - db(ms[a:b_][on].mean()), 1)}
            spans = [(int(f / HOP), min(int(e / HOP), b_)) for f, e in spec["held"][i].get(name, [])]
            hb = np.concatenate([pk[f:e] for f, e in spans if e > f] or [np.zeros(0)])
            if len(hb):
                t["held"] = round(float((hb >= hb.max() * 10 ** (-SOUNDS_DB / 20)).mean()), 3) if hb.max() > 0 else 0.0
            para["tracks"][name] = t
        out.append(para)
    return out


def master(src, dst):
    sr, x = wf.read(src)
    y = np.clip(x.astype(np.float64) * 10 ** (HEADROOM_DB / 20), -32767, 32767)
    wf.write(dst, sr, np.round(y).astype(np.int16))


if __name__ == "__main__":
    if sys.argv[1:2] == ["--master"]:
        master(sys.argv[2], sys.argv[3])
        sys.exit(0)
    if sys.argv[1:2] == ["--levels"]:
        with open(sys.argv[2]) as f:
            print(json.dumps(levels(json.load(f))))
        sys.exit(0)
    for p in sys.argv[1:]:
        check(p)
