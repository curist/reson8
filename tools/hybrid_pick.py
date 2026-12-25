# SPDX-License-Identifier: MPL-2.0
"""Re-cut the guitars' contacts from the original 48 kHz Meta Steel Guitar WAVs.
Run with uv run --with numpy --with scipy python tools/hybrid_pick.py WAV_DIR OUT_DIR.
Only needed to rebuild the committed source samples. See tools/hybrid/steel/SOURCE.txt.
"""
import hashlib
import sys
from pathlib import Path

import numpy as np
from scipy.io import wavfile
from scipy.signal import butter, resample_poly, sosfilt

# End just before the pitched attack, in ms. Four short releases, then four sustained brushes.
CUTS = (("D_Vel03_G3", 25), ("G_Vel03_Cs4", 28), ("D_Vel03_Fs3", 25), ("A_Vel03_Gs3", 41),
        ("LowE_Vel02_D3", 31), ("LowE_Vel03_A2", 121), ("B_Vel03_F5", 49), ("LowE_Vel02_As2", 71))


def scrape(y, take):
    """Shape the recorded friction into a pick catching and slipping across a winding."""
    # Give each stroke a different travel speed and edge resonance. The small
    # irregularities keep the roughly 29 ms sweep from becoming a pitched buzz.
    start, finish, edge = ((190, 640, 4200), (310, 890, 5300),
                           (720, 260, 4700), (240, 760, 3800))[take]
    t = np.arange(len(y)) / 22050
    travel = np.linspace(0, 1, len(y))
    rate = start + (finish - start) * travel
    rate *= 1 + 0.19 * np.sin(2 * np.pi * 117 * t + take) + 0.11 * np.sin(2 * np.pi * 213 * t)
    phase = np.cumsum(rate) / 22050
    # Each slip briefly opens up the bright part of the actual recording.
    # A short, damped click marks the leading edge of that same slip.
    slip = np.exp(-6 * (phase % 1))
    bright = np.diff(y, prepend=y[0])
    bright /= np.sqrt(np.mean(bright ** 2))
    ring = np.exp(-3100 * t[:40]) * np.sin(2 * np.pi * edge * t[:40])
    clicks = np.convolve(np.maximum(0, np.diff(slip, prepend=0)), ring)[:len(y)]
    return 0.28 * y / np.sqrt(np.mean(y ** 2)) + (0.22 + 2.5 * slip) * bright + 1.8 * clicks


def main(src, out):
    pcm = bytearray()
    credits = ["Contacts from Meta Steel Guitar, CC0 1.0 (release and archive in SOURCE.txt).",
               "tools/hybrid_pick.py, in playback order. End in ms, source file and SHA-256.", ""]
    for i, (name, end) in enumerate(CUTS):
        path = src / f"INSGuitarSteel_String{name}_01.wav"
        rate, data = wavfile.read(path)
        if rate != 48000 or data.ndim != 2 or len(data) < end * 48:
            raise ValueError(path)
        n = 192 if i < 4 else 640
        # Reject the moving string's low modes. Stop before resampling so no pitched
        # audio beyond the cut can bleed backwards through the resampler.
        x = data[:end * 48].astype(float).mean(axis=1)
        hp = butter(3, 1200 if i < 4 else 950, btype="highpass", fs=rate, output="sos")
        y = resample_poly(sosfilt(hp, x), 147, 320)[-n:]
        if len(y) != n or not np.any(np.diff(y)):
            raise ValueError(path)
        if i >= 4:
            # Soft-limit the catches before fading the edges. This keeps even the
            # lighter ridges audible within the same signed-byte playback range.
            y = np.tanh(0.38 * scrape(y, i - 4))
        y[:24] *= np.linspace(0, 1, 24)
        y[-16:] *= np.linspace(1, 0, 16)
        peak, rms = np.max(np.abs(y)), np.sqrt(np.mean(y * y))
        if not rms > 0:
            raise ValueError(path)
        target = 22 if i < 4 else 32
        pcm.extend(np.rint(y * min(120 / peak, target / rms)).astype('i1').tobytes())
        credits.append(f"{end:3}  {path.name}  {hashlib.sha256(path.read_bytes()).hexdigest()}")
    out.mkdir(parents=True, exist_ok=True)
    (out / 'pick.pcm').write_bytes(pcm)
    (out / 'PICK.txt').write_text("\n".join(credits) + "\n")


if __name__ == "__main__":
    main(Path(sys.argv[1]), Path(sys.argv[2]))
