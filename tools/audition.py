#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The audition's computer side: a project's seven store objects as SysEx frames (app/samples.c: AUD_BEGIN, AUD_DATA,
AUD_END; app/audition.c), so the unit opens it from RAM with no slot and never writes its store
(docs/superpowers/specs/2026-12-06-audition-design.md).

  objects(store, slot)  a store image (a backup file, as tools/song_to_unit.py's build writes one) and a slot 1..8 ->
                        (object 0, [the arena's objects 1..6 that the slot holds]), as the store holds them
  frames(obj0, arena)   AUD_BEGIN, each object's AUD_DATA frames, AUD_END (apply), whole frames F0 .. F7
  leave_frame()         AUD_END leave: the project that was open comes back
  send(dev, frames)     each frame answered before the next; raises on a rc other than 0, naming it
                        (dev: anything with .out and .inp, tools/perf_read.py's Port)"""
from __future__ import annotations

import sys
import time
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "base/tools"))
import fm1_backup as B  # noqa: E402

HDR = (0x7D, 0x46, 0x4C)
BEGIN, DATA, END = 29, 30, 31                       # samples.c's SB_AUD_*
FRAME_MAX = 640                                     # plat.h: the most between F0 and F7 the app takes
OBJ_PROJ0, PROJ_NOBJ = 2, 7                         # app/app.h: a slot's seven objects start at 2 + 7 (slot - 1)
RC = {1: "the unit is playing or recording", 2: "the open project has unsaved changes",
      3: "a backup or restore holds the store", 4: "a CRC did not match", 5: "a frame out of order",
      6: "not a project this build opens", 7: "no audition running"}


class AuditionError(Exception):
    def __init__(self, msg: str, rc: int = 0):
        super().__init__(msg)
        self.rc = rc                                # the unit's answer (RC), 0 when it gave none


def objects(store: Path, slot: int) -> tuple[bytes, list[bytes]]:
    """slot 1..8's object 0 and its arena objects (1..6, the empty ones left out) from a store image"""
    if not 1 <= slot <= 8:
        raise AuditionError(f"no slot {slot}")
    image, _sections = B.split(Path(store).read_bytes())
    held = dict(B.parse(image)[1])
    base = OBJ_PROJ0 + (slot - 1) * PROJ_NOBJ
    obj0 = held.get(base, b"")
    if not obj0:
        raise AuditionError(f"slot {slot} holds no project")
    arena = [held[base + k] for k in range(1, PROJ_NOBJ) if held.get(base + k)]
    return bytes(obj0), [bytes(o) for o in arena]


def num(v: int) -> bytes:
    """five groups of seven bits, the lowest first"""
    return bytes(v >> (7 * i) & 0x7F for i in range(5))


def pack7(data: bytes) -> bytes:
    """7 to 8: a byte of high bits (bit i for the i'th byte after it), then up to seven bytes' low seven bits"""
    out = bytearray()
    for i in range(0, len(data), 7):
        part = data[i:i + 7]
        out.append(sum((b >> 7) << k for k, b in enumerate(part)))
        out += bytes(b & 0x7F for b in part)
    return bytes(out)


def frame(cmd: int, args: bytes) -> bytes:
    return bytes([0xF0, *HDR, cmd]) + args + b"\xF7"


def frames(obj0: bytes, arena: list[bytes], chunk: int = 512) -> list[bytes]:
    """BEGIN, the data (object 0, then the arena's objects in order, each in pieces of `chunk` bytes), END"""
    if chunk < 1 or 4 + 4 + (chunk + 6) // 7 * 8 > FRAME_MAX:
        raise ValueError(f"a chunk of {chunk} bytes makes a frame over {FRAME_MAX} bytes between F0 and F7")
    held = b"".join(arena)
    out = [frame(BEGIN, num(len(obj0)) + num(zlib.crc32(obj0)) + num(len(held)) + num(zlib.crc32(held)))]
    for k, obj in enumerate([obj0, *arena]):
        for at in range(0, len(obj), chunk):
            out.append(frame(DATA, bytes([k, at & 0x7F, at >> 7 & 0x7F, at >> 14 & 0x7F]) + pack7(obj[at:at + chunk])))
    out.append(frame(END, b"\x00"))
    return out


def leave_frame() -> bytes:
    return frame(END, b"\x01")


def rc_of(reply: bytes, cmd: int) -> int:
    if len(reply) != 7 or reply[:4] != bytes([0xF0, *HDR]) or reply[4] != cmd or reply[-1] != 0xF7:
        raise AuditionError(f"an unexpected answer: {reply.hex(' ')}")
    return reply[5]


def send(dev, frames_: list[bytes], timeout: float = 3.0) -> None:
    """each frame sent and its answer read before the next; AuditionError on a rc other than 0"""
    import mido
    for f in frames_:
        dev.out.send(mido.Message("sysex", data=list(f[1:-1])))
        end = time.time() + timeout
        reply = None
        while reply is None and time.time() < end:
            for m in dev.inp.iter_pending():
                if m.type == "sysex" and list(m.data[:4]) == [*HDR, f[4]]:
                    reply = bytes([0xF0, *m.data, 0xF7])
            if reply is None:
                time.sleep(0.002)
        if reply is None:
            raise AuditionError(f"no answer to command {f[4]}")
        rc = rc_of(reply, f[4])
        if rc:
            raise AuditionError(f"command {f[4]} refused, rc {rc}: {RC.get(rc, 'unknown')}", rc)


def main(argv=None) -> int:
    import argparse
    sys.path.insert(0, str(ROOT / "tools"))
    import perf_read
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("store", nargs="?", type=Path, help="a store image (a backup file)")
    ap.add_argument("slot", nargs="?", type=int, help="the slot 1..8")
    ap.add_argument("--leave", action="store_true", help="end an audition: the project that was open comes back")
    ap.add_argument("--port")
    a = ap.parse_args(argv)
    dev = perf_read.Port(a.port)
    if a.leave:
        send(dev, [leave_frame()])
    elif a.store and a.slot:
        send(dev, frames(*objects(a.store, a.slot)))
    else:
        ap.error("a store and a slot, or --leave")
    return 0


if __name__ == "__main__":
    sys.exit(main())
