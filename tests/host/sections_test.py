#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""(format v1) The containers' sections, and what they refuse.

A section this build does not know survives a save, byte for byte, in a project's object 0, in the presets object (the
kits) and in a user presets' object (OBJ_UP0) — including across a preset save in between (which is where the buffers
used to alias), and including a section large enough to overlap its move in the buffer. A section whose bytes are not
what its CRC says is refused (the presets objects) or not carried (a project: its settings and patterns are still good),
an arena-flagged section in a presets object is refused, a section too large for the object is not carried rather than
overflowed, and a container whose table points a body outside the object does not crash the boot. A user preset the
store holds on an engine this build does not have keeps its bytes and is not offered, and its neighbours keep theirs; a project whose track engine is such
a number is refused whole (the slot opens the defaults, never half of it) while its neighbour loads as stored. A user
kit carries its drums' filter envelopes in the top bits of its key bytes (no level or tone byte), and a kit with none
set (a parent's) loads with every drum as amp.

Non-vacuous on purpose: the objects the firmware is asked to load do hold the sections, so a writer that drops or
mangles them writes different bytes, and every assertion reads the flash the firmware wrote.
From the repository, after ./build.sh --host:  python3 tests/host/sections_test.py"""
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
HOST = ROOT / "build/app/host/reson8_host"
TMP = Path(tempfile.mkdtemp(prefix="sections_test_", dir=ROOT / "build/app"))

OBJ_PRESETS, OBJ_PROJ0 = 1, 2    # app.h: OBJ_PANEL, OBJ_PRESETS, then the slots' seven objects each
SETG, PATT = 0x47544553, 0x54544150
PRES, KITS = 0x53455250, 0x5354494B
PRME = 0x454D5250                # container.h CT_PRME ("PRME"): the old presets object's user mod envelopes (retired)
MAGIC_PROJ, MAGIC_PRES = 0x384E5352, 0x52505352
ARENA = 0x80000000
ZZZZ = 0x5A5A5A5A
CT_HEAD, CT_ENT = 20, 16
CT_VERSION = int(re.search(r"#\s*define\s+CT_VERSION\s+(\d+)u?", (ROOT / "app/container.h").read_text()).group(1))
SETG_HEAD = 50          # project.c: the settings from name[] on (offsetof(settings_t, trk) - 8)


def define(text, name):
    m = re.search(r"^#define %s (\S+?)u?\s" % name, text, re.M)
    return int(m[1], 0)


def store_objs(path):
    """the simulator's storesave file -> {obj: payload}"""
    data, pos, o, out = path.read_bytes(), 0, 0, {}
    while pos < len(data):
        n = struct.unpack_from("<i", data, pos)[0]
        pos += 4
        if n > 0:
            out[o] = data[pos:pos + n]
            pos += n
        o += 1
    return out


def store_file(objs, nobj):
    out = bytearray()
    for o in range(nobj):
        d = objs.get(o, b"")
        out += struct.pack("<i", len(d)) + d
    return bytes(out)


def parse(obj, want=MAGIC_PROJ):
    """the container, checked independently of the firmware (zlib's CRC-32 is the one the format uses)"""
    magic, version, count = struct.unpack_from("<IHH", obj, 0)
    assert magic == want, hex(magic)
    assert version == CT_VERSION, version
    arena_len, arena_crc, hdr = struct.unpack_from("<III", obj, 8)
    table = obj[CT_HEAD:CT_HEAD + CT_ENT * count]
    assert hdr == zlib.crc32(obj[:16] + table) & 0xFFFFFFFF, "hdr_crc"
    ents = [struct.unpack_from("<IIII", table, CT_ENT * i) for i in range(count)]
    body_at = CT_HEAD + CT_ENT * count
    sections = {}
    for tag, off, ln, crc in ents:
        assert ln, (hex(tag), ln)
        assert (tag & ~ARENA) not in sections, "duplicate %s" % hex(tag)
        if tag & ARENA:
            assert off + ln <= arena_len, (hex(tag), off, ln, arena_len)
            sections[tag & ~ARENA] = (off, ln, crc, None, tag)
        else:
            assert off + ln <= len(obj) - body_at, (hex(tag), off, ln, len(obj) - body_at)
            body = obj[body_at + off:body_at + off + ln]
            assert zlib.crc32(body) & 0xFFFFFFFF == crc, hex(tag)
            sections[tag & ~ARENA] = (off, ln, crc, body, tag)
    return {"count": count, "arena_len": arena_len, "arena_crc": arena_crc, "sections": sections}


def add_section(obj, tag, body, want=MAGIC_PROJ, flags=0):
    """the object with an inline section appended after the inline bodies it has (table, header CRC, body);
    flags: CT_ARENA to flag it (an arena body, whose bytes are not in the object)"""
    c = parse(obj, want)
    assert tag not in c["sections"], "the tag is already there"
    ents, inline_end = [], 0
    for _t, (off, ln, crc, _b, etag) in c["sections"].items():
        ents.append((etag, off, ln, crc))
        if not etag & ARENA:
            inline_end = max(inline_end, off + ln)
    ents.append((tag | flags, inline_end, len(body), zlib.crc32(body) & 0xFFFFFFFF))
    table = b"".join(struct.pack("<IIII", *e) for e in ents)
    out = bytearray(obj[:16])
    struct.pack_into("<H", out, 6, len(ents))
    out += struct.pack("<I", zlib.crc32(bytes(out) + table) & 0xFFFFFFFF)
    out += table
    out += obj[CT_HEAD + CT_ENT * c["count"]:]          # the bodies as they were...
    out += body                                         # ...and the new one after them
    return bytes(out)


def container(magic, sections):
    """an object with the given inline sections: [(tag, body)]"""
    table, bodies = b"", b""
    for tag, body in sections:
        table += struct.pack("<IIII", tag, len(bodies), len(body), zlib.crc32(body) & 0xFFFFFFFF)
        bodies += body
    head = struct.pack("<IHHIII", magic, CT_VERSION, len(sections), 0, 0, 0)
    return head[:16] + struct.pack("<I", zlib.crc32(head[:16] + table) & 0xFFFFFFFF) + table + bodies


def corrupt_section(obj, tag, want=MAGIC_PROJ):
    """a section's first body byte changed, the header CRC re-stamped: the section's own CRC now fails"""
    c = parse(obj, want)
    count, body_at = c["count"], CT_HEAD + CT_ENT * c["count"]
    off, ln, _crc, _b, _tag = c["sections"][tag]
    d = bytearray(obj)
    d[body_at + off] ^= 0xFF
    struct.pack_into("<I", d, 16, zlib.crc32(bytes(d[:16]) + bytes(d[CT_HEAD:body_at])) & 0xFFFFFFFF)
    return bytes(d)


def run(script, name):
    d = TMP / name
    d.mkdir(exist_ok=True)
    (d / "s.xy").write_text(script % {"d": d} if "%(" in script else script)
    r = subprocess.run([str(HOST), str(d / "s.xy"), str(d)], cwd=ROOT, capture_output=True, text=True)
    assert r.returncode == 0, (name, r.stdout[-900:], r.stderr[-400:])
    return r.stdout, d


BIG = 2701      # the largest unknown section a saved project has room for: PLAT_STORE_MAX 3,840 less the project's own
                # (SETG, PATT's entry, CT_SLOT, CT_MIXR, CT_MSTX and the table; 3,000 was the number before CT_SLOT's 96 B, and
                # 2,880 the one before CT_MIXR's 24 B body and 16 B table entry: 2,880 - 24 - 16 = 2,840; landing 5a's CT_MSTX
                # is 5 B and a 16 B entry more, the container pads nothing: 2,840 - 5 - 16 = 2,819; landing 5b's four filter values are 4 B more in the same section: 2,815). Landing 7c's
                # TP_HPF is one more byte a track in SETG's stream, a run of zeros the packer takes whole: a new
                # project's object is 861 B before and after (998 B at 6b, the envelopes' defaults not being zeros), so BIG moved by 31 only through SETG's stream (the object would take 2,923 B, 3,840
                # - 861 - 16 - 24 - 16, with two sections injected; at 6b 2,786 B: 3,840 - 998 - 16 - 24 - 16; BIG 2,784 keeps 2 B). Its PRLC is the presets object's, not a project's. Landing 6b's fourteen mod envelope ids are SETG's too, and their defaults
                # (decay 64, release 64, amount 64) are not zeros the packer takes whole: 2,815 - 31 = 2,784, the largest that loads. The arp's gate (upstream
                # LOOM 4d3c702): TP_AP1's default 1 -> 64 on every track, 9 B more packed (998 -> 1,007 B): 3,840 - 1,007 - 16 - 24
                # - 16 = 2,777, BIG 2,775 keeps 2 B. The drum filter envelope: 22 ids a track, `00 7F` x 11 packed: 14 B on
                # the project this case saves first (1,007 -> 1,021 B), 33 B on the one it saves after the load and the
                # preset save, which is the one that must fit (1,002 B at the parent's stride -> 1,035 B): 3,840 - 1,035
                # - 16 - 24 - 16 = 2,749, the largest that saves, BIG 2,747 keeps 2 B. Insert 1's six (landing 3 of 90): six
                # zeros a track at the end of par[], 32 B more packed on the one that must fit: 2,717 the largest that
                # saves (measured), BIG 2,715 kept 2 B. The arp's STEPS, 0xF0 on each track where a zero
                # was: 13 B more packed, BIG 2,701


def project_case(nobj, body_size):
    """a project's unknown inline section across a load, a PRESET save (which used to reuse object 0's stage buffer),
    and a save"""
    _out, d = run("wait 300\nblank\nbpm 120\nwait 50\nprojsave 1\nwait 100\nstoresave %(d)s/store.bin\n",
                  "p0_%d" % body_size)
    objs = store_objs(d / "store.bin")
    before = parse(objs[OBJ_PROJ0])
    assert SETG in before["sections"] and PATT in before["sections"], [hex(t) for t in before["sections"]]
    assert before["sections"][PATT][4] & ARENA, "PATT is not in the arena"
    body = bytes((i * 37 + 11) & 0xFF for i in range(body_size))
    injected = add_section(objs[OBJ_PROJ0], ZZZZ, body)
    second = bytes((i * 91 + 5) & 0xFF for i in range(24))
    if body_size == BIG:                                 # (two sections this build does not know: the offsets of the
        injected = add_section(injected, 0x59595959, second)    # second, and the CRCs of both, must survive)
    parse(injected)                                      # (a valid injection: the firmware will load it)
    objs[OBJ_PROJ0] = injected
    (d / "injected.bin").write_bytes(store_file(objs, nobj))
    d2 = TMP / ("p_after_%d" % body_size)
    d2.mkdir()
    (d2 / "s.xy").write_text("wait 300\nstoreload %s/injected.bin\nprojload 1\nwait 100\nexpect tempo 120\n"
                             "usersave 1 1\nwait 100\nprojsave 1\nwait 100\nstoresave %s/after.bin\n" % (d, d2))
    r = subprocess.run([str(HOST), str(d2 / "s.xy"), str(d2)], cwd=ROOT, capture_output=True, text=True)
    assert r.returncode == 0, (r.stdout[-900:], r.stderr[-400:])
    after = parse(store_objs(d2 / "after.bin")[OBJ_PROJ0])
    assert ZZZZ in after["sections"], "the unknown section was dropped by the save: " + \
                                     ", ".join(hex(t) for t in after["sections"])
    _off, ln, crc, kept, _tag = after["sections"][ZZZZ]
    assert kept == body, "the unknown section's bytes changed across the saves (%d B)" % body_size
    assert ln == len(body) and crc == zlib.crc32(body) & 0xFFFFFFFF, (ln, crc)
    if body_size == BIG:
        assert 0x59595959 in after["sections"], "the second unknown section was dropped"
        assert after["sections"][0x59595959][3] == second, "the second unknown section's bytes changed"
    assert SETG in after["sections"] and PATT in after["sections"], "a known section went missing"
    assert after["arena_len"] == after["sections"][PATT][1], "the header and PATT disagree on the arena"
    assert after["arena_crc"] == after["sections"][PATT][2], "the header and PATT disagree on the arena"
    print("  ok    a project keeps %s unknown inline section%s (%d B%s) across a load, a preset save and a save" %
          (("two", "s", BIG, " + 24") if body_size == BIG else ("one", "", body_size, "")))


KIT_SAVE = "tap EDIT\ntap SEL\nrow SAVE KIT\ntap SEL\nwait 40\n"   # (T1, a new project's kit: SAVE KIT into K1)
PRESET_LEN, UP_PER = 74, 32       # app.h: user_preset_t (name[12] + engine + par[39] + o2fine + hpf + me[14] + Insert 1's
                                  # six), 32 an object
UP_LEN = PRESET_LEN * UP_PER


def preset(name, engine, fill=0, fine=64):
    """a user preset's 74 bytes: name, engine, par[39] (fill: a pattern a save must keep), o2fine, hpf 0, me[14] 0,
    Insert 1's six 0"""
    e = bytearray(PRESET_LEN)
    e[0:len(name)] = name
    e[12] = engine
    if fill:
        e[13:52] = bytes((i * 7 + fill) & 0x7F for i in range(39))
    e[52] = fine
    return bytes(e)


def one_object_cases(nobj, obj, what, script, known, save, room):
    """an object's own section (known) and an unknown inline one across a save, a corrupt `known` refused, an
    arena-flagged section refused, a section too large for the object's rebuild dropped (room: what the rebuild writes
    besides it). script makes the object; save writes it again"""
    _out, d = run("wait 300\n" + script + "storesave %(d)s/store.bin\n", "q0_%d" % obj)
    objs = store_objs(d / "store.bin")
    before = parse(objs[obj], MAGIC_PRES)
    assert known in before["sections"] and before["count"] == 1, [hex(t) for t in before["sections"]]
    body = bytes(reversed(range(24)))
    objs[obj] = add_section(objs[obj], ZZZZ, body, MAGIC_PRES)
    parse(objs[obj], MAGIC_PRES)                         # (a valid injection)
    (d / "injected.bin").write_bytes(store_file(objs, nobj))
    d2 = TMP / ("q_after_%d" % obj)
    d2.mkdir()
    (d2 / "s.xy").write_text("wait 300\nstoreload %s/injected.bin\npresetsreload\n%swait 100\nstoresave %s/after.bin\n"
                             % (d, save, d2))
    r = subprocess.run([str(HOST), str(d2 / "s.xy"), str(d2)], cwd=ROOT, capture_output=True, text=True)
    assert r.returncode == 0, (r.stdout[-900:], r.stderr[-400:])
    after = parse(store_objs(d2 / "after.bin")[obj], MAGIC_PRES)
    assert ZZZZ in after["sections"], "the unknown section was dropped by the save: " + \
                                     ", ".join(hex(t) for t in after["sections"])
    _off, ln, crc, kept, _tag = after["sections"][ZZZZ]
    assert kept == body and ln == len(body) and crc == zlib.crc32(body) & 0xFFFFFFFF, (ln, kept)
    assert known in after["sections"] and after["count"] == 2, (before["count"], after["count"])
    print("  ok    %s keeps an unknown inline section across a save (%d -> %d sections)" %
          (what, before["count"], after["count"]))

    def reloaded(objs, name):
        D = TMP / ("%s_%d" % (name, obj))
        D.mkdir()
        (D / "s.xy").write_text("wait 300\nstoreload %s/in.bin\npresetsreload\n" % D)
        (D / "in.bin").write_bytes(store_file(objs, nobj))
        r = subprocess.run([str(HOST), str(D / "s.xy"), str(D)], cwd=ROOT, capture_output=True, text=True)
        assert r.returncode == 0, (name, r.stdout[-900:], r.stderr[-400:])
        return r.stdout

    # its own section's bytes not what they say: refused (the presets object names the tag; a user presets' object
    # gives no preset)
    bad = dict(objs)
    bad[obj] = corrupt_section(objs[obj], known, MAGIC_PRES)
    out = reloaded(bad, "q_bad_crc")
    assert "presetsreload: 0" in out and (known != KITS or "KITS" in out), out[-400:]
    print("  ok    %s whose %s is not what it says is refused" % (what, "KITS" if known == KITS else "PRES"))

    # an arena-flagged section, with arena_len set so the parser's own bounds accept it: refused, not dereferenced
    # (its off/len index a space the object does not have)
    arena = bytearray(add_section(objs[obj], 0x41414141, b"c" * 8, MAGIC_PRES))
    count = struct.unpack_from("<H", arena, 6)[0]
    body_at = CT_HEAD + CT_ENT * count
    idx = [i for i in range(count) if struct.unpack_from("<I", arena, CT_HEAD + CT_ENT * i)[0] & ~ARENA
           == 0x41414141][0]
    struct.pack_into("<I", arena, CT_HEAD + CT_ENT * idx, 0x41414141 | ARENA)
    struct.pack_into("<I", arena, CT_HEAD + CT_ENT * idx + 4, 3000)          # off: inside a claimed arena
    struct.pack_into("<I", arena, CT_HEAD + CT_ENT * idx + 8, 400)           # len
    struct.pack_into("<I", arena, 8, 4096)                                   # arena_len: the parser accepts it
    struct.pack_into("<I", arena, 16, zlib.crc32(bytes(arena[:16]) + bytes(arena[CT_HEAD:body_at])) & 0xFFFFFFFF)
    flagged = dict(objs)
    flagged[obj] = bytes(arena)
    out = reloaded(flagged, "q_arena")
    assert "presetsreload: 0" in out and (known != KITS or "arena section" in out), out[-400:]
    print("  ok    an arena-flagged section in %s is refused" % what)

    # a SPEC-VALID object whose rebuild would not fit: a short own section and an unknown one that fits the wire but
    # not the rebuild (its own section written at its full size). It must be dropped, never written past the buffer
    big = 3840 - room - CT_HEAD - 2 * CT_ENT + 8
    short = container(MAGIC_PRES, [(known, before["sections"][known][3][:8]), (0x59595959, b"d" * big)])
    assert len(short) <= 3840, len(short)
    objs[obj] = short
    d3 = TMP / ("q_big_%d" % obj)
    d3.mkdir()
    (d3 / "in.bin").write_bytes(store_file(objs, nobj))
    (d3 / "s.xy").write_text("wait 300\nstoreload %s/in.bin\npresetsreload\n%swait 100\nstoresave %s/after.bin\n"
                             % (d3, save, d3))
    r = subprocess.run([str(HOST), str(d3 / "s.xy"), str(d3)], cwd=ROOT, capture_output=True, text=True)
    assert r.returncode == 0, (r.stdout[-900:], r.stderr[-400:])
    shrunk = store_objs(d3 / "after.bin")[obj]
    assert len(shrunk) <= 3840, len(shrunk)
    parsed = parse(shrunk, MAGIC_PRES)
    assert 0x59595959 not in parsed["sections"], "the oversized section was written anyway"
    assert known in parsed["sections"], "its own section went missing"
    print("  ok    a section too large for %s (%d B) is dropped, and nothing is written past the buffer" % (what, big))

    # and the largest that fits is kept: two unknown sections that fill the object to 3,840 B exactly
    fit = (3840 - room - CT_HEAD - 3 * CT_ENT) // 2
    _out, d = run("wait 300\n" + script + "storesave %(d)s/store.bin\n", "g0_%d" % obj)
    objs = store_objs(d / "store.bin")
    one, two = bytes((k * 7 + 3) & 0xFF for k in range(fit)), bytes((k * 11 + 1) & 0xFF for k in range(fit))
    objs[obj] = add_section(add_section(objs[obj], ZZZZ, one, MAGIC_PRES), 0x59595959, two, MAGIC_PRES)
    assert len(objs[obj]) <= 3840, len(objs[obj])
    d4 = TMP / ("g_after_%d" % obj)
    d4.mkdir()
    (d4 / "in.bin").write_bytes(store_file(objs, nobj))
    (d4 / "s.xy").write_text("wait 300\nstoreload %s/in.bin\npresetsreload\n%swait 100\nstoresave %s/after.bin\n"
                             % (d4, save, d4))
    r = subprocess.run([str(HOST), str(d4 / "s.xy"), str(d4)], cwd=ROOT, capture_output=True, text=True)
    assert r.returncode == 0, (r.stdout[-900:], r.stderr[-400:])
    after = store_objs(d4 / "after.bin")[obj]
    got = parse(after, MAGIC_PRES)["sections"]
    assert ZZZZ in got and 0x59595959 in got, "two %d B sections that fit were dropped" % fit
    assert got[ZZZZ][3] == one and got[0x59595959][3] == two, "a fitting section's bytes changed"
    assert len(after) <= 3840, len(after)
    print("  ok    two %d B unknown sections that fit %s are kept (%d of 3,840 B)" % (fit, what, len(after)))


def presets_case(nobj, obj_up0):
    """the presets object (KITS, written by SAVE KIT) and a user presets' object (PRES, written by SAVE AS PRESET), each
    as one_object_cases says; and a presets object that still holds an older build's PRES, PRLC and PRME (the 16 user
    presets before OBJ_UP0) loses them at its next save, its kits kept (no converter: the owner's rule)"""
    one_object_cases(nobj, OBJ_PRESETS, "the presets object", KIT_SAVE, KITS, KIT_SAVE, 2520)
    one_object_cases(nobj, obj_up0, "a user presets' object", "usersave 1 1\nwait 100\n", PRES, "usersave 2 2\n",
                     UP_LEN)
    _out, d = run("wait 300\n" + KIT_SAVE + "storesave %(d)s/store.bin\n", "o0")   # (an old preset: 53 B)
    objs = store_objs(d / "store.bin")
    kits = parse(objs[OBJ_PRESETS], MAGIC_PRES)["sections"][KITS][3]
    objs[OBJ_PRESETS] = container(MAGIC_PRES, [(PRES, (b"old" + bytes(9) + b"\x02" + bytes(40)) * 16), (KITS, kits), (0x434C5250, bytes(16)),
                                               (PRME, bytes(224))])
    d2 = TMP / "o_after"
    d2.mkdir()
    (d2 / "in.bin").write_bytes(store_file(objs, nobj))
    (d2 / "s.xy").write_text("wait 300\nstoreload %s/in.bin\npresetsreload\ntap EDIT\ntap SEL\nrow SAVE KIT\n"
                             "turn ALGO 1\ntap SEL\nwait 100\nstoresave %s/after.bin\n" % (d2, d2))
    r = subprocess.run([str(HOST), str(d2 / "s.xy"), str(d2)], cwd=ROOT, capture_output=True, text=True)
    assert r.returncode == 0, (r.stdout[-900:], r.stderr[-400:])
    assert "presetsreload: 0" in r.stdout, r.stdout[-400:]   # (the old PRES is not read: no user preset)
    after = parse(store_objs(d2 / "after.bin")[OBJ_PRESETS], MAGIC_PRES)
    assert list(after["sections"]) == [KITS], [hex(t) for t in after["sections"]]
    assert after["sections"][KITS][3][:KIT_LEN] == kits[:KIT_LEN], "K1 changed across the save into K2"
    print("  ok    an older presets object's PRES, PRLC and PRME are not read, and its next save drops them")


def full_presets_case(nobj, obj_up0):
    """all 64 presets and 8 kits populated, plus an unknown section in each object: they load, and a preset's save keeps
    every byte of its object it does not deliberately change (U1 is saved from the track, so it moves), and the other
    two objects are not written. (A preset's engine is its byte 12; a kit's engine at byte 12, EG_DRUMLINE)"""
    _out, d = run("wait 300\nusersave 1 1\nwait 100\nstoresave %(d)s/store.bin\n", "f0")
    objs = store_objs(d / "store.bin")
    pres = [b"".join(preset(b"P%02d" % (o * UP_PER + k + 1), 2) for k in range(UP_PER)) for o in range(2)]
    kits = bytearray()
    for k in range(8):
        e = bytearray(KIT_LEN)
        nm = b"K%d" % (k + 1)
        e[0:len(nm)] = nm
        e[12] = 1                                               # EG_DRUMLINE
        kits += e
    unknown = bytes((k * 5 + 1) & 0xFF for k in range(64))
    objs[OBJ_PRESETS] = container(MAGIC_PRES, [(KITS, bytes(kits)), (ZZZZ, unknown)])
    for o in range(2):
        objs[obj_up0 + o] = container(MAGIC_PRES, [(PRES, pres[o]), (ZZZZ, unknown)])
    d2 = TMP / "f_after"
    d2.mkdir()
    (d2 / "in.bin").write_bytes(store_file(objs, nobj))
    (d2 / "s.xy").write_text("wait 300\nstoreload %s/in.bin\npresetsreload\nusersave 1 1\nwait 100\n"
                             "dump %s/d.txt all\nstoresave %s/after.bin\n" % (d2, d2, d2))
    r = subprocess.run([str(HOST), str(d2 / "s.xy"), str(d2)], cwd=ROOT, capture_output=True, text=True)
    assert r.returncode == 0, (r.stdout[-900:], r.stderr[-400:])
    assert "presetsreload: 64" in r.stdout, r.stdout[-400:]
    dump = (d2 / "d.txt").read_text()
    for k in range(1, 64):
        assert 'user U%d "P%02d"' % (k + 1, k + 1) in dump, "user preset %d went missing" % (k + 1)
    for k in range(8):
        assert 'kit K%d "K%d"' % (k + 1, k + 1) in dump, "kit %d went missing" % (k + 1)
    got = store_objs(d2 / "after.bin")
    after = parse(got[obj_up0], MAGIC_PRES)
    got_pres = after["sections"][PRES][3]
    assert got_pres[PRESET_LEN:] == pres[0][PRESET_LEN:], "the 31 presets the save did not touch changed"
    assert got_pres[:PRESET_LEN] != pres[0][:PRESET_LEN], "the save wrote nothing (U1 should have moved)"
    assert after["sections"][ZZZZ][3] == unknown, "the unknown section changed across the save"
    assert got[obj_up0 + 1] == objs[obj_up0 + 1], "U33..U64's object was written by a save of U1"
    assert got[OBJ_PRESETS] == objs[OBJ_PRESETS], "the presets object was written by a save of U1"
    print("  ok    64 populated presets, 8 populated kits and the unknown sections all load and survive a save")


NAME_LEN, KIT_LEN, NDRUM = 12, 315, 11     # app.h: a kit's name, its stored element; the kit's keys
DP = ["model", "k1", "k2", "k3", "k4", "random", "pan", "volume", "mode", "attack", "hold", "decay", "lag", "cut", "res",
      "fenv", "drive", "ftype", "send1", "send2", "k5", "k6", "k7", "k8"]   # synth.h DP_*, then a key's knobs 5..8
LOUD = ["volume", "pan", "decay", "cut", "res", "fenv", "drive", "send1", "send2"]   # a parent plays them unclamped
EXTREMES = {1: (0, 0), 6: (127, 126), 11: (1, 127)}   # drum: (fattack, fdecay); the rest at 0, 127


def kit_fenv_case(nobj):
    """the drum filter envelope in a user kit (the design's "The store": KITS keeps its 315 B element, a drum's two
    values in the top bits of its own key and knob bytes, the flag in DP_MODEL's):
      a. a kit saved with extremes (d1 0/0, d6 127/126, d11 1/127) loads back as K1 with the same 22 values, and its 315
         bytes masked to seven bits are the bytes of the same kit saved at the defaults (K2: no bit set)
      b. a KITS whose bytes have no top bit (a parent's kit) loads over T1's d2 50/20 and d9 127/0 with every drum at
         0/127
      c. the parent's view of a.'s bytes: every level and tone byte is under 128, DP_MODEL is 128 or more exactly for
         the three drums with an envelope, and the other drums' 24 bytes are the defaults' (K2's)"""
    names = ["player", "d1.model"] + ["d%d.%s" % (k, n) for k in range(1, NDRUM + 1) for n in DP]
    out, _d = run("wait 100\n" + "".join("paramno %s\n" % " ".join(names[i:i + 8]) for i in range(0, len(names), 8)), "kf_pn")
    pn = dict(re.findall(r"^pn (\S+) (\d+)$", out, re.M))
    keys = NAME_LEN + int(pn["player"])                  # (the kit image: the name, par[0..NTP_SOUND), the keys)
    at = lambda name: keys + int(pn[name]) - int(pn["d1.model"])
    fenv = lambda k: EXTREMES.get(k, (0, 127))
    setp = "".join("param 1 d%d.fattack %d\nparam 1 d%d.fdecay %d\n" % (k, a, k, dd) for k, (a, dd) in EXTREMES.items())
    defp = "".join("param 1 d%d.fattack 0\nparam 1 d%d.fdecay 127\n" % (k, k) for k in EXTREMES)
    _out, d = run("wait 300\nblank\ntap EDIT\n" + setp + "projsave 1\nwait 100\nlisten\ntap SEL\nrow SAVE KIT\ntap SEL\nwait 40\n"
                  "said KIT SAVED\n" + defp + "tap SEL\nrow SAVE KIT\nturn ALGO 1\ntap SEL\nwait 40\nsaid KIT SAVED\n"
                  "dump %(d)s/all.txt all\nstoresave %(d)s/store.bin\n", "kf_a")
    objs = store_objs(d / "store.bin")
    pres = parse(objs[OBJ_PRESETS], MAGIC_PRES)
    kits = pres["sections"][KITS][3]
    k1, k2 = kits[:KIT_LEN], kits[KIT_LEN:2 * KIT_LEN]
    expect = "".join("expect par1.d%d.fattack %d\nexpect par1.d%d.fdecay %d\n" % ((k,) + fenv(k)[:1] + (k,) + fenv(k)[1:])
                     for k in range(1, NDRUM + 1))
    load_k1 = "wait 300\nblank\nstoreload %s\npresetsreload\ntap EDIT\nlisten\ntap SEL\nrow KIT\nturn ALGO -8\ntap SEL\nwait 40\n" \
              "said K1\n"
    out, d2 = run(load_k1 % (d / "store.bin") + expect + "projsave 2\nwait 100\ndump %(d)s/two.txt all\n", "kf_a2")
    assert "FAIL" not in out, out[-900:]
    t1 = lambda f, slot: [ln for ln in f.read_text().split("slot %d" % slot, 1)[1].split("\nslot ", 1)[0].splitlines()
                          if ln.startswith("T1 ")]
    assert t1(d2 / "two.txt", 2) == t1(d / "all.txt", 1), "K1 loads a different kit from the one saved"
    dump = (d / "all.txt").read_text()
    for k in range(1, NDRUM + 1):
        for w, v in zip(("fattack", "fdecay"), fenv(k)):
            t = re.search(r"^T1 d%d\.%s (.*)$" % (k, w), dump, re.M)
            u = re.search(r"^kit K1 d%d\.%s (.*)$" % (k, w), dump, re.M)
            assert t and u and t[1] == u[1], ("the dump's K1 reads another d%d.%s" % (k, w), t and t[1], u and u[1])
    assert bytes(b & 0x7F for b in k1[NAME_LEN:]) == k2[NAME_LEN:], "K1's bytes are not the kit's, masked"
    print("  ok    a kit saved with d1 0/0, d6 127/126, d11 1/127 loads back as K1 with its 22 values, the dump's K1 the "
          "same; its bytes masked are the kit's at the defaults")
    # c. the parent's view of K1's bytes
    for k in range(1, NDRUM + 1):
        for n in LOUD:
            assert k1[at("d%d.%s" % (k, n))] < 128, "d%d.%s carries a bit a parent plays" % (k, n)
        assert (k1[at("d%d.model" % k)] >= 128) == (k in EXTREMES), "d%d's flag" % k
        if k not in EXTREMES:
            assert all(k1[at("d%d.%s" % (k, n))] == k2[at("d%d.%s" % (k, n))] for n in DP), "d%d's bytes moved" % k
    print("  ok    a parent reading K1: no level or tone byte over 127, the flag on d1, d6 and d11 alone, the other "
          "drums' bytes the defaults'")
    # b. a parent's kit (no top bit set): every drum at 0/127
    old = bytes(b & 0x7F for b in k1) + kits[KIT_LEN:]
    objs[OBJ_PRESETS] = container(MAGIC_PRES, [(t, old if t == KITS else v[3]) for t, v in pres["sections"].items()])
    (d / "old.bin").write_bytes(store_file(objs, nobj))
    moved = "param 1 d2.fattack 50\nparam 1 d2.fdecay 20\nparam 1 d9.fattack 127\nparam 1 d9.fdecay 0\n" \
            "expect par1.d2.fattack 50\nexpect par1.d9.fdecay 0\n"   # (T1 off 0/127 first: KIT must set every drum)
    out, _d3 = run((load_k1 % (d / "old.bin")).replace("tap EDIT\n", moved + "tap EDIT\n", 1)
                   + "".join("expect par1.d%d.fattack 0\nexpect par1.d%d.fdecay 127\n" % (k, k)
                             for k in range(1, NDRUM + 1)), "kf_b")
    assert "FAIL" not in out, out[-900:]
    print("  ok    a kit with no top bit set (a parent's) loads over d2 50/20 and d9 127/0 with every drum's filter "
          "envelope as its amp envelope")


def unknown_engine_preset_case(nobj, obj_up0):
    """a user preset the store holds on an engine this build does not have (200, past the offered engines): the store
    loads, that preset is not offered (app/project.c user_preset_from's eg_valid) and keeps its bytes, and its neighbours
    keep theirs. (The engine's number is dsp/synth.h's: 200 stays unknown as engines are added.)"""
    _out, d = run("wait 300\nusersave 1 1\nwait 100\nstoresave %(d)s/store.bin\n", "u0")
    objs = store_objs(d / "store.bin")
    gone = preset(b"gone", 200, 200, 73)                    # (no engine has 200; 73 is in range, so a load that
                                                            # reset the field to its default would show)
    pres = preset(b"keep one", 2, 2) + gone + preset(b"keep two", 2, 2)
    objs[obj_up0] = container(MAGIC_PRES, [(PRES, pres)])
    d2 = TMP / "u_after"
    d2.mkdir()
    (d2 / "in.bin").write_bytes(store_file(objs, nobj))
    (d2 / "s.xy").write_text("wait 300\nstoreload %s/in.bin\npresetsreload\nusersave 2 8\nwait 100\n"
                             "dump %s/d.txt all\nstoresave %s/after.bin\n" % (d2, d2, d2))
    r = subprocess.run([str(HOST), str(d2 / "s.xy"), str(d2)], cwd=ROOT, capture_output=True, text=True)
    assert r.returncode == 0, (r.stdout[-900:], r.stderr[-400:])
    assert "presetsreload: 2" in r.stdout, r.stdout[-400:]
    dump = (d2 / "d.txt").read_text()
    assert 'user U1 "keep one" engine hybrid' in dump, dump[-800:]
    assert "user U2 empty" in dump, "the preset on an engine this build lacks is still offered"
    assert 'user U3 "keep two" engine hybrid' in dump, dump[-800:]
    got = parse(store_objs(d2 / "after.bin")[obj_up0], MAGIC_PRES)["sections"][PRES][3]
    assert len(got) == UP_LEN, len(got)
    for k in range(UP_PER):
        e = got[k * PRESET_LEN:(k + 1) * PRESET_LEN]
        if k == 0 or k == 2:
            assert e == preset(b"keep one" if k == 0 else b"keep two", 2, 2), \
                "a neighbour of the retired engine's preset changed across the save"
        elif k == 1:
            assert e == gone, "the preset on a retired engine did not keep its bytes"
        elif k == 7:
            assert e[0:12] != bytes(12), "the preset the test saved itself was not saved"
        else:
            assert e == bytes(PRESET_LEN), "slot %d was written by the load" % (k + 1)
    print("  ok    a user preset on an engine this build does not have is not offered, keeps its bytes, and its "
          "neighbours keep theirs")


def corrupt_unknown_case(nobj):
    """a project's unknown section whose bytes are not what its CRC says: the project is refused, and the dump names
    the section (the design's 5.4), rather than loading and then silently dropping it"""
    _out, d = run("wait 300\nbpm 111\nwait 50\nprojsave 1\nwait 100\nstoresave %(d)s/store.bin\n", "c0")
    objs = store_objs(d / "store.bin")
    objs[OBJ_PROJ0] = corrupt_section(add_section(objs[OBJ_PROJ0], ZZZZ, b"z" * 32), ZZZZ)
    d2 = TMP / "c_after"
    d2.mkdir()
    (d2 / "in.bin").write_bytes(store_file(objs, nobj))
    (d2 / "s.xy").write_text("wait 300\nstoreload %s/in.bin\nprojload 1\nwait 100\ndump %s/d.txt 1\n"
                             % (d2, d2))
    r = subprocess.run([str(HOST), str(d2 / "s.xy"), str(d2)], cwd=ROOT, capture_output=True, text=True)
    assert r.returncode == 0, (r.stdout[-900:], r.stderr[-400:])
    assert 'projload: slot 1' in r.stdout, r.stdout[-400:]
    dump = (d2 / "d.txt").read_text()
    assert "unreadable: ZZZZ: crc" in dump, dump[:400]
    print("  ok    a project's unknown section that is not what it says is refused, and named by the dump")


def new_project_case(nobj):
    """NEW PROJECT does not inherit the previous project's unknown sections, and SAVE TO does (same sections, new slot)"""
    _out, d = run("wait 300\nbpm 111\nwait 50\nprojsave 1\nwait 100\nstoresave %(d)s/store.bin\n", "n0")
    objs = store_objs(d / "store.bin")
    body = b"P" * 16
    objs[OBJ_PROJ0] = add_section(objs[OBJ_PROJ0], ZZZZ, body)
    d2 = TMP / "n_after"
    d2.mkdir()
    (d2 / "in.bin").write_bytes(store_file(objs, nobj))
    (d2 / "s.xy").write_text("wait 300\nstoreload %s/in.bin\nprojload 1\nwait 100\nprojsave 3\nwait 100\n"
                             "projnew\nwait 100\nprojsave 2\nwait 100\nstoresave %s/after.bin\n" % (d2, d2))
    r = subprocess.run([str(HOST), str(d2 / "s.xy"), str(d2)], cwd=ROOT, capture_output=True, text=True)
    assert r.returncode == 0, (r.stdout[-900:], r.stderr[-400:])
    after = store_objs(d2 / "after.bin")
    slot2, slot3 = OBJ_PROJ0 + 7, OBJ_PROJ0 + 14
    assert ZZZZ in parse(after[slot3])["sections"], "SAVE TO another slot lost the project's unknown section"
    assert parse(after[slot3])["sections"][ZZZZ][3] == body
    assert ZZZZ not in parse(after[slot2])["sections"], "NEW PROJECT inherited the previous project's section"
    print("  ok    SAVE TO keeps a project's unknown section, and NEW PROJECT does not inherit it")


def arena_setg_case(nobj):
    """an arena-flagged SETG, with arena_len set so the parser's own bounds accept it: the boot reads every slot's count,
    so it must not follow that offset into the object's inline space"""
    _out, d = run("wait 300\nbpm 100\nwait 50\nprojsave 1\nwait 100\nstoresave %(d)s/store.bin\n", "s0")
    objs = store_objs(d / "store.bin")
    c = parse(objs[OBJ_PROJ0])
    count, body_at = c["count"], CT_HEAD + CT_ENT * c["count"]
    idx = [i for i in range(count) if struct.unpack_from("<I", objs[OBJ_PROJ0], CT_HEAD + CT_ENT * i)[0] & ~ARENA
           == SETG][0]
    o = bytearray(objs[OBJ_PROJ0])
    struct.pack_into("<I", o, CT_HEAD + CT_ENT * idx, SETG | ARENA)
    struct.pack_into("<I", o, CT_HEAD + CT_ENT * idx + 4, 0x10000000)
    struct.pack_into("<I", o, CT_HEAD + CT_ENT * idx + 8, 100)
    struct.pack_into("<I", o, 8, 0x10000100)                                # arena_len
    struct.pack_into("<I", o, 16, zlib.crc32(bytes(o[:16]) + bytes(o[CT_HEAD:body_at])) & 0xFFFFFFFF)
    objs[OBJ_PROJ0] = bytes(o)
    parse(bytes(o))                                    # (the parser's own bounds accept it)
    d2 = TMP / "s_after"
    d2.mkdir()
    (d2 / "in.bin").write_bytes(store_file(objs, nobj))
    (d2 / "s.xy").write_text("wait 300\nstoreload %s/in.bin\nreboot\nwait 300\nprojload 1\nexpect tempo 120\n"
                             % d2)
    r = subprocess.run([str(HOST), str(d2 / "s.xy"), str(d2)], cwd=ROOT, capture_output=True, text=True)
    assert r.returncode == 0, ("the boot did not survive an arena-flagged SETG: rc %d" % r.returncode,
                               r.stdout[-900:], r.stderr[-400:])
    print("  ok    an arena-flagged SETG is not followed into the object, and the boot survives it")


def robust_case(nobj):
    """a container whose table points a body outside the object: the boot reads it (project_last_slot) and must not
    crash or read outside the buffer"""
    _out, d = run("wait 300\nbpm 100\nwait 50\nprojsave 1\nwait 100\nstoresave %(d)s/store.bin\n", "r0")
    objs = store_objs(d / "store.bin")
    c = parse(objs[OBJ_PROJ0])
    count, body_at = c["count"], CT_HEAD + CT_ENT * c["count"]
    idx = [i for i in range(count) if struct.unpack_from("<I", objs[OBJ_PROJ0], CT_HEAD + CT_ENT * i)[0] & ~ARENA
           == SETG][0]
    d2 = bytearray(objs[OBJ_PROJ0])
    struct.pack_into("<I", d2, CT_HEAD + CT_ENT * idx + 4, 0xFFFFFFF0)      # SETG's off: outside anything
    struct.pack_into("<I", d2, 16, zlib.crc32(bytes(d2[:16]) + bytes(d2[CT_HEAD:body_at])) & 0xFFFFFFFF)
    objs[OBJ_PROJ0] = bytes(d2)
    (d / "corrupt.bin").write_bytes(store_file(objs, nobj))
    # the boot path (project_last_slot reads every slot's count) after a reboot, with the corrupt object in place
    (d / "r.xy").write_text("wait 300\nstoreload %s/corrupt.bin\nreboot\nwait 300\nprojload 1\nexpect tempo 120\n" % d)
    r = subprocess.run([str(HOST), str(d / "r.xy"), str(d)], cwd=ROOT, capture_output=True, text=True)
    assert r.returncode == 0, (r.stdout[-900:], r.stderr[-400:])
    print("  ok    a table pointing a body outside the object is refused, and the boot survives it")


def lz_decode(stream):
    """app/lz.c's stream (the SETG section's tracks): a control byte, then that many literals + 1, or a match of
    (c & 0x7F) + 3 bytes at the u16 distance after it - 1, copied a byte at a time"""
    out, i = bytearray(), 0
    while i < len(stream):
        c = stream[i]
        i += 1
        if c < 0x80:
            out += stream[i:i + c + 1]
            i += c + 1
        else:
            n = (c & 0x7F) + 3
            dist = struct.unpack_from("<H", stream, i)[0] + 1
            i += 2
            assert dist <= len(out), (dist, len(out))
            for _ in range(n):
                out.append(out[-dist])
    return bytes(out)


def setg_tracks(obj):
    """a project object's SETG: (its tempo in tenths, the tracks) — the head is the settings from name[] on
    (project.c SETG_HEAD), then the packed tracks' length and app/lz.c's stream of settings_t.trk"""
    setg = parse(obj)["sections"][SETG][3]
    assert len(setg) > SETG_HEAD + 4, len(setg)
    tempo = struct.unpack_from("<H", setg, 12)[0]
    packed = struct.unpack_from("<I", setg, SETG_HEAD)[0]
    assert packed <= len(setg) - SETG_HEAD - 4, (packed, len(setg))
    return tempo, lz_decode(setg[SETG_HEAD + 4:SETG_HEAD + 4 + packed])


def hole_engine_project_case(nobj):
    """a stored project whose track engine is a number this build does not have (200, past the offered engines):
    settings_valid refuses it whole, so the slot opens the defaults with nothing of the refused object applied,
    while its neighbours - one written by the same script with a valid engine, one with another engine - load as
    stored. (The number is dsp/synth.h's; the store is read back here through app/lz.c's own stream, so the byte the
    case plants is the byte the firmware stored.)"""
    _out, d = run("wait 300\nbpm 111\nparam 2 engine 200\nwait 50\nprojsave 1\nwait 100\nbpm 133\n"
                  "param 2 engine 0\nwait 50\nprojsave 2\nwait 100\nbpm 111\nparam 2 engine 2\nwait 50\n"
                  "projsave 3\nwait 100\nstoresave %(d)s/store.bin\n", "h0")
    objs = store_objs(d / "store.bin")
    slots = {k: objs[OBJ_PROJ0 + 7 * (k - 1)] for k in (1, 2, 3)}
    assert all(slots.values()), "a slot the script saved is empty"
    tempo, tracks = setg_tracks(slots[1])
    step = len(tracks) // 13                             # (seq/pattern.h: 8 tracks, conductor, throws, FX 1, FX 2, WEAVE)
    assert len(tracks) % 13 == 0, "the tracks' length does not divide into 13 records: %d" % len(tracks)
    eng = lambda t: tracks[t * step]                      # a trk_t starts with its par[], the engine first
    assert tempo == 1110, tempo
    assert eng(0) == 1, "track 1 is not the project's kit: %d" % eng(0)
    assert eng(1) == 200, "the store does not hold the hole's number on track 2: %d" % eng(1)
    tempo3, tracks3 = setg_tracks(slots[3])               # (the same script, a valid engine: the control)
    assert tempo3 == 1110 and tracks3[step] == 2, "the control slot is not as the script left it"
    differ = [i for i in range(len(tracks)) if tracks[i] != tracks3[i]]
    assert differ == [step], "the two slots' tracks differ in more than track 2's engine byte: %r" % differ[:8]
    assert setg_tracks(slots[2])[0] == 1330 and setg_tracks(slots[2])[1][step] == 0, "slot 2 is not as the script left it"
    parse(slots[1])                                      # (a valid object: the firmware reads it)
    d2 = TMP / "h_after"
    d2.mkdir()
    (d2 / "in.bin").write_bytes(store_file(objs, nobj))
    (d2 / "s.xy").write_text("wait 300\nstoreload %s/in.bin\nprojload 2\nwait 100\nexpect tempo 133\n"
                             "expect par2.engine 0\ndump %s/slot2.txt 2\nwait 100\nlisten\nprojload 1\n"
                             "wait 100\nsaid OLD FORMAT\nexpect projslot 8\nexpect tempo 120\nexpect par2.engine 2\n"
                             "dump %s/slot1.txt 1\nwait 100\nprojload 3\nwait 100\nexpect tempo 111\n"
                             "expect par2.engine 2\nstoresave %s/after.bin\n" % (d2, d2, d2, d2))
    r = subprocess.run([str(HOST), str(d2 / "s.xy"), str(d2)], cwd=ROOT, capture_output=True, text=True)
    assert r.returncode == 0, ("the refused load did not open the defaults, or the control slot did not load: rc %d"
                               % r.returncode, r.stdout[-900:], r.stderr[-400:])
    slot2_txt = (d2 / "slot2.txt").read_text()
    assert "tempo 133.0" in slot2_txt and "T2 engine midi" in slot2_txt, slot2_txt[:400]
    slot1_txt = (d2 / "slot1.txt").read_text()
    assert "slot 1: unreadable: its settings" in slot1_txt, slot1_txt[:400]
    after = store_objs(d2 / "after.bin")
    assert after[OBJ_PROJ0] == slots[1], "the refused load rewrote the slot's object"
    for k, want in ((2, (1330, 0)), (3, (1110, 2))):     # (a loaded slot is touched: its save count only)
        t, tr = setg_tracks(after[OBJ_PROJ0 + 7 * (k - 1)])
        assert (t, tr[step]) == want, "slot %d's stored values did not survive its load: %r" % (k, (t, tr[step]))
    print("  ok    a project whose track engine is a hole is refused whole (the slot opens the defaults, nothing of it "
          "applied), and its neighbours load as stored")


def main():
    app_h = (ROOT / "app/app.h").read_text()
    obj_up0 = 2 + define(app_h, "NPROJ") * define(app_h, "PROJ_NOBJ")    # OBJ_UP0, OBJ_UP1, then OBJ_BLE
    nobj = obj_up0 + 3
    project_case(nobj, 16)
    project_case(nobj, BIG)
    presets_case(nobj, obj_up0)
    full_presets_case(nobj, obj_up0)
    kit_fenv_case(nobj)
    unknown_engine_preset_case(nobj, obj_up0)
    hole_engine_project_case(nobj)
    corrupt_unknown_case(nobj)
    new_project_case(nobj)
    arena_setg_case(nobj)
    robust_case(nobj)
    shutil.rmtree(TMP, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
