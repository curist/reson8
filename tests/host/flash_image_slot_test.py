#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""fm1pkg_make.flash_image lays the app area out at its slot (base/tools/fm1pkg_make.py), not at APP_SLOT:

  - at app_hi = 0x97000 (the pre-N=8 slot) an app longer than the normal slot comes back byte for byte from the
    decoded app area, padded with 0xFF; app.bin's record declares app_slot(0x97000) and its CRC-16 is over exactly
    those bytes; cfg_tool.bin starts after it with the SDK's bytes; PRCT/CODE is 0 .. 0x97000;
  - at app_hi = 0x9F000 (N = 8) and 0xA3000 (app/fm1.toml app_end) the same, with their larger slots;
  - at the default end, an app of APP_SLOT bytes the same, so the normal path stays as it was.

Lost once (93aaaad0): the slot sized the image while APP_SLOT laid it out, so a bigger app_end packed an app whose tail
cfg_tool overwrote and whose record failed its CRC -- with no build error. Synthetic apps, no build artefact (the SDK's
files come from AC79_SDK, as the packager's).

  tests/host/flash_image_slot_test.py
"""
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "base" / "tools"))
import fm1pkg_make as pk  # noqa: E402

AREA = 0x4000                      # the app area's flash offset (app_dir_head)
bad = []


def check(what, ok):
    print(f"  {'ok  ' if ok else 'FAIL'} {what}")
    if not ok:
        bad.append(what)


def records(area):
    """the app area's 32-byte records after app_area_head, as (name, offset, length, dcrc, tail16)"""
    out = []
    for i in range(1, 8):
        raw = area[i * 32:(i + 1) * 32]
        if pk.crc16(raw[2:]) != struct.unpack_from("<H", raw, 0)[0]:
            break
        dcrc, off, size = struct.unpack_from("<HII", raw, 2)
        name = raw[16:32].split(b"\0")[0].decode(errors="replace")
        out.append((name, off, size, dcrc, bytes(raw[16:32])))
    return out


def case(label, app_hi, app_len):
    app = bytes(i * 7 + (i >> 8) & 0xFF for i in range(app_len))       # every offset distinct enough to see a shift
    flash = pk.flash_image(app, pk.KEY, app_hi)
    slot = pk.app_slot(app_hi)
    check(f"{label}: flash.bin is {app_hi:#x} B", len(flash) == app_hi)
    area = bytearray(flash[AREA:])
    pk.sfc(area, 0, len(area), 0, pk.KEY)                                # the region's own base (flash_image's)
    recs = {r[0]: r for r in records(area)}
    a = recs.get("app.bin")
    check(f"{label}: app.bin's record declares the slot, {slot:#x} B", a is not None and a[2] == slot)
    stored = bytes(area[0x120:0x120 + slot])
    check(f"{label}: the stored bytes are the app padded with 0xFF, byte for byte",
          stored == app + b"\xFF" * (slot - len(app)))
    check(f"{label}: app.bin's CRC-16 is over exactly those bytes", a is not None and
          a[3] == pk.crc16(bytes(area[a[1]:a[1] + a[2]])))
    c = recs.get("cfg_tool.bin")
    cfg_tool = pk.sdk_file("cfg_tool.bin")
    check(f"{label}: cfg_tool.bin starts at 0x120 + {slot:#x}, the SDK's bytes",
          c is not None and c[1] == 0x120 + slot and c[2] == len(cfg_tool) and
          bytes(area[c[1]:c[1] + c[2]]) == cfg_tool)
    prct = [r for r in recs.values() if r[4][:4] == b"PRCT"]
    check(f"{label}: PRCT/CODE is 0 .. {app_hi:#x}", len(prct) == 1 and prct[0][1] == 0 and prct[0][2] == app_hi)


def main():
    case("0x97000, an app 36 B past the normal slot", 0x97000, pk.APP_SLOT + 36)
    case("0x9F000 (N = 8), an app 36 B past the 0x97000 slot", 0x9F000, pk.app_slot(0x97000) + 36)
    case("0xA3000, an app 36 B past the 0x9F000 slot", 0xA3000, pk.app_slot(0x9F000) + 36)
    case("the default slot, an app of APP_SLOT bytes", pk.FLASH_SIZE, pk.APP_SLOT)
    print(f"flash_image_slot: {len(bad)} failed" if bad else "flash_image_slot: the app area at its slot")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
