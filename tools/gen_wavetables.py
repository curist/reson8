#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The wavetable engine's nine tables (shapes, nasal, grit, vocal, spiral, fold, octaves, glass,
chirp), 16 frames x 256 int8 samples each (8 bits, the quantising some 48 dB under each frame's peak,
below what the linear read itself leaves), each frame at one pitch level (LEVELS below): 36,864 B in
flash. (The fork's shorter levels for high notes were cut on 2026-11-03; LEVELS records why.)

    tools/gen_wavetables.py build/gen/wavetables.h

writes wavetables.h (the sizes and levels, which the firmware includes) and, beside it, wavetables_data.h (the WT
array, static: for the host's tests and tools; the firmware reads the resource region's copy, region_bytes()).

Every frame is built from a harmonic recipe or drawn in the time domain and then band-limited to
NHARM harmonics through a plain 256-point DFT (no numpy), so the device plays them with a linear
read and no gross aliasing below about C6. Frames are peak-normalised so the position knob does
not change the level. The data header defines the table (synth.c's WTNAME_N names them in this
order). Each table's character follows its name:
  shapes   sine -> triangle -> saw -> square, the classic shapes in a row
  nasal    a saw with a resonant peak climbing the harmonics: nasal, then buzzing
  grit     a sine quantised to fewer steps and sample-held: digital grit
  vocal    a saw's harmonics through two formant peaks, the vowels a -> e -> i -> o -> u
  spiral   partials at the Fibonacci numbers 1 2 3 5 8 13 21 34, one more each frame
  fold     a sine through a wavefolder, its gain rising from 1x to 6x
  octaves  octave stacks 1 2 4 8 16 32 in a geometric series, from a near sine to equal octaves
  glass    the fundamental plus partials at the primes, one more each frame
  chirp    a chirp inside the cycle, high to low, steeper each frame"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_out  # noqa: E402

N = 256
FRAMES = 16
NHARM = 40
TWO_PI = 2.0 * math.pi

TABLES = ["shapes", "nasal", "grit", "vocal", "spiral", "fold", "octaves", "glass", "chirp"]


def from_harmonics(amp, phase=None):
    """amp[k] = amplitude of harmonic k+1"""
    out = []
    for i in range(N):
        t = i / N
        s = 0.0
        for k, a in enumerate(amp[:NHARM]):
            if a:
                ph = phase[k] if phase else 0.0
                s += a * math.sin(TWO_PI * (k + 1) * t + ph)
        out.append(s)
    return out


def bandlimit(x):
    """keep harmonics 1..NHARM of a time-domain cycle (DFT, 256 points)"""
    re = []
    im = []
    for k in range(1, NHARM + 1):
        sr = si = 0.0
        for i in range(N):
            a = TWO_PI * k * i / N
            sr += x[i] * math.cos(a)
            si -= x[i] * math.sin(a)
        re.append(sr * 2.0 / N)
        im.append(si * 2.0 / N)
    out = []
    for i in range(N):
        s = 0.0
        for k in range(NHARM):
            a = TWO_PI * (k + 1) * i / N
            s += re[k] * math.cos(a) - im[k] * math.sin(a)
        out.append(s)
    return out


def normalise(x):
    p = max(abs(v) for v in x) or 1.0
    return [v / p for v in x]


def lerp(a, b, t):
    return a + (b - a) * t


def tri_amp():
    amp = [0.0] * NHARM
    for k in range(NHARM):
        n = k + 1
        if n % 2 == 1:
            amp[k] = (1.0 / (n * n)) * (1.0 if (n // 2) % 2 == 0 else -1.0)
    return amp


def saw_amp():
    return [1.0 / (k + 1) for k in range(NHARM)]


def square_amp():
    return [1.0 / (k + 1) if (k + 1) % 2 == 1 else 0.0 for k in range(NHARM)]


# -------------------------------------------------------------------- the tables ---
def t_shapes(f):
    """sine -> triangle -> saw -> square over the 16 frames"""
    sine = [1.0] + [0.0] * (NHARM - 1)
    shapes = [sine, tri_amp(), saw_amp(), square_amp()]
    u = f / (FRAMES - 1) * 3.0
    i0 = min(int(u), 2)
    w = u - i0
    return from_harmonics([lerp(shapes[i0][k], shapes[i0 + 1][k], w) for k in range(NHARM)])


def t_nasal(f):
    """a saw whose spectrum carries a resonant peak, climbing from the 2nd to the 28th harmonic"""
    u = f / (FRAMES - 1)
    c = lerp(2.0, 28.0, u)
    w = 1.5 + c * 0.18
    amp = []
    for k in range(NHARM):
        n = k + 1
        amp.append((1.0 / n) * (1.0 + 7.0 * math.exp(-((n - c) / w) ** 2)))
    return from_harmonics(amp)


def t_grit(f):
    """a sine quantised to fewer and fewer steps, then sample-and-held: aliasing by design, tamed by the DFT"""
    levels = max(2, int(round(lerp(64, 2, f / (FRAMES - 1)))))
    hold = 1 + f // 2
    x = []
    for i in range(N):
        j = (i // hold) * hold
        s = math.sin(TWO_PI * j / N)
        x.append(round(s * levels * 0.5) / (levels * 0.5))
    return bandlimit(x)


# the vowels' first two formants (Hz, an adult voice's averages): a e i o u
VOWELS = [(730.0, 1090.0), (530.0, 1840.0), (270.0, 2290.0), (570.0, 840.0), (300.0, 870.0)]
VOCAL_F0 = 130.0                                     # the formants sit where they belong at C3


def formant(hz, centre, bw):
    """a resonance's weight: 1 at its centre, half at +-bw, falling as 1 / distance^2 past it (a
    two-pole's power), so the peak stands out of the saw's slope"""
    return 1.0 / (1.0 + ((hz - centre) / bw) ** 2)


def t_vocal(f):
    """a saw's harmonics weighted by two formant peaks that glide a -> e -> i -> o -> u over the frames
    (log-frequency steps between the vowels); harmonic n sits at n x VOCAL_F0"""
    u = f / (FRAMES - 1) * (len(VOWELS) - 1)
    i0 = min(int(u), len(VOWELS) - 2)
    w = u - i0
    f1 = math.exp(lerp(math.log(VOWELS[i0][0]), math.log(VOWELS[i0 + 1][0]), w))
    f2 = math.exp(lerp(math.log(VOWELS[i0][1]), math.log(VOWELS[i0 + 1][1]), w))
    amp = []
    for k in range(NHARM):
        n = k + 1
        hz = n * VOCAL_F0
        amp.append((1.0 / n) * (0.03 + formant(hz, f1, 110.0) + formant(hz, f2, 160.0)))
    return from_harmonics(amp)


FIB = [1, 2, 3, 5, 8, 13, 21, 34]


def t_spiral(f):
    """partials at the Fibonacci numbers; frame f has the first 1 + f * 7 / 15 of them (the last fading in)"""
    cnt = 1.0 + f * 7.0 / (FRAMES - 1)
    amp = [0.0] * NHARM
    for j, n in enumerate(FIB):
        g = min(1.0, max(0.0, cnt - j))
        if n <= NHARM and g > 0.0:
            amp[n - 1] = g / math.sqrt(j + 1)
    return from_harmonics(amp, [0.61 * j * j for j in range(NHARM)])


def fold(x):
    """a triangle wavefolder: x inside +-1 passes, past it reflects back (and again), never leaving +-1"""
    return 1.0 - 4.0 * abs(((x + 1.0) / 4.0) % 1.0 - 0.5)


def t_fold(f):
    """a sine through the wavefolder, the gain into it rising from 1x (the sine itself) to 6x"""
    gain = lerp(1.0, 6.0, f / (FRAMES - 1))
    return bandlimit([fold(gain * math.sin(TWO_PI * i / N)) for i in range(N)])


def t_octaves(f):
    """octaves 1 2 4 8 16 32 with amplitudes r^k: r from 0.08 (a sine with a whisper of its octave) to 1"""
    r = lerp(0.08, 1.0, f / (FRAMES - 1))
    amp = [0.0] * NHARM
    for k in range(6):
        n = 2 ** k
        if n <= NHARM:
            amp[n - 1] = r ** k
    return from_harmonics(amp, [0.0, 0.5, 1.1, 1.9, 2.6, 0.3] + [0.0] * (NHARM - 6))


PRIMES = [2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37]


def t_glass(f):
    """the fundamental plus partials at the primes, 0 .. 12 of them over the frames"""
    cnt = f * 12.0 / (FRAMES - 1)
    amp = [0.0] * NHARM
    amp[0] = 1.0
    for j, p in enumerate(PRIMES):
        g = min(1.0, max(0.0, cnt - j))
        if p <= NHARM and g > 0.0:
            amp[p - 1] = g * 0.8 / math.sqrt(p)
    return from_harmonics(amp, [0.37 * k * k for k in range(NHARM)])


def t_chirp(f):
    """a chirp inside each cycle: the phase runs fast at the start and slow at the end, steeper each frame"""
    k = lerp(0.0, 11.0, f / (FRAMES - 1))
    x = []
    for i in range(N):
        t = i / N
        ph = t + k * t * (1.0 - t)                  # rate 1 + k (1 - 2 t): high, then low; whole at t = 1
        x.append(math.sin(TWO_PI * ph))
    return bandlimit(x)


GEN = [t_shapes, t_nasal, t_grit, t_vocal, t_spiral, t_fold, t_octaves, t_glass, t_chirp]


# ---------------------------------------------------------------- the pitch levels ---
# (local fork, rated-320: the Jacquard plan of 2026-10-28) each frame at five lengths, each keeping fewer of its
# harmonics: a high note reads a level whose top harmonic stays under Nyquist (synth.c wt_prep picks it by the
# oscillator's rate, cycles a sample, and crossfades the next as the rate climbs). Every length keeps at least
# level 0's 6.4 samples a harmonic, so the linear read's images sit no higher than they do in level 0; the last
# level is the fundamental alone in 16 samples (its image ~47 dB down). A level is the base frame's own harmonics,
# cut, at the base frame's gain (removing brightness never turns into a level change), each pre-scaled against the
# linear read's droop on a shorter cycle (droop_comp: the level plays back as level 0 would). 496 B a frame, 71,424 B.
# (2026-11-03, Bluetooth's room: RATED-320.md "Bluetooth") level 0 alone again, 256 B a frame, 36,864 B: high notes
# alias as before 2026-10-29; the code that picks and crossfades the levels stays, with one to pick
LEVELS = [(40, 256)]   # (harmonics kept, samples)
FRAME_STRIDE = sum(n for _, n in LEVELS)
FADE_LO, FADE_HI = 0.35, 0.48      # a level whole while rate x cap < FADE_LO, gone by FADE_HI (Nyquist: 0.5)
SCALE = 125                        # (the level as at 16 bits: 125/128 = 32000/32768)


def level_offsets():
    out, at = [], 0
    for _, n in LEVELS:
        out.append(at)
        at += n
    return out


def harmonics(x):
    """x (a cycle of N, harmonics 1..NHARM only) -> [(re, im)] for harmonics 1..NHARM, as bandlimit's"""
    out = []
    for k in range(1, NHARM + 1):
        sr = si = 0.0
        for i in range(N):
            a = TWO_PI * k * i / N
            sr += x[i] * math.cos(a)
            si -= x[i] * math.sin(a)
        out.append((sr * 2.0 / N, si * 2.0 / N))
    return out


def sinc2(x):
    return 1.0 if x == 0 else (math.sin(math.pi * x) / (math.pi * x)) ** 2


def droop_comp(k, n):
    """the linear read dulls harmonic k of an n-sample cycle by sinc^2(k/n): a level's kept harmonics pre-scaled so it
    plays back as level 0 would (no brightness step at a crossover; ~+0.7 dB at most, a level's top harmonic)"""
    return 1.0 if n == N else sinc2(k / N) / sinc2(k / n)


def synth_level(h, cap, n):
    """harmonics 1..cap of h, as one cycle of n samples (floats, the base frame's scale, droop_comp'd)"""
    out = []
    for i in range(n):
        s = 0.0
        for k in range(cap):
            a = TWO_PI * (k + 1) * i / n
            s += (h[k][0] * math.cos(a) - h[k][1] * math.sin(a)) * droop_comp(k + 1, n)
        out.append(s)
    return out


def quantise(x, g=1.0):
    return [int(max(-127, min(127, round(v * SCALE * g)))) for v in x]


# cutting harmonics can raise a cycle's peak (up to ~1.3x here): each table's level is stored at a gain (<= 1, one
# for all its frames, level 0 at 1) that keeps its loudest frame inside int8; synth.c plays it back by 1 / gain
# (WT_UNGAIN, folded into the level's crossfade weight once a chunk: no cost a sample)
_GAINS = []


def level_gains():
    """[table][level] -> the storage gain (build() first)"""
    return _GAINS


def build():
    """[table][frame][level] -> int8 samples; level_gains() filled"""
    del _GAINS[:]
    _PEAK[0] = 0.0
    tables = []
    for gen in GEN:
        xs = [normalise(gen(f)) for f in range(FRAMES)]
        hs = [harmonics(x) for x in xs]
        fl = [[synth_level(h, cap, n) for cap, n in LEVELS[1:]] for h in hs]
        gains = [1.0]
        for li in range(len(LEVELS) - 1):
            peak = max(max(abs(v) for v in fl[f][li]) for f in range(FRAMES)) * SCALE
            gains.append(min(1.0, 127.0 / peak))
        _GAINS.append(gains)
        for f in range(FRAMES):
            for li in range(len(LEVELS) - 1):
                _PEAK[0] = max(_PEAK[0], max(abs(v) for v in fl[f][li]) * SCALE * gains[li + 1])
        tables.append([[quantise(xs[f])] + [quantise(fl[f][li], gains[li + 1]) for li in range(len(LEVELS) - 1)]
                       for f in range(FRAMES)])
    return tables


_PEAK = [0.0]


def max_level_peak(tables):
    """the filtered levels' largest |sample| before rounding, at their gains, in steps (clipping past 127)"""
    return _PEAK[0]


def flatten(tables):
    """the table bytes in WT's order (table, frame, level, sample), int8 as two's complement"""
    return bytes(v & 0xFF for frames in tables for fr in frames for lv in fr for v in lv)


def region_bytes():
    """the 36,864 table bytes as the resource region carries them (tools/gen_instruments.py), in WT's order"""
    return flatten(build())


def main(out=None):
    out = out or (sys.argv[1] if len(sys.argv) > 1 else "build/gen/wavetables.h")
    tables = build()
    caps = ", ".join("%d" % c for c, _ in LEVELS)
    lens = ", ".join("%d" % n for _, n in LEVELS)
    offs = ", ".join("%d" % o for o in level_offsets())
    lines = ["/* SPDX-License-Identifier: MPL-2.0 */",
             "/* generated by tools/gen_wavetables.py: %d tables x %d frames, each frame at %d pitch levels (%s "
             "samples); do not edit */" % (len(GEN), FRAMES, len(LEVELS), lens),
             "#pragma once", "#include <stdint.h>",
             "#define WT_NTABLE %d" % len(GEN), "#define WT_NFRAME %d" % FRAMES,
             "#define WT_N %d                     /* level 0's length */" % N,
             "#define WT_NLEVEL %d" % len(LEVELS),
             "#define WT_FRAME %d                 /* a frame's stride: its levels back to back */" % FRAME_STRIDE,
             "#define WT_FADE_LO %.2ff            /* a level whole while rate x cap < this, gone by WT_FADE_HI */" % FADE_LO,
             "#define WT_FADE_HI %.2ff" % FADE_HI,
             "static const uint16_t WT_CAP[WT_NLEVEL] = {%s};   /* the harmonics each level keeps */" % caps,
             "static const uint16_t WT_LEN[WT_NLEVEL] = {%s};" % lens,
             "static const uint16_t WT_OFF[WT_NLEVEL] = {%s};   /* each level's start in a frame */" % offs,
             "/* each table's levels played back by 1 / their storage gain (tools/gen_wavetables.py level_gains) */",
             "static const float WT_UNGAIN[WT_NTABLE][WT_NLEVEL] = {" +
             ", ".join("{" + ", ".join("%.7ff" % (1.0 / g) for g in gs) + "}" for gs in level_gains()) + "};",
             ]
    data = ["/* SPDX-License-Identifier: MPL-2.0 */",
            "/* generated by tools/gen_wavetables.py, beside wavetables.h: the tables' bytes, for the host's tests and tools "
            "(the firmware reads the resource region's copy); do not edit */",
            "#pragma once", '#include "wavetables.h"',
            "/* static: a host test that includes this and links synth.c gets no second definition */",
            "static const int8_t WT[%d][%d][%d] = {" % (len(GEN), FRAMES, FRAME_STRIDE)]
    lines_hdr, lines = lines, data
    for ti, frames in enumerate(tables):
        lines.append("{ /* %s */" % TABLES[ti])
        for f in range(FRAMES):
            vals = [v for lv in frames[f] for v in lv]
            rows = []
            for i in range(0, len(vals), 16):
                rows.append(",".join("%d" % v for v in vals[i:i + 16]))
            lines.append("{" + ",\n".join(rows) + "},")
        lines.append("},")
    lines.append("};")
    gen_out.write(out, "\n".join(lines_hdr) + "\n")
    gen_out.write(os.path.join(os.path.dirname(out) or ".", "wavetables_data.h"), "\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
