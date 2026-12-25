#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Charles Vestal
"""Write a firmware's resource region into the attached FM-1 over USB-MIDI: an fm1-base firmware built with
resources = FILE (fm1.toml; device/res.c). After Melodee's tools/fm1_resources.py (Kerem Kilic, Ellic Studio; used
under MPL-2.0 with permission). tools/fm1_install.py runs it after an update when NAME-res.bin is beside the package.

    python3 tools/fm1_resources.py build/NAME-res.bin [--port NAME]

The file is build/NAME-res.bin (tools/build.py): the region as the FM-1 holds it, a 32-byte header (magic RES1, the
payload's length and CRC-32, the header's CRC-32) then the payload. With a second run (name-res2.bin beside it, a
type-102 member of the package at 0xEA000) both sidecars' payloads go in one request as the logical payload A then B:
the FM-1 takes only its own build's (the length and CRC-32 its build knows), answers at once when it holds them
already, and is stopped first (STOP FIRST). Then it erases both runs, pulls the payload (read requests, as a restore:
tools/fm1_backup.py), checks it as written and commits each run.

Exit codes: 0 written or there already, 1 failed, 2 bad arguments or file, 3 FM-1 not found, 4 connection lost or the
FM-1 stopped answering, 5 playing (stop it first), 6 another build's resources.
"""
import argparse
import struct
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fm1_backup as B  # noqa: E402
import fm1_install as I  # noqa: E402

RES_REQ, MAGIC, HEAD = 0x44, 0x31534552, 32
RES_TYPE, XRES_TYPE, RES2_BASE = 101, 102, 0xEA000
EXIT = dict(B.EXIT, build=6)
ERRORS = {2: "the transfer (a read request unanswered)",
          5: "a run B sector tail that could read as an update request (a payload the build's gate did not check)", 7: "a flash erase", 8: "a flash write",
          10: "the FM-1 is playing: STOP FIRST, then again", 20: "these resources are another build's than the FM-1 runs",
          21: "the FM-1 is still moving its projects (switch it off and on, then again)",
          22: "the check of what was written"}


class ResError(Exception):
    pass


def payload_of(region):
    """the payload of a NAME-res.bin (its header checked) -> (payload, crc)"""
    if len(region) < HEAD:
        raise ResError("too short for a resource file")
    magic, length, crc = struct.unpack_from("<3I", region)
    if magic != MAGIC or struct.unpack_from("<I", region, 28)[0] != zlib.crc32(region[:28]):
        raise ResError("not a resource file (tools/build.py's NAME-res.bin)")
    payload = region[HEAD:HEAD + length]
    if len(payload) != length or zlib.crc32(payload) != crc:
        raise ResError("cut short or damaged")
    return payload, crc


def logical_payload(region, region2=None):
    """the logical payload (run A's payload, then run B's when there is one) and its CRC-32"""
    a, crc = payload_of(region)
    if region2 is None:
        return a, crc
    b, _crc_b = payload_of(region2)
    payload = a + b
    return payload, zlib.crc32(payload)


def res2_path(res_path):
    """the second-run sidecar beside a NAME-res.bin: NAME-res2.bin"""
    p = Path(res_path)
    if p.name.endswith("-res.bin"):
        return p.with_name(p.name[:-len("-res.bin")] + "-res2.bin")
    return p.with_name(p.stem + "-res2.bin")


def _ufw_dec(b):
    out = bytearray(b)
    k = 0xFFFF
    for i in range(len(out)):
        out[i] ^= k & 0xFF
        k = ((k << 1) ^ (0x1021 if k & 0x8000 else 0)) & 0xFFFF
    return bytes(out)


def package_entries(raw):
    """a .fwsc's update entries as (type, addr, off, len, member bytes); header and entries are ENC 0xFFFF"""
    logical = I.logical_image(raw)
    if len(logical) < 0x40:
        raise ResError("not an FM-1 package (too short)")
    hdr = _ufw_dec(logical[:0x40])
    if I.crc16(hdr[2:0x40]) != struct.unpack_from("<H", hdr, 0)[0]:
        raise ResError("the package's header checksum")
    n = struct.unpack_from("<H", hdr, 8)[0]
    end = 0x40 + n * 0x50
    if not n or end > len(logical):
        raise ResError("the package's list of parts")
    lst = logical[0x40:end]
    if I.crc16(lst) != struct.unpack_from("<H", hdr, 2)[0]:
        raise ResError("the package's list of parts is damaged")
    out = []
    for i in range(n):
        e = _ufw_dec(lst[i * 0x50:(i + 1) * 0x50])
        typ = struct.unpack_from("<H", e, 0)[0]
        off, ln = struct.unpack_from("<II", e, 8)
        addr = struct.unpack_from("<I", e, 0x14)[0]
        if off + ln > len(logical):
            raise ResError(f"the package is damaged (part {typ} outside the file)")
        out.append((typ, addr, off, ln, logical[off:off + ln]))
    return out


def resource_members(raw):
    """the package's resource members: {'a': (addr, member), 'b': (addr, member) or None}; B is the type-102 entry
    whose address at +0x14 is RES2_BASE (0xEA000), never 'some type 102' (generic extras are ignored)"""
    mem = {"a": None, "b": None}
    for typ, addr, _off, _ln, data in package_entries(raw):
        if typ == RES_TYPE and mem["a"] is None:
            mem["a"] = (addr, data)
        elif typ == XRES_TYPE and addr == RES2_BASE and mem["b"] is None:
            mem["b"] = (addr, data)
    return mem


def sidecar_matches(member, region):
    """a NAME-res.bin equals its package member before the member's whole-sector 0xFF padding"""
    return (len(region) <= len(member) and member[:len(region)] == region and
            all(b == 0xFF for b in member[len(region):]))


def require_sidecars(raw, res_path, res2_path=None):
    """read the sidecars beside a package and check them against its members (before anything is installed); B's
    need is the package's type-102 member at 0xEA000. -> (region_a, region_b or None); raises ResError"""
    mem = resource_members(raw)

    def read(p):
        if p is None:
            return None
        p = Path(p)
        return p.read_bytes() if p.is_file() else None

    a, b = read(res_path), read(res2_path)
    if mem["a"] is not None:
        if a is None:
            raise ResError(f"no resource sidecar {res_path} for the package's res.bin")
        if not sidecar_matches(mem["a"][1], a):
            raise ResError(f"{res_path} does not match the package's res.bin (before its sector padding)")
    elif a is not None:
        raise ResError(f"{res_path}: the package carries no res.bin to match")
    if mem["b"] is not None:
        if b is None:
            raise ResError(f"no second-run sidecar {res2_path} for the package's type-102 member at {RES2_BASE:#x}")
        if not sidecar_matches(mem["b"][1], b):
            raise ResError(f"{res2_path} does not match the package's type-102 member at {RES2_BASE:#x} (before "
                           f"its sector padding)")
    elif b is not None:
        raise ResError(f"{res2_path}: the package carries no type-102 member at {RES2_BASE:#x} to match")
    if a is not None:
        payload_of(a)
    if b is not None:
        payload_of(b)
    return a, b


def push(dev, region, out=sys.stdout, region2=None):
    """the region (A, or the logical payload A then B when region2 is given) into the FM-1 found (fm1_install's
    device) -> 0, else an error code (ERRORS)"""
    payload, crc = logical_payload(region, region2)
    dev.link.drain()
    dev.link.send(B.frame(RES_REQ, struct.pack("<II", len(payload), crc)))
    try:
        return B.serve(dev.link, payload, out)
    finally:
        print(file=out)


def run(backend, path, port=None, out=sys.stdout):
    try:
        region = Path(path).read_bytes()
        payload_of(region)
        p2 = res2_path(path)
        region2 = p2.read_bytes() if p2.is_file() else None
        if region2 is not None:
            payload_of(region2)
    except OSError as e:
        raise I.InstallError("usage", f"cannot read {path}: {e.strerror}")
    except ResError as e:
        raise I.InstallError("badpkg", f"{path}: {e}")
    dev = B.find(backend, port)
    print(f"device: {dev.id.text}  ({dev.name})", file=out)
    try:
        code = push(dev, region, out, region2)
    finally:
        dev.link.close()
    if code:
        print(f"error: resources not written: {ERRORS.get(code, 'code %d' % code)}", file=sys.stderr)
        return EXIT["playing"] if code == 10 else EXIT["build"] if code == 20 else 1
    print("done: the resources are on the FM-1", file=out)
    return 0


def main(argv=None, backend=None, out=sys.stdout):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("file", help="build/NAME-res.bin")
    ap.add_argument("--port", metavar="NAME", help="MIDI port to use (part of its name)")
    a = ap.parse_args(argv)
    try:
        if backend is None:
            try:
                backend = I.MidoBackend()
            except ImportError:
                raise I.InstallError("usage", "needs mido and python-rtmidi (pip install mido python-rtmidi)")
        return run(backend, a.file, a.port, out)
    except I.InstallError as e:
        print(f"error: {e}", file=sys.stderr)
        return EXIT.get(e.code, 1)
    except KeyboardInterrupt:
        print("\ninterrupted (the FM-1 keeps no half-written region: it writes the resources again when asked)",
              file=sys.stderr)
        return 130


if __name__ == "__main__":
    sys.exit(main())
