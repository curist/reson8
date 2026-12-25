#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The instruments' region payload (docs/superpowers/specs/2026-11-17-hybrid-band-region-design.md §4, §6): the
`HBS1` header, one 24-byte entry a set, then the sets themselves, each a HYB1 record and its one IMA attack stream, and
last the frames wavetables' entry and bytes.
The package takes it as its resource file (fm1.toml resources) and fm1-base's device/res.c vouches for it as it would
for any payload; app/instruments.c reads it in place and hyb_parse is the judge of each record it addresses.

  header 16 B   'HBS1' · u16 version 2 · u16 count · u32 len (this header and the table) · u32 0
  entry 24 B    u16 identity · u8 family · u8 flags (0) · u32 rec_off · u32 rec_len · u32 adp_off · u32 n ·
                u32 ck_off      (offsets from the payload's first byte; nck = (n + 127) / 128, never stored)
  then, a set at a time: the record · pad to 4 · its checkpoints · its IMA bytes · pad to 4
  the tables    one more entry, the last: identity 0, family 3 (HBS_FAM_WT), rec_off/rec_len the 36,864 table bytes
                (gen_wavetables.region_bytes(), WT's order), 4-aligned; adp_off, n, ck_off 0. Its bytes follow the sets.

With --font FILE one more entry, the last: identity 0, family 4 (HBS_FAM_FONT), rec_off/rec_len the two big
faces' glyph data (tools/gen_font.py writes FILE beside loom_font.h; app/gfx_loom.c draws from it in place: upstream LOOM
4dbbc8f1's LFL1), 4-aligned, after the tables' bytes (in run B with --split); adp_off, n, ck_off 0. With --presets FILE
one more after it: family 5 (HBS_FAM_PRESETS), the factory presets' bytes (tools/gen_presets.py --region writes FILE:
app/project.c presets_find takes them in place), the same way. With --pick FILE one more after the presets': family 7
(HBS_FAM_PICK), the guitars' one bank of signed 8-bit contacts (with --split in run A after its sets, or in run B if it
doesn't fit there; app/instruments.c instr_pick reads it in place). With --vox FILE one more after that: family 6 (HBS_FAM_VOX), the glottal table's Q15 bytes (tools/gen_vox.py --region writes FILE; app/instruments.c instr_vox and
app/dsp/vox.c read them in place), the same way.

With --split the payload is written in two files (docs/superpowers/specs/2026-12-09-flash-map-n8-design.md §3, §4):
run A gets the header, the directory (all its entries), the sets that fit its capacity, whole, and then the pick bank;
run B gets the frames wavetables' bytes (always, because the entry stays in directory A and only its addressed bytes
move), the other extras and any set A no longer holds. Logical offsets are run A's bytes then run B's. Every run B sector's bytes at
0xF06/0xF07 must not be a bit-subset of "A"/"T" -- no complete or partially programmed NOR tail may read as an update
request -- so on a trip the generator inserts 4 B of padding at the beginning of run B's payload (shifting every
logical offset at or past the cut) and re-checks, at most MAX_PADDING_PASSES times.

The builtin piano (`grand`, identity 1, the first entry) is a set like the others, from the files tools/gen_hybrid.py
compiles into hybrid_set.h (tools/hybrid/piano.rec and piano.atk, flat). tools/instruments.py is the table: which sets
there are, their identities and their names.

Beside the payload it writes `instr_sets.h` (the firmware's tables, app/dsp/synth.c: HYB_SETS, HYB_SET_ID, HYB_SET_N,
and each set's family, HYB_SET_FAM, which names a held set's X1 the vibrato's rate), so the build's list and the
region's contents come from one place.

  tools/gen_instruments.py OUT.bin                  (run by the build: app/fm1.toml gen; the host tests run it too)
  tools/gen_instruments.py OUT_A.bin --split OUT_B.bin [--font FONT.bin] [--presets PRESETS.bin] [--pick pick.pcm] [--vox VOX.bin]
"""
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import instruments  # noqa: E402
import gen_wavetables  # noqa: E402
import gen_out  # noqa: E402

MAGIC, VERSION = b"HBS1", 2
FAM_WT, WT_BYTES = 3, 36864                           # app/instruments.h: HBS_FAM_WT, HBS_WT_BYTES
FAM_FONT = 4                                          # app/instruments.h: HBS_FAM_FONT
FAM_PRESETS = 5                                       # app/instruments.h: HBS_FAM_PRESETS
FAM_VOX = 6                                           # app/instruments.h: HBS_FAM_VOX
FAM_PICK = 7                                         # app/instruments.h: HBS_FAM_PICK
HEAD, ENT = 16, 24
BLK = 128                                            # a checkpoint a block of the attack stream (sampleio.BLK)
HERE = Path(__file__).resolve().parent
RES_SECTORS_A, RES_SECTORS_B = 19, 18                # the map after N = 8: 37 sectors in two runs
MAX_PAYLOAD_A = RES_SECTORS_A * 4096 - 32            # each run's payload space: its sectors less its record
MAX_PAYLOAD_B = RES_SECTORS_B * 4096 - 32
assert MAX_PAYLOAD_A + MAX_PAYLOAD_B == 37 * 4096 - 64
MAX_PAYLOAD = MAX_PAYLOAD_A + MAX_PAYLOAD_B          # the host fixture's whole logical payload: both runs less both records
# The 146-preset bank put sector 12's tail in the glottal table's zeros: its first safe shift was 440 B (110 passes).
# The search goes to 512 B: a payload that needs more is refused for its length (pad_run_b) when run B has less room.
MAX_PADDING_PASSES = 128


def fail(msg):
    sys.exit(f"gen_instruments: {msg}")


def load(spec):
    """a set's committed record and attack stream, checked the way tools/gen_hybrid.py checks the piano's"""
    # the builtin's files are flat (tools/hybrid/piano.*, where gen_hybrid.py reads them); a region set's have a directory
    d = HERE / "hybrid" if spec["builtin"] else HERE / "hybrid" / spec["name"]
    rec_p, atk_p = d / f"{spec['name']}.rec", d / f"{spec['name']}.atk"
    for p in (rec_p, atk_p):
        if not p.exists():
            fail(f"{p.relative_to(HERE.parent)} is missing: run tools/hybrid_cal.py --set {spec['name']}")
    rec, atk = rec_p.read_bytes(), atk_p.read_bytes()
    if rec[:4] != b"HYB1" or len(rec) < 32 or struct.unpack_from("<I", rec, 24)[0] != len(rec):
        fail(f"{rec_p.relative_to(HERE.parent)} is not a whole HYB1 record")
    ident, family = struct.unpack_from("<H", rec, 6)[0], rec[5]
    if ident != spec["identity"] or family != spec["family"]:
        fail(f"{rec_p.name}: identity {ident}, family {family} (tools/instruments.py says "
             f"{spec['identity']}, {spec['family']})")
    n, nck = struct.unpack_from("<II", atk)
    if nck != (n + BLK - 1) // BLK or len(atk) != 8 + 4 * nck + (n + 1) // 2:
        fail(f"{atk_p.name}: {n} samples, {nck} checkpoints, {len(atk)} B do not agree")
    return rec, atk[8:8 + 4 * nck], atk[8 + 4 * nck:], n


def pack_set(rec, ck, adp):
    """one set's bytes in the payload: its record padded to 4, its checkpoints, its IMA bytes padded to 4"""
    return rec + b"\0" * (-len(rec) % 4) + ck + adp + b"\0" * (-len(adp) % 4)


def tail_pair_ok(f6, f7):
    """0 when a run B sector's payload bytes at 0xF06/0xF07 could combine into "A"/"T" under some NOR state"""
    return (f6 & ~0x41) != 0 or (f7 & ~0x54) != 0


def first_bad_b_sector(payload):
    """(sector, payload offset, f6, f7) of the first run B sector whose 0xF06/0xF07 is a bit-subset of "A"/"T", or None.
    The wrapped B image is its 32-byte record then the payload, as device/res.c checks each fetched sector."""
    n = len(payload)
    for k in range((32 + n + 4095) // 4096):
        p = k * 4096 + 0xF06 - 32
        f6 = payload[p] if p < n else 0xFF
        f7 = payload[p + 1] if p + 1 < n else 0xFF
        if not tail_pair_ok(f6, f7):
            return k, p, f6, f7
    return None


def pad_run_b(body):
    """run B's payload (its sets and the tables' bytes) with padding at its start until every sector's tail rule holds"""
    pad, passes = 0, 0
    while True:
        payload = b"\0" * pad + body
        if len(payload) > MAX_PAYLOAD_B:
            fail(f"run B's payload is {len(payload)} B ({pad} B of it padding), {len(payload) - MAX_PAYLOAD_B} B more than "
                 f"its {MAX_PAYLOAD_B} B: take something out of the region (docs/flash-map.md)")
        bad = first_bad_b_sector(payload)
        if bad is None:
            return payload, passes
        if passes >= MAX_PADDING_PASSES:
            sector, _off, f6, f7 = bad
            fail(f"run B sector {sector} is still a bit-subset of \"A\"/\"T\" at 0xF06/0xF07 "
                 f"({f6:#04x}/{f7:#04x}) after {passes} padding passes")
        pad += 4
        passes += 1


def write_sets_header(out, sets):
    ids = ", ".join(f"{s['identity']}u" for s in sets)
    names = ", ".join(f"\"{s['name']}\"" for s in sets)
    fams = ", ".join(f"{s['family']}u" for s in sets)
    gen_out.write(out.parent / "instr_sets.h",
        "/* SPDX-License-Identifier: MPL-2.0 */\n"
        "/* generated by tools/gen_instruments.py from tools/instruments.py: the hybrid's instruments, the builtin first. E1 is\n"
        " * this table's index (identity 1 + knob); the identity is the record's own. */\n"
        "#pragma once\n"
        f"#define HYB_SETS {len(sets)}u\n"
        "static const uint16_t HYB_SET_ID[HYB_SETS] = {" + ids + "};\n"
        "static const char *const HYB_SET_N[HYB_SETS] = {" + names + "};\n"
        "/* the record's family, 1 keyed or 2 held (HYB_FAM_KEYS, HYB_FAM_HELD): a held set's X1 is its vibrato's rate */\n"
        "static const uint8_t HYB_SET_FAM[] = {" + fams + "};\n"
        "_Static_assert(sizeof HYB_SET_FAM == HYB_SETS, \"a family for every set\");\n")


def extras_of(font, presets, vox, pick):
    """the entries after the tables', in their order: (family, what, bytes)"""
    out = []
    for fam, what, f in ((FAM_FONT, "font", font), (FAM_PRESETS, "presets", presets),
                         (FAM_PICK, "pick", pick), (FAM_VOX, "vox", vox)):
        if f:
            b = Path(f).read_bytes()
            if fam == FAM_PICK and len(b) != 4 * (192 + 640):
                fail("expected four ticks and four scrapes in pick.pcm")
            if not b:
                fail(f"--{what}: an empty file")
            out.append((fam, what, b))
    return out


def main(out, out_split=None, font=None, presets=None, vox=None, pick=None):
    sets = instruments.SETS                          # the builtin piano first (identity 1), then the region's sets
    wt = gen_wavetables.region_bytes()
    if len(wt) != WT_BYTES:
        fail(f"the tables are {len(wt)} B, app/instruments.h's HBS_WT_BYTES is {WT_BYTES}")
    p = Path(out)
    xs = extras_of(font, presets, vox, pick)
    extra = 1 + len(xs)                              # the tables and optional assets
    if out_split is not None:
        return split_main(p, Path(out_split), sets, wt, xs)
    base, body, table = HEAD + ENT * (len(sets) + extra), b"", b""
    for s in sets:
        rec, ck, adp, n = load(s)
        rec_off = base + len(body)
        body += rec + b"\0" * (-len(rec) % 4)
        ck_off = base + len(body)
        body += ck
        adp_off = base + len(body)
        body += adp + b"\0" * (-len(adp) % 4)
        table += struct.pack("<HBBIIIII", s["identity"], s["family"], 0, rec_off, len(rec), adp_off, n, ck_off)
        print(f"  {s['name']}: identity {s['identity']}, record {len(rec)} B, attack {n} samples "
              f"({(n + 1) // 2} B + {len(ck) // 4} checkpoints), {len(rec) + len(ck) + len(adp)} B")
    assert len(body) % 4 == 0 and base % 4 == 0      # the tables start 4-aligned
    wt_off = base + len(body)
    table += struct.pack("<HBBIIIII", 0, FAM_WT, 0, wt_off, len(wt), 0, 0, 0)
    body += wt
    print(f"  tables: identity 0, family {FAM_WT}, {len(wt)} B at {wt_off}")
    for fam, what, b in xs:
        table += struct.pack("<HBBIIIII", 0, fam, 0, base + len(body), len(b), 0, 0, 0)
        print(f"  {what}: identity 0, family {fam}, {len(b)} B at {base + len(body)}")
        body += b + b"\0" * (-len(b) % 4)
    assert len(table) == ENT * (len(sets) + extra)
    payload = struct.pack("<4sHHII", MAGIC, VERSION, len(sets) + extra, HEAD + len(table), 0) + table + body
    if len(payload) > MAX_PAYLOAD:
        fail(f"{len(payload)} B does not fit the region's {MAX_PAYLOAD} B")

    gen_out.write(p, payload)
    write_sets_header(p, sets)
    print(f"instruments: {len(payload)} B, {len(sets)} set(s) and the tables: {len(payload) + 32} B of record in "
          f"{-(-(len(payload) + 32) // 4096)} of the region's {RES_SECTORS_A + RES_SECTORS_B} sectors (one run; "
          f"the build splits {RES_SECTORS_A} + {RES_SECTORS_B})")


def split_main(p, pb, sets, wt, xs=()):
    entries = []
    for s in sets:
        rec, ck, adp, n = load(s)
        entries.append((s, rec, ck, adp, n, pack_set(rec, ck, adp)))
        print(f"  {s['name']}: identity {s['identity']}, record {len(rec)} B, attack {n} samples "
              f"({(n + 1) // 2} B + {len(ck) // 4} checkpoints), {len(rec) + len(ck) + len(adp)} B")

    base = HEAD + ENT * (len(sets) + 1 + len(xs))
    a_sets, b_sets = [], []
    a_local, b_local = {}, {}
    a_len = b_len = 0
    a_fits = True
    for i, e in enumerate(entries):
        if a_fits and base + a_len + len(e[5]) <= MAX_PAYLOAD_A:
            a_local[i] = a_len
            a_sets.append(e)
            a_len += len(e[5])
        else:
            a_fits = False
            b_local[i] = b_len
            b_sets.append(e)
            b_len += len(e[5])
    # the pick bank goes after run A's sets while it fits: run B's room is for what grows, the presets
    a_xs = [x for x in xs if x[0] == FAM_PICK and base + a_len + len(x[2]) + (-len(x[2]) % 4) <= MAX_PAYLOAD_A]
    a_extra = b"".join(b + b"\0" * (-len(b) % 4) for _fam, _what, b in a_xs)
    cut = base + a_len + len(a_extra)

    b_body = b"".join(e[5] for e in b_sets) + wt     # (the tables' bytes are 4-aligned: the extras' starts are too)
    for x in xs:
        b = b"" if x in a_xs else x[2]
        b_body += b + b"\0" * (-len(b) % 4)
    b_payload, padding_passes = pad_run_b(b_body)
    B_pad = padding_passes * 4

    table = b""
    for i, (s, rec, ck, adp, n, _blk) in enumerate(entries):
        block_start = (cut + B_pad + b_local[i]) if i in b_local else (base + a_local[i])
        rec_off = block_start
        ck_off = block_start + len(rec) + (-len(rec) % 4)
        adp_off = ck_off + len(ck)
        table += struct.pack("<HBBIIIII", s["identity"], s["family"], 0, rec_off, len(rec), adp_off, n, ck_off)
    wt_off = cut + B_pad + b_len
    table += struct.pack("<HBBIIIII", 0, FAM_WT, 0, wt_off, len(wt), 0, 0, 0)
    print(f"  tables: identity 0, family {FAM_WT}, {len(wt)} B at {wt_off}")
    at = {"A": base + a_len, "B": wt_off + len(wt)}
    for x in xs:
        fam, what, b = x
        run = "A" if x in a_xs else "B"
        table += struct.pack("<HBBIIIII", 0, fam, 0, at[run], len(b), 0, 0, 0)
        print(f"  {what}: identity 0, family {fam}, {len(b)} B at {at[run]} (run {run})")
        at[run] += len(b) + (-len(b) % 4)
    assert len(table) == ENT * (len(sets) + 1 + len(xs))
    a_payload = (struct.pack("<4sHHII", MAGIC, VERSION, len(table) // ENT, HEAD + len(table), 0) + table +
                 b"".join(e[5] for e in a_sets) + a_extra)
    assert len(a_payload) == cut
    if len(a_payload) > MAX_PAYLOAD_A:
        fail(f"run A's payload is {len(a_payload)} B, more than its {MAX_PAYLOAD_A} B")

    gen_out.write(p, a_payload)
    gen_out.write(pb, b_payload)
    write_sets_header(p, sets)
    sa = (len(a_payload) + 32 + 4095) // 4096
    sb = (len(b_payload) + 32 + 4095) // 4096
    print(f"  split: run A {len(a_payload)} B payload / {len(a_payload) + 32} B wrapped / "
          f"{sa} of {RES_SECTORS_A} sectors, {MAX_PAYLOAD_A - len(a_payload)} B left")
    print(f"  split: run B {len(b_payload)} B payload / {len(b_payload) + 32} B wrapped / "
          f"{sb} of {RES_SECTORS_B} sectors, {padding_passes} padding pass(es), {MAX_PAYLOAD_B - len(b_payload)} B left")


if __name__ == "__main__":
    args = sys.argv[1:]
    out, split, font, presets, vox, pick = None, None, None, None, None, None
    i = 0
    while i < len(args):
        if args[i] == "--font":
            if i + 1 >= len(args) or font is not None:
                sys.exit(__doc__)
            font = args[i + 1]
            i += 2
        elif args[i] == "--presets":
            if i + 1 >= len(args) or presets is not None:
                sys.exit(__doc__)
            presets = args[i + 1]
            i += 2
        elif args[i] == "--pick":
            if i + 1 >= len(args) or pick is not None:
                sys.exit(__doc__)
            pick = args[i + 1]
            i += 2
        elif args[i] == "--vox":
            if i + 1 >= len(args) or vox is not None:
                sys.exit(__doc__)
            vox = args[i + 1]
            i += 2
        elif args[i] == "--split":
            if i + 1 >= len(args) or split is not None:
                sys.exit(__doc__)
            split = args[i + 1]
            i += 2
        elif out is None:
            out = args[i]
            i += 1
        else:
            sys.exit(__doc__)
    if out is None:
        sys.exit(__doc__)
    main(out, split, font, presets, vox, pick)
