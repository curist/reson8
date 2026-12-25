#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""RESON-8's boot-record gate (tools/check_boot_records.py), against the built firmware and its regions:

  - the image as built carries no window that the bootloader's update-request scan would select (the CLI on the real
    app and region reports none, and prints every span);
  - a window planted in the app's code (the old store pool's band) is reported: boundary 0x98000 for a window at 0x97F00, its type field
    zero, because the scan selects before it validates (m-bootloader src/core.c core_request_scan);
  - a window planted in run A's first sector tail (its boundary derived from FM1B_RES_BASE), and one whose stored
    CRC-16 is zero (the loader rejects it, ldr_core.c:162-165, but the bootloader selects it), are refused by the
    CLI (non-zero, the boundary named);
  - a two-run image whose second sector of B (0xEBF00, boundary 0xEC000) holds a matching window is refused with
    exit 1;
  - a B sector whose 0xF06/0xF07 is a bit-subset of "A"/"T" (a pair a partial NOR program could read as a record) is
    refused, even when no complete window matches;
  - the build's span list (build/app/gen/regions.txt) names run A and run B, at their own bases;
  - the gate-then-publish order leaves no final artifact after a rejected or missing span.

  tests/host/boot_records_test.py          (./build.sh first: build/app/reson8.bin, build/app/reson8-res.bin)
"""
import os
import re
import shlex
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "base" / "tools"))
sys.path.insert(0, str(ROOT / "tools"))
import build  # noqa: E402
import check_boot_records as G  # noqa: E402
import fm1pkg_make  # noqa: E402
import fm1_resources  # noqa: E402

BUILD = ROOT / "build" / "app"
GEN = BUILD / "gen"
TOOL = ROOT / "tools" / "check_boot_records.py"
BUILD_PY = ROOT / "base" / "tools" / "build.py"
REGIONS = GEN / "regions.txt"
WINDOW_AT = 0x97F00                     # (inside the app's code since N = 8, once the store pool's band): the boundary above it is 0x98000
B_BASE = 0xEA000                        # run B's window [0xEA000, 0xFC000): spec §4
bad = []


def check(what, ok):
    print(f"  {'ok  ' if ok else 'FAIL'} {what}")
    if not ok:
        bad.append(what)


def res_base(name="FM1B_RES_BASE"):
    m = re.search(rf"^#define {name} (0x[0-9a-f]+)u$", (GEN / "fm1_res.h").read_text(), re.M)
    return int(m[1], 0)


def window(kind=0):
    """80 bytes the bootloader's scan selects: "AT" at +6, a CRC-16 over +2..79 at +0, and a type of zero at +2"""
    w = bytearray(80)
    struct.pack_into("<H", w, 6, 0x5441)
    struct.pack_into("<H", w, 2, kind)
    struct.pack_into("<H", w, 0, fm1pkg_make.crc16(bytes(w[2:80])))
    return bytes(w)


def _crc16_table():
    t = []
    for i in range(256):
        c = i << 8
        for _ in range(8):
            c = ((c << 1) ^ 0x1021) if c & 0x8000 else c << 1
            c &= 0xFFFF
        t.append(c)
    return t


CRC_T = _crc16_table()


def crc16_fast(data, c=0):
    for b in data:
        c = ((c << 8) & 0xFFFF) ^ CRC_T[((c >> 8) ^ b) & 0xFF]
    return c


def zero_crc_window():
    """80 bytes with "AT" at +6, type zero, stored CRC-16 zero, and bytes 2..79 whose CRC-16 is also zero: the
    loader's record test refuses a zero CRC (ldr_core.c:162-165), the bootloader's scan selects it"""
    w = bytearray(80)
    struct.pack_into("<H", w, 6, 0x5441)
    struct.pack_into("<H", w, 2, 0)
    for v in range(65536):
        w[78], w[79] = v & 0xFF, v >> 8
        if crc16_fast(w[2:80]) == 0:
            return bytes(w)
    raise AssertionError("no two-byte field makes the CRC-16 zero")


def scan_selects(w):
    """m-bootloader's predicate (core_request_scan): no condition on the type, and a zero CRC counts"""
    return struct.unpack_from("<H", w, 6)[0] == 0x5441 and \
        fm1pkg_make.crc16(w[2:80]) == struct.unpack_from("<H", w, 0)[0]


def cli(app, spans):
    args = [sys.executable, str(TOOL), str(app)]
    for path, base in spans:
        args += ["--span", f"{path}={base:#x}"]
    r = subprocess.run(args, capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def gate_then_publish(app, app_dir, spans, out_dir):
    """the order tools/build.sh enforces: a failing gate stops before base/tools/build.py --publish (its build
    directory FM1B_OUT, as tools/build.sh sets it)"""
    args = [sys.executable, str(TOOL), str(app)]
    for path, base in spans:
        args += ["--span", f"{path}={base:#x}"]
    cmd = "set -e; " + " ".join(shlex.quote(str(a)) for a in args) + "; " + \
        " ".join(shlex.quote(str(a)) for a in [sys.executable, str(BUILD_PY), str(app_dir), "--publish"])
    return subprocess.run(["sh", "-c", cmd], capture_output=True, text=True, env={**os.environ, "FM1B_OUT": str(out_dir)})


def main():
    app_path, res_path, res2_path = BUILD / "reson8.bin", BUILD / "reson8-res.bin", BUILD / "reson8-res2.bin"
    for p in (app_path, res_path, res2_path, REGIONS):
        if not p.exists():
            sys.exit(f"boot-records: no {p} (./build.sh first)")
    app, res, base = app_path.read_bytes(), res_path.read_bytes(), res_base()
    res2, base2 = res2_path.read_bytes(), res_base("FM1B_RES2_BASE")
    planted = window()

    # ---- (a) the image as built: no window reads as an update request
    image = G.image_of(app, [(res, base), (res2, base2)])
    check(f"the built image ({len(image)} B) has no window the scan selects", G.check(image) == [])
    rc, out = cli(app_path, [(res_path, base), (res2_path, base2)])
    check("the CLI on the real app and regions passes and says so",
          rc == 0 and "boot records: none" in out)
    check(f"the CLI prints the spans at {base:#x} and {base2:#x}",
          f"at {base:#x}" in out and f"at {base2:#x}" in out)

    # ---- (b) a window planted in the app's code (once the pool's band): check() names its boundary, though its type is zero
    check("the planted window is one the scan selects (AT at +6, its CRC-16 at +0, type zero at +2)",
          scan_selects(planted) and struct.unpack_from("<H", planted, 2)[0] == 0)
    image = bytearray(image)
    image[WINDOW_AT:WINDOW_AT + 80] = planted
    hits = G.check(bytes(image))
    check(f"check() reports it: boundary 0x98000 at a window 0x97F00 (got {[(hex(b), hex(w)) for b, w in hits]})",
          hits == [(0x98000, WINDOW_AT)])

    # ---- (c) a window planted in run A's first sector tail (boundary derived from FM1B_RES_BASE): the CLI carries
    # the region as the part's own bytes: the region's payload padded as the loader pads it, the tail then 0xFF
    a_boundary, a_tail = base + 0x1000, base + 0xF00
    off = a_tail - (base + fm1_resources.HEAD)
    payload = bytearray(b"\xFF" * (0x1000 - fm1_resources.HEAD))
    check(f"the window fits A's sector tail at {off:#x} (absolute {base + fm1_resources.HEAD + off:#x})",
          off + 80 <= len(payload) and a_tail == base + 0xF00 and a_boundary == base + 0x1000)
    payload[off:off + 80] = planted
    with tempfile.TemporaryDirectory() as tmp:
        planted_res = Path(tmp) / "planted-res.bin"
        planted_res.write_bytes(build.res_file(bytes(payload)))
        rc, out = cli(app_path, [(planted_res, base)])
    check(f"the CLI refuses it, naming the boundary {a_boundary:#x} (exit {rc})",
          rc != 0 and f"{a_boundary:#x}" in out.lower())
    if rc == 0:
        print(out)

    # ---- (d) a stored zero CRC-16 window: the loader refuses it, the bootloader selects it
    zero = zero_crc_window()
    check("the zero-CRC window is selected by the scan (AT at +6, computed CRC-16 zero at +0)",
          scan_selects(zero) and struct.unpack_from("<H", zero, 0)[0] == 0)
    payload[off:off + 80] = zero
    with tempfile.TemporaryDirectory() as tmp:
        zero_res = Path(tmp) / "zero-res.bin"
        zero_res.write_bytes(build.res_file(bytes(payload)))
        rc, out = cli(app_path, [(zero_res, base)])
    check(f"the CLI refuses the zero-CRC window, naming {a_boundary:#x} (exit {rc})",
          rc == 1 and f"{a_boundary:#x}" in out.lower())
    if rc != 1:
        print(out)

    # ---- (e) a two-run image: B's second sector tail at 0xEBF00, boundary 0xEC000, holds a matching window
    b_win_at, b_boundary = B_BASE + 0x1F00, B_BASE + 0x2000
    b_payload = bytearray(b"\xFF" * 0x2000)
    b_off = b_win_at - (B_BASE + fm1_resources.HEAD)
    check(f"B's window is at 0xEBF00 with boundary 0xEC000 (payload offset {b_off:#x})",
          b_win_at == 0xEBF00 and b_boundary == 0xEC000 and b_off + 80 <= len(b_payload))
    b_payload[b_off:b_off + 80] = planted
    b_win_res = build.res_file(bytes(b_payload))
    with tempfile.TemporaryDirectory() as tmp:
        b_res = Path(tmp) / "b-res.bin"
        b_res.write_bytes(b_win_res)
        rc, out = cli(app_path, [(res_path, base), (b_res, B_BASE)])
    check(f"the CLI refuses it with exit 1, naming 0xec000 (exit {rc})",
          rc == 1 and "0xec000" in out.lower())
    if rc != 1:
        print(out)

    # ---- (f) a B sector whose 0xF06/0xF07 is a bit-subset of "A"/"T" (0x00/0x00, not literal "AT"): refused by the
    # interrupted-write rule, though the complete byte scan selects no window
    b_payload = bytearray(b"\xFF" * 0x2000)
    toe = 0xF06 - fm1_resources.HEAD
    b_payload[toe], b_payload[toe + 1] = 0x00, 0x00
    b_tail_res = build.res_file(bytes(b_payload))
    image = G.image_of(app, [(b_tail_res, B_BASE)])
    check("the complete byte scan alone selects no window there", G.check(image) == [])
    check("tail_hits names B's first sector with 0x00/0x00",
          G.tail_hits(image, B_BASE, len(b_tail_res)) == [(B_BASE, 0x00, 0x00)])
    with tempfile.TemporaryDirectory() as tmp:
        b_res = Path(tmp) / "b-tail-res.bin"
        b_res.write_bytes(b_tail_res)
        rc, out = cli(app_path, [(b_res, B_BASE)])
    check(f"the CLI refuses it with exit 1, naming the tail rule and 0xF06 (exit {rc})",
          rc == 1 and "tail rule" in out.lower() and "0xf06" in out.lower() and f"{B_BASE:#x}" in out.lower())
    if rc != 1:
        print(out)

    # ---- (g) the build's span list reports run A and run B at their own bases
    lines = [line for line in REGIONS.read_text().splitlines() if line.strip()]
    parsed = [line.partition("=") for line in lines]
    check("the build's span list has two spans (run A and run B)", len(lines) == 2)
    check(f"its spans are the built sidecars at FM1B_RES_BASE {base:#x} and FM1B_RES2_BASE {base2:#x}",
          bool(lines) and [(Path(p), int(b, 0)) for p, _, b in parsed] ==
          [(res_path, base), (res2_path, base2)])
    rc, out = cli(app_path, [(res_path, base), (res2_path, base2)])
    span_lines = [line for line in out.splitlines() if line.startswith("span ")]
    check("the gate prints both spans", rc == 0 and len(span_lines) == 2 and
          f"{base:#x}" in span_lines[0] and f"{base2:#x}" in span_lines[1])

    # ---- (h) build-level: a rejected or missing span stops before publish, leaving no final artifact
    def deferred(tmp):
        out_dir = Path(tmp) / "build" / "app"
        out_dir.mkdir(parents=True)
        (out_dir / "reson8.fwsc.tmp").write_bytes(b"fake-package")
        (out_dir / "reson8-res.bin.tmp").write_bytes(res)
        (out_dir / "publish.txt").write_text("reson8.fwsc.tmp\treson8.fwsc\nreson8-res.bin.tmp\treson8-res.bin\n")
        return Path(tmp) / "app", out_dir

    with tempfile.TemporaryDirectory() as tmp:
        app_dir, out_dir = deferred(tmp)
        r = gate_then_publish(app_path, app_dir, [(Path(tmp) / "missing-res.bin", B_BASE)], out_dir)
        check("a missing span fails the gate before publish: no final package or sidecar",
              r.returncode != 0 and not (out_dir / "reson8.fwsc").exists()
              and not (out_dir / "reson8-res.bin").exists() and (out_dir / "reson8.fwsc.tmp").exists())
    with tempfile.TemporaryDirectory() as tmp:
        app_dir, out_dir = deferred(tmp)
        b_res = Path(tmp) / "bad-b.bin"
        b_res.write_bytes(b_win_res)
        r = gate_then_publish(app_path, app_dir, [(b_res, B_BASE)], out_dir)
        check("a rejected span fails the gate before publish: no final package or sidecar",
              r.returncode != 0 and not (out_dir / "reson8.fwsc").exists()
              and not (out_dir / "reson8-res.bin").exists() and (out_dir / "reson8.fwsc.tmp").exists())
        r = gate_then_publish(app_path, app_dir, [(res_path, base)], out_dir)
        check("a passing gate publishes both by rename, leaving no temp names",
              r.returncode == 0 and (out_dir / "reson8.fwsc").read_bytes() == b"fake-package"
              and (out_dir / "reson8-res.bin").read_bytes() == res
              and not (out_dir / "reson8.fwsc.tmp").exists()
              and not (out_dir / "reson8-res.bin.tmp").exists()
              and not (out_dir / "publish.txt").exists())

    print(f"boot records: {'FAIL' if bad else 'none'}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
