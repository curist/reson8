#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""VOX's constant data (the source-filter voice, spec docs/superpowers/specs/2026-12-20-vox-source-filter-design.md
§5.3, §6.1; the cost spike's step 1): the band-limited glottal table, the breath's flow table, the vowel table and the
coefficients a run would otherwise take an exp or a cosine for. No numpy: a plain DFT.

    tools/gen_vox.py build/gen/vox_tab.h [--region FILE] [--c-table FILE]

vox_tab.h carries the level offsets and lengths, the constants, VOX_FLOW and VOX_VOWEL; the glottal levels themselves
live in the resource region's run B (--region FILE writes their Q15 little-endian bytes; tools/gen_instruments.py --vox
places them there, 4-aligned). --c-table FILE compiles the same levels into a host-only array for the byte-equivalence
check (tests/host/vox_test.c), never in the firmware.

The glottal source is record 94's SF core (build/vox-round/eng_sf.py): the Rosenberg flow (opening 40 %, closing 16 %
of the period), differentiated (radiation), its harmonics rolled off from 8.5 to 10 kHz. One level an octave from
32 Hz (F0: 32, 64 .. 2,048 Hz), each built for its own base pitch; Q15 under one gain for every level
(VOX_GLOT_GAIN gives the fundamental's amplitude 1), with one guard sample a level. A run reads two neighbouring
levels linearly and crossfades them by where the pitch sits in its octave.

Task 2's alias search (tools/vox_twin.py --alias) chose the lengths and each level's harmonic ceiling: levels 2 and 3
keep double the step 1 length (1,024 / 512 / 512 / 256 / 128 / 128 / 128 samples) and the ceilings hold harmonics
1..312 / 78 / 39 / 29 / 9 / 9 / 4 (all, 1/2, 1/2, 3/4, 1/2, all, all of what each holds): 2,695 int16, 5,390 B, the
smallest passing table within run B's ~6.5 KB budget (-60 dBc at every semitone MIDI 33-84), linear winning over the
cubic read's 5,418 B. LEVELS, CEILINGS and READ below are its result.

The vowels keep the spike's frequencies and bandwidths with the levels chosen in record 94 §9.
The header holds log2 Hz, Hz and linear gain respectively."""
import cmath
import functools
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_out  # noqa: E402

SR = 22050.0                                     # VOX renders at half the output rate (spec §6.4)
F0 = [32.0 * 2 ** i for i in range(7)]           # the seven octave levels' base pitches
BASE_N = (1024, 512, 256, 128, 128, 128, 128)    # the step 1 lengths: the alias search's reference table
# Task 2's choice (tools/vox_twin.py --alias): the smallest set within the ~6.5 KB budget passing -60 dBc at every
# semitone MIDI 33-84; linear wins at 5,390 B against cubic's 5,418 B (the same lengths, cubic's 28 B more guards).
# Levels 2 and 3 double their lengths; the ceilings keep harmonics 1..312 / 78 / 39 / 29 / 9 / 9 / 4 (all, 1/2, 1/2,
# 3/4, 1/2, all, all of what each holds).
LEVELS = list(zip(F0, (1024, 512, 512, 256, 128, 128, 128)))   # the chosen lengths (f0, n)
CEILINGS = [312, 78, 39, 29, 9, 9, 4]            # each level's highest kept harmonic
READ = "linear"                                  # "linear" (one trailing guard a level) or "cubic" (3 guards)
LEN_MULT = (1, 2)                                # the alias search's length choices a level
CEIL_FRACS = ((1, 1), (7, 8), (3, 4), (5, 8), (1, 2))   # its harmonic ceilings, of what a level holds today
GUARDS = {"linear": 1, "cubic": 3}               # guard samples a level: linear one after; cubic one before, two after
TOP, ROLL = 10000.0, 1500.0                      # harmonics to 10 kHz, rolled off over the 1.5 kHz under it
P = 4096                                         # the DFT's points over one period
# Resonator gains in dB. The higher F2 of e and i needs more lift through the source's tilt.
VOWELS = [("u", (340, 700, 2600), (60, 70, 130), (-3, -12, -14)),
          ("o", (460, 830, 2700), (75, 85, 120), (-3, -6, -9)),
          ("a", (700, 1150, 2700), (90, 100, 130), (0, -5, -8)),
          ("e", (440, 1800, 2650), (70, 90, 120), (-4, -3, -11)),
          ("i", (310, 2050, 2900), (55, 100, 130), (-3, -2, -9))]


def flow(p):
    """Rosenberg glottal flow over one period (p in 0..1)"""
    p %= 1.0
    tp, tn = 0.40, 0.16
    if p < tp:
        return 0.5 * (1.0 - math.cos(math.pi * p / tp))
    if p < tp + tn:
        return math.cos(math.pi * (p - tp) / (2.0 * tn))
    return 0.0


@functools.lru_cache(maxsize=None)
def harmonics(kmax):
    """the flow derivative's complex harmonics 1..kmax, the fundamental's magnitude 1 (eng_sf.py's _C)"""
    x = [flow(n / P) for n in range(P)]
    cs = [cmath.exp(-2j * math.pi * n / P) for n in range(P)]
    c = [0j]
    for k in range(1, kmax + 1):
        s = sum(x[n] * cs[(k * n) % P] for n in range(P)) / P
        c.append(s * 2j * math.pi * k)
    a1 = abs(c[1])
    return tuple(v / a1 for v in c)


def held(f0, n):
    """the harmonics a level of n samples at base pitch f0 holds: (k, its band-limit roll-off gain), k ascending"""
    out = []
    for k in range(1, n // 2):
        g = (TOP - k * f0) / ROLL
        if g <= 0.0:
            break
        out.append((k, g if g < 1.0 else 1.0))
    return out


def ceiling_ks(f0, n, frac):
    """a level's kept harmonics under the ceiling `frac` (a (num, den) share of what it holds)"""
    ks = held(f0, n)
    return ks[:len(ks) * frac[0] // frac[1]]


def level(c, f0, n, kmax=None):
    """one level: n samples of the band-limited derivative at base pitch f0, the fundamental's amplitude 1;
    kmax keeps harmonics 1..kmax (None: all the level holds)"""
    ks = held(f0, n)
    if kmax is not None:
        ks = ks[:kmax]
    return [sum(g * abs(c[k]) * math.cos(2.0 * math.pi * k * i / n + cmath.phase(c[k])) for k, g in ks)
            for i in range(n)]


def make_table(read=None, lens=None, ceils=None, q=None):
    """the Q15 glottal table as the C and the twin read it:
    read    "linear" (one trailing guard a level) or "cubic" (the 4-point Hermite: one guard before and two after)
    lens    the seven levels' sample counts (default: the chosen LEVELS)
    ceils   each level's highest kept harmonic, None for all it holds (default: the chosen CEILINGS)
    q       the Q15 scale (default: 32767 / the loudest sample of these levels)
    Returns raw (each level's unguarded samples), data (the flat C array with its guards), offs (each level's first
    sample in data), bits (each length's log2), q, gain, guards, read, lens and ceils."""
    read = READ if read is None else read
    if read not in GUARDS:
        raise ValueError(f"gen_vox.make_table: unknown read {read!r} (linear or cubic)")
    lens = tuple(n for _, n in LEVELS) if lens is None else tuple(lens)
    ceils = CEILINGS if ceils is None else tuple(ceils)
    if len(lens) != len(F0) or len(ceils) != len(F0):
        raise ValueError("gen_vox.make_table: lens and ceils are one entry a level")
    c = harmonics(max(len(held(f0, n)) for f0, n in zip(F0, lens)))
    tabs = [level(c, f0, n, km) for f0, n, km in zip(F0, lens, ceils)]
    if q is None:
        peak = max(abs(v) for t in tabs for v in t)
        q = 32767.0 / peak
    raw = [[int(round(v * q)) for v in t] for t in tabs]
    if max(abs(v) for lv in raw for v in lv) > 32767:
        raise ValueError(f"gen_vox.make_table: the table overflows int16 at Q {q!r}")
    data, offs = [], []
    for lv in raw:
        if read == "cubic":
            offs.append(len(data) + 1)
            data += [lv[-1]] + lv + [lv[0], lv[1]]
        else:
            offs.append(len(data))
            data += lv + [lv[0]]
    return dict(read=read, lens=lens, ceils=ceils, raw=raw, data=data, offs=offs, bits=[int(math.log2(n)) for n in lens],
                q=q, gain=1.0 / q, guards=GUARDS[read])


@functools.lru_cache(maxsize=1)
def base_q():
    """the alias search's fixed Q15 scale: the step 1 table's (its lengths, no ceiling cuts)"""
    return make_table(read="linear", lens=BASE_N, ceils=[None] * len(F0))["q"]


def biquad_lp(fc, q):
    """a two-pole all-pole low-pass, y = g x + k1 y1 + k2 y2, unit gain at DC (the breath's 6 kHz)"""
    w = 2.0 * math.pi * fc / SR
    r = math.exp(-w / (2.0 * q))
    k1 = 2.0 * r * math.cos(w * math.sqrt(max(1.0 - 1.0 / (4.0 * q * q), 0.0)))
    k2 = -r * r
    return 1.0 - k1 - k2, k1, k2


def main(out, region=None, c_table=None):
    tab = make_table()
    data, offs = tab["data"], tab["offs"]
    q = tab["q"]
    lp = biquad_lp(6000.0, 0.7071)
    hp = math.exp(-2.0 * math.pi * 400.0 / SR)
    chunk = 32.0 / SR                             # (a 64-frame chunk at 44.1 kHz)
    guards = ("one guard sample before and two after each level (the 4-point cubic read)"
              if tab["read"] == "cubic" else "one guard sample after each level (the linear read)")
    L = ["/* generated by tools/gen_vox.py: VOX's tables (the cost spike, record 94's SF core) */", "#pragma once",
         "#include <stdint.h>", "",
         f"#define VOX_NLEVEL {len(LEVELS)}",
         f"#define VOX_GLOT_BYTES {2 * len(data)}u    /* the glottal levels in the resource region: Q15 int16, little-endian */",
         f"#define VOX_GLOT_GAIN {1.0 / q:.9e}f    /* a table's Q15 to the fundamental's amplitude 1 */",
         f"#define VOX_HP_A {hp:.9f}f           /* the breath's one-pole high-pass at 400 Hz */",
         f"#define VOX_LP_G {lp[0]:.9f}f           /* the breath's two-pole low-pass at 6 kHz, Q 0.707 */",
         f"#define VOX_LP_K1 {lp[1]:.9f}f",
         f"#define VOX_LP_K2 {lp[2]:.9f}f",
         f"#define VOX_K_TRACK {1.0 - math.exp(-chunk / 0.060):.9f}f     /* the 60 ms level tracker, a chunk */",
         f"#define VOX_K_JIT {1.0 - math.exp(-2.0 * math.pi * 25.0 * chunk):.9f}f      /* jitter's 25 Hz, a chunk */",
         f"#define VOX_K_SHIM {1.0 - math.exp(-2.0 * math.pi * 18.0 * chunk):.9f}f     /* shimmer's 18 Hz */",
         f"#define VOX_K_WAN {1.0 - math.exp(-2.0 * math.pi * 1.0 * chunk):.9f}f      /* the pitch wander's 1 Hz */",
         f"#define VOX_K_FWAN {1.0 - math.exp(-2.0 * math.pi * 0.4 * chunk):.9f}f     /* the formants' 0.4 Hz */",
         f"#define VOX_K_DRIFT {1.0 - math.exp(-2.0 * math.pi * 0.6 * chunk):.9f}f    /* the vibrato's drift */", "",
         f"/* each level's offset in the glottal table (samples; its first sample; {guards}) and its length's log2 */",
         "static const uint16_t VOX_LVL_AT[VOX_NLEVEL] = {" + ", ".join(str(o) for o in offs) + "};",
         "static const uint8_t VOX_LVL_BITS[VOX_NLEVEL] = {" + ", ".join(str(b) for b in tab["bits"]) + "};", "",
         "/* the flow over a period, 64 points: the breath's glottal gating */",
         "static const float VOX_FLOW[64] = {"]
    fl = [flow(i / 64.0) for i in range(64)]
    for i in range(0, 64, 8):
        L.append("    " + ", ".join(f"{v:.6f}f" for v in fl[i:i + 8]) + ",")
    L += ["};", "", "/* the vowels u, o, a, e, i: F1..F3 in log2 Hz, BW1..BW3 in Hz, the three levels (linear) */",
          "static const float VOX_VOWEL[5][9] = {"]
    for name, f, bw, db in VOWELS:
        row = [math.log2(x) for x in f] + list(map(float, bw)) + [10 ** (d / 20.0) for d in db]
        L.append("    {" + ", ".join(f"{v:.6f}f" for v in row) + "},   /* " + name + " */")
    L += ["};", ""]
    gen_out.write(out, "\n".join(L))
    if region:
        gen_out.write(region, struct.pack(f"<{len(data)}h", *data))
    if c_table:
        T = ["/* generated by tools/gen_vox.py --c-table: the glottal table's levels compiled, host-only (the byte-equivalence\n"
             " * check, tests/host/vox_test.c; never in the firmware) */", "#pragma once", "#include <stdint.h>", "",
             f"static const int16_t VOX_GLOT_REF[{len(data)}] = {{"]
        for i in range(0, len(data), 16):
            T.append("    " + ", ".join(str(v) for v in data[i:i + 16]) + ",")
        T += ["};", ""]
        gen_out.write(c_table, "\n".join(T))


if __name__ == "__main__":
    args = sys.argv[1:]
    out, region, c_table = None, None, None
    i = 0
    while i < len(args):
        if args[i] == "--region":
            if i + 1 >= len(args) or region is not None:
                sys.exit(__doc__)
            region = args[i + 1]
            i += 2
        elif args[i] == "--c-table":
            if i + 1 >= len(args) or c_table is not None:
                sys.exit(__doc__)
            c_table = args[i + 1]
            i += 2
        elif out is None:
            out = args[i]
            i += 1
        else:
            sys.exit(__doc__)
    if out is None:
        sys.exit(__doc__)
    main(out, region, c_table)
