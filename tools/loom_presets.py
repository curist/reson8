#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Charles Vestal
"""Preset packs: user presets in a .syx file, sent into U1..U64 over USB-MIDI (LOOM 3257221, 910bb38, b7a147e).

  tools/loom_presets.py make PACK.syx SOUND.xy [SOUND.xy ...] [--slot N] [--level]
        each SOUND.xy (the host simulator's lines for track 2: param 2 ..., a sound built from a new project's T2)
        saved as a user preset, named after its file (or a "# name: ..." line), into the pack, U(N) onward (default
        U1). --level: each sound's volume set so a two-octave chord at full velocity peaks at -28 dBFS (level_fit)
  tools/loom_presets.py list PACK.syx         each preset in a pack: its slot, its name, its presets format
  tools/loom_presets.py send PACK.syx [--slot N] [--port NAME]
        each preset into the FM-1's slot (--slot: the first one's, the rest after it); RESON-8 saves each at once
        and says it (U3 SAVED, its name)

A pack is a run of RESON-8's USER_PUT messages (app/samples.c: F0 7D 46 4C 20 slot fmt fmt data F7, the preset as
RESON-8 saves one -- app.h user_preset_t -- 7 bits packed), so any SysEx sender plays one in. The format is app.h's
PRESETS_FORMAT: a pack of a newer format than the FM-1 knows is refused (rc 9). Upstream's packs are LOOM-8's
presets on LOOM-8's engines, in its own format and command number: they do not go into RESON-8.
As a library: preset_from_lines(name, lines) -> (fmt, bytes); level_fit(lines); frame(slot, fmt, data); frames(pack).
"""
import math
import os
import struct
import subprocess
import sys
import tempfile
import time
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HDR = [0x7D, 0x46, 0x4C]                            # app/samples.c SB_HDR*
USER_PUT = 32                                       # app/samples.c SB_UPUT (upstream's 29 is the audition's here)
NUSER = 64                                          # app.h NUSER_PRESETS
NAME_LEN = 11                                       # (app.h NAME_LEN 12, the last its 0)
RC = {1: "slot, size or format", 3: "the save failed (or an audition is being sent)", 5: "no sound", 9: "a newer presets format than this RESON-8's"}


def host():
    h = ROOT / "build/app/host/reson8_host"
    if not h.exists():
        sys.exit("loom_presets: build the host simulator first (make host)")
    return h


def pack7(data):
    """7 to 8: a byte of high bits (bit i for the i'th byte after it), then up to seven bytes' low seven bits"""
    out = bytearray()
    for i in range(0, len(data), 7):
        part = data[i:i + 7]
        out.append(sum((b >> 7) << k for k, b in enumerate(part)))
        out += bytes(b & 0x7F for b in part)
    return bytes(out)


def unpack7(a):
    out = []
    for g in range(0, len(a), 8):
        run = a[g:g + 8]
        out.extend(x | (run[0] >> (k - 1) & 1) << 7 for k, x in enumerate(run) if k)
    return bytes(out)


def preset_from_lines(name, lines, track=2):
    """a sound made in the host simulator (its lines for the track, from a new project's) as a user preset:
    (presets format, its bytes as RESON-8 saves them)"""
    nm = "".join(c if c.isprintable() else " " for c in name)[:NAME_LEN].replace(" ", "_") or "preset"
    with tempfile.TemporaryDirectory(dir=ROOT / "build") as d:
        dump = Path(d) / "u.bin"
        script = ["wait 300", *lines, f"trkname {track} {nm}", f"usersave {track} 1", f"userdump 1 {dump}"]
        (Path(d) / "s.xy").write_text("\n".join(script) + "\n")
        r = subprocess.run([str(host()), str(Path(d) / "s.xy"), d], capture_output=True, text=True,
                           env={**os.environ, "LOOM_LOAD": "0"})
        if r.returncode or not dump.exists():
            sys.exit(f"loom_presets: the simulator failed on {name}:\n{r.stdout[-600:]}{r.stderr[-600:]}")
        b = dump.read_bytes()
    return struct.unpack("<I", b[:4])[0], b[4:]


CHORD = ("C3", "E3", "G3", "C4", "E4", "G4")         # (two octaves, as a chord is played: the user's clipping)
LEVEL_DB = -28.0                                     # a chord's peak (upstream's factory pads: glass -30, octave -29)


def chord_peak(lines, track=2):
    """a sound's peak (dBFS, the simulator's output) on CHORD at full velocity"""
    with tempfile.TemporaryDirectory(dir=ROOT / "build") as d:
        sc = ["wait 2500", *lines, "wait 300", "wav take.wav"] + [f"play {track} {n} on 127" for n in CHORD]
        sc += ["wait 1200"] + [f"play {track} {n} off" for n in CHORD] + ["wait 500", "wavstop"]
        (Path(d) / "s.xy").write_text("\n".join(sc) + "\n")
        subprocess.run([str(host()), str(Path(d) / "s.xy"), d], capture_output=True, env={**os.environ, "LOOM_LOAD": "0"})
        w = wave.open(str(Path(d) / "take.wav"))
        n, ch, sw = w.getnframes(), w.getnchannels(), w.getsampwidth()
        v = struct.unpack(f"<{n * ch}{'h' if sw == 2 else 'i'}", w.readframes(n))
    return 20.0 * math.log10(max(abs(x) for x in v) / (32767 if sw == 2 else 2 ** 31 - 1) + 1e-9)


def level_fit(lines, track=2, target=LEVEL_DB):
    """the sound's lines with its volume set so a two-octave chord peaks at target: measured 12 dB down (clear of the
    output's ceiling), the volume a square law (synth.c: gain = volume^2). -> (lines, the peak at its volume, the
    volume)"""
    vol = 100
    for ln in lines:
        w = ln.split()
        if len(w) == 4 and w[0] in ("knob", "param") and w[2] == "volume":
            vol = int(w[3])
    rest = [ln for ln in lines if not (len(ln.split()) == 4 and ln.split()[2] == "volume")]
    low = max(1, round(vol / 2))                     # (-12 dB: 20 log10 (1/2)^2)
    pk = chord_peak(rest + [f"param {track} volume {low}"], track)
    pk += 40.0 * math.log10(vol / low)
    new = max(1, min(127, round(vol * 10.0 ** ((target - pk) / 40.0))))
    return rest + [f"param {track} volume {new}"], pk, new


def frame(slot, fmt, data):
    """one USER_PUT message: a preset into slot (0..63)"""
    return bytes([0xF0, *HDR, USER_PUT, slot & 127, fmt & 127, fmt >> 7 & 127, *pack7(data), 0xF7])


def frames(b):
    """a pack's messages: [(slot, fmt, packed data)]"""
    out, i = [], 0
    while (i := b.find(0xF0, i)) >= 0:
        j = b.find(0xF7, i)
        if j < 0:
            break
        m = b[i + 1:j]
        if list(m[:4]) == HDR + [USER_PUT] and len(m) > 7:
            out.append((m[4], m[5] | m[6] << 7, m[7:]))
        i = j + 1
    return out


def name_of(data):
    return data[:NAME_LEN + 1].split(b"\0")[0].decode("latin-1")


class Link:
    """the FM-1 over USB-MIDI (base/tools/fm1_remote.py's ports), asked in samples.c's protocol: req sends a command
    and waits for its answer"""

    def __init__(self, port=None):
        sys.path.insert(0, str(ROOT / "base" / "tools"))
        try:
            import fm1_remote
        except ImportError:
            sys.exit("needs mido: uv run --with mido --with python-rtmidi python tools/loom_presets.py ...")
        self.dev = fm1_remote.FM1(port)
        self.i = self.dev.inp
        for _ in range(3):                           # (a port just opened can miss its first frame: PING until heard)
            try:
                self.req(25, [], 1.0)
                return
            except TimeoutError:
                pass

    def req(self, cmd, args, timeout=3.0):
        for _ in self.i.iter_pending():              # (what came before is not this command's answer)
            pass
        self.dev.sysex(HDR + [cmd] + list(args))
        end = time.time() + timeout
        while time.time() < end:
            for m in self.i.iter_pending():
                d = list(m.data) if m.type == "sysex" else []
                if d[:4] == HDR + [cmd]:
                    return d[4:]
            time.sleep(0.002)
        raise TimeoutError(f"no reply to command {cmd}")


def main():
    a = sys.argv[1:]
    slot, port, level = 1, None, "--level" in a
    a = [x for x in a if x != "--level"]
    for opt in ("--slot", "--port"):
        if opt in a:
            i = a.index(opt)
            if opt == "--slot":
                slot = int(a[i + 1])
            else:
                port = a[i + 1]
            del a[i:i + 2]
    if len(a) < 2 or a[0] not in ("make", "list", "send") or not 1 <= slot <= NUSER:
        sys.exit(__doc__)
    if a[0] == "make":
        sounds = a[2:]
        if not sounds or slot - 1 + len(sounds) > NUSER:
            sys.exit(f"loom_presets: 1 to {NUSER} sounds, in U1..U{NUSER}")
        out = bytearray()
        for k, f in enumerate(sounds):
            text = Path(f).read_text().splitlines()
            name = next((ln.split(":", 1)[1].strip() for ln in text if ln.lower().startswith("# name:")), Path(f).stem)
            lines = [ln for ln in text if ln.strip() and not ln.startswith("#")]
            said = ""
            if level:
                lines, pk, vol = level_fit(lines)
                said = f"  chord {pk:+.1f} dB -> volume {vol}"
            fmt, data = preset_from_lines(name, lines)
            out += frame(slot - 1 + k, fmt, data)
            print(f"U{slot + k} {name_of(data)}{said}")
        Path(a[1]).write_bytes(bytes(out))
        print(f"{a[1]}: {len(sounds)} presets")
        return
    fr = frames(Path(a[1]).read_bytes())
    if not fr:
        sys.exit(f"loom_presets: no presets in {a[1]}")
    if a[0] == "list":
        for s, fmt, p in fr:
            print(f"U{s + 1:<3} {name_of(unpack7(p)):12s} presets format {fmt}")
        return
    link, bad = Link(port), 0
    first = fr[0][0] if "--slot" not in sys.argv else slot - 1
    for k, (s, fmt, p) in enumerate(fr):
        to = first + k if "--slot" in sys.argv else s
        if to > NUSER - 1:
            print(f"{name_of(unpack7(p))}: no slot past U{NUSER}")
            bad += 1
            continue
        r = link.req(USER_PUT, [to, fmt & 127, fmt >> 7 & 127, *p], 5.0)
        rc = r[1] if len(r) > 1 else 99
        print(f"U{to + 1} {name_of(unpack7(p))}: {'saved' if rc == 0 else RC.get(rc, f'rc {rc}')}")
        bad += rc != 0
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
