#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Cut a University of Iowa MIS chromatic scale file (one note after another, silence between) into one WAV a note, so a
held set's roots come from a committed step, never a hand edit (design 2026-11-18-hybrid-held-instruments §5d). From the
spike's build/strings-src/segment.py.

A note is a region above -45 dB of the file's peak (20 ms frames; gaps under 0.3 s bridged; regions under 1 s dropped),
numbered chromatically from the low note of the file name's range (Violin.arco.mf.sulA.C5B5.mono.aif: 72..83), its pitch
checked within +-60 cents of the number: a note outside raises ValueError naming it (the spike's sulG.G3B3 merged two
notes, which is that case). Output: <instrument>.<string>.<range>.<k:02d>_<name>_<midi>.wav, 16-bit mono at the file's
rate, normalised by the file's peak (0.9).

  uv run --with numpy python tools/iowa_cut.py IN.aif|IN.wav OUT_DIR"""
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import wave

import numpy as np

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import sampleio  # noqa: E402

FLOOR_DB = 45.0          # a note is within this of the file's peak
FRAME = 0.02             # s
BRIDGE = 15              # frames (0.3 s): a gap shorter than this is inside a note
MIN_NOTE = 1.0           # s: a shorter region is a click or a breath, dropped
CENTS = 60               # the pitch check's tolerance
SEMI = {"C": 0, "Db": 1, "D": 2, "Eb": 3, "E": 4, "F": 5, "Gb": 6, "G": 7, "Ab": 8, "A": 9, "Bb": 10, "B": 11}
NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]


def note_range(name):
    """(low midi, high midi) from the file name's range field (`C5B5`, `D3Db4`)"""
    f = name.split(".")
    if len(f) < 5:
        raise ValueError(f"{name}: not an Iowa file name (Instrument.arco.mf.string.RANGE...)")
    a = re.findall(r"([A-G]b?)(\d)", f[4])
    if len(a) < 2:
        raise ValueError(f"{name}: no note range in {f[4]!r}")
    midi = lambda n, o: SEMI[n] + 12 * (int(o) + 1)
    return midi(*a[0]), midi(*a[-1])


def regions(x, rate):
    """[(start, end)] samples of the notes: frames above the floor, short gaps bridged, short regions dropped"""
    hop = int(FRAME * rate)
    e = np.array([np.sqrt(np.mean(x[i:i + hop] ** 2)) for i in range(0, len(x) - hop, hop)])
    on = 20 * np.log10(e + 1e-9) > 20 * np.log10(e.max()) - FLOOR_DB
    out, i = [], 0
    while i < len(on):
        if on[i]:
            j = i
            while j < len(on) and (on[j] or any(on[j:j + BRIDGE])):
                j += 1
            if (j - i) * FRAME > MIN_NOTE:
                out.append((i * hop, j * hop))
            i = j
        else:
            i += 1
    return out


def pitch_cents(s, rate, midi):
    """the note's pitch against `midi`'s, in cents, searched +-150 around it by the first five harmonics' spectrum over
    0.5 s to min(its length - 0.3, 2.0) s"""
    mid = s[int(0.5 * rate):int(min(len(s) / rate - 0.3, 2.0) * rate)]
    spec = np.abs(np.fft.rfft(mid * np.hanning(len(mid)), 1 << 19))
    fr = np.fft.rfftfreq(1 << 19, 1 / rate)
    cents = np.arange(-150, 151)
    c = 440 * 2 ** ((midi - 69) / 12) * 2 ** (cents / 1200)
    sc = [sum(np.interp(h * v, fr, spec) for h in range(1, 6)) for v in c]
    return int(cents[int(np.argmax(sc))])


def cut(path, out_dir):
    """cut `path` (a WAV) into `out_dir`, returns [(midi, Path)] low to high; ValueError for a note out of tune"""
    path, out_dir = pathlib.Path(path), pathlib.Path(out_dir)
    rate, x, _ = sampleio.read_any_wav(path)
    x = np.asarray(x, float)
    lo, hi = note_range(path.name)
    segs = regions(x, rate)
    if len(segs) > hi - lo + 1:
        raise ValueError(f"{path.name}: {len(segs)} notes found, its range holds {hi - lo + 1}")
    f = path.name.split(".")
    peak = np.abs(x).max()
    out_dir.mkdir(parents=True, exist_ok=True)
    out = []
    for k, (a, b) in enumerate(segs):
        m = lo + k
        s = x[max(0, a - int(0.01 * rate)):b + int(0.2 * rate)]
        c = pitch_cents(s, rate, m)
        if abs(c) > CENTS:
            raise ValueError(f"{path.name}: note {k} (numbered {NAMES[m % 12]}{m // 12 - 1}, {m}) measures {c:+d} cents "
                             f"off its number: more than {CENTS}, a merged or missing note")
        p = out_dir / f"{f[0]}.{f[3]}.{f[4]}.{k:02d}_{NAMES[m % 12]}{m // 12 - 1}_{m}.wav"
        with wave.open(str(p), "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(rate)
            w.writeframes((np.clip(s / peak * 0.9, -1, 1) * 32767).astype("<i2").tobytes())
        out.append((m, p))
    return out


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    src = pathlib.Path(argv[1])
    if src.suffix.lower() in (".aif", ".aiff"):
        if not shutil.which("afconvert"):
            print(f"no afconvert: convert it first, e.g. ffmpeg -i {src} -acodec pcm_s16le {src.with_suffix('.wav')}")
            return 1
        with tempfile.TemporaryDirectory() as d:
            wav = pathlib.Path(d) / (src.stem + ".wav")
            subprocess.run(["afconvert", "-f", "WAVE", "-d", "LEI16", str(src), str(wav)], check=True)
            res = cut(wav, argv[2])
    else:
        res = cut(src, argv[2])
    for m, p in res:
        print(m, p.name)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
