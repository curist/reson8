#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Charles Vestal
"""Refuse a flash image whose asset bytes could read as an update request.

The bootloader, before anything else, scans the part for a pending update request (m-bootloader src/core.c
core_request_scan, read at 505cb43): from the top, at every `step`, it reads the 80 bytes at `boundary - 256` and
**selects** the window when

    little-endian 16 bits at +6 == 0x5441 ("AT")  and  CRC-16 (init 0, poly 0x1021) over +2..79 == the 16 bits at +0

and only the highest match is taken (the scan walks down from the end of the part and stops at the first one when it
counts). The type field at +2 and the rest of the request are checked *after* that choice, in core_request_valid —
so a window with a type of zero, or garbage, is still selected, validated false, and the real request further down
is never looked at. A CRC of zero is selected too, even though the loader's own record test requires a nonzero one
(base/bsp/loader/ldr_core.c:162-165). `step` is the alignment the decrypted flash header carries in byte 13
(0x10 here, so 4096), 256-byte units when it is 1..16, and 4096 otherwise; a header whose CRC-16 does not check reads
as none.

No asset may therefore land such a window anywhere in the part. Two writers put bytes there: the package's app and
region images (`fm1pkg_make.flash_image`, the update loader's region write), and the firmware itself at run time
(core_request_retire programs two zero bytes over an update request's +0, a retirement, not an 80-byte asset
window). This gate covers what the build can see: the app image and every region span the build lists.

Nor may a run B sector's bytes at 0xF06/0xF07 be a bit-subset of "A"/"T" (spec §4): NOR programming only clears
bits, so a partially programmed sector could read "AT" there and be selected while an update is being written. Run B
is any span in the part's USR window [0xEA000, 0xFC000).

`fm1pkg_make.flash_image` returns the app area's end (0xA3000 with this tree's `app_end`), the part's used span, not
the part: the rest reads as erased (0xFF) and the scan covers all of it, so the image is synthesised to the full 1 MiB
before it is checked.

    python3 tools/check_boot_records.py APP.bin --span PATH=BASE [--span PATH=BASE ...]
    python3 tools/check_boot_records.py APP.bin                        (a build with no resource region)

Each --span names a wrapped resource sidecar (build/app/NAME-res.bin, NAME-res2.bin) and the flash address the
loader puts it at; paths are checked in a full image with the app.

Exit codes: 0 none, 1 a record found (each named with its boundary) or a tail pair a partial program could make a
record, 2 bad arguments or file.
"""
import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "base" / "tools"))
import build  # noqa: E402  (res_file: the region as the FM-1 holds it; no side effects on import)
import fm1_resources  # noqa: E402  (payload_of: a NAME-res.bin's commit record, checked)
import fm1pkg_make  # noqa: E402  (flash_image, the ciphers, the chip key)

CAPACITY = 0x100000                    # the part: 1 MiB (the scan's own limit, core_request_scan's f->capacity)
REQUEST = 80                           # the window the scan reads
REQUEST_AT = 256                       # ... ending at each boundary
MARK = 0x5441                          # "AT" at +6
APPEND = 0xFFFF                        # core_enc's state for the header and the record table
B_LO, B_HI = 0xEA000, 0xFC000          # run B's window (PLAT_XDATA1's USR span, spec §2, §4)
TMARK = (0x41, 0x54)                   # "A", "T": a BIT-SUBSET of these at 0xF06/0xF07 can read as a record
FM1_TOML = Path(__file__).resolve().parents[1] / "app" / "fm1.toml"


def le16(b):
    return struct.unpack_from("<H", b, 0)[0]


def aligns(data):
    """the scan's alignment: the decrypted flash header's byte 13 (core_header_read), 0 when the header is invalid"""
    head = bytearray(data[:32])
    if len(head) < 32:
        return 0
    fm1pkg_make.enc(head, 0, 32, APPEND)
    if fm1pkg_make.crc16(head[2:32]) != le16(head):
        return 0
    if struct.unpack_from("<I", head, 8)[0] > max(CAPACITY, len(data)):
        return 0
    return head[13]


def step_of(data):
    """core_request_scan's step: 256-byte units for an alignment of 1..16, else one 4 KiB sector"""
    alignment = aligns(data)
    return alignment * 256 if 1 <= alignment <= 16 else 4096


def check(image):
    """the windows of `image` (a whole part, or a prefix: the rest reads erased) that the bootloader's scan selects,
    highest boundary first, as (boundary, window address)"""
    part = bytes(image) + b"\xFF" * max(0, CAPACITY - len(image))
    step = step_of(part)
    hits = []
    for boundary in range(len(part) - step, 4096, -step):
        w = part[boundary - REQUEST_AT:boundary - REQUEST_AT + REQUEST]
        if len(w) < REQUEST:
            break
        if le16(w[6:8]) == MARK and fm1pkg_make.crc16(w[2:REQUEST]) == le16(w[0:2]):
            hits.append((boundary, boundary - REQUEST_AT))
    return hits


def tail_hits(image, base, size):
    """sectors of a span at `base` (size bytes, its wrapped record + payload) whose 0xF06/0xF07 are a bit-subset of
    "A"/"T", as (sector address, f6, f7). A byte past the span reads erased (0xFF), as after the install's padding."""
    part = bytes(image) + b"\xFF" * max(0, CAPACITY - len(image))
    hits = []
    for k in range((size + 0xFFF) // 0x1000):
        at = base + k * 0x1000 + 0xF06
        if at + 1 >= len(part):
            break
        f6, f7 = part[at], part[at + 1]
        if (f6 & ~TMARK[0]) == 0 and (f7 & ~TMARK[1]) == 0:
            hits.append((base + k * 0x1000, f6, f7))
    return hits


def app_hi():
    """the app area's end the build packed at: app/fm1.toml app_end (or FM1B_APP_END), else 0x93000 -- build.CONF is
    empty on import (build.py reads fm1.toml only from its own main), so it is read here"""
    if not build.CONF:
        build.CONF.update(build.read_conf(FM1_TOML))
    return build.app_end() or build.APP_END


def image_of(app, spans=()):
    """the part as the update loader leaves it: flash_image's span, each (wrapped region bytes, base) placed, 0xFF
    beyond"""
    image = bytearray(b"\xFF" * CAPACITY)
    flash = fm1pkg_make.flash_image(app, fm1pkg_make.KEY, app_hi())
    if len(flash) > CAPACITY:
        raise SystemExit(f"check_boot_records: flash_image is {len(flash)} B, past the part's {CAPACITY:#x}")
    image[:len(flash)] = flash
    for res, res_base in spans:
        if res_base & 0xFFF or res_base < 0x4000 or res_base + len(res) > CAPACITY:
            raise SystemExit(f"check_boot_records: the region ({len(res)} B at {res_base:#x}) is not a whole "
                             f"sector's place in the part")
        image[res_base:res_base + len(res)] = res
    return bytes(image)


def parse_span(s):
    if "=" not in s:
        raise argparse.ArgumentTypeError(f"--span {s!r}: PATH=BASE")
    path, base = s.rsplit("=", 1)
    try:
        return Path(path), int(base, 0)
    except ValueError:
        raise argparse.ArgumentTypeError(f"--span {s!r}: BASE is not a number")


def main(argv=None):
    ap = argparse.ArgumentParser(description="Refuse a flash image whose asset bytes could read as an update request.")
    ap.add_argument("app", type=Path, help="the app image (build/app/NAME.bin)")
    ap.add_argument("--span", action="append", type=parse_span, default=[], metavar="PATH=BASE",
                    help="a wrapped region sidecar and its flash address, repeatable")
    a = ap.parse_args(argv)
    for p in [a.app] + [p for p, _ in a.span]:
        if not p.is_file():
            print(f"check_boot_records: no {p}", file=sys.stderr)
            return 2
    spans = []
    for p, base in a.span:
        try:
            region = p.read_bytes()
            payload, _crc = fm1_resources.payload_of(region)
        except (OSError, fm1_resources.ResError) as e:
            print(f"check_boot_records: {p}: {e}", file=sys.stderr)
            return 2
        spans.append((build.res_file(payload), base, p))
    image = image_of(a.app.read_bytes(), [(res, base) for res, base, _ in spans])
    for res, base, p in spans:
        print(f"span     {p} at {base:#x} ({len(res)} B)")
    hits = check(image)
    if hits:
        for boundary, window in hits:
            print(f"boot record: boundary {boundary:#x}, a window at {window:#x} the bootloader would take for an "
                  f"update request (asset bytes must not read as one)", file=sys.stderr)
        return 1
    tails = []
    for res, base, p in spans:
        if B_LO <= base < B_HI:
            for sector, f6, f7 in tail_hits(image, base, len(res)):
                tails.append((p, base, sector, f6, f7))
    if tails:
        for p, base, sector, f6, f7 in tails:
            print(f"tail rule: {p} at {base:#x}, sector {sector:#x}: 0xF06/0xF07 = {f6:#04x}/{f7:#04x} is a "
                  f"bit-subset of \"A\"/\"T\" (a partial NOR program could read as an update request)", file=sys.stderr)
        return 1
    print("boot records: none")
    return 0


if __name__ == "__main__":
    sys.exit(main())
