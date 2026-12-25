# SPDX-License-Identifier: MPL-2.0
"""The held family's reference model: the analysis of the 2026-11-18 sustain spike (four blind rounds, record
docs/reson8/37-held-spike-2026-11-18.md), promoted from the git-ignored build/sustain-spike/make.py. The design is
docs/superpowers/specs/2026-11-18-hybrid-held-instruments-design.md; §4 is the model these functions measure for.

  track(y, midi)    f0, the fundamental's phase, each harmonic's amplitude through a heterodyne that follows it, the steady
                    window (the spike's `analyse`)
  motion(tr)        the vibrato's rate and depth, each harmonic's level against the pitch (the flicker), and the slow
                    wander of pitch and level (the spike's `measure_motion`)
  held_levels(tr)   each harmonic's RMS amplitude over the steady window (the spike's `held_levels`)
  het(y, tr, n)     harmonic n's complex heterodyne, following n phi1 (2 |het| is its `amps` row), through
                    period_kernel (a fractional two-period triangle: no leak between harmonics)
  floor(y, tr)      each harmonic's band's noise floor, from the spectrum halfway between the harmonics
  over_floor(y, tr) which harmonics a held set may keep: held FLOOR_DB or more over their band's floor

Nothing here renders: the renderer is tools/hybrid_cal.py's. `y` is a signal at hybrid_spike.SR (22,050 Hz), as
`hybrid_spike.load` makes it. Python + numpy only."""
import math
import pathlib
import sys

import numpy as np

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import hybrid_spike as hs  # noqa: E402

SR = hs.SR

# the spike's constants (design §4): the model's, so the calibration and the C voice answer to them
GLIDE = 0.30             # s: a partial's level, linear in dB from its join level to its held level
ONSET = 0.25             # s after the note's onset: the vibrato is 0 until here ...
FULL = 0.60              # ... and at full depth from here (a linear rise between)
FLICK_MAX_DB = 6.0       # the flicker's clamp: g_k * vibrato, at most this either way
WANDER = (0.05, 0.2)     # the breath's relative wander of the vibrato's rate and depth (n1, n2)
LP_HZ = (0.7, 0.5, 0.4, 0.6)   # the four breath noises' low-pass corners: rate, depth, pitch drift, level drift
SLOW_C_MAX = 5.0         # cents: the slow pitch drift's clamp
SLOW_DB = (0.4, 1.5)     # dB: the slow level drift's clamp (low, high)

_WIN0, _WIN1_MAX, _WIN1_TAIL = 0.6, 2.2, 0.4   # the steady window: 0.6 s to min(2.2 s, the recording's length - 0.4 s)
_PAD = 1 << 19           # the pitch search's FFT
_FMAX = 10000.0          # harmonics are tracked up to this (and 0.45 SR)

# a held set keeps a harmonic only where it stands over the recording's noise (the plan's Task 5a, as the review
# corrected it): its held level at least FLOOR_DB over its band's noise floor (`floor`), so the sinusoid holds at least
# half its band's power and the tail renders it within 3 dB of its own level. A band at the floor is noise, which a
# steady partial would turn into a whistle. White noise alone reads within +-1.5 dB of its floor (the synthetic tests),
# so 3 dB is twice that. (What Task 5a first took for the flute's breath at its harmonics was the integer-period box's
# leak of the fundamental, period_kernel's docstring; with the kernel, the VSCO flute's bands between its harmonics
# read 34 to 87 dB under the fundamental, and its zones keep 4 to 12 harmonics: Task 5a's report.)
FLOOR_DB = 3.0
_FLOOR_BAND = 0.1        # floor: the spectrum within +-0.1 f0 of each half-harmonic, clear of a 20-cent vibrato to n 30


def box(z, n):
    """a moving average of n points, the same length"""
    return np.convolve(z, np.ones(n) / n, mode="same")


def period_kernel(f0):
    """the heterodyne's low-pass: a box exactly one period (SR / f0 samples, fractional: each tap its sample's overlap
    with the period) convolved with itself, a triangle two periods wide, gain 1. A box nulls only the frequencies its
    width divides, so an integer-period box (round(SR / f0), Task 1's) leaks a harmonic into its neighbours' bands:
    33 samples for E5's 33.46 pass the fundamental up to -35 dB into the harmonics' bands, 13 for A5's 12.53 -27 dB; against
    harmonics 40 to 70 dB under the fundamental that leak was most of what a weak harmonic read. The fractional box
    nulls every multiple of f0 (to its taps' aliasing) and the second pass squares its response: the worst leak at a
    multiple of f0 is under -100 dB to 440 Hz, -83 dB at E5, -70 dB at C7, and -62 dB even 20 cents off the multiple
    (a vibrato the phase would not follow). Its noise bandwidth is about two thirds of f0."""
    P = SR / f0
    h = int(math.ceil(P / 2 + 0.5))
    i = np.arange(-h, h + 1)
    k = np.clip(np.minimum(i + 0.5, P / 2) - np.maximum(i - 0.5, -P / 2), 0.0, None)
    k = np.convolve(k, k)
    return k / k.sum()


def lowpass(z, k):
    """z through the kernel k (odd, symmetric), the same length"""
    return np.convolve(z, k, mode="same")


def track(y, midi):
    """f0 (Hz; the best of +-80 cents around `midi`'s pitch by the first five harmonics' spectrum over the steady
    window), `fin` (the instantaneous f0 per sample, from the strongest of the first four harmonics' phase, smoothed
    20 ms), `phi1` (the fundamental's phase, vibrato and all), `amps` ([nmax, len(y)]: each harmonic's amplitude
    through a heterodyne that follows `phi1`: 2 |het|), `w` (the steady window, s), `nmax` (harmonics below 10 kHz and
    0.45 SR), `kern` (the heterodyne's low-pass, period_kernel's)."""
    span = len(y) / SR
    w0, w1 = _WIN0, min(_WIN1_MAX, span - _WIN1_TAIL)
    seg = y[int(w0 * SR):int(w1 * SR)]
    s = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), _PAD))
    fr = np.fft.rfftfreq(_PAD, 1.0 / SR)
    nom = 440.0 * 2 ** ((midi - 69) / 12)
    cands = nom * 2 ** (np.linspace(-80, 80, 1601) / 1200)
    sc = [sum(np.interp(h * c, fr, s) for h in range(1, 6)) for c in cands]
    f0 = float(cands[int(np.argmax(sc))])
    nmax = int(min(_FMAX, 0.45 * SR) // f0)
    t = np.arange(len(y))
    lv = [float(np.interp(n * f0, fr, s)) for n in range(1, min(nmax, 4) + 1)]
    ns = 1 + int(np.argmax(lv))                       # the strongest of the first four: the pitch tracker's
    kern = period_kernel(f0)
    z = lowpass(y * np.exp(-2j * np.pi * ns * f0 / SR * t), kern)
    ph = np.unwrap(np.angle(z)) + 2 * np.pi * ns * f0 / SR * t
    fin = box(np.gradient(ph) * SR / (2 * np.pi * ns), int(0.02 * SR))
    phi1 = ph / ns
    tr = dict(f0=f0, fin=fin, phi1=phi1, w=(w0, w1), nmax=nmax, kern=kern)
    tr["amps"] = np.array([2 * np.abs(het(y, tr, n)) for n in range(1, nmax + 1)])
    return tr


def het(y, tr, n, phi=None):
    """harmonic n's complex heterodyne: y against n phi (phi1 unless given), a period's moving average (its amplitude
    is 2 |het|, its phase against n phi is arg het: steady for a partial locked to the fundamental, wandering for
    noise)"""
    return lowpass(y * np.exp(-1j * n * (tr["phi1"] if phi is None else phi)), tr["kern"])


def motion(tr):
    """over the steady window, on a 5 ms grid with a 300 ms moving average taken off: `rate` (Hz, the spectral peak
    of the pitch between 3.5 and 8.5 Hz), `depth` (cents, the vibrato's amplitude: sqrt 2 times the standard deviation, corrected for the 300 ms average's own gain; `depth_spike` is the uncorrected figure the blind rounds' scripts used, 1.17 times it at 5.5 Hz), `g` (dB per cent, one a
    harmonic: the regression of its level on the pitch), `slow_c` (cents) and `slow_db` (dB): the standard deviations of
    the 300 ms average of the pitch and of the summed level, the slow wander a held note has"""
    w0, w1 = tr["w"]
    i0, i1 = int(w0 * SR), int(w1 * SR)
    cents = 1200 * np.log2(np.maximum(tr["fin"][i0:i1], 1.0) / tr["f0"])
    hop = SR // 200
    c = cents[::hop]
    sl = box(c, 60)
    vib = (c - sl)[30:-30]
    spec = np.abs(np.fft.rfft(vib * np.hanning(len(vib)), 8192))
    fr = np.fft.rfftfreq(8192, hop / SR)
    band = (fr > 3.5) & (fr < 8.5)
    rate = float(fr[band][np.argmax(spec[band])])
    raw = float(math.sqrt(2) * vib.std())
    # the 300 ms average takes the vibrato's own movement off too: its box has gain H at the vibrato's rate (negative
    # above 3.3 Hz), so c - sl is 1 - H times the vibrato. The spike used `raw` (16 % over at 5.5 Hz); `depth` divides it out
    n, h = 60, 1.0 / hop * SR
    H = math.sin(math.pi * rate * n / h) / (n * math.sin(math.pi * rate / h))
    depth = raw / (1.0 - H)
    g, tot = [], None
    for a in tr["amps"]:
        d = 20 * np.log10(a[i0:i1][::hop] + 1e-9)
        dv = (d - box(d, 60))[30:-30]
        g.append(float(np.dot(dv, vib) / (np.dot(vib, vib) + 1e-12)))
        p = a[i0:i1][::hop] ** 2
        tot = p if tot is None else tot + p
    td = 10 * np.log10(tot + 1e-18)
    return dict(rate=rate, depth=depth, depth_spike=raw, g=np.array(g), slow_c=float(sl[30:-30].std()),
                slow_db=float(box(td, 60)[30:-30].std()))


def held_levels(tr):
    """each harmonic's RMS amplitude over the steady window"""
    w0, w1 = tr["w"]
    return np.sqrt(np.mean(tr["amps"][:, int(w0 * SR):int(w1 * SR)] ** 2, axis=1))


def floor(y, tr):
    """each harmonic's band's noise floor, as an amplitude in held_levels' units: the noise the heterodyne passes
    (its kernel's sum of squares) at the power density the steady window's spectrum has between the harmonics (the
    median of the Hann-windowed spectrum within _FLOOR_BAND f0 of (n - 1/2) f0 and (n + 1/2) f0, over ln 2: a noise
    bin's power is exponential). Halfway between harmonics there is only noise: the kernel has no response at the
    harmonic spacing to leak into a band, and the long window's sidelobes are 100 dB down by then"""
    w0, w1 = tr["w"]
    seg = y[int(w0 * SR):int(w1 * SR)]
    win = np.hanning(len(seg))
    p = np.abs(np.fft.rfft(seg * win)) ** 2 / np.sum(win ** 2)     # the noise's variance, per sample
    fr = np.fft.rfftfreq(len(seg), 1.0 / SR)
    f0, k2 = tr["f0"], float(np.sum(tr["kern"] ** 2))
    out = []
    for n in range(1, tr["nmax"] + 1):
        sel = (np.abs(fr - (n - 0.5) * f0) <= _FLOOR_BAND * f0) | (np.abs(fr - (n + 0.5) * f0) <= _FLOOR_BAND * f0)
        out.append(2 * math.sqrt(float(np.median(p[sel])) / math.log(2) * k2))
    return np.array(out)


def over_floor(y, tr, fl=None):
    """the harmonics a held set may keep (a bool a harmonic): the held level at least FLOOR_DB over the band's floor
    (`fl`: floor(y, tr), when the caller has it). `y` is the signal `tr` tracked"""
    fl = floor(y, tr) if fl is None else fl
    return 20 * np.log10(np.maximum(held_levels(tr), 1e-30) / np.maximum(fl, 1e-30)) >= FLOOR_DB
