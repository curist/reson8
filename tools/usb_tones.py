#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The stereo USB input (SETTINGS' USB AUDIO at stereo) checked with tones, on an FM-1, at 48 and at 44.1 kHz.

  uv run --with numpy --with sounddevice --with mido --with python-rtmidi python tools/usb_tones.py
  uv run --with numpy python tools/usb_tones.py --files 44100=a.wav 48000=b.wav     (recordings made before)
  uv run --with numpy python tools/usb_tones.py --host                              (the reference alone, no FM-1)

First, by hand: transport stopped, the project saved; SETTINGS: AUDIO TO USB, USB AUDIO stereo (the FM-1 leaves USB for
about a second); no other program may have the FM-1's input open.

It sends a project of one pm track by audition (tools/audition.py: opened from RAM, the store never written), plays the
notes of NOTES on it over USB MIDI, records the FM-1's two channels at each rate and ends the audition. The recording
refuses a rate the device does not run at itself, so nothing on the computer converts. The host simulator must be the
firmware's own (make host): it renders the same notes, and that is the reference.

The FM-1 has no perfect sine: pm at bright 0 is one within about -60 dB, its other parts the quick sine's, folded. They
are the same in the reference, so each is found there and fitted in the recording too. The report, a tone each:
  level     dBFS, and against the reference
  residue   what is left without the tone and without the reference's own parts, dB under the tone: the conversion's
  whole     what is left without the tone alone, and the same of the reference
and from the first tone, held HOLD seconds: frames missing or repeated (steps of its phase), and the longest run of
one same value (the ring ran dry: its last frame is held).
Exit 0: every level within 0.5 dB, no frame lost, and at 44.1 kHz a residue under -78 dB (the samples pass as they are;
at 48 kHz it is the converter's figure, reported, not judged)."""
from __future__ import annotations

import argparse
import subprocess
import sys
import time
import wave
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
HOST = ROOT / "build/app/host/reson8_host"
OUT = ROOT / "build/usb_tones"
TRK = 2                                             # the project's track, and its MIDI channel
NOTES = (71, 99, 109, 116, 121)                     # at octave 3: 0.99, 4.98, 8.87, 13.3 and 17.7 kHz
HOLD, LEN, GAP = 60.0, 3.0, 0.5                     # seconds: the first tone, the others, between them
PROJECT = ["wait 300", "projnew", *(f"knob {TRK} {k}" for k in (
    "engine pm", "e1 0", "e3 0", "e4 0", "a 0", "s 127", "cut 127", "res 0", "volume 127", "level 127", "send1 0", "send2 0",
    "ctype 0", "oct 3"))]


def die(why: str) -> None:
    sys.exit(f"usb_tones: {why}")


def host(lines: list[str], work: Path) -> None:
    if not HOST.exists():
        die("no host simulator: make host")
    work.mkdir(parents=True, exist_ok=True)
    (work / "run.xy").write_text("\n".join(lines) + "\n")
    r = subprocess.run([str(HOST), str(work / "run.xy"), str(work)], capture_output=True, text=True)
    if r.returncode or "FAIL" in r.stdout:
        die(f"the simulator refused {work / 'run.xy'}:\n{(r.stdout + r.stderr)[-800:]}")


def reference() -> np.ndarray:
    """the notes, each LEN seconds, as the firmware renders them: the master's left channel"""
    s = [*PROJECT, "master 4096", "wait 500", "usbwav ref.wav"]
    for n in NOTES:
        s += [f"midi {0x90 + TRK - 1:02X} {n:02X} 64", f"wait {int(LEN * 1000)}",
              f"midi {0x80 + TRK - 1:02X} {n:02X} 00", f"wait {int(GAP * 1000)}"]
    host([*s, "usbwavstop"], OUT)
    return read(OUT / "ref.wav")[1]


def read(path: Path) -> tuple[int, np.ndarray]:
    with wave.open(str(path)) as w:
        if w.getsampwidth() != 2:
            die(f"{path}: 16-bit PCM only")
        x = np.frombuffer(w.readframes(w.getnframes()), "<i2").reshape(-1, w.getnchannels())
        return w.getframerate(), x[:, 0] / 32768.0


def tones(x: np.ndarray, fs: int) -> list[np.ndarray]:
    """each note's steady part: the stretches over -50 dBFS, 0.3 s off each end"""
    b = fs // 50
    loud = np.sqrt((x[:len(x) // b * b].reshape(-1, b) ** 2).mean(1)) > 10 ** (-50 / 20)
    edge = np.flatnonzero(np.diff(np.r_[0, loud, 0]))
    runs = [(s * b, e * b) for s, e in zip(edge[::2], edge[1::2]) if (e - s) * b > fs]
    if len(runs) != len(NOTES):
        die(f"{len(runs)} tones found, not {len(NOTES)} (a long gap in the sound, or another sound over them)")
    return [x[s + int(.3 * fs):e - int(.3 * fs)] for s, e in runs]


def basis(n: int, freqs) -> np.ndarray:
    t = 2 * np.pi * np.arange(n)[:, None] * np.asarray(freqs)[None, :]
    return np.hstack([np.cos(t), np.sin(t), np.ones((n, 1))])


def left(s: np.ndarray, freqs) -> tuple[np.ndarray, np.ndarray]:
    m = basis(len(s), freqs)
    q = np.linalg.lstsq(m, s, rcond=None)[0]
    return s - m @ q, q


def pitch(s: np.ndarray) -> float:
    """the strongest part's frequency, cycles a frame: the spectrum's peak, then its phase's slope"""
    w = np.hanning(len(s))
    f = float(np.argmax(np.abs(np.fft.rfft(s * w)))) / len(s)
    h = len(s) // 2
    for d in (h // 16, h // 4, h):                  # (each step's error well inside the next one's half turn)
        def ph(at: int) -> float:
            k = np.arange(at, at + h)
            return float(np.angle(np.sum(s[k] * np.hanning(h) * np.exp(-2j * np.pi * f * k))))
        e = ph(d) - ph(0)
        f += ((e + np.pi) % (2 * np.pi) - np.pi) / (2 * np.pi * d)
    return f


def parts(s: np.ndarray, f: float, most: int = 40) -> list[float]:
    """the other parts' frequencies, as multiples of the tone's: the peaks over -95 dB of it"""
    r, q = left(s, [f])
    w = np.blackman(len(r))
    a = np.abs(np.fft.rfft(r * w)) * 2 / w.sum() / np.hypot(q[0], q[1])
    at = [i for i in range(3, len(a) - 3) if a[i] > 10 ** (-95 / 20) and a[i] == a[i - 3:i + 4].max()]
    out = []
    for i in sorted(at, key=lambda i: -a[i])[:most]:
        y0, y1, y2 = np.log(a[i - 1:i + 2] + 1e-12)
        out.append((i + 0.5 * (y0 - y2) / (y0 - 2 * y1 + y2)) / len(r) / f)
    return out


def db(v: float) -> float:
    return 20 * float(np.log10(v + 1e-12))


def slips(s: np.ndarray, f: float) -> tuple[list[tuple[float, float]], int]:
    """steps of the tone's phase, [(second's share of the stretch, frames: + missing, - repeated)], and the longest run
    of one value"""
    b = round(round(480 * f) / f)                   # (whole turns of the tone, so its own mirror stays out)
    n = len(s) // b
    k = np.arange(n * b)
    z = (s[:n * b] * np.exp(-2j * np.pi * f * k)).reshape(n, b).sum(1)
    p = np.unwrap(np.angle(z)) / (2 * np.pi * f)    # frames the tone is ahead by
    out, i = [], 2
    while i < n - 2:
        d = float(np.median(p[i + 1:i + 6]) - np.median(p[max(0, i - 5):i]))
        if abs(d) > 0.5:
            out.append((i * b / len(s), d))
            i += 6
        i += 1
    same = np.flatnonzero(np.diff(s) != 0)
    return out, int(np.diff(np.r_[-1, same, len(s) - 1]).max())


def report(x: np.ndarray, fs: int, ref: np.ndarray, ref_fs: int = 44100) -> bool:
    ok = True
    print(f"{fs} Hz")
    for k, (s, r) in enumerate(zip(tones(x, fs), tones(ref, ref_fs))):
        whole = s
        s = s[:int(fs * 1.5)]
        r = r[:int(ref_fs * 1.5)]
        f, g = pitch(s), pitch(r)
        own = [m for m in parts(r, g) if 0.0005 < m * f < 0.4999]
        a, qa = left(s, [f])
        c, qc = left(r, [g])
        res, _ = left(s, [f, *(m * f for m in own)])
        la, lc = np.hypot(qa[0], qa[1]), np.hypot(qc[0], qc[1])
        rms = lambda v, l: db(float(np.sqrt(2 * np.mean(v * v))) / l)   # noqa: E731
        print(f"  {f * fs:8.1f} Hz  level {db(la):6.2f} dBFS ({db(la) - db(lc):+.2f})  residue {rms(res, la):6.1f} dB"
              f"  whole {rms(a, la):6.1f} (reference {rms(c, lc):.1f})")
        ok &= abs(db(la) - db(lc)) < 0.5 and (fs != 44100 or rms(res, la) < -78)
        if k == 0:
            st, run = slips(whole, pitch(whole[:len(whole) // 2 * 2]))
            print(f"  {len(whole) / fs:.0f} s of it: {len(st)} slip(s)" +
                  "".join(f", {d:+.1f} frames at {t * len(whole) / fs:.2f} s" for t, d in st[:12]) +
                  f"; the longest run of one value {run}")
            ok &= not st and run < 8
    return ok


def record(rate: int, port) -> np.ndarray:
    import mido
    import sounddevice as sd
    sd._terminate()                                 # (the FM-1 may have come back since: look again)
    sd._initialize()
    devs = [(i, d) for i, d in enumerate(sd.query_devices()) if "FM-1" in d["name"] and d["max_input_channels"]]
    if len(devs) != 1:
        die(f"{len(devs)} audio inputs named FM-1")
    i, d = devs[0]
    if d["max_input_channels"] != 2:
        die(f"{d['name']} has {d['max_input_channels']} channels: SETTINGS' USB AUDIO to stereo first")
    got, late = [], []

    def take(data, _frames, _time, status):
        got.append(data.copy())
        if status:
            late.append(str(status))
    extra = sd.CoreAudioSettings(change_device_parameters=True, fail_if_conversion_required=True) \
        if sys.platform == "darwin" else None
    with sd.InputStream(device=i, samplerate=rate, channels=2, dtype="int16", callback=take, extra_settings=extra):
        time.sleep(1.0)
        for k, n in enumerate(NOTES):
            port.out.send(mido.Message("note_on", channel=TRK - 1, note=n, velocity=100))
            time.sleep(HOLD if k == 0 else LEN)
            port.out.send(mido.Message("note_off", channel=TRK - 1, note=n))
            time.sleep(GAP)
    x = np.concatenate(got)
    if late:
        print(f"  the computer dropped input {len(late)} time(s) ({late[0]}): its slips are not the FM-1's; run again")
    with wave.open(str(OUT / f"usb_{rate}.wav"), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(x.astype("<i2").tobytes())
    return x[:, 0] / 32768.0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--files", nargs="+", metavar="RATE=WAV", help="judge these recordings; no FM-1")
    ap.add_argument("--host", action="store_true", help="the reference alone, judged against itself; no FM-1")
    ap.add_argument("--port", help="the FM-1's MIDI port, as make info's PORT")
    a = ap.parse_args()
    ref = reference()
    if a.host:
        return 0 if report(ref, 44100, ref) else 1
    if a.files:
        ok = True
        for f in a.files:
            rate, _, path = f.partition("=")
            fs, x = read(Path(path))
            if str(fs) != rate:
                die(f"{path} is at {fs} Hz")
            ok &= report(x, fs, ref)
        return 0 if ok else 1
    sys.path.insert(0, str(ROOT / "tools"))
    import audition
    import perf_read
    host([*PROJECT, "projsave 1", "wait 500", "backup out:store.bin"], OUT / "store")
    port = perf_read.Port(a.port)
    audition.send(port, audition.frames(*audition.objects(OUT / "store/store.bin", 1)))
    ok = True
    try:
        time.sleep(3.0)
        for rate in (48000, 44100):
            ok &= report(record(rate, port), rate, ref)
    finally:
        audition.send(port, [audition.leave_frame()])
    print(f"recordings in {OUT.relative_to(ROOT)}/")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
