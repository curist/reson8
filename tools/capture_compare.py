#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A recording of the FM-1's USB audio input compared, sample for sample, with the host simulator's render of the same
score (the data-centric render's host-and-device check, spec 1.7).

  uv run --with numpy python tools/capture_compare.py CAPTURE.wav --score build/demos/scores/harbor.xy \\
      --probe build/cap/summary.json --operator-checked
  uv run --with numpy python tools/capture_compare.py CAPTURE.wav --host REF.wav --host-log LOG --probe SUMMARY.json \\
      --operator-checked                       (a host render made before: REF the score's usbwav, LOG its output)

What the two sides are. The FM-1 sends the computer 10 channels of 16 bits at 44.1 kHz (fm1.toml usb_audio_channels:
the master on 1 and 2, tracks 1..8 on 3..10; felucca-bsp usb.c UA_MC: no 24-bit, no 48 kHz, no resampling): each
sample is the render's 24-bit output word (engine.c: the mix x 4194303, Felucca's -6 dBFS of the codec) rounded to 16
bits, (v + 128) >> 8 and saturated (usb.c uac_tap), with no dither and no gain after it when Setup's USB AUDIO is full
(the render at 4096, MASTER only on the speaker). The host's `usbwav` writes the same words the same way
(base/host/plat_host.c usb_ch_master), and the host and device compute the same floats (both -ffp-contract=off, no
libm in the audio path). So a capture can be sample-exact. With --score this tool makes the host's side: the score run
with `master 4096` first (the render's gain 4096, as USB AUDIO full gives it), its `wav`..`wavstop` recorded as
`usbwav`, LOOM_LOAD=0, and `stats reset` / `stats` around it for the load decisions; the host is
build/app/host/reson8_host as it is, so `make host` at the commit the unit runs first.

It refuses (exit 2, with the reasons) unless what it can check holds:
  - the host: guard trips 0 and load steals 0 over the recording (its stats line);
  - the device: guard 0 and steals 0 over the run (tools/load_probe.py's summary.json, which carries `steals`);
  - --operator-checked: the operator says the rest held, which no tool on either side can read:
      1. AUDIO TO is USB and Setup's USB AUDIO is full (MASTER not in the recording);
      2. nothing sent the FM-1 MIDI during the capture: no notes, CCs, clock, start or stop from a DAW, a keyboard,
         TRS or Bluetooth (the probe's own SysEx reads and its PLAY tap change no audio); CLOCK internal;
      3. the FM-1 recorded directly as a 44.1 kHz input device: not an aggregate or multi-output device, no
         sample-rate conversion in the app, no dither (sox -D, or 32-bit float). Its frames come at its own clock,
         24 MHz / 544 = 44,117.6 Hz, under the 44.1 kHz label (usb.c: an asynchronous device, the packets' sizes
         carry the rate): recorded as they come they are the render's; resampled to another clock, none is;
      4. the project loaded (its PROJECT row, the slot song_to_unit wrote from this score) and played once from the
         start, as the host plays it: a free-running LFO's phase depends on the blocks before PLAY.
--skip-check host|device leaves that side unchecked; the report then says so.

Alignment: each side's first non-zero frame on the master pair, then the best integer offset within --search frames
of it (the most equal samples over the next 1024 frames). Differences are counted from the host's first non-zero frame
to its end. A run of differences dense enough to be a slip (frames the FM-1 repeated when the ring ran dry, or a
256-frame half dropped when nobody read it: usb.c uac_packet, uac_render_start) is re-synchronised within --slip
frames and reported as one. The report: samples compared, differing samples (count, first frame, largest difference
in 16-bit LSBs, a histogram), per channel group (master; tracks) and per channel, slips, samples off the 16-bit grid
(a capture converted on the way: resampled, gained or dithered), and whether the capture covers the host's render.
Exit 0 sample-exact, 1 not, 2 refused or bad input. --json PATH writes the report as data.

Step 3 on the unit (nothing installed: the firmware it runs, the score song_to_unit put in slot N). AUDIO TO USB,
USB AUDIO full; in Audio MIDI Setup the FM-1's input at 44,100 Hz (its only rate; with USB AUDIO at
stereo it has 48,000 too, and is resampled there). Record with SoX (Homebrew `sox`) at
the device's own format, so nothing converts:
  sox -D -t coreaudio "<the FM-1's input name>" -r 44100 -c 10 -e signed-integer -b 16 build/cap/capture.wav
(`sox -V3 -t coreaudio x -n` lists the input names; -D: no dither; `soxi` on the file should say 44100 Hz, 10
channels, 16-bit; -c 2 records the master alone). Start it, run
  uv run --with mido --with python-rtmidi python tools/load_probe.py --slot N --name "<song>" --label cap --song \\
      --out build/cap --frames <the song's frames, one pass>
then stop the recording (Ctrl-C) after the song's tail, and compare as above.
"""

import argparse
import json
import os
import re
import struct
import subprocess
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
HOST = ROOT / "build/app/host/reson8_host"
RATE = 44100
ALIGN_WINDOW = 1024          # frames after the first non-zero one that pick the offset (short: before a slip)
SLIP_WINDOW = 1024           # frames a slip's re-synchronisation must match exactly
BUCKETS = [(1, 1), (2, 2), (3, 4), (5, 8), (9, 16), (17, 256), (257, 65536)]
GROUPS = (("master", slice(0, 2)), ("tracks", slice(2, None)))


class Refused(Exception):
    pass


# ---- WAV ----------------------------------------------------------------------------------------------------------
def read_wav(path):
    """(rate, frames x channels int32 16-bit codes, samples off the 16-bit grid, a description). PCM 16/24/32 bits and
    32/64-bit float, plain or WAVE_FORMAT_EXTENSIBLE"""
    b = Path(path).read_bytes()
    if len(b) < 12 or b[:4] not in (b"RIFF", b"RF64") or b[8:12] != b"WAVE":
        raise Refused(f"{path}: not a WAV file")
    fmt = data = None
    i = 12
    while i + 8 <= len(b):
        cid, size = b[i:i + 4], struct.unpack("<I", b[i + 4:i + 8])[0]
        body = b[i + 8:i + 8 + size]
        if cid == b"fmt ":
            fmt = body
        elif cid == b"data":
            data = body
            if size == 0xFFFFFFFF or i + 8 + size > len(b):     # (a recording stopped hard: the header unwritten)
                data = b[i + 8:]
            break
        i += 8 + size + (size & 1)
    if fmt is None or data is None:
        raise Refused(f"{path}: no fmt or data chunk")
    tag, nch, rate = struct.unpack("<HHI", fmt[:8])
    bits = struct.unpack("<H", fmt[14:16])[0]
    if tag == 0xFFFE and len(fmt) >= 26:
        tag = struct.unpack("<H", fmt[24:26])[0]
    width = bits // 8
    n = len(data) // (width * nch)
    raw = data[:n * width * nch]
    if tag == 1 and bits == 16:
        codes, off = np.frombuffer(raw, "<i2").astype(np.int32), 0
    elif tag == 1 and bits == 24:
        u = np.frombuffer(raw, np.uint8).reshape(-1, 3).astype(np.int64)
        v = u[:, 0] | u[:, 1] << 8 | u[:, 2] << 16
        v = np.where(v >= 1 << 23, v - (1 << 24), v)
        codes, off = np.floor_divide(v + 128, 256).astype(np.int32), int(np.count_nonzero(v & 255))
    elif tag == 1 and bits == 32:
        v = np.frombuffer(raw, "<i4").astype(np.int64)
        codes, off = np.floor_divide(v + 32768, 65536).astype(np.int32), int(np.count_nonzero(v & 65535))
    elif tag == 3 and bits in (32, 64):
        x = np.frombuffer(raw, "<f4" if bits == 32 else "<f8").astype(np.float64) * 32768.0
        r = np.rint(x)
        codes = np.clip(r, -32768, 32767).astype(np.int32)
        off = int(np.count_nonzero((r != x) | (r < -32768) | (r > 32767)))
    else:
        raise Refused(f"{path}: format {tag}, {bits} bits: not PCM 16/24/32 or float 32/64")
    kind = f"{'float' if tag == 3 else 'PCM'} {bits}-bit, {nch} ch, {rate} Hz, {n} frames"
    return rate, codes.reshape(n, nch), off, kind


def write_wav16(path, frames):
    """frames x channels int16 to a plain PCM WAV (the self-test's captures)"""
    a = np.asarray(frames, dtype="<i2")
    n, ch = a.shape
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + a.nbytes) + b"WAVEfmt ")
        f.write(struct.pack("<IHHIIHH", 16, 1, ch, RATE, RATE * ch * 2, ch * 2, 16))
        f.write(b"data" + struct.pack("<I", a.nbytes) + a.tobytes())


# ---- the host's side ------------------------------------------------------------------------------------------------
def host_script(text, ref):
    """the score with the render's gain at 4096 from the start and its one wav..wavstop recorded as usbwav REF, the
    load decisions counted over it; refused for what the device's capture cannot have (MIDI in, a clock, MASTER)"""
    out, n_wav, n_stop, recording = ["master 4096   # (capture_compare: USB AUDIO full's gain)"], 0, 0, False
    for ln in text.splitlines():
        w = ln.split("#", 1)[0].split()
        cmd = w[0] if w else ""
        if cmd == "wav":
            n_wav += 1
            recording = True
            out += ["stats reset", f"usbwav {ref}"]
            continue
        if cmd == "wavstop":
            n_stop += 1
            recording = False
            out += ["usbwavstop", "stats"]
            continue
        if cmd == "master":
            raise Refused(f"the score turns MASTER ({ln.strip()!r}): the capture is taken at USB AUDIO full, without it")
        if recording and cmd in ("midi", "clock", "usbh", "sysex"):
            raise Refused(f"the score sends the FM-1 MIDI while it records ({ln.strip()!r}): live input is timing")
        out.append(ln)
    if (n_wav, n_stop) != (1, 1):
        raise Refused(f"the score has {n_wav} wav and {n_stop} wavstop lines: one of each marks what is compared")
    return "\n".join(out) + "\n"


def host_counts(log):
    """(guard trips, load steals) from the host's last stats line, or None"""
    m = re.findall(r"guard trips (\d+), load steals (\d+)", log)
    return tuple(int(x) for x in m[-1]) if m else None


def render_host(score, outdir):
    if not HOST.exists():
        raise Refused(f"no host simulator at {HOST} (make host)")
    outdir.mkdir(parents=True, exist_ok=True)
    script = outdir / "capture_ref.xy"
    script.write_text(host_script(Path(score).read_text(), "capture_ref.wav"))
    r = subprocess.run([str(HOST), str(script), str(outdir)], capture_output=True, text=True,
                       env={**os.environ, "LOOM_LOAD": "0"})
    (outdir / "log.txt").write_text(r.stdout + r.stderr)
    if r.returncode != 0 or not (outdir / "capture_ref.wav").exists():
        tail = "\n  ".join((r.stdout + r.stderr).splitlines()[-10:])
        raise Refused(f"the host's render failed (exit {r.returncode}; {outdir / 'log.txt'}):\n  {tail}")
    return outdir / "capture_ref.wav", r.stdout


# ---- preconditions --------------------------------------------------------------------------------------------------
def preconditions(host, probe, operator_checked, skip):
    """the reasons to refuse (empty: go on), and the notes the report keeps"""
    why, notes = [], []
    if "host" in skip:
        notes.append("host's load decisions not checked (--skip-check host)")
    elif host is None:
        why.append("the host's guard and load steals are unknown: give --host-log (its stats line) or --score")
    else:
        g, s = host
        if g:
            why.append(f"the host's guard tripped {g} times over the recording")
        if s:
            why.append(f"the host's load check stole {s} voices over the recording")
    if "device" in skip:
        notes.append("device's load decisions not checked (--skip-check device)")
    elif probe is None:
        why.append("the device's guard and load steals are unknown: give --probe (load_probe's summary.json)")
    else:
        if probe.get("guard") != 0:
            why.append(f"the FM-1's guard tripped {probe.get('guard')} times over the run")
        if probe.get("steals") is None:
            why.append("the probe's summary has no load steals (an older load_probe, or a firmware whose reply lacks "
                       "them)")
        elif probe["steals"]:
            why.append(f"the FM-1's load check stole {probe['steals']} voices over the run")
        for k in ("heals", "trips", "drops"):
            if probe.get(k):
                notes.append(f"device {k} {probe[k]} over the run")
    if not operator_checked:
        why.append("--operator-checked not given: USB AUDIO full, no MIDI in, CLOCK internal, recorded directly at "
                   "44.1 kHz without conversion, played once from its PROJECT row (this tool's help)")
    return why, notes


# ---- alignment and comparison ---------------------------------------------------------------------------------------
def first_sound(a):
    nz = np.flatnonzero(np.any(a[:, :2] != 0, axis=1))
    return int(nz[0]) if nz.size else None


def align(host, cap, search):
    """the capture's offset from the host's frames: cap[i + off] is host[i]"""
    h0, c0 = first_sound(host), first_sound(cap)
    if h0 is None:
        raise Refused("the host's render is silent on the master pair")
    if c0 is None:
        raise Refused("the capture is silent on the master pair")
    best, best_eq = None, -1
    for d in range(-search, search + 1):
        off = c0 - h0 + d
        lo = max(h0, -off)
        hi = min(len(host), len(cap) - off, h0 + ALIGN_WINDOW)
        if hi <= lo:
            continue
        eq = int(np.count_nonzero(host[lo:hi, :2] == cap[lo + off:hi + off, :2]))
        if eq > best_eq or (eq == best_eq and abs(d) < abs(best - (c0 - h0))):
            best, best_eq = off, eq
    return h0, best


def resync(host, cap, j, off, slip):
    """after a slip at host frame j: (the host frame the match resumes at, the new offset), within slip frames, the
    master pair matching exactly from there; None if no slip explains it. Frames the FM-1 repeated: the capture runs m
    ahead (host[j..] at cap[j + off + m..]); frames it dropped: the host's j..j+m-1 are not in it (host[j + m..] at
    cap[j + off..])"""
    for m in range(1, slip + 1):
        for i, o in ((j, off + m), (j + m, off - m)):
            k = min(SLIP_WINDOW, len(host) - i, len(cap) - i - o)
            if k < 64 or i + o < 0 or not np.any(host[i:i + k, :2]):
                continue
            if np.array_equal(host[i:i + k, :2], cap[i + o:i + o + k, :2]):
                return i, o
    return None


def walk(host, cap, h0, off, slip, max_slips=100):
    """the compared stretches [(start, end, offset)] and the slips [(host frame, frames: + repeated, - dropped)]"""
    segs, slips, i = [], [], h0
    while True:
        end = min(len(host), len(cap) - off)
        if end <= i:
            break
        m = np.any(host[i:end, :2] != cap[i + off:end + off, :2], axis=1)
        k = min(SLIP_WINDOW, len(m))
        cs = np.concatenate(([0], np.cumsum(m)))
        dense = np.flatnonzero(cs[k:] - cs[:-k] > k // 2)
        if not dense.size or len(slips) >= max_slips:
            segs.append((i, end, off))
            break
        j = i + int(dense[0]) + int(np.argmax(m[dense[0]:]))
        rs = resync(host, cap, j, off, slip)
        if rs is None:                                   # (not a slip: the frames differ; counted as they are)
            segs.append((i, end, off))
            break
        segs.append((i, j, off))
        slips.append((j, rs[1] - off))
        i, off = rs
    return segs, slips


def histogram(d):
    return {f"{lo}" if lo == hi else f"{lo}-{hi}": int(np.count_nonzero((d >= lo) & (d <= hi))) for lo, hi in BUCKETS}


def compare(host, cap, segs, nch):
    """per channel and per channel group: samples, differing, the first differing host frame, the largest |diff| in
    LSBs, a histogram (a channel at a time: a song's ten channels are hundreds of MB at once)"""
    per = []
    for c in range(nch):
        n, first, largest, hist = 0, None, 0, dict.fromkeys(histogram(np.zeros(0, np.int32)), 0)
        for a, b, o in segs:
            if b <= a:
                continue
            d = np.abs(host[a:b, c] - cap[a + o:b + o, c])
            nz = np.flatnonzero(d)
            n += int(d.size)
            if nz.size:
                first = a + int(nz[0]) if first is None else first
                largest = max(largest, int(d[nz].max()))
                for k, v in histogram(d[nz]).items():
                    hist[k] += v
        per.append({"samples": n, "differ": sum(hist.values()), "first": first, "largest": largest, "histogram": hist})
    out = {}
    for g, sl in GROUPS:
        chans = per[sl]
        if not chans:
            continue
        firsts = [p["first"] for p in chans if p["first"] is not None]
        out[g] = {"samples": sum(p["samples"] for p in chans), "differ": sum(p["differ"] for p in chans),
                  "first": min(firsts) if firsts else None, "largest": max(p["largest"] for p in chans),
                  "histogram": {k: sum(p["histogram"][k] for p in chans) for k in chans[0]["histogram"]}}
    out["per_channel"] = [{k: v for k, v in p.items() if k != "histogram"} for p in per]
    return out


def run(capture, ref, host_log_counts, probe, operator_checked, skip, search, slip):
    why, notes = preconditions(host_log_counts, probe, operator_checked, skip)
    if why:
        raise Refused("; ".join(why))
    rate, cap, off_grid, kind = read_wav(capture)
    hrate, host, h_off, hkind = read_wav(ref)
    if rate != RATE or hrate != RATE:
        raise Refused(f"capture at {rate} Hz, host at {hrate} Hz: both must be the FM-1's {RATE} (a capture at another "
                      "rate was resampled: record the device at its own)")
    if h_off:
        raise Refused(f"{ref}: {h_off} samples off the 16-bit grid: not a usbwav render")
    if cap.shape[1] < 2:
        raise Refused(f"the capture has {cap.shape[1]} channel(s): the master is channels 1 and 2")
    nch = min(cap.shape[1], host.shape[1])
    if nch not in (2, host.shape[1]):
        nch = 2                                          # (a partial set of track channels: the master alone)
    h0, off = align(host, cap, search)
    segs, slips = walk(host, cap, h0, off, slip)
    res = compare(host, cap, segs, nch)
    covered = segs[-1][1] if segs else h0
    rep = {"capture": str(capture), "capture_format": kind, "host": str(ref), "host_format": hkind,
           "channels": nch, "host_first": h0, "offset": off, "off_grid": off_grid, "slips": slips,
           "covered_to": covered, "host_frames": len(host), "short_by": len(host) - covered, "notes": notes, **res}
    rep["exact"] = (not off_grid and not slips and rep["short_by"] == 0
                    and all(res[g]["differ"] == 0 for g, _ in GROUPS if g in res))
    return rep


def report_text(r):
    sec = lambda f: f"{f / RATE:.3f} s" if f is not None else "-"
    lines = [f"capture: {r['capture']} ({r['capture_format']})", f"host:    {r['host']} ({r['host_format']})",
             f"aligned: host frame {r['host_first']} (first sound) is capture frame {r['host_first'] + r['offset']} "
             f"(offset {r['offset']}); {r['channels']} channels compared"]
    if r["off_grid"]:
        lines.append(f"OFF GRID: {r['off_grid']} capture samples are not 16-bit codes: converted on the way "
                     "(resampled, gained or dithered), so it cannot be exact")
    for at, n in r["slips"]:
        lines.append(f"SLIP at host frame {at} ({sec(at - r['host_first'])} in): {abs(n)} frames "
                     f"{'repeated' if n > 0 else 'dropped'} by the FM-1's USB ring")
    if r["short_by"]:
        lines.append(f"SHORT: the capture ends {r['short_by']} frames before the host's render does")
    for g, _ in GROUPS:
        if g not in r:
            continue
        s = r[g]
        lines.append(f"{g}: {s['samples']} samples, {s['differ']} differ"
                     + (f", the first at host frame {s['first']} ({sec(s['first'] - r['host_first'])} in), largest "
                        f"{s['largest']} LSB; |diff| {' '.join(f'{k}:{v}' for k, v in s['histogram'].items() if v)}"
                        if s["differ"] else ""))
    for c, s in enumerate(r["per_channel"]):
        if s["differ"]:
            lines.append(f"  channel {c + 1}: {s['differ']} differ, first at {s['first']}, largest {s['largest']} LSB")
    lines += [f"note: {n}" for n in r["notes"]]
    lines.append("SAMPLE-EXACT" if r["exact"] else "NOT EXACT")
    return "\n".join(lines)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("capture", help="the recording of the FM-1's USB audio input (WAV)")
    src = ap.add_mutually_exclusive_group(required=True)
    src.add_argument("--score", help="render this score on the host (build/app/host/reson8_host: make host)")
    src.add_argument("--host", help="a host render made before: the score's usbwav (16-bit WAV)")
    ap.add_argument("--host-log", help="with --host: the host run's output (its stats line: guard, steals)")
    ap.add_argument("--out", help="with --score: where the host's render goes (default build/capture/<score>)")
    ap.add_argument("--probe", help="the device run's load_probe summary.json (guard, steals)")
    ap.add_argument("--operator-checked", action="store_true", help="the operator's conditions held (see above)")
    ap.add_argument("--skip-check", action="append", default=[], choices=("host", "device"))
    ap.add_argument("--search", type=int, default=64, help="frames around the first sound to look for the offset")
    ap.add_argument("--slip", type=int, default=1024, help="frames a slip may move the offset")
    ap.add_argument("--json", help="write the report as JSON here")
    a = ap.parse_args(argv)
    try:
        probe = json.loads(Path(a.probe).read_text()) if a.probe else None
        if a.score:
            why, _ = preconditions((0, 0), probe, a.operator_checked, a.skip_check)
            if why:                                      # (the device's side refused before the host renders)
                raise Refused("; ".join(why))
            out = Path(a.out) if a.out else ROOT / "build/capture" / Path(a.score).stem
            ref, log = render_host(a.score, out)
        else:
            ref, log = a.host, Path(a.host_log).read_text() if a.host_log else ""
        counts = host_counts(log)
        if (a.score or a.host_log) and counts is None and "host" not in a.skip_check:
            raise Refused("the host's output has no stats line with guard trips and load steals")
        r = run(a.capture, ref, counts, probe, a.operator_checked, a.skip_check, a.search, a.slip)
    except Refused as e:
        print(f"capture_compare: refused: {e}", file=sys.stderr)
        return 2
    print(report_text(r))
    if a.json:
        Path(a.json).write_text(json.dumps(r, indent=1) + "\n")
    return 0 if r["exact"] else 1


if __name__ == "__main__":
    sys.exit(main())
