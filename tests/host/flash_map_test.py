#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""RESON-8's package and its flash map, from the built package and the built payload (no device):

  - the app area's JLFS records: run A is 19 whole sectors at app.h's APP_RES_BASE (0xC9000) and no record of the
    package's own files runs into it;
  - the package's update files: res.bin is a type-101 entry at that address (run A) and a type-102 extra at 0xEA000
    (run B); each has its own commit record naming its payload's length and CRC-32, each payload is the split
    generator's byte for byte, both sidecars (reson8-res.bin, reson8-res2.bin) are the package members before the sector
    padding, and base/tools/build.py's embedded arrays (build/app/gen/fm1_res_data.h) hold them;
  - the reset plan: a bootloader "WIPE USER DATA" re-derived from m-bootloader's own rule (../m-bootloader/src/core.c
    core_wipe_plan, 671-760, read at the revision this workspace has) over the package's descriptors erases the store
    pool and the presets and nothing else: not the app, not the instruments' region, not the panel calibration, not the
    update's staging, not the radio's band, not key_mac.

The plan is a re-derivation of that rule, not a substitute for m-bootloader's own suite (../m-bootloader: `make test`).

  tests/host/flash_map_test.py            (./build.sh first: build/app/reson8.bin, reson8.fwsc, reson8-res*.bin)
"""
import re
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "base" / "tools"))
import fm1pkg_make  # noqa: E402

BUILD = ROOT / "build" / "app"
GEN = ROOT / "build" / "gen"
FONT = BUILD / "gen" / "loom_font_big.bin"          # the bold and big faces the build put in run B (gen_font.py)
FONT_LEN = FONT.stat().st_size if FONT.exists() else -1
PRESETS = BUILD / "gen" / "presets.bin"            # the factory presets the build put in run B (gen_presets.py --region)
PRESETS_LEN = PRESETS.stat().st_size if PRESETS.exists() else -1
VOX = BUILD / "gen" / "vox_glot.bin"                # the glottal table the build put in run B (gen_vox.py --region)
VOX_LEN = VOX.stat().st_size if VOX.exists() else -1
PICK = ROOT / "tools/hybrid/steel/pick.pcm"
CAPACITY = 0x100000
APP_HI = 0xA3000                       # the app area's end (app/fm1.toml app_end)
APP_TABLE = 0x4000                     # app_dir_head's address: the app area's JLFS records (flash offset 0x4000)
REGION = (0xC9000, 19 * 0x1000)        # app.h APP_RES_BASE / APP_RES_SECTORS
REGION2 = (0xEA000, 18 * 0x1000)       # app.h APP_RES2_BASE / APP_RES2_SECTORS (USR, spec §3)
RES_MAGIC = 0x31534552                 # "RES1" (base/device/res.c)

bad = []


def _entry_ok(payload, i):
    """one 24 B entry (app/instruments.h), inside the payload: a set (identity 1 the builtin piano's, 2.. the region's;
    family 1 keyed or 2 held; a HYB1 record, its IMA stream and checkpoints), or the tables' (family 3 HBS_FAM_WT,
    identity 0: rec_len exactly 36864 B, no record, so no HYB1 and nothing else addressed), or the bold and
    big faces' (family 4 HBS_FAM_FONT, identity 0: the build's loom_font_big.bin, its length exactly, nothing else
    addressed), or the factory presets' (family 5 HBS_FAM_PRESETS, identity 0: the build's presets.bin, its length
    exactly), or the glottal table's (family 6 HBS_FAM_VOX, identity 0: the build's vox_glot.bin, its length exactly,
    nothing else addressed), or the shared guitar pick bank (family 7, 3328 bytes)"""
    at = 16 + 24 * i
    ident, family, flags, rec_off, rec_len, adp_off, n, ck_off = struct.unpack_from("<HBBIIIII", payload, at)
    nck = (n + 127) // 128
    if family in (4, 5, 6, 7):
        want = {4: FONT_LEN, 5: PRESETS_LEN, 6: VOX_LEN, 7: 3328}[family]
        return (ident == 0 and flags == 0 and not (rec_off & 3) and rec_len == want and
                rec_off + rec_len <= len(payload) and adp_off == 0 and n == 0 and ck_off == 0)
    if family == 3:
        return (ident == 0 and flags == 0 and not (rec_off & 3) and rec_len == 36864 and rec_off + rec_len <= len(payload) and
                adp_off == 0 and n == 0 and ck_off == 0)
    return (family in (1, 2) and flags == 0 and ident >= 1 and not (rec_off & 3) and not (ck_off & 3) and rec_len >= 32 and
            rec_off + rec_len <= len(payload) and adp_off + (n + 1) // 2 <= len(payload) and
            ck_off + 4 * nck <= len(payload) and payload[rec_off:rec_off + 4] == b"HYB1")


def _directory_ok(payload, count):
    """across the directory: every entry sound, identities unique, exactly one identity-1 entry (the builtin piano's,
    keys family 1), exactly one HBS_FAM_WT entry (the tables') and exactly one HBS_FAM_VOX entry (the glottal table's)"""
    ents = [struct.unpack_from("<HBB", payload, 16 + 24 * i) for i in range(count)]
    idents = [e[0] for e in ents if e[1] not in (3, 4, 5, 6, 7)]
    ones = [e for e in ents if e[0] == 1]
    return (all(_entry_ok(payload, i) for i in range(count)) and len(set(idents)) == len(idents) and
            len(ones) == 1 and ones[0][1] == 1 and sum(e[1] == 3 for e in ents) == 1 and
            sum(e[1] == 4 for e in ents) == 1 and sum(e[1] == 5 for e in ents) == 1 and
            sum(e[1] == 6 for e in ents) == 1 and sum(e[1] == 7 for e in ents) == 1)


def check(what, ok):
    print(f"  {'ok  ' if ok else 'FAIL'} {what}")
    if not ok:
        bad.append(what)


def n(mark):
    """the .fwsc's logical image: one marker byte after each of ufw()'s first 20 0x2F-byte blocks (fm1pkg_make.ufw)"""
    out, at = bytearray(), 0
    for _ in range(20):
        out += mark[at:at + 0x2F]
        at += 0x30
    return out + mark[at:]


def ufw_files(logical):
    """the package's update files as (type, name, offset, length, data): the header and each entry are ENC 0xFFFF
    (fm1pkg_make.ufw's own cipher, applied again)"""
    hdr = bytearray(logical[0:0x40])
    fm1pkg_make.enc(hdr, 0, len(hdr))
    out = []
    for i in range(struct.unpack_from("<H", hdr, 8)[0]):
        e = bytearray(logical[0x40 + i * 0x50:0x40 + (i + 1) * 0x50])
        fm1pkg_make.enc(e, 0, len(e))
        typ, _, _, _, off, ln, _ = struct.unpack_from("<HHHHIII", e, 0)
        out.append((typ, e[0x40:0x50].split(b"\0")[0].decode(), off, ln, bytes(logical[off:off + ln]),
                    struct.unpack_from("<I", e, fm1pkg_make.RES_AT)[0]))
    return out


def records(flash):
    """the app area's 32-byte JLFS records, as the bootloader reads them: SFC-decrypted with the region's base
    (flash_image wrote a region-local buffer with base 0, so the block addresses are the flash's own), each
    checked by its CRC-16 (core_record_parse)"""
    area = bytearray(flash)
    fm1pkg_make.sfc(area, APP_TABLE, 32 * 8, APP_TABLE, fm1pkg_make.KEY)
    out = []
    for i in range(8):
        raw = area[APP_TABLE + i * 32:APP_TABLE + (i + 1) * 32]
        dcrc, addr, size, attr, index = struct.unpack_from("<HIIBH", raw, 2)     # (the record: its CRC-16 first)
        name = raw[16:32].split(b"\0")[0].decode(errors="replace")
        if fm1pkg_make.crc16(raw[2:]) != struct.unpack_from("<H", raw, 0)[0]:
            break                                    # (an erased or foreign record ends the table)
        out.append({"name": name, "address": addr, "length": size, "attribute": attr, "index": index})
        if i == 0 and (attr != 0x83 or name != "app_area_head"):
            break
    return out


# the two descriptors the reset plan is built from: name, address, length, attribute (m-bootloader's meaning)
VM = ("VM", 0xA3000, 0x26000, 0x12)        # the store pool: 38 sectors of projects
BTIF = ("BTIF", 0xDE000, 0x2000, 0x92)    # the presets


def reserved(regions):
    """the package's reset descriptors, as (VM, BTIF) keyed by name: the addresses and lengths it declares for them"""
    found = {r["name"]: (r["address"], r["length"], r["attribute"]) for r in regions if r["name"] in ("VM", "BTIF")}
    return (("VM",) + found.get("VM", (None, None, None)) if "VM" in found else None,
            ("BTIF",) + found.get("BTIF", (None, None, None)) if "BTIF" in found else None)


def reserved_ok(regions):
    """1 when VM is the store pool and BTIF the presets, each with m-bootloader's own attribute"""
    vm, btif = reserved(regions)
    return vm == VM and btif == BTIF


def wipe_plan(regions, files, capacity=CAPACITY, table=APP_TABLE, smk=False):
    """m-bootloader's own rule (src/core.c core_wipe_plan, 671-760): a region named VM or BTIF, 4 KiB aligned and in
    range, overlapping no app file, kept whole; the plan is those ranges, at most two, not overlapping"""
    def overlaps(a, b_, c, d):
        return a < d and c < b_

    plan = []
    for r in regions:
        if r["name"] not in ("VM", "BTIF"):
            continue
        if r["attribute"] not in (0x12, 0x92) or not r["length"] or ((r["address"] | r["length"]) & 0xFFF):
            continue
        if not r["address"] + r["length"] <= capacity:
            continue
        end = r["address"] + r["length"]
        if any(overlaps(r["address"], end, table + f["address"], table + f["address"] + f["length"]) for f in files):
            continue
        start = max(r["address"], 0x4000)
        end = min(end, capacity - 0x1000)
        if smk and start >= 0xC1000 and start < 0xC2000:
            start = 0xC2000                       # (the smk board's radio trim: the FM-1 is not that board)
        if smk and 0xC1000 < end <= 0xC2000:
            end = 0xC1000
        if start >= end:
            continue
        if len(plan) == 2:
            return None                           # (the plan refuses a third)
        plan.append((start, end))
    plan.sort()
    if len(plan) == 2 and plan[1][0] < plan[0][1]:
        return None
    return plan or None


def constants_agree():
    """the addresses the map spells in several tools (a lint of the recurring-literal kind: a move fails here, with the
    place named): run B's base in every reader, and the loader's clear end as the store pool's end"""
    h = (ROOT / "app" / "app.h").read_text()

    def define(name):
        return int(re.search(rf"^\s*#\s*define\s+{name}\s+(0[xX][0-9A-Fa-f]+|\d+)u?\b", h, re.M)[1], 0)

    b = define("APP_RES2_BASE")
    sources = [("base/tools/fm1_resources.py", r"XRES_TYPE, RES2_BASE = 101, 102, (0[xX][0-9A-Fa-f]+)"),
               ("base/web/fm1pkg.js", r"RES2_BASE = (0[xX][0-9A-Fa-f]+)"),
               ("tools/check_boot_records.py", r"B_LO, B_HI = (0[xX][0-9A-Fa-f]+)"),
               ("tests/host/boot_records_test.py", r"B_BASE = (0[xX][0-9A-Fa-f]+)"),
               ("tests/host/flash_map_test.py", r"REGION2 = \((0[xX][0-9A-Fa-f]+)")]
    for rel, rx in sources:
        m = re.search(rx, (ROOT / rel).read_text())
        got = int(next(g for g in m.groups() if g), 0) if m else None
        check(f"{rel} spells run B's base as app.h's APP_RES2_BASE ({b:#x})", got == b)
    pool_end = define("APP_STORE_POOL_BASE") + define("APP_STORE_POOL_N") * 0x1000
    toml = (ROOT / "app" / "fm1.toml").read_text()
    clear = int(re.search(r"^app_clear_end\s*=\s*(0[xX][0-9A-Fa-f]+)", toml, re.M)[1], 0)
    check(f"fm1.toml's app_clear_end ({clear:#x}) is the store pool's end ({pool_end:#x})", clear == pool_end)
    tool = (ROOT / "base" / "tools" / "fm1pkg_make.py").read_text()
    check("fm1pkg_make's USR descriptor starts at run B's base",
          re.search(rf"entry\(0xFFFF, {b:#x}, 0x12000", tool, re.I) is not None)


def main():
    constants_agree()
    bin_path = BUILD / "reson8.bin"
    pkg_path = BUILD / "reson8.fwsc"
    res_path = BUILD / "reson8-res.bin"
    res2_path = BUILD / "reson8-res2.bin"
    for p in (bin_path, pkg_path, res_path, res2_path, FONT, PRESETS, VOX):
        if not p.exists():
            sys.exit(f"flash_map: no {p} (./build.sh first)")
    with tempfile.TemporaryDirectory() as td:
        ga, gb = Path(td) / "instr_res.bin", Path(td) / "instr_res2.bin"
        subprocess.run([sys.executable, str(ROOT / "tools/gen_instruments.py"), str(ga), "--split", str(gb),
                        "--font", str(FONT), "--presets", str(PRESETS), "--pick", str(PICK), "--vox", str(VOX)],
                       cwd=ROOT, check=True, capture_output=True)
        gen_a, gen_b = ga.read_bytes(), gb.read_bytes()
    logical = gen_a + gen_b

    # ---- the package's own view of the flash and of its update files
    files = ufw_files(n(pkg_path.read_bytes()))
    by_type = {f[0]: f for f in files}
    check("the package carries flash.bin, ota.bin, res.bin (101) and run B's extra (102)",
          sorted(by_type) == [0, 100, fm1pkg_make.RES_TYPE, fm1pkg_make.XRES_TYPE])
    flash = by_type[0][4]
    check("its flash image is the built app's, byte for byte (0x0..0xA3000: the app area and the boot head)",
          flash == fm1pkg_make.flash_image(bin_path.read_bytes(), fm1pkg_make.KEY, APP_HI) and len(flash) == APP_HI)

    # ---- the app area's records: the region's descriptor, and no file in it
    recs = records(flash)
    names = [r["name"] for r in recs]
    check("the app area's records decode (sfc with base 0x4000, every CRC-16)",
          names[:2] == ["app_area_head", "app.bin"] and set(names) >= {"app.bin", "cfg_tool.bin", "VM", "BTIF"})
    app_files = [r for r in recs[1:] if r["attribute"] == 0x82]
    regions = [r for r in recs[1:] if r["attribute"] in (0x12, 0x92)]
    vm_rec = [r for r in regions if r["name"] == "VM"]
    check(f"every app file ends at or below {APP_HI:#x}, and the VM descriptor starts there (adjacent, no overlap)",
          app_files and all(APP_TABLE + f["address"] + f["length"] <= APP_HI for f in app_files) and
          len(vm_rec) == 1 and vm_rec[0]["address"] == APP_HI)
    check("no file of the app's own runs into the instruments' region",
          not any(APP_TABLE + f["address"] < sum(REGION) and REGION[0] < APP_TABLE + f["address"] + f["length"]
                  for f in app_files))

    # ---- res.bin (run A): the region's first run the loader writes
    res_file = by_type[fm1pkg_make.RES_TYPE]
    sectors_a = -(-(32 + len(gen_a)) // 0x1000)        # the commit record and the payload, whole sectors
    check(f"res.bin is {sectors_a} whole sector(s) at {REGION[0]:#x}, inside the region's {REGION[1] // 0x1000}",
          res_file[5] == REGION[0] and res_file[3] == sectors_a * 0x1000 and len(res_file[4]) == res_file[3] and
          res_file[3] <= REGION[1])
    magic, ln, crc, _r0, _r1, _r2, _r3, hcrc = struct.unpack_from("<8I", res_file[4], 0)
    payload_a = res_file[4][32:32 + ln]
    check("run A's commit record: RES1, its payload's length, its CRC-32 and the record's own",
          magic == RES_MAGIC and hcrc == zlib.crc32(res_file[4][:28]) and ln == len(gen_a))
    check(f"run A's payload is {len(gen_a)} B and its CRC-32 is the record's", len(payload_a) == len(gen_a) and
          crc == zlib.crc32(payload_a))
    check("run A's payload is the split generator's run A byte for byte", payload_a == gen_a)

    # ---- res2.bin (run B): the type-102 extra in USR the loader writes
    res2_file = by_type[fm1pkg_make.XRES_TYPE]
    sectors_b = -(-(32 + len(gen_b)) // 0x1000)
    check(f"run B's extra is {sectors_b} whole sector(s) at {REGION2[0]:#x}, inside the run's {REGION2[1] // 0x1000}",
          res2_file[5] == REGION2[0] and res2_file[3] == sectors_b * 0x1000 and len(res2_file[4]) == res2_file[3] and
          res2_file[3] <= REGION2[1])
    magic2, ln2, crc2, _q0, _q1, _q2, _q3, hcrc2 = struct.unpack_from("<8I", res2_file[4], 0)
    payload_b = res2_file[4][32:32 + ln2]
    check("run B's commit record: RES1, its payload's length, its CRC-32 and the record's own",
          magic2 == RES_MAGIC and hcrc2 == zlib.crc32(res2_file[4][:28]) and ln2 == len(gen_b))
    check(f"run B's payload is {len(gen_b)} B and its CRC-32 is the record's", len(payload_b) == len(gen_b) and
          crc2 == zlib.crc32(payload_b))
    check("run B's payload is the split generator's run B byte for byte", payload_b == gen_b)

    contacts = PICK.read_bytes()
    check("both guitars share one pick bank in run A and no copy in the app",
          len(contacts) == 3328 and payload_a.count(contacts) == 1 and
          contacts not in payload_b and contacts not in bin_path.read_bytes())

    header = (BUILD / "gen" / "loom_font.h").read_text()
    at = [(m[1], [int(v) for v in m[2].split(",")]) for m in re.finditer(r"\{ &LFONT_(\w), \d, ([\d, ]+) \}", header)]
    faces, app = FONT.read_bytes(), bin_path.read_bytes()
    pixels = [faces[a[3]:b] for (_, a), b in zip(at, [min(n) for _, n in at[1:]] + [len(faces)])]   # (adv, boxes, off, data)
    check("the bold and the two big faces are in run B, one after the other, and the pixels of none are in the app",
          [f for f, _ in at] == ["B", "M", "L"] and [len(p) > n for p, n in zip(pixels, (3000, 2000, 5000))] == [True] * 3 and
          payload_b.count(faces) == 1 and f"#define LFONT_BIG_LEN {len(faces)}u" in header and
          not any(p in app for p in pixels))

    magic, version, count, dlen, rsv = struct.unpack_from("<4sHHII", gen_a, 0)
    check(f"run A's directory: HBS1 v{version}, {count} set(s), len {dlen} = 16 + 24 * {count}, reserved 0, in A",
          magic == b"HBS1" and version == 2 and dlen == 16 + 24 * count and rsv == 0 and dlen <= len(gen_a))
    check("   ...and each entry's fields lie inside the logical payload it addresses",
          all(_entry_ok(logical, i) for i in range(count)))
    check("   ...and across it: unique identities, exactly one identity-1 entry (keys family), one tables, one font, "
          "one presets, one pick and one vox entry",
          _directory_ok(logical, count))
    ents = [struct.unpack_from("<HBB", logical, 16 + 24 * i) for i in range(count)]
    pick = next(i for i, e in enumerate(ents) if e[1] == 7)
    off, size = struct.unpack_from("<II", logical, 16 + 24 * pick + 4)
    check("the pick entry addresses the original eight contacts", logical[off:off + size] == contacts)
    piano = next(i for i, e in enumerate(ents) if e[0] == 1)
    tables = next(i for i, e in enumerate(ents) if e[1] == 3)
    vox = next(i for i, e in enumerate(ents) if e[1] == 6)
    sets = [i for i, e in enumerate(ents) if e[0] > 1]
    for what, at, fmt, val in (("a second identity-1 entry", sets[0], "<H", 1),
                               ("a duplicate identity", sets[0], "<H", ents[sets[1]][0]),
                               ("the identity-1 entry in the held family", piano, "<B", 2),
                               ("a second tables entry", sets[0], "<B", 3),
                               ("no tables entry", tables, "<B", 1),
                               ("a second font entry", sets[0], "<B", 4),
                               ("a second presets entry", sets[0], "<B", 5)):
        broken = bytearray(logical)
        struct.pack_into(fmt, broken, 16 + 24 * at + (0 if fmt == "<H" else 2), val)   # identity at 0, family at 2
        check(f"the directory check bites: {what} is refused", not _directory_ok(bytes(broken), count))
    # the two vox cases isolate the directory's exactly-one-family-6 rule: every entry stays valid (_entry_ok), so
    # only that count refuses them (a family changed on a set or on the vox entry fails _entry_ok on its own)
    dup = bytearray(logical)
    dup[16 + 24 * sets[0]:16 + 24 * (sets[0] + 1)] = logical[16 + 24 * vox:16 + 24 * (vox + 1)]
    check("a second vox entry leaves every entry valid", all(_entry_ok(dup, i) for i in range(count)))
    check("the directory check bites: a second vox entry is refused", not _directory_ok(bytes(dup), count))
    check("no vox entry: the vox entry is the last and the entries before it stay valid",
          ents[-1][1] == 6 and all(_entry_ok(logical, i) for i in range(count - 1)))
    check("the directory check bites: no vox entry is refused", not _directory_ok(logical, count - 1))
    built = res_path.read_bytes()
    built2 = res2_path.read_bytes()
    check("built reson8-res.bin is run A's package member (its commit record and payload, before the sector padding)",
          res_file[4][:len(built)] == built and set(res_file[4][len(built):]) <= {0xFF} and
          len(built) == 32 + len(gen_a))
    check("built reson8-res2.bin is run B's package member (its commit record and payload, before the sector padding)",
          res2_file[4][:len(built2)] == built2 and set(res2_file[4][len(built2):]) <= {0xFF} and
          len(built2) == 32 + len(gen_b))

    fm1_res = (BUILD / "gen" / "fm1_res.h").read_text()
    mine = {k: int(v, 0) for k, v in
            re.findall(r"#define (FM1B_RES2?_[A-Z_]+) +(0[xX][0-9A-Fa-f]+|\d+)u?", fm1_res)}
    expect = {"FM1B_RES_LEN": len(logical), "FM1B_RES_CRC": zlib.crc32(logical), "FM1B_RES_CUT": len(gen_a),
              "FM1B_RES_CRC_A": zlib.crc32(gen_a), "FM1B_RES_BASE": REGION[0],
              "FM1B_RES2_BASE": REGION2[0], "FM1B_RES2_LEN": len(gen_b), "FM1B_RES2_CRC": zlib.crc32(gen_b)}
    check("build/app/gen/fm1_res.h: the logical length and CRC-32, run A's cut and CRC, both bases and run B's",
          mine == expect)
    data_h = (BUILD / "gen" / "fm1_res_data.h").read_text()

    def host_array(name):
        m = re.search(rf"{name}\[\] = \{{(.*?)\}};", data_h, re.S)
        return bytes(int(v) for v in m[1].replace("\n", "").split(",") if v.strip()) if m else b""

    check("the host build's embedded arrays (fm1_res_data.h) are run A then run B",
          host_array("fm1b_res_data") == gen_a and host_array("fm1b_res_data2") == gen_b)

    # ---- the reset plan: its two descriptors by name first (an aggregate range would pass whatever carried them)
    vm, btif = reserved(regions)
    check("the package declares VM = the store pool: 0xA3000 + 0x26000 (38 sectors), attribute 0x12", vm == VM)
    check("the package declares BTIF = the presets: 0xDE000 + 0x2000 (2 sectors), attribute 0x92", btif == BTIF)
    swapped = [dict(r) for r in regions]                     # the check bites: a temporary copy, names swapped
    for r in swapped:
        r["name"] = {"VM": "BTIF", "BTIF": "VM"}.get(r["name"], r["name"])
    check("a VM/BTIF swap in the decoded records is refused (the by-name check is not an aggregate)", not reserved_ok(swapped))
    before = [dict(r) for r in regions]                       # the descriptors this build carried before the sounds
    for r in before:                                          # moved (dfc9681: fm1pkg_make.py:145,147)
        if r["name"] == "VM":
            r["address"], r["length"] = 0x93000, 0x56000
        elif r["name"] == "BTIF":
            r["address"], r["length"] = 0xE9000, 0x1000
    # (that build had the normal slot: its app files end at 0x93000, which is where its VM began -- judged against this
    # build's files, the bigger slot's app.bin overlaps that VM and m-bootloader's rule would drop it). The records'
    # places are the slot's and cfg_tool's, not the app's bytes: any app that fits the normal slot gives them
    normal = [r for r in records(fm1pkg_make.flash_image(bin_path.read_bytes()[:fm1pkg_make.APP_SLOT],
                                                          fm1pkg_make.KEY))[1:]
              if r["attribute"] == 0x82]
    check("the descriptors of the build before the sounds moved are refused, and their plan would erase them",
          not reserved_ok(before) and
          any(a < REGION[0] + REGION[1] and REGION[0] < b_ for a, b_ in wipe_plan(before, normal)))
    plan = wipe_plan(regions, app_files)
    check("the wipe plan is the store pool and the presets", plan == [(0xA3000, 0xC9000), (0xDE000, 0xE0000)])
    check("the plan's two ranges are VM's and BTIF's own, in that order",
          vm is not None and btif is not None and
          plan == [(vm[1], vm[1] + vm[2]), (btif[1], btif[1] + btif[2])])
    keep = [("the instruments' region", *REGION), ("the instruments' second run", *REGION2), ("the panel calibration", 0xDC000, 0x2000),
            ("the update's staging", 0xE0000, 0x5000), ("the radio's VM band", 0xE7000, 0x3000),
            ("Felucca's settings", 0xFC000, 0x2000), ("key_mac", 0xFF000, 0x1000)]
    for what, at, size in keep:
        check(f"the wipe plan leaves {what} ({at:#x}, {size:#x}) alone",
              not any(a < at + size and at < b_ for a, b_ in plan))
    for f in app_files:
        check(f"the wipe plan leaves {f['name']} alone",
              not any(a < APP_TABLE + f["address"] + f["length"] and APP_TABLE + f["address"] < b_ for a, b_ in plan))
    check("the plan's own bounds: 4 KiB aligned, whole, inside the data area",
          all(a % 0x1000 == 0 and b_ % 0x1000 == 0 and 0x4000 <= a < b_ <= CAPACITY - 0x1000 for a, b_ in plan))

    print(f"flash_map: {len(bad)} failed" if bad else "flash_map: the package's map, payload and reset plan")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
