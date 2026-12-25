# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Charles Vestal
"""The hybrid's codec, shared by tools/gen_hybrid.py (a set's attack) and the calibration tools (tools/hybrid_cal.py):
WAV reading, resampling, the playback's pre-emphasis, and IMA ADPCM with checkpoints (dsp/sample.c).

A stream is mono IMA ADPCM, 4 bits a sample, the low nibble first, from predictor 0 / index 0, at its own rate. Every
BLK (128) samples a checkpoint: the decoder's state before that sample, (predictor & 0xFFFF) | index << 16, one
uint32 each, so a voice can start at, or jump to, any block (dsp/sample.c decodes from the checkpoint before a window
of 32 into the voice's cache). A second of sound takes 0.53125 bytes a sample: 11.4 KB at 22050 Hz.
"""
import math
import struct

RATE = 22050                    # the pinned rate an attack is written at (dsp/hybrid.h HYB_RATE; a stream states its own)
BLK = 128                       # samples a checkpoint (SMP_BLK)

# IMA ADPCM's step sizes and index changes: the standard's tables (IMA Digital Audio Focus and Technical Working
# Groups, "Recommended Practices for Enhancing Digital Audio Compatibility in Multimedia Systems", 1992)
IMA_STEP = [
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17,
    19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
    5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767]
IMA_IDX = [-1] * 4 + [2, 4, 6, 8]          # by a code's magnitude bits (0..7)


# ---- WAV in

def _riff(d):
    """a RIFF/WAVE file's chunks in order, as (four-letter id, body)"""
    if len(d) < 12 or bytes(d[0:4]) != b"RIFF" or bytes(d[8:12]) != b"WAVE":
        raise ValueError("not a WAV file")
    pos = 12
    while pos + 8 <= len(d):
        size = int.from_bytes(d[pos + 4:pos + 8], "little")
        yield bytes(d[pos:pos + 4]), d[pos + 8:pos + 8 + size]
        pos += 8 + size + (size & 1)          # (a chunk of odd size is padded to even)


def _samples(raw, width, floating):
    """interleaved little-endian PCM (or IEEE float) of width bytes a value -> floats, full scale 1.0"""
    raw = raw[:len(raw) - len(raw) % width]
    if floating:
        return list(memoryview(raw).cast("f" if width == 4 else "d"))
    if width == 1:                            # (8-bit WAV is unsigned, 128 the middle)
        return [(b - 128) / 128 for b in raw]
    if width == 3:
        return [int.from_bytes(raw[i:i + 3], "little", signed=True) / 8388608 for i in range(0, len(raw), 3)]
    scale = {2: 32768, 4: 2147483648}[width]
    return [v / scale for v in memoryview(raw).cast("h" if width == 2 else "i")]


def read_any_wav(path):
    """PCM 8/16/24/32 or float, any channel count, mixed to mono -> (rate, [float], loop or None).
    The loop: the first 'smpl' loop (start, end) in samples of the file's rate."""
    found = {}
    for cid, body in _riff(memoryview(path.read_bytes())):
        found.setdefault(cid, body)           # (the first of each kind)
    fmt = found.get(b"fmt ")
    if fmt is None:
        raise ValueError("WAV without a fmt chunk")
    word = lambda b, at, n: int.from_bytes(b[at:at + n], "little")
    kind, channels, rate, bits = word(fmt, 0, 2), word(fmt, 2, 2), word(fmt, 4, 4), word(fmt, 14, 2)
    if kind == 0xFFFE and len(fmt) >= 26:     # WAVE_FORMAT_EXTENSIBLE: the real format leads its sub-format GUID
        kind = word(fmt, 24, 2)
    width = bits // 8
    if kind not in (1, 3) or not width or not channels:
        raise ValueError(f"{path}: unsupported WAV format (tag {kind}, {bits} bit)")
    data = found.get(b"data", b"")
    data = data[:len(data) // (width * channels) * width * channels]
    v = _samples(bytes(data), width, kind == 3)
    if channels > 1:
        v = [sum(v[f:f + channels]) / channels for f in range(0, len(v), channels)]
    loop, smpl = None, found.get(b"smpl")
    if smpl is not None and len(smpl) >= 52 and word(smpl, 28, 4):   # (its loop count, then the first loop's record)
        loop = (word(smpl, 44, 4), word(smpl, 48, 4))
    return rate, v, loop


def _fir(x, h):
    """x through the symmetric FIR h (odd length), centred (no delay), zeros beyond the ends"""
    k = len(h) // 2
    try:
        import numpy as np
        return list(np.convolve(np.asarray(x, dtype=float), np.asarray(h, dtype=float), mode="same"))
    except ImportError:
        xp = [0.0] * k + list(x) + [0.0] * k
        return [sum(h[j] * xp[i + j] for j in range(len(h))) for i in range(len(x))]


def _lowpass(fc, sr, taps=63):
    """a windowed-sinc low-pass (Blackman) at fc Hz, unity at DC"""
    k = taps // 2
    h = []
    for n in range(-k, k + 1):
        s = 2.0 * fc / sr if n == 0 else math.sin(2.0 * math.pi * fc / sr * n) / (math.pi * n)
        w = 0.42 + 0.5 * math.cos(math.pi * n / k) + 0.08 * math.cos(2.0 * math.pi * n / k)
        h.append(s * w)
    g = sum(h)
    return [v / g for v in h]


# the playback's linear interpolation (dsp/hybrid.c hyb_seg's attack read: a sample and its neighbour out of the
# cache window) rolls the top off as sinc^2(f / 22050): -3.9 dB at 8 kHz, -6.3 at 10 kHz. This 5-tap pre-emphasis
# (least squares, DC 1) puts it back: flat within 0.3 dB to 9 kHz
EMPHASIS = [v / 1.0196 for v in (0.0517, -0.21, 1.3362, -0.21, 0.0517)]


def resample(x, sr, to):
    """down: a windowed-sinc low-pass under the new rate's half (with numpy; without, a 63-tap one), then linear
    interpolation (an earlier version averaged neighbours instead: -2.4 dB at 10 kHz and the band above folded back)"""
    if sr == to:
        return list(x)
    try:
        import numpy as np
    except ImportError:
        np = None
    if np is not None and len(x) > 1:
        a = np.asarray(x, dtype=np.float64)
        if to < sr:
            fc = 0.45 * to / sr                         # the cut, cycles a sample: 90 % of the new half rate
            half = int(math.ceil(8.0 / fc))
            t = np.arange(-half, half + 1)
            h = 2.0 * fc * np.sinc(2.0 * fc * t) * np.blackman(len(t))
            a = np.convolve(a, h / h.sum(), mode="same")
        n = int(math.ceil((len(a) - 1) * to / sr))
        return np.interp(np.arange(n) * (sr / to), np.arange(len(a)), a).tolist()
    if sr > to:
        x = _fir(x, _lowpass(0.47 * to, sr))
    step, out, p, last = sr / to, [], 0.0, len(x) - 1
    while p < last:
        i = int(p)
        f = p - i
        out.append(x[i] * (1 - f) + x[i + 1] * f)
        p += step
    return out


def emphasis(x):
    """at any rate: the pre-emphasis that the playback's linear interpolation takes back off (EMPHASIS)"""
    return _fir(x, EMPHASIS)


def to_int16(x, peak_to=30000):
    """mono float -> int16 list, the peak normalised to peak_to"""
    pk = max(1e-9, max(map(abs, x)))
    return [max(-32768, min(32767, int(round(v / pk * peak_to)))) for v in x]


# ---- IMA ADPCM with checkpoints

def _ima_delta(step, code):
    """the difference a code's three magnitude bits stand for (the standard's: step/8 + step·bits/4, by shifts)"""
    d = step >> 3
    for bit, shift in ((4, 0), (2, 1), (1, 2)):
        if code & bit:
            d += step >> shift
    return d


def _ima_next(pred, idx, code):
    """the decoder's state after one code"""
    d = _ima_delta(IMA_STEP[idx], code)
    pred = max(-32768, min(32767, pred - d if code & 8 else pred + d))
    return pred, max(0, min(88, idx + IMA_IDX[code & 7]))


def ima_encode(samples):
    """int16 samples -> (ADPCM bytes, checkpoints): the decoder's state before every BLK-th sample,
    (pred & 0xFFFF) | idx << 16. The encoder runs the decoder's own state, so the two agree exactly."""
    pred, idx, codes, ck = 0, 0, [], []
    for n, x in enumerate(samples):
        if n % BLK == 0:
            ck.append((pred & 0xFFFF) | idx << 16)
        step, left = IMA_STEP[idx], abs(x - pred)
        code = 8 if x < pred else 0
        for bit, shift in ((4, 0), (2, 1), (1, 2)):   # the magnitude, a bit at a time from the largest share
            if left >= step >> shift:
                code |= bit
                left -= step >> shift
        codes.append(code)
        pred, idx = _ima_next(pred, idx, code)
    codes += [0] * (len(codes) & 1)
    return bytes(codes[k] | codes[k + 1] << 4 for k in range(0, len(codes), 2)), ck


def ima_decode(adp, n):
    """the firmware's decoder (dsp/sample.c), for the tests"""
    pred, idx, out = 0, 0, []
    for i in range(n):
        pred, idx = _ima_next(pred, idx, adp[i >> 1] >> 4 * (i & 1) & 15)
        out.append(pred)
    return out
