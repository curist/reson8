#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""(format v1) The store's rules, proved by loading a save an older build made (project.c's "the store's rules").

tests/fixtures/store_v1.bin is a store the simulator wrote at 5024c10f (format 1, CT_VERSION 1): tests/host/
dump_make.xy's project in slot 2 and its user preset U1. It is frozen history -- never regenerated: a build that
changes the format adds a fixture beside it and keeps this one loading. tests/fixtures/store_v1_dump.txt is that store
as this build's dump reads it; only the text is ever rewritten (--save, after a change to dump.c's wording or to the
factory data its guesses name), and always from the frozen store.

tests/fixtures/store_v2.bin is a store the simulator wrote at 93ce0410 (container version 1, ten delay divisions, the
build just before the effects list's store move): its project in slot 2 holds what the conversion changes -- FX 1 the
delay with its TIME at 127 (the top of the 1/4 under ten divisions, so 122..127 could not have meant the 1/4D), FX 2
PSX space echo (a reverb mode that is not the plate), the character (Insert 1) on two tracks, a cutoff of its own on
T2, T3 and T8 (a shifted stride reads a track as its neighbour) -- and its user preset U1. It is frozen the same way,
and for the same reason: a build after the move writes version 2, which would make the conversion's test read itself.

  - the frozen store loads: the dump is the text, line for line, and the lines that hold stored values are named. Its
    user preset U1 is in the presets object's old PRES, which this build does not read (the user presets moved to
    OBJ_UP0/OBJ_UP1 with no converter, owner's rule: landing 4 of 90), so the dump says U1 empty
  - the version 1 store converts: every field the effects list moved (the FX picks, the reverb's mode, the delay's
    TIME), the stride, Insert 2 as none, a save that writes it as version 2 and reads it back as it was
  - the conversion is keyed on CT_SLOT's absence, not on the version: the same image re-stamped version 2 (no section)
    converts exactly the same way
  - the whole path in the app: the slot opened, a step played, SAVE TO another slot, that slot reads the same
  - a section format 1 requires, missing: the settings load, the patterns are the defaults, the load says so (a
    section added later is never required: an object without it is an older one, project_upgrade's case)
  - a version this build does not read (the project's object 0, the presets object): refused, never read as
    something else; the project's slot is left with no slot, so the autosave does not write over it, also after a USB
    restore -- while the same edits on the frozen store do write (the positive controls). (An older firmware over a
    newer store is not otherwise supported, SAVE TO and a user preset's save may replace them.)
  - a version 1 object is one whose payload ends where the shorter stride does: a stream carrying a byte past it is
    refused whole, never read as its prefix (the section's absence is the key, not a promise about the body)
  - the MOD track (landing 6), on stores this build's host writes: a round trip of its patterns, scenes and lanes; a
    project saved with MOD picked opens with it picked; a PATT of any length this build does not know is refused with
    no slot and never written over; a torn save still takes the previous copy; patterns_clamp's MOD branch
  - the page pool (variable patterns, 2026-12-06): tests/fixtures/store_p64.bin, a store the build before the pool
    (d6d69775) wrote, frozen as store_v1.bin is -- its PATT is RAW_LEN_OLD, the patterns holding their 64 steps -- loads
    as this build reads it (the dump, line for line), plays, saves to another slot and reads the same; the pre-MOD
    length RAW_LEN31_OLD is store_v1.bin's and store_v2.bin's (they pass through the same migration, then the MOD
    track's defaults: landing 6's prefix case moved to them); a page named past the pool or by two patterns loads as none

From the repository, after ./build.sh --host:  python3 tests/host/store_migrate_test.py [--save]"""
import atexit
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
STORE = ROOT / "tests/fixtures/store_v1.bin"
STORE2 = ROOT / "tests/fixtures/store_v2.bin"
TEXT = ROOT / "tests/fixtures/store_v1_dump.txt"
TMP = Path(tempfile.mkdtemp(prefix="store_migrate_", dir=ROOT / "build/app"))
atexit.register(shutil.rmtree, TMP, ignore_errors=True)   # (a failed case left its directory: dozens of them)

OBJ_PRESETS, OBJ_PROJ0, PROJ_NOBJ = 1, 2, 7    # app.h: OBJ_PANEL, OBJ_PRESETS, then the slots' seven objects each
SLOT2 = OBJ_PROJ0 + PROJ_NOBJ
PATT, ARENA = 0x54544150, 0x80000000
SLOT = 0x534C4F54               # container.h CT_SLOT ("TOLS")
PRLC = 0x434C5250               # container.h CT_PRLC ("PRLC"): the old presets object's user low cuts (retired)
PRES = 0x53455250               # container.h CT_PRES ("PRES"): an OBJ_UP object's 32 user presets, 74 B each
MIXR = 0x5258494D               # container.h CT_MIXR ("MIXR"): the mixer, 24 B -- eight states, then eight key masks
MSTX = 0x5854534D               # container.h CT_MSTX ("MSTX"): the master's values past sixteen, 9 B -- ck3, cx1 .. cx4, dfilt, melf, mfilt, fres
SETG = 0x47544553               # container.h CT_SETG ("GETS" in the table's byte order)
NEWER = 4                      # a container version this build does not read (CT_VERSION 3: 1 and 2 convert)
CT_HEAD, CT_ENT = 20, 16
SETG_HEAD = 50                 # project.c SETG_HEAD: the section's own head, then the packed tracks' length
OLD = "5ef45f24"                # the commit before the low cut (landing 7c's BASE_C): its host saves a project this build refuses

# the lines that hold the stored values (not the dump's guesses or wording): each must be there as it is
STORED = [
    r"slot 1: empty", r"slot 2 \(open\)", r"format 1", r"tempo 97\.5", r"groove lilt", r"T2 engine hybrid",
    r"T3 engine midi", r"T7 e1 \(set\) piano", r"T2 P1 len 16 .*", r"T2 P1 S1 notes C3 E3 len 1 vel 100 cond always",
    r"T2 P1 S1 trick pulse .*", r"T2 P1 S5 notes G3 len 2 vel 80 cond 1:2", r"T2 P1 S5 lock cut \(cutoff\) .+",
    r"T2 P2 S3 lock cut .*", r"T2 P3 S1 lock res .*", r"T1 P1 S1 hits d1 .*", r"T4 P3 empty",
    r"scene 2 patterns .*", r"scene 2 mute T1", r"song 1 scene 1 bars 2", r"song 2 scene 2 bars 4", r"song loop on",
    r"user U1 empty", r"kit K1 empty",
    r"throws P1 S1 fx stutter/drums stutter/melodic len 1 vel 100 cond always",
] + [r"slot %d: empty" % s for s in range(3, 9)]


def store_objs(data):
    """a storesave file -> [payload or b""], one an object"""
    pos, out = 0, []
    while pos < len(data):
        n = struct.unpack_from("<i", data, pos)[0]
        pos += 4
        out.append(data[pos:pos + max(n, 0)])
        pos += max(n, 0)
    return out


def store_file(objs):
    return b"".join(struct.pack("<i", len(d)) + d for d in objs)


def restamp(obj):
    """the header's CRC over bytes 0..15 and the table, after a change to them"""
    d = bytearray(obj)
    count = struct.unpack_from("<H", d, 6)[0]
    struct.pack_into("<I", d, 16, zlib.crc32(bytes(d[:16]) + bytes(d[CT_HEAD:CT_HEAD + CT_ENT * count])) & 0xFFFFFFFF)
    return bytes(d)


def with_version(obj, v):
    d = bytearray(obj)
    struct.pack_into("<H", d, 4, v)
    return restamp(d)


def without(obj, tag):
    """the object with one section's table entry gone (its bytes stay where they were: an older writer's object that
    never had the section reads the same way); the inline offsets do not move, they count from the table's end"""
    count = struct.unpack_from("<H", obj, 6)[0]
    ents = [obj[CT_HEAD + CT_ENT * i:CT_HEAD + CT_ENT * (i + 1)] for i in range(count)]
    keep = [e for e in ents if struct.unpack_from("<I", e)[0] & ~ARENA != tag]
    assert len(keep) == count - 1, "no such section"
    d = bytearray(obj[:16]) + b"\0" * 4 + b"".join(keep) + obj[CT_HEAD + CT_ENT * count:]
    struct.pack_into("<H", d, 6, len(keep))
    if tag == PATT:                                     # (the header's arena words are PATT's: none now)
        struct.pack_into("<II", d, 8, 0, 0)
    return restamp(d)


def with_stream_byte(obj, tag):
    """the object with one byte added to a section's declared stream: its payload gains the byte, its length word and
    the entry's length and CRC follow. A reader for the shorter stride fills the stride from that stream and stops
    with the byte unread -- the stream is longer than the output it was given. (The frozen project's other section is
    the arena's PATT, whose body is in the arena and not in this object, so the inline payload is the object's end.)"""
    count = struct.unpack_from("<H", obj, 6)[0]
    d = bytearray(obj)
    base = CT_HEAD + CT_ENT * count
    for i in range(count):
        t, off, ln = struct.unpack_from("<III", d, CT_HEAD + CT_ENT * i)
        if t & ~ARENA != tag:
            continue
        p = base + off
        assert p + ln == len(d), "the inline body is not the object's end"
        for q in range(4, ln - 4):                  # the payload's own length word: its stream ends at the payload's end
            if struct.unpack_from("<I", d, p + q)[0] == ln - q - 4:
                struct.pack_into("<I", d, p + q, ln - q - 3)
                d.append(0)
                struct.pack_into("<I", d, CT_HEAD + CT_ENT * i + 8, ln + 1)
                crc = zlib.crc32(bytes(d[p:p + ln + 1])) & 0xFFFFFFFF
                struct.pack_into("<I", d, CT_HEAD + CT_ENT * i + 12, crc)
                return restamp(d)
        raise AssertionError("no length word in the section")
    raise AssertionError("no such section")


def run(name, script, store=None):
    d = TMP / name
    d.mkdir(exist_ok=True)
    if store is not None:
        (d / "in.bin").write_bytes(store)
    (d / "s.xy").write_text(script.replace("@D@", str(d)))
    r = subprocess.run([str(HOST), str(d / "s.xy"), str(d)], cwd=ROOT, capture_output=True, text=True)
    assert r.returncode == 0, (name, r.stdout[-900:], r.stderr[-400:])
    return r.stdout, d


def loads_case(save):
    out, d = run("load", "storeload %s\ndump @D@/all.txt all\n" % STORE)
    text = (d / "all.txt").read_text()
    lines = text.splitlines()
    for rx in STORED:
        assert any(re.fullmatch(rx, ln) for ln in lines), "the frozen store lost /%s/" % rx
    if save:
        TEXT.write_text(text)
        print("  saved %s (%d lines, from the frozen store)" % (TEXT.relative_to(ROOT), len(lines)))
    else:
        want = TEXT.read_text()
        if text != want:
            import difflib
            diff = "".join(list(difflib.unified_diff(want.splitlines(True), text.splitlines(True),
                                                     str(TEXT), "this build"))[:40])
            raise AssertionError("the frozen store reads differently:\n" + diff)
    print("  ok    the format-1 store of 5024c10f loads as this build converts and reads it (%d lines, %d of them stored "
          "values named)" % (len(lines), len(STORED)))


def round_trip_case():
    """the slot opened as HOME's list opens it, played, saved to another slot, and that slot read back"""
    out, d = run("trip", "storeload %s\npresetsreload\nprojload 2\nwait 300\nexpect tempo10 975\nexpect uset 0\ntap PLAY\nwait 800\nexpect playing 1\n"
                         "tap PLAY\nwait 400\nprojsave 3\nwait 100\nprojload 3\nwait 100\nexpect tempo10 975\n"
                         "dump @D@/two.txt 2\ndump @D@/three.txt 3\n" % STORE)
    assert 'projload: slot 3 "' in out and "(defaults)" not in out, out[-600:]
    body = lambda p: [ln for ln in p.read_text().splitlines() if not ln.startswith("slot ")]
    two, three = body(d / "two.txt"), body(d / "three.txt")
    assert two == three, "SAVE TO changed what the slot holds: " + repr(set(two) ^ set(three))[:600]
    print("  ok    opened, played, saved to slot 3: it reads as slot 2 (%d lines)" % len(two))


def missing_section_case():
    objs = store_objs(STORE.read_bytes())
    objs[SLOT2] = without(objs[SLOT2], PATT)
    out, d = run("nopatt", "storeload @D@/in.bin\nprojload 2\nwait 100\nexpect tempo10 975\nexpect filled2 0\n"
                           "dump @D@/two.txt 2\n", store_file(objs))
    assert "slot 2: unreadable: no patterns section" in (d / "two.txt").read_text()
    print("  ok    an object without PATT (a section format 1 requires): its settings load, its patterns are the "
          "defaults, and the load says why")


def newer_case():
    objs = store_objs(STORE.read_bytes())
    edit = "storeload @D@/in.bin\npresetsreload\nprojload 2\nwait 100\nbpm 140\nknob 2 cut 20\nwait 4500\n" \
           "storesave @D@/after.bin\n"
    out, d = run("control", edit, store_file(objs))           # the frozen store: the same edits do write
    after = store_objs((d / "after.bin").read_bytes())
    assert after[SLOT2] != objs[SLOT2], "the control: the autosave did not write slot 2 (the case below is vacuous)"
    objs[SLOT2] = with_version(objs[SLOT2], NEWER)
    objs[OBJ_PRESETS] = with_version(objs[OBJ_PRESETS], NEWER)
    out, d = run("newer", "storeload @D@/in.bin\npresetsreload\nexpect uset 0\n" + edit,
                 store_file(objs))
    assert "presetsreload: refused: a newer presets format" in out, out[-600:]
    assert "(defaults)" in out, out[-600:]
    after = store_objs((d / "after.bin").read_bytes())
    assert after[SLOT2] == objs[SLOT2], "a newer-format project was written over"
    print("  ok    a version this build does not read is refused (a project, the presets), and the autosave does not "
          "write over the project; the same edits on the frozen store do")


def newer_slot_case():
    """a slot holding a project of a newer container version is not free (2026-11-30, on a unit: NEW PROJECT took the
    lowest slot this build could not read and the autosave wrote over it). Slot 1 holds slot 2's project re-stamped as
    a newer version: NEW PROJECT passes it by (slot 2 is ours, so slot 3), and the autosave leaves slot 1's objects as
    they were. The control: the same store with slot 1 empty gives NEW PROJECT slot 1, and the autosave writes it"""
    objs = store_objs(STORE.read_bytes())
    edit = "storeload @D@/in.bin\nprojnew\nwait 100\nexpect projslot %d\nbpm 140\nknob 2 cut 20\nwait 4500\n" \
           "storesave @D@/after.bin\n"
    _out, d = run("newslot0", edit % 0, store_file(objs))
    after = store_objs((d / "after.bin").read_bytes())
    assert after[OBJ_PROJ0] and after[OBJ_PROJ0] != objs[OBJ_PROJ0], \
        "the control: NEW PROJECT's slot 1 was not written by the autosave (the case below is vacuous)"
    newer = list(objs)
    for k in range(PROJ_NOBJ):                      # (slot 2's objects in slot 1, object 0 a version this build
        newer[OBJ_PROJ0 + k] = objs[SLOT2 + k]      # does not read)
    newer[OBJ_PROJ0] = with_version(objs[SLOT2], NEWER)
    _out, d = run("newslot", edit % 2, store_file(newer))
    after = store_objs((d / "after.bin").read_bytes())
    assert after[OBJ_PROJ0:OBJ_PROJ0 + PROJ_NOBJ] == newer[OBJ_PROJ0:OBJ_PROJ0 + PROJ_NOBJ], \
        "a newer-format project's slot was taken by NEW PROJECT and written over"
    assert after[OBJ_PROJ0 + 2 * PROJ_NOBJ], "NEW PROJECT's slot 3 was not written by the autosave"
    print("  ok    a slot holding a newer-format project is occupied: NEW PROJECT passes it by and the autosave leaves "
          "it as it was; the control (slot 1 empty) takes and writes slot 1")
    # its PROJ row on it names what happened: NEWER FORMAT, no slot. Version 0 is below every format, not newer: it stays
    # OLD FORMAT (the refusal can tell only a version past this build's)
    for v, word, other in ((NEWER, "NEWER FORMAT", "OLD FORMAT"), (0, "OLD FORMAT", "NEWER FORMAT")):
        objs1 = list(newer)
        objs1[OBJ_PROJ0] = with_version(objs[SLOT2], v)
        out, _d = run("newslot-v%d" % v, "storeload @D@/in.bin\nlisten\nprojload 1\nwait 100\nsaid %s\n"
                      "expect projslot 8\n" % word, store_file(objs1))
        assert "FAIL" not in out and 'projload: slot 1 "NEW" (defaults)' in out, (v, out[-600:])
        assert other not in out, (v, out[-600:])
    print("  ok    a load of it says NEWER FORMAT, no slot; a version 0 frame says OLD FORMAT")


def restore_case():
    """a USB restore that brings a newer-format project into the open slot: refused, and the slot kept from the autosave
    (app_backup_restored keeps the refusal's no slot); the same restore of the frozen store reopens slot 2 and writes"""
    objs = store_objs(STORE.read_bytes())
    newer = list(objs)
    newer[SLOT2] = with_version(objs[SLOT2], NEWER)
    _out, src = run("bkp", "storeload @D@/in.bin\nbackup @D@/newer.bkp\n", store_file(newer))
    _out, src0 = run("bkp0", "storeload %s\nbackup @D@/same.bkp\n" % STORE)
    take = "storeload %s\npresetsreload\nprojload 2\nwait 300\nrestore %%s\nexpect restore_rc 0\nwait 100\n" \
           "bpm 140\nknob 2 cut 20\nwait 4500\nstoresave @D@/after.bin\n" % STORE
    _out, d = run("restore0", take % (src0 / "same.bkp"))
    after = store_objs((d / "after.bin").read_bytes())
    assert after[SLOT2] != objs[SLOT2], "the control: after the restore the autosave did not write slot 2"
    _out, d = run("restore", take % (src / "newer.bkp"))
    after = store_objs((d / "after.bin").read_bytes())
    assert after[SLOT2] == newer[SLOT2], "a restore reopened a newer-format project's slot and the autosave wrote over it"
    assert after[OBJ_PROJ0] == objs[OBJ_PROJ0], "a restore's refusal moved the open project into slot 1"
    print("  ok    a restore that brings a newer-format project into the open slot leaves it unwritten; the control writes")


def convert_case():
    """tests/fixtures/store_v2.bin, a store a version 1 build wrote, loaded by this build: every field the effects list
    moved, read as what it now means. The lines are the fixture's values, field by field."""
    out, d = run("convert", "storeload %s\nprojload 2\nwait 100\ndump @D@/two.txt 2\npresetsreload\n" % STORE2)
    lines = (d / "two.txt").read_text().splitlines()
    want = [
        (r"format 3", "the load touched the slot: it is a version 3 project now"),
        (r"fx1 engine 11", "FX 1's pick 1 (the delay) is the catalog's delay (EF_DELAY 11)"),
        (r"fx1 fxmode 0", "a delay has no mode"),
        (r"fx1 e1 121", "its TIME, saved at 127 (the 1/4's top under ten divisions), is the 1/4's own byte: 122..127 "
                        "was the 1/4"),
        (r"fx1 e2 50", "its fine, as it was"), (r"fx1 e3 70", "its repeats"), (r"fx1 e4 90", "its tone"),
        (r"fx2 engine 12", "FX 2's pick 11 (PSX space echo) is the catalog's reverb (EF_REVERB 12)"),
        (r"fx2 fxmode 7", "and its mode is the same mode (RV_SPACE_ECHO 7), in its own byte"),
        (r"fx2 e1 100", "its size, as it was"), (r"fx2 e2 60", "its decay"), (r"fx2 e3 70", "its tone"),
        (r"fx2 e4 30", "its damp"),
        (r"T2 cut \(cutoff\) 1\.4 kHz", "T2's own cutoff (71) is T2's: the stride"),
        (r"T2 res \(reso\) 87 %", "and its resonance (111)"),
        (r"T2 ctype \(effect\) drive", "Insert 1 is the character, read where its fields are"),
        (r"T2 camt \(amount\) 55 %", "its amount (70)"),
        (r"T3 cut \(cutoff\) 330 Hz", "T3's cutoff (40) is T3's"), (r"T3 ctype \(effect\) fold", "its character"),
        (r"T8 engine pm", "T8's engine"), (r"T8 cut \(cutoff\) 5\.6 kHz", "T8's cutoff (100)"),
        (r"T2 i2ef \(effect\) off", "Insert 2: a version 1 project has none"),
        (r"T2 i2mix \(mix\) 0 %", "nor a mix"),
        (r"T2 P1 S1 lock cut \(cutoff\) 330 Hz", "the pattern's lock, and its parameter, as they were"),
    ]
    for rx, why in want:
        assert any(re.fullmatch(rx, ln) for ln in lines), "the converted store lost /%s/ (%s)" % (rx, why)
    assert "presetsreload: 0" in out and "refused" not in out, out[-500:]   # (a version 1 presets object loads; its
    pre = store_objs(STORE2.read_bytes())[OBJ_PRESETS]   # old PRES is not read) ... and it is a version 1 container, so
    ver, count = struct.unpack_from("<HH", pre, 4)       # what loads it is the version acceptance alone (it has no
    assert ver == 1 and count >= 2, ("the fixture's presets object is not a version 1 container (%d, %d sections)"
                                     % (ver, count))
    print("  ok    the version 1 store converts: the FX picks, the reverb's mode, the delay's TIME, the stride, "
          "Insert 2 as none (%d lines)" % len(lines))
    return d / "two.txt"


def version_key_case(converted):
    """the conversion's key is CT_SLOT's absence, never the version: the same version 1 image with its header re-stamped
    version 2 (and still no CT_SLOT) reads exactly the same lines -- a converter keyed on h->version would leave the
    picks as fx.h's and read the delay's TIME as the 1/4D"""
    objs = store_objs(STORE2.read_bytes())
    objs[SLOT2] = with_version(objs[SLOT2], 2)
    _out, d = run("key", "storeload @D@/in.bin\nprojload 2\nwait 100\ndump @D@/two.txt 2\n", store_file(objs))
    body = lambda p: [ln for ln in p.read_text().splitlines() if not ln.startswith("slot ")]
    assert body(d / "two.txt") == body(converted), "a version 2 header without CT_SLOT read differently"
    print("  ok    a version 2 header with no CT_SLOT converts exactly as the version 1 one (the key is the section)")


def engine_order_case():
    """tests/fixtures/store_eg2.bin, a store the build before the engines' order wrote (make_eg2.sh: container version 2,
    frames 6, h1 7, vox 8): T2..T8 a track of each engine, U1..U4 frames, h1, vox and pm sounds. It reads here as it read
    there, but for the version. A user preset saved beside them rewrites their object at version 3: the others move with it,
    once. So does the project saved. The three engines' bytes are looked at as stored, too"""
    norm = lambda p: [ln for ln in p.read_text().splitlines() if not re.match(r"format |slot \d", ln)]
    want = norm(ROOT / "tests/fixtures/store_eg2_dump.txt")
    out, d = run("eg2", "storeload %s\npresetsreload\nprojload 2\ndump @D@/a.txt all\nwait 300\nusersave 2 5\n"
                 "projsave 2\nwait 300\nstoresave @D@/s.bin\n" % (ROOT / "tests/fixtures/store_eg2.bin"))
    # (vox's X3 and X4 had no name there; they are its soft and close now, 0 still: T8 and U3 are the vox sounds)
    for who in ("T8", "user U3"):
        for x, name in (("x3", "soft"), ("x4", "close")):
            at = want.index("%s %s (-) 0" % (who, x))
            want[at] = "%s %s (%s) 00" % (who, x, name)
    got = norm(d / "a.txt")
    assert got == want, "a version 2 store reads differently: " + repr(sorted(set(got) ^ set(want)))[:600]
    objs = store_objs((d / "s.bin").read_bytes())
    up = objs[2 + PROJ_NOBJ * 8]
    for what, o in (("the project", objs[SLOT2]), ("the user presets", up)):
        assert struct.unpack_from("<H", o, 4)[0] == 3, what + " is not saved at version 3"
    count = struct.unpack_from("<H", up, 6)[0]
    at = next(e[1] for e in (struct.unpack_from("<4I", up, CT_HEAD + CT_ENT * i) for i in range(count)) if e[0] == PRES)
    at += CT_HEAD + CT_ENT * count
    assert [up[at + 74 * k + 12] for k in range(5)] == [7, 8, 6, 3, 2], "the presets beside a saved one kept old numbers"
    _out, d2 = run("eg3", "storeload %s\npresetsreload\nprojload 2\ndump @D@/b.txt all\n" % (d / "s.bin"))
    # (U5 is a copy of T2's sound: it is new, and T2's preset, the dump's guess, is then U5, so it is not edited)
    kept = lambda lines: [ln for ln in lines if not ln.startswith(("user U5 ", "T2 preset ", "T2 edited "))]
    again, want = kept(norm(d2 / "b.txt")), kept(want)
    assert again == want, (
        "saved at version 3 it reads differently: " + repr(sorted(set(again) ^ set(want)))[:600])
    print("  ok    a version 2 store's engines (frames 6, h1 7, vox 8) and user presets convert, once, also beside a "
          "preset saved")


def song_ends_case():
    """tests/fixtures/store_riser.bin, a store the build before pattern.h SONG_ENDS wrote (make_riser.sh: song_t's last byte
    0, a slot's riser leads into it): slot 1's song loops, slot 2's does not, slot 3's is one slot into itself, slot 4's
    is in 3/4. Each riser reads here at the end of the slot before, a tail left without one is no cut, and the riser is
    heard where the old build played it (store_riser_heard.txt: its kind at every sixteenth). Saved, it is not turned
    again"""
    fix = ROOT / "tests/fixtures/store_riser.bin"
    want = {1: ["song 1 scene 1 bars 2 riser 2 tail bar", "song 2 scene 2 bars 2", "song 3 scene 1 bars 1 riser 1 tail beat"],
            2: ["song 1 scene 1 bars 2 riser 2 tail bar", "song 2 scene 2 bars 2", "song 3 scene 1 bars 1"],
            3: ["song 1 scene 1 bars 2 riser 1 tail beat"],
            4: ["song 1 scene 1 bars 3 riser 1 tail cut", "song 2 scene 2 bars 1 riser 4 tail 2bars", "song 3 scene 1 bars 2"]}
    heard = (ROOT / "tests/fixtures/store_riser_heard.txt").read_text().split()
    songs = lambda p: [ln for ln in p.read_text().splitlines() if re.match(r"song \d", ln)]
    for k in want:
        play = "".join("expect rise %s\nexpect songcut 0\nwait 125\n" % c for c in heard[k - 1])
        _out, d = run("ends%d" % k, "storeload %s\npresetsreload\nprojload %d\ndump @D@/a.txt %d\nwait 300\n"
                      "projsave 5\nwait 300\nprojload 5\ndump @D@/b.txt 5\nprojload %d\nturn SELECT 1\nwait 300\n"
                      "tap PLAY\nwait 60\n%s" % (fix, k, k, k, play))
        assert songs(d / "a.txt") == want[k], (k, songs(d / "a.txt"))
        assert songs(d / "b.txt") == want[k], ("saved and read again", k, songs(d / "b.txt"))
    print("  ok    a song from before SONG_ENDS: each riser at the end of the slot before it, heard where it was (%d "
          "sixteenths of four songs), and turned once" % sum(map(len, heard)))


def octup_case():
    """tests/fixtures/store_octup.bin, a store the build before the arp's HITS wrote (make_octup.sh): its arps play every
    step (the notes that build counted), whatever the random player left in the byte that is HITS now, on the knob, a step
    or a MOD lane; a track or a step on random keeps its octaves up. Saved, HITS set since stay"""
    old = ("expect par2.rup 0\nexpect par3.rup 0\nexpect par4.rup 2\nexpect par5.rup 0\nexpect lock 3 1 1 rup 255\n"
           "expect lock 3 1 9 rup 2\nexpect lock 4 1 1 rup 255\nexpect modval 1 2 rup 1 255\nexpect arpkeys5 0\n" +
           "".join("expect arpsteps%d 16\n" % t for t in range(1, 9)))
    run("octup", "storeload %s\npresetsreload\nprojload 1\n%swait 300\ntap PLAY\nwait 4000\nexpect noteons 53\n"
        "tap PLAY\nwait 300\nprojsave 5\nwait 300\nprojload 5\n%sknob 2 rup 3\nlock 3 1 1 rup 5\nmodval 1 2 rup 1 7\n"
        "projsave 5\nwait 300\nprojload 5\nexpect par2.rup 3\nexpect lock 3 1 1 rup 5\nexpect lock 3 1 9 rup 2\n"
        "expect modval 1 2 rup 1 7\nexpect par4.rup 2\n" % (ROOT / "tests/fixtures/store_octup.bin", old, old))
    print("  ok    a project from before the arp's HITS: its arps play every step, random keeps its octaves")


def convert_round_trip():
    """the converted project saved: it is written as a version 3 one (the CT_SLOT section in it), and read back as it
    was -- converted once, not twice (a second conversion would read the 1/4 as 124 again and take the reverb's mode
    from a byte that is no longer a pick)"""
    _out, d = run("trip2", "storeload %s\nprojload 2\nwait 300\nprojsave 3\nwait 100\nprojload 3\nwait 100\n"
                           "dump @D@/three.txt 3\ndump @D@/two.txt 2\nstoresave @D@/v2.bin\n" % STORE2)
    body = lambda p: [ln for ln in p.read_text().splitlines() if not ln.startswith("slot ")]
    two, three = body(d / "two.txt"), body(d / "three.txt")
    assert two == three, "SAVE TO changed what the converted project holds: " + repr(set(two) ^ set(three))[:600]
    obj = store_objs((d / "v2.bin").read_bytes())[SLOT2 + PROJ_NOBJ]
    version, count = struct.unpack_from("<HH", obj, 4)
    tags = [struct.unpack_from("<I", obj, CT_HEAD + CT_ENT * i)[0] & ~ARENA for i in range(count)]
    assert version == 3, "the saved project is not a version 3 one (%d)" % version
    assert SLOT in tags, "the saved project carries no CT_SLOT section: " + ", ".join(hex(t) for t in tags)
    print("  ok    the converted project saved to slot 3: version 3 with CT_SLOT, and it reads as slot 2 (%d lines)" %
          len(two))


def backup_image(objs, version):
    """a backup image (base/device/backup.c: the magic, u16 version, u16 count, u32 flags and the head's CRC, then
    u16 id / u16 length / u32 CRC / payload a record, then the whole's CRC) of `objs` -- the app's list's first ones,
    in its order (APP_BACKUP_OBJS: the presets object, the slots' objects, then OBJ_UP0 and OBJ_UP1)"""
    ids = [OBJ_PRESETS] + list(range(2, 2 + PROJ_NOBJ * 8)) + [2 + PROJ_NOBJ * 8, 3 + PROJ_NOBJ * 8]
    head = struct.pack("<IHHI", 0x4B423852, version, len(objs), 0)      # (APP_BACKUP_MAGIC, "R8BK")
    out = bytearray(head + struct.pack("<I", zlib.crc32(head)))
    for o, payload in zip(ids, objs):
        out += struct.pack("<HHI", o, len(payload), zlib.crc32(payload)) + payload
    return bytes(out + struct.pack("<I", zlib.crc32(bytes(out))))


def backup_version_case():
    """the backup's versions (app.h APP_BACKUP_VERSION 4, MIN 2): a version 2 image -- one taken before the effects list,
    its objects at container version 1 -- is taken and its project converts, and version 3's (before the user presets'
    objects: the list's first 57) too; version 4 holds the user presets' two objects at the end; version 1 (an object
    set from before the container) and a version this build does not read are refused at the head, and what the unit
    holds stays"""
    objs = store_objs(STORE2.read_bytes())[OBJ_PRESETS:OBJ_PRESETS + 1 + PROJ_NOBJ * 8]   # (APP_BACKUP_OBJS: the
    assert len(objs) == 1 + PROJ_NOBJ * 8, len(objs)                                       # presets, then the slots')
    empty = store_file([b""] * len(store_objs(STORE2.read_bytes())))     # (a unit as it leaves the factory)
    want = [(r"fx1 engine 11", "the FX pick converted"), (r"fx1 e1 121", "the delay's TIME"),
            (r"fx2 engine 12", "the reverb"), (r"fx2 fxmode 7", "its mode"), (r"format 3", "rewritten as version 3's")]
    up = (b"", b"")                                      # (OBJ_UP0, OBJ_UP1: none saved)
    for version, rc, img in ((2, 0, objs), (3, 0, objs), (4, 0, objs + list(up))):
        (TMP / ("bk%d" % version)).mkdir()
        (TMP / ("bk%d" % version) / "bk.bkp").write_bytes(backup_image(img, version))
        out, d = run("bk%d" % version, "storeload @D@/in.bin\nrestore @D@/bk.bkp\nexpect restore_rc %d\nwait 200\n"
                                       "presetsreload\nprojload 2\nwait 100\ndump @D@/d.txt 2\n" % rc,
                     empty)
        assert "presetsreload: 0" in out, out[-400:]   # (the old PRES is not read: no user preset)
        lines = (d / "d.txt").read_text().splitlines()
        for rx, why in want:
            assert any(re.fullmatch(rx, ln) for ln in lines), "a version %d backup lost /%s/ (%s)" % (version, rx, why)
    print("  ok    a backup of version 2 (container version 1 in it) restores and its project converts; version 3's "
          "and 4's too")
    for name, version, why in (("v1", 1, "version 1 (before the container)"),
                               ("v5", 5, "a version this build does not read")):
        (TMP / ("bk%s" % name)).mkdir()
        (TMP / ("bk%s" % name) / "refused.bkp").write_bytes(backup_image(objs, version))
        _out, d = run("bk%s" % name, "storeload %s\npresetsreload\nprojload 2\nwait 200\n"
                                     "restore @D@/refused.bkp\nexpect restore_rc 3\nwait 100\npresetsreload\n"
                                     "expect uset 0\ndump @D@/d.txt 2\n" % STORE2)
        lines = (d / "d.txt").read_text().splitlines()
        for rx in (r"fx1 engine 11", r"fx1 e1 121", r"fx2 fxmode 7"):
            assert any(re.fullmatch(rx, ln) for ln in lines), "a refused backup (%s) changed the project" % why
    print("  ok    a backup of version 1 (before the container) and one of a version this build does not read are "
          "refused at the head, and what the unit holds stays")


def trailing_case():
    """a version 1 object whose SETG stream carries more than the shorter stride: the decompressor fills the stride and
    stops with bytes unread, so the load must refuse the object whole instead of reading its prefix as a version 1 one
    (the key is CT_SLOT's absence; the body must end where the stride does). The counts and the length word are the
    section's own, so a reader that trusted them alone would half-read it -- the same hazard as half_read_case, from
    the other side"""
    objs = store_objs(STORE.read_bytes())
    objs[SLOT2] = with_stream_byte(objs[SLOT2], SETG)
    _out, d = run("trailing", "storeload @D@/in.bin\nprojload 2\nwait 100\ndump @D@/two.txt 2\n", store_file(objs))
    lines = (d / "two.txt").read_text().splitlines()
    assert any("unreadable: its settings" in ln for ln in lines), lines[:3]
    print("  ok    a version 1 object whose stream carries a byte past the stride is refused whole")


def half_read_case():
    """a version 2 object stripped of its CT_SLOT cannot be read as a version 1 one: its SETG is the longer stride, so
    the unpack refuses the object whole ("its settings") instead of shifting every track -- the other arm of "never
    half-read" (the key is the section; a body that is not v1's is not converted as one)"""
    objs = store_objs(STORE2.read_bytes())
    _out, d = run("mk2", "storeload %s\nprojload 2\nwait 300\nprojsave 3\nwait 100\nstoresave @D@/v2.bin\n"
                         % STORE2)
    saved = store_objs((d / "v2.bin").read_bytes())
    objs[SLOT2 + PROJ_NOBJ] = without(saved[SLOT2 + PROJ_NOBJ], SLOT)      # (slot 3's, its section gone)
    _out, d = run("halfread", "storeload @D@/in.bin\nprojload 3\nwait 100\ndump @D@/three.txt 3\n",
                  store_file(objs))
    lines = (d / "three.txt").read_text().splitlines()
    assert any("unreadable: its settings" in ln for ln in lines), lines[:3]
    assert "fx1 engine 11" not in lines, "a version 2 object without its section was read as a version 1 one"
    print("  ok    a version 2 object stripped of CT_SLOT is refused whole (its settings), never shifted as a v1 one")


def section_body(obj, tag):
    """(offset in the object, length, table index) of one inline section's body, None if it has none"""
    count = struct.unpack_from("<H", obj, 6)[0]
    for i in range(count):
        t, off, ln, _crc = struct.unpack_from("<IIII", obj, CT_HEAD + CT_ENT * i)
        if t == tag:
            return CT_HEAD + CT_ENT * count + off, ln, i
    return None


def with_body(obj, tag, body):
    """the object with one inline section's body rewritten (the same length), its CRC and the header's fixed"""
    at, ln, i = section_body(obj, tag)
    assert len(body) == ln, (len(body), ln)
    d = bytearray(obj)
    d[at:at + ln] = body
    struct.pack_into("<I", d, CT_HEAD + CT_ENT * i + 12, zlib.crc32(body) & 0xFFFFFFFF)
    return restamp(d)


def mixer_case():
    """the mixer's section (landing 7b, MIXR: eight track states, then eight little-endian key masks, 24 B): the frozen
    stores hold none (an older save: every track on, no key muted) and a save of them writes one, all zero; a body the
    test writes (Mix's gestures come later) loads, saves, and is the same body, with every other value in place"""
    for store, name in ((STORE, "v1"), (STORE2, "v2")):
        assert section_body(store_objs(store.read_bytes())[SLOT2], MIXR) is None, "the frozen store holds a MIXR"
        _out, d = run("mix0" + name, "storeload %s\nprojload 2\nwait 300\nprojsave 3\nwait 100\nstoresave @D@/s.bin\n"
                      % store)
        obj = store_objs((d / "s.bin").read_bytes())[SLOT2 + PROJ_NOBJ]
        found = section_body(obj, MIXR)
        assert found and found[1] == 24, "a saved project has no 24 B MIXR section"
        assert obj[found[0]:found[0] + 24] == bytes(24), "an older save's mixer is not every track on, no key muted"
    _out, d = run("mix1", "storeload %s\nprojload 2\nwait 300\nprojsave 3\nwait 100\nstoresave @D@/s.bin\n"
                  "dump @D@/two.txt 2\n" % STORE)
    saved = store_objs((d / "s.bin").read_bytes())
    states = [0, 1, 2, 0, 0, 0, 0, 0]               # T2 muted (MIX_MUTE 1), T3 wet only (MIX_WET 2)
    masks = [0x0004, 0, 0, 0, 0, 0, 0, 0]           # T1's key 3 muted (bit 2)
    body = bytes(states) + b"".join(struct.pack("<H", m) for m in masks)
    saved[SLOT2 + PROJ_NOBJ] = with_body(saved[SLOT2 + PROJ_NOBJ], MIXR, body)
    (TMP / "mix2").mkdir()
    (TMP / "mix2" / "in.bin").write_bytes(store_file(saved))
    _out, d2 = run("mix2", "storeload @D@/in.bin\nprojload 3\nwait 300\nprojsave 4\nwait 100\nstoresave @D@/s.bin\n"
                   "dump @D@/three.txt 3\ndump @D@/four.txt 4\n")
    after = store_objs((d2 / "s.bin").read_bytes())[SLOT2 + 2 * PROJ_NOBJ]
    found = section_body(after, MIXR)
    assert found and after[found[0]:found[0] + found[1]] == body, "the saved MIXR is not the one that was loaded"
    keep = lambda p: [ln for ln in p.read_text().splitlines() if not ln.startswith("slot ")]
    assert keep(d2 / "three.txt") == keep(d2 / "four.txt") == keep(d / "two.txt"), "a mixer changed another value"
    # the clamp on load (spec 5): a state past MIX_WET loads as on, a key mask keeps its eleven keys (bits 11-15 off)
    states = [3, 255, 2, 1, 0, 0, 0, 0]
    masks = [0xF804, 0xFFFF, 0, 0, 0, 0, 0, 0]
    wild = bytes(states) + b"".join(struct.pack("<H", m) for m in masks)
    saved[SLOT2 + PROJ_NOBJ] = with_body(saved[SLOT2 + PROJ_NOBJ], MIXR, wild)
    (TMP / "mix3").mkdir()
    (TMP / "mix3" / "in.bin").write_bytes(store_file(saved))
    _out, d3 = run("mix3", "storeload @D@/in.bin\nprojload 3\nwait 300\nprojsave 4\nwait 100\nstoresave @D@/s.bin\n")
    after = store_objs((d3 / "s.bin").read_bytes())[SLOT2 + 2 * PROJ_NOBJ]
    found = section_body(after, MIXR)
    clamped = bytes([0, 0, 2, 1, 0, 0, 0, 0]) + b"".join(struct.pack("<H", m & 0x7FF) for m in masks)
    assert found and after[found[0]:found[0] + found[1]] == clamped, "MIXR's clamp on load is not as the spec says"
    print("  ok    MIXR: the frozen stores save it all zero; a mixer with T2 muted, T3 wet only and T1's key 3 muted "
          "loads, saves as the same 24 B, and every other value is in place; a state past wet only loads as on, a mask keeps "
          "eleven keys")


def mstx_case():
    """the master's values past sixteen (landing 5a, MSTX: ck3, cx1 .. cx4; landing 5b appends dfilt, melf, mfilt, fres: 9 B;
    clip is master[3], in SETG's head):
      1. a round trip: clip 90 and the colour slot a delay with its knobs (camount, ctone, ck3, cmix) and extras
         (cx1 .. cx4) off their defaults, saved and loaded -- every value back, and the object carries MSTX
      2. the frozen stores (no MSTX) load with ck3 and cx1 .. cx4 their defaults, clip 0, every other value as before"""
    sets = [("clip", 90), ("camount", 70), ("ctone", 30), ("ck3", 55), ("cmix", 90),
            ("cx1", 11), ("cx2", 22), ("cx3", 33), ("cx4", 44),
            ("dfilt", 30), ("melf", 100), ("mfilt", 40), ("fres", 90)]
    script = "wait 300\nmst color delay\n" + "".join("mst %s %d\n" % kv for kv in sets) + \
             "projsave 1\nwait 100\nstoresave @D@/s.bin\n"
    _out, d = run("mx1", script)
    obj = store_objs((d / "s.bin").read_bytes())[OBJ_PROJ0]
    found = section_body(obj, MSTX)
    assert found and found[1] == 9, "a saved project has no 9 B MSTX section"
    assert obj[found[0]:found[0] + 9] == bytes([55, 11, 22, 33, 44, 30, 100, 40, 90]), \
        "MSTX is not ck3, cx1 .. cx4, dfilt, melf, mfilt, fres"
    back = "storeload %s\npresetsreload\nprojload 1\nwait 300\nexpect projslot 0\nexpect mst.color 11\n" % (d / "s.bin")
    back += "".join("expect mst.%s %d\n" % kv for kv in sets)
    out2, _d2 = run("mx1b", back)
    assert "FAIL" not in out2, out2[-600:]
    for store, name in ((STORE, "v1"), (STORE2, "v2")):
        assert section_body(store_objs(store.read_bytes())[SLOT2], MSTX) is None, "the frozen store holds an MSTX"
        out3, _d3 = run("mx2" + name, "storeload %s\nprojload 2\nwait 300\nexpect projslot 1\nexpect mst.clip 0\n"
                        "expect mst.ck3 0\nexpect mst.cx1 0\nexpect mst.cx2 0\nexpect mst.cx3 0\nexpect mst.cx4 0\n"
                        "expect mst.color 0\nexpect mst.camount 40\nexpect mst.cmix 127\nexpect mst.level 100\n"
                        % store)
        assert "FAIL" not in out3, out3[-600:]
    print("  ok    MSTX: clip 90 and a delay in the colour slot with its knobs and extras off their defaults save as "
          "the 9 B section (the four filter values among them) and load back; the frozen stores load with it absent and "
          "every new value its default (the filters 64, 64, 64, 0)")
    mstx_older_case()


def with_short_body(obj, tag, n):
    """the object with one inline section cut to its first n bytes (what an older writer's shorter section is): the
    entry's length and CRC and the header's follow; the bytes after the cut stay where they were"""
    at, ln, i = section_body(obj, tag)
    assert 0 < n < ln, (n, ln)
    d = bytearray(obj)
    struct.pack_into("<I", d, CT_HEAD + CT_ENT * i + 8, n)
    struct.pack_into("<I", d, CT_HEAD + CT_ENT * i + 12, zlib.crc32(bytes(d[at:at + n])) & 0xFFFFFFFF)
    return restamp(d)


def mstx_older_case():
    """a project saved with landing 5b's MSTX (5 B, no filters) loads with its Master FX values and the filters off
    (64, 64, 64, 0). The save is this build's with the section cut to 5 B: landing 5b's own host (BASE_B) saves
    the 5b stride (NTP_V2LC), which this build still accepts; the case cuts this build's own save instead, so it does
    not depend on that host; the section's element rule is the same either way"""
    sets = [("clip", 90), ("camount", 70), ("ctone", 30), ("ck3", 55), ("cmix", 90),
            ("cx1", 11), ("cx2", 22), ("cx3", 33), ("cx4", 44)]
    _out, d = run("mx3w", "wait 300\nmst color delay\n" + "".join("mst %s %d\n" % kv for kv in sets) +
                  "projsave 1\nwait 100\nstoresave @D@/s.bin\n")
    objs = store_objs((d / "s.bin").read_bytes())
    found = section_body(objs[OBJ_PROJ0], MSTX)
    assert found and found[1] == 9, "this build's MSTX is not 9 B"
    objs[OBJ_PROJ0] = with_short_body(objs[OBJ_PROJ0], MSTX, 5)
    older = store_file(objs)
    back = "storeload @D@/in.bin\npresetsreload\nprojload 1\nwait 300\nexpect projslot 0\nexpect mst.color 11\n"
    back += "".join("expect mst.%s %d\n" % kv for kv in sets)
    back += "expect mst.dfilt 64\nexpect mst.melf 64\nexpect mst.mfilt 64\nexpect mst.fres 0\n"
    out, _d = run("mx3", back, older)
    assert "FAIL" not in out, out[-600:]
    print("  ok    a project with landing 5b's MSTX (5 B) loads with its Master FX values and the filters off (64, 64, 64, 0)")


def lowcut_case():
    """the low cut (landing 7c: TP_HPF, the last of par[], packed in SETG; a user preset's is its hpf byte, 53 of its 74 in
    OBJ_UP0's PRES since landing 4 of 90):
      1. a round trip: low cuts on T2, T3 and T8, a lock on T2's, and user presets U1 and U2 saved with theirs -- all
         back, U2's name and sound with them (a shifted PRES would show first in U2)
      2. the frozen stores (container version 1) load with every low cut 0
      3. a project saved before it (CT_SLOT present, SETG one parameter shorter) loads with the low cut off, its
         own values kept, and the next save writes it at this build's stride
      4. a SETG of a stride this build does not know (that save's stream, one byte longer) is an older project
         format: the defaults, no slot, and the autosave and SAVE leave its bytes where they were"""
    _out, d = run("lc1", "wait 300\nparam 2 lowcut 40\nusersave 2 1\npreset 3 grand\nparam 3 lowcut 80\n"
                         "usersave 3 2\nparam 8 lowcut 120\nlock 2 1 3 lowcut 50\nprojsave 1\nwait 100\n"
                         "dump @D@/before.txt all\nstoresave @D@/s.bin\n")
    objs = store_objs((d / "s.bin").read_bytes())
    up0 = OBJ_PROJ0 + 8 * PROJ_NOBJ
    found = section_body(objs[up0], PRES)
    assert found and found[1] == 32 * 74, "OBJ_UP0 has no 2,368 B PRES section"
    hpf = [objs[up0][found[0] + 74 * k + 53] for k in range(32)]
    assert hpf == [40, 80] + [0] * 30, "U1's and U2's low cuts are not 40 and 80, the rest 0: %r" % hpf[:4]
    out2, d2 = run("lc1b", "storeload %s\npresetsreload\nprojload 1\nwait 300\nexpect projslot 0\n"
                           "expect par2.lowcut 40\nexpect par3.lowcut 80\nexpect par8.lowcut 120\n"
                           "expect par1.lowcut 0\nexpect lock 2 1 3 lowcut 50\n"
                           "param 5 lowcut 99\npreset 5 U1\nexpect par5.lowcut 40\n"
                           "param 5 lowcut 99\npreset 5 U2\nexpect par5.lowcut 80\n"
                           "param 5 lowcut 99\npreset 5 grand\nexpect par5.lowcut 0\n"   # (a factory preset: none)
                           "dump @D@/after.txt all\n" % (d / "s.bin"))
    assert "FAIL" not in out2, out2[-600:]
    keep = lambda p: [ln for ln in p.read_text().splitlines() if not ln.startswith("slot ")]
    before, after = keep(d / "before.txt"), keep(d2 / "after.txt")
    assert any(ln.startswith("T8 lowcut") and "off" not in ln for ln in after), "T8's low cut is not in the dump"
    assert any(ln.startswith('user U2 "') for ln in after), "U2 is empty"
    assert [ln for ln in before if ln.startswith("user ") or ln.startswith("T")] == \
           [ln for ln in after if ln.startswith("user ") or ln.startswith("T")], "a value changed across the load"
    print("  ok    low cuts on T2, T3, T8, a lock on T2's and user presets U1 and U2 save, load and apply back "
          "(their hpf bytes: 40, 80)")
    for store, name in ((STORE, "v1"), (STORE2, "v2")):          # 2. the frozen stores
        script = "storeload %s\npresetsreload\nprojload 2\nwait 300\n" % store
        script += "".join("expect par%d.lowcut 0\n" % t for t in range(1, 9))
        out, _d = run("lc2" + name, script)
        assert "FAIL" not in out, out[-600:]
        assert section_body(store_objs(store.read_bytes())[OBJ_PRESETS], PRLC) is None, "the frozen store holds a PRLC"
    print("  ok    the frozen stores load with the low cut 0 on every track")
    # 3. a project an older build saved: the host of the commit before this landing
    # (tests/fixtures/store_lowcut.bin and .txt: that build's store and dump, frozen: the public repository lacks the commit)
    older = (ROOT / "tests/fixtures/store_lowcut.bin").read_bytes()
    older_txt = (ROOT / "tests/fixtures/store_lowcut.txt").read_text()
    oobjs = store_objs(older)
    assert section_body(oobjs[OBJ_PROJ0], SLOT) is not None, "the older save has no CT_SLOT (not a v2 object)"
    # 3. it loads: its tempo and cutoff as saved, every low cut off, the slot its own; a save writes this stride
    out, d = run("lc3", "storeload @D@/in.bin\npresetsreload\nprojload 1\nwait 100\nexpect projslot 0\n"
                        "expect tempo 123\n" +
                        "".join("expect par%d.lowcut 0\n" % t for t in range(1, 9)) +
                        "".join("expect par%d.%s %d\n" % (t, k, v) for t in range(1, 9) for k, v in MENV_DEF) +
                        "dump @D@/one.txt 1\nparam 3 lowcut 60\nprojsave 1\nwait 100\nstoresave @D@/after.bin\n", older)
    assert "FAIL" not in out, out[-600:]
    one = (d / "one.txt").read_text()
    assert "unreadable" not in one, one[:300]
    cut = lambda t: [ln for ln in t.splitlines() if ln.startswith("T2 cut ")]
    assert cut(one) and cut(one) == cut(older_txt), "T2's cutoff moved across the load"
    _o, d3 = run("lc3b", "storeload @D@/in.bin\npresetsreload\nprojload 1\nwait 100\nexpect projslot 0\n"
                         "expect tempo 123\nexpect par3.lowcut 60\n", (d / "after.bin").read_bytes())
    assert "FAIL" not in _o, _o[-600:]
    print("  ok    a project an older build saved (%s) loads with its values and the low cut off, and saves back at "
          "this stride" % OLD)
    # 4. a stride this build does not know: the older save's stream with one match a byte longer (the same bytes,
    # one more out: neither stride's length), its CRCs fixed
    at, ln, _i = section_body(oobjs[OBJ_PROJ0], SETG)
    body = bytearray(oobjs[OBJ_PROJ0][at:at + ln])
    q, end = SETG_HEAD + 4, SETG_HEAD + 4 + struct.unpack_from("<I", body, SETG_HEAD)[0]
    while q < end:
        c = body[q]
        if c < 0x80:
            q += c + 2
        elif c != 0xFF:
            body[q] = c + 1
            break
        else:
            q += 3
    assert q < end, "no match to lengthen in the older save's stream"
    odd = list(oobjs)
    odd[OBJ_PROJ0] = with_body(oobjs[OBJ_PROJ0], SETG, bytes(body))
    oddbin = store_file(odd)
    edit = "storeload @D@/in.bin\npresetsreload\nprojload 1\nwait 100\nexpect projslot 8\ndump @D@/one.txt 1\n" \
           "bpm 140\nknob 2 cut 20\nwait 4500\nstoresave @D@/after.bin\n"
    out, d = run("lc4", edit, oddbin)
    one = (d / "one.txt").read_text()
    assert "slot 1: unreadable: an older project format" in one, one[:300]
    assert "FAIL" not in out, out[-600:]
    after = store_objs((d / "after.bin").read_bytes())
    # (the control: the same edits on a project this build saved do write it, so the check below can fail)
    _o, dc = run("lc4c", "wait 300\nprojsave 1\nwait 100\nstoresave @D@/saved.bin\n")
    saved = (dc / "saved.bin").read_bytes()
    _o, dc2 = run("lc4d", edit.replace("expect projslot 8", "expect projslot 0"), saved)
    assert store_objs((dc2 / "after.bin").read_bytes())[OBJ_PROJ0] != store_objs(saved)[OBJ_PROJ0], \
        "the control: the autosave did not write a project this build saved (the case below is vacuous)"
    for k in range(PROJ_NOBJ):
        assert after[OBJ_PROJ0 + k] == odd[OBJ_PROJ0 + k], "a project of an unknown stride was written over (object %d)" % k
    print("  ok    a SETG of a stride this build does not know is refused as an older project format: the defaults, "
          "no slot, and the autosave and SAVE leave its bytes unchanged")


# ---- the MOD track (landing 6; spec 4, S1-S3): every store here is written by this build's host, no frozen fixture.


def obj0(objs, slot):
    return objs[OBJ_PROJ0 + (slot - 1) * PROJ_NOBJ]


def patt_entry(obj):
    """(the PATT entry's length, CRC), (the header's arena length, CRC)"""
    count = struct.unpack_from("<H", obj, 6)[0]
    for i in range(count):
        tag, _off, ln, crc = struct.unpack_from("<IIII", obj, CT_HEAD + CT_ENT * i)
        if tag == PATT | ARENA:
            return (ln, crc), struct.unpack_from("<II", obj, 8)
    raise AssertionError("no PATT entry")


def slot_objs(objs, slot):
    return objs[OBJ_PROJ0 + (slot - 1) * PROJ_NOBJ:OBJ_PROJ0 + slot * PROJ_NOBJ]


P64_PATT = 71620                # store_p64.bin's PATT: the build before the pool's sizeof(patterns_t), RAW_LEN_OLD (project.c)


def raw_len():
    """RAW_LEN, sizeof(patterns_t): the PATT entry's length of a project this build saves"""
    _out, d = run("rawlen", "wait 300\nprojsave 1\nwait 100\nstoresave @D@/s.bin\n")
    (ln, _crc), (alen, _acrc) = patt_entry(obj0(store_objs((d / "s.bin").read_bytes()), 1))
    assert ln == alen, (ln, alen)
    return ln


def ntp():
    """synth.h NTP: the first parameter number `param` refuses (a host run each probe)"""
    lo, hi = 1, 4096                                    # (lo is a parameter, hi is not)
    while hi - lo > 1:
        mid = (lo + hi) // 2
        d = TMP / "ntp"
        d.mkdir(exist_ok=True)
        (d / "s.xy").write_text("param 2 %d 0\n" % mid)
        r = subprocess.run([str(HOST), str(d / "s.xy"), str(d)], cwd=ROOT, capture_output=True, text=True)
        lo, hi = (mid, hi) if r.returncode == 0 else (lo, mid)
    return hi


def body(p):
    return [ln for ln in p.read_text().splitlines() if not ln.startswith("slot ")]


MOD_WRITE = """wait 300
mst color chorus
modpat 1 12 1
modpat 2 24 2
modpat 3 7 3
modpat 4 64 4
modpat 5 5 5
modpat 6 33 6
modpat 7 48 8
modpat 8 3 16
modlane 1 2 cut step
modval 1 2 cut 1 10 5 100 16 127
modlane 1 1 d1.cut linear
modval 1 1 d1.cut 1 0 3 90
modlane 2 11 e1 ease_in
modval 2 11 e1 1 20 9 120
modlane 3 mst lo ease_out
modval 3 mst lo 1 30 2 100
modlane 3 mst camount smooth
modval 3 mst camount 1 0 4 127
modlane 8 mst dfilt glide
modval 8 mst dfilt 1 64 2 0
scenedef 2 1 1 1 1 1 1 1 1 1 1
scenedef 3 2 2 2 2 2 2 2 2 2 2
scenemod 1 1
scenemod 2 8
scenemod 3 -
"""
MOD_EXPECT = """expect modlanes 1 2
expect modlanes 2 1
expect modlanes 3 2
expect modlanes 8 1
expect modlanes 4 0
expect modshape 1 1 0
expect modshape 1 2 1
expect modshape 2 1 2
expect modshape 3 1 3
expect modshape 3 2 4
expect modshape 8 1 1
expect modglide 1 1 0
expect modglide 8 1 1
expect smod1 1
expect smod2 8
expect smod3 0
"""
MOD_LINES = [
    "modpat 1 12 1", "modpat 2 24 2", "modpat 3 7 3", "modpat 4 64 4", "modpat 5 5 5", "modpat 6 33 6",
    "modpat 7 48 8", "modpat 8 3 16", "scenemod 1 1", "scenemod 2 8",
    "modlane 1 2 cut step", "modval 1 2 cut 1 10 5 100 16 127",
    "modlane 1 1 d1.cut linear", "modval 1 1 d1.cut 1 0 3 90",
    "modlane 2 11 e1 ease_in", "modval 2 11 e1 1 20 9 120",
    "modlane 3 mst lo ease_out", "modval 3 mst lo 1 30 2 100",
    "modlane 3 mst camount smooth", "modval 3 mst camount 1 0 4 127",
    "modlane 8 mst dfilt linear", "modval 8 mst dfilt 1 64 2 0",
]


def mod_round_trip_case():
    """lanes on T2's cutoff, a kit key's cutoff (T1 is the kit), FX 1's first knob and the master (lo, camount with a
    chorus, dfilt), each shape once, eight patterns of different lengths and scales, scenes 1-3 picking P1, P8 and
    none: saved, the store loaded in a fresh run, opened -- the data as written, and SAVE TO reads the same"""
    out, d = run("mod1", MOD_WRITE + MOD_EXPECT + "projsave 1\nwait 100\nstoresave @D@/s.bin\ndump @D@/one.txt 1\n")
    assert "FAIL" not in out, out[-600:]
    lines = body(d / "one.txt")
    for want in MOD_LINES:
        assert want in lines, "the dump lost %r" % want
    assert not any(ln.startswith("modpat") or ln.startswith("scenemod") or ln.startswith("modlane")
                   for ln in lines if ln not in MOD_LINES), "a MOD line the script did not write"
    out2, d2 = run("mod1b", "storeload %s\nprojload 1\nwait 100\n" % (d / "s.bin") + MOD_EXPECT +
                   "projsave 2\nwait 100\ndump @D@/two.txt 2\n")
    assert "FAIL" not in out2 and "(defaults)" not in out2, out2[-600:]
    assert body(d2 / "two.txt") == lines, "the MOD project reloaded and saved reads differently: " + \
        repr(set(body(d2 / "two.txt")) ^ set(lines))[:600]
    print("  ok    MOD round trip: lanes on a track, a kit key, FX 1 and the master, each shape, eight patterns, "
          "scenes picking P1, P8 and none, saved and reloaded as written (%d MOD lines)" % len(MOD_LINES))


def mod_picked_case():
    """S2: a project saved with MOD picked (trk_sel AUX_MOD) opens with MOD picked, its settings kept"""
    _out, d = run("mod2", "wait 300\nbpm 133\ntrack 14\nexpect trk 14\nprojsave 2\nwait 100\nstoresave @D@/s.bin\n")
    out, _d = run("mod2b", "storeload %s\nprojload 2\nwait 100\nexpect trk 14\nexpect tempo10 1330\n" % (d / "s.bin"))
    assert "FAIL" not in out and "(defaults)" not in out, out[-600:]
    print("  ok    MOD picked: saved with track 14 selected, it opens with it selected and its tempo")


def mod_unknown_case(raw):
    """S1, ours: a PATT of a length this build does not know is refused with no slot -- OLD FORMAT, the defaults -- and
    an edit and the autosave's wait leave its objects byte for byte (the control: a slot this build saved is written)"""
    edit = "bpm 140\nknob 2 cut 20\nwait 4500\nstoresave @D@/after.bin\n"
    _out, d = run("mod4", "wait 300\nbpm 101\nnotes 2 1 1 1 100 C3\npattlen %d\nprojsave 4\nwait 100\n"
                  "projsave 5\nwait 100\nstoresave @D@/s.bin\n" % (raw + 1))
    before = store_objs((d / "s.bin").read_bytes())
    assert patt_entry(obj0(before, 4))[0][0] == raw + 1
    assert patt_entry(obj0(before, 5))[0][0] == raw, "pattlen was not forgotten after one save"
    out, d2 = run("mod4b", "storeload %s\nprojload 5\nwait 100\nlisten\nprojload 4\nwait 100\nsaid OLD FORMAT\n"
                  "expect projslot 8\nexpect tempo10 1200\n" % (d / "s.bin") + edit)
    assert "FAIL" not in out and 'projload: slot 4 "NEW" (defaults)' in out, out[-600:]
    after = store_objs((d2 / "after.bin").read_bytes())
    assert slot_objs(after, 4) == slot_objs(before, 4), "a project of an unknown PATT length was written over"
    _out, d3 = run("mod4c", "storeload %s\nprojload 5\nwait 100\nexpect projslot 4\n" % (d / "s.bin") + edit)
    assert obj0(store_objs((d3 / "after.bin").read_bytes()), 5) != obj0(before, 5), \
        "the control: the autosave did not write slot 5 (the case above is vacuous)"
    print("  ok    a PATT of an unknown length (RAW_LEN + 1) is refused: OLD FORMAT, no slot, and the autosave "
          "leaves its objects as they were; the control writes")


def with_patt_len(obj, entry=None, header=None):
    """object 0 with its PATT entry's length, or its header's arena length, set to n (a store's corruption: the two
    disagree), the header's CRC restamped"""
    d = bytearray(obj)
    count = struct.unpack_from("<H", d, 6)[0]
    if header is not None:
        struct.pack_into("<I", d, 8, header)
    for i in range(count):
        at = CT_HEAD + CT_ENT * i
        if entry is not None and struct.unpack_from("<I", d, at)[0] == PATT | ARENA:
            struct.pack_into("<I", d, at + 8, entry)
    return restamp(bytes(d))


def mod_unknown_dispute_case(raw):
    """71 §11: a PATT whose entry or header names a length this build does not know is refused with no slot even when
    the two disagree (a corrupt store), never opened empty and written over: OLD FORMAT, and an edit and the
    autosave's wait leave its objects byte for byte"""
    edit = "bpm 140\nknob 2 cut 20\nwait 4500\nstoresave @D@/after.bin\n"
    _out, d = run("mod4d", "wait 300\nbpm 101\nnotes 2 1 1 1 100 C3\nprojsave 4\nwait 100\nstoresave @D@/s.bin\n")
    saved = store_objs((d / "s.bin").read_bytes())
    i0 = OBJ_PROJ0 + 3 * PROJ_NOBJ
    for what, kw in (("its entry", {"entry": raw - 1}), ("its header", {"header": raw + 1})):
        objs = list(saved)
        objs[i0] = with_patt_len(saved[i0], **kw)
        (ln, _c), (alen, _ac) = patt_entry(objs[i0])
        assert ln != alen and (raw - 1 in (ln, alen) or raw + 1 in (ln, alen)), (ln, alen)
        out, d2 = run("mod4e", "storeload @D@/in.bin\nlisten\nprojload 4\nwait 100\nsaid OLD FORMAT\n"
                      "expect projslot 8\nexpect tempo10 1200\n" + edit, store_file(objs))
        assert "FAIL" not in out and 'projload: slot 4 "NEW" (defaults)' in out, (what, out[-600:])
        after = store_objs((d2 / "after.bin").read_bytes())
        assert slot_objs(after, 4) == slot_objs(objs, 4), "a project whose %s names an unknown PATT length was written over" % what
    print("  ok    a PATT length this build does not know in its entry or in its header, the two disagreeing, is refused: "
          "OLD FORMAT, no slot, its objects as they were")


P64 = ROOT / "tests/fixtures/store_p64.bin"
P64_TEXT = ROOT / "tests/fixtures/store_p64_dump.txt"


def p64_case():
    """the pool's migration (spec 2.2): the store the build before the pool wrote (store_p64.bin, frozen: every kind of
    step data and lane of a 64-step project, d6d69775's make_p64.xy) is read by this build as that build read it -- the
    dump, line for line, but for the one line of the saved loop (T2 P1, bars 5-12), which this build clears at load
    (a064603: nothing sets or clears a loop now, S7) and so reads whole; the preset lines name today's factory table, so T4's
    e-piano reads edited since its release went to 104 (the store kept the old 60) -- and its PATT is the old length; opened, played, saved to slot 3 and reloaded, slot 3 reads as slot 2"""
    out, d = run("p64", "storeload %s\ndump @D@/two.txt 2\n" % P64)
    got, want = (d / "two.txt").read_text().splitlines(), P64_TEXT.read_text().splitlines()
    loop_line, cleared = "T2 P1 len 64 scale 1 nlen 50 groove 0 quant 100 shape 40 loop 5-12", \
        "T2 P1 len 64 scale 1 nlen 50 groove 0 quant 100 shape 40 loop 1-64"
    assert want.count(loop_line) == 1, "the fixture's dump has no saved loop line"
    want = [cleared if x == loop_line else x for x in want]       # (the one expected difference: the loop cleared)
    if got != want:
        import difflib
        raise AssertionError("the frozen p64 store reads differently:\n" +
                             "\n".join(list(difflib.unified_diff(want, got, str(P64_TEXT), "this build", lineterm=""))[:40]))
    (ln, _crc), (alen, _acrc) = patt_entry(obj0(store_objs(P64.read_bytes()), 2))
    assert ln == alen == P64_PATT, "the fixture's PATT is not the build before the pool's (%d)" % ln
    out, d = run("p64b", "storeload %s\npresetsreload\nprojload 2\nwait 300\nexpect tempo10 1010\ntap PLAY\nwait 800\n"
                         "expect playing 1\ntap PLAY\nwait 400\nprojsave 3\nwait 100\nprojload 3\nwait 100\n"
                         "expect tempo10 1010\ndump @D@/two.txt 2\ndump @D@/three.txt 3\n" % P64)
    assert 'projload: slot 3 "' in out and "(defaults)" not in out, out[-600:]
    two, three = body(d / "two.txt"), body(d / "three.txt")
    assert two == three, "SAVE TO changed what the slot holds: " + repr(set(two) ^ set(three))[:600]
    print("  ok    the p64 store (RAW_LEN_OLD %d B, d6d69775's) loads as that build read it (%d dump lines), plays, saves "
          "to slot 3 and reads the same" % (ln, len(want)))


def clamp_case():
    """patterns_clamp's page checks: two patterns naming one page, and one naming page 81 (the pool holds 80), as a store
    could hold them (rawpg): both load as none -- the first holder keeps its page and its notes, the others hold nothing
    (a page named past the pool is no page; a page named twice goes to the first)"""
    _out, d = run("clamp", "wait 300\nnotes 2 1 1 1 100 60\nnotes 2 2 1 1 100 62\nnotes 2 3 1 1 100 64\nexpect pagesfree 77\n"
                  "rawpg 2 2 1 1\nrawpg 2 3 1 81\nprojsave 1\nwait 100\nstoresave @D@/s.bin\n")
    out, d2 = run("clampb", "storeload %s\nprojload 1\nwait 100\nexpect note 2 1 1 60\nexpect note 2 2 1 0\n"
                  "expect note 2 3 1 0\nexpect pagesfree 79\nexpect pagezero 1 0\nexpect pagezero 2 1\nexpect pagezero 3 1\n"
                  % (d / "s.bin"))
    assert "FAIL" not in out and 'projload: slot 1 "' in out and "(defaults)" not in out, out[-600:]
    print("  ok    two patterns naming one page and one naming page 81 load as none: the first holder keeps its page "
          "and its notes, the pool then has 79 free, and the pages no one names (the dropped ones' own, 2 and 3) are cleared")


def mod_torn_case():
    """a torn save (cut after the arena, before object 0: its length a known one, the arena failing object 0's CRC)
    still takes the previous copy, as before landing 6"""
    out, _d = run("mod5", "wait 300\nnotes 2 1 1 1 100 60\nwait 50\nprojsave 5\nwait 100\n"
                  "notes 2 1 1 1 100 64\nwait 50\nstorefail 2\nlisten\ntap SAVE\nwait 100\nsaid NOT SAVED\n"
                  "projload 5\nwait 100\nexpect note 2 1 1 60\nexpect projslot 4\n")
    assert "FAIL" not in out and 'projload: slot 5 "' in out and "(defaults)" not in out, out[-600:]
    print("  ok    a torn save (object 0 cut, the new arena written) loads the save before from the arena's "
          "previous copy")


def mod_clamp_case():
    """S3, patterns_clamp: bad MOD bytes written as a store could hold them (rawlane, rawmodpat, rawscenemod) -- a MOD
    lane with a stray pat bit, one on the master's NMS, one on T2's NTP: dropped; (final review m3) mod_target_ok's
    master rule (MS_CTYPE 4, MS_PUMP_BY 12, MS_PUMP_ACC 14) and a track no lane takes (COND 8, THROW 9, WEAVE 12):
    dropped; a value past T2's octave's top: clamped to it (4); a scene's MOD 9: none; a MOD pattern of 0 bytes (nst 0
    is 256 steps since the MOD pages) and one of 65 steps (valid now) at scale NTS: a sixteenth each"""
    n = ntp()
    _out, d = run("mod6", "wait 300\nrawlane 0x41 0x08 17 64\nrawlane 0x4D 0 25 64\nrawlane 0x41 0 %d 64\n"
                  "rawlane 0x41 0 38 127 2\nrawlane 0x4D 1 4 1\nrawlane 0x4D 1 12 1\nrawlane 0x4D 1 14 1\n"
                  "rawlane 0x48 1 25 64\nrawlane 0x49 1 25 64\nrawlane 0x4C 1 25 64\n"
                  "rawmodpat 2 0 1\nrawmodpat 3 65 9\nrawscenemod 4 9\n"
                  "expect modlanes 1 4\nexpect modlanes 2 6\nexpect smod4 9\nprojsave 1\nwait 100\nstoresave @D@/s.bin\n" % n)
    out, d2 = run("mod6b", "storeload %s\nprojload 1\nwait 100\nexpect modlanes 1 1\nexpect modlanes 2 0\nexpect smod4 0\n"
                  "dump @D@/one.txt 1\n" % (d / "s.bin"))
    assert "FAIL" not in out and "(defaults)" not in out, out[-600:]
    lines = body(d2 / "one.txt")
    mod = [ln for ln in lines if ln.startswith(("modpat", "scenemod", "modlane", "modval"))]
    assert mod == ["modpat 2 256 1", "modpat 3 65 1", "modlane 1 2 oct step", "modval 1 2 oct 1 4 2 2"], mod
    print("  ok    patterns_clamp: a MOD lane with a stray bit, on the master's NMS, on NTP (%d), on the master's type, "
          "pump source or accent, on COND, THROW or WEAVE dropped; a value past "
          "its knob's top clamped; a scene's MOD 9 none; MOD patterns of 0 bytes (256 steps) and 65 steps kept, "
          "their scale a sixteenth" % n)


def meter_case():
    """the time signature (landing 3), patterns_clamp and the dump: a meter byte past the table (rawmeter 9) saved is
    loaded as 4/4 (the dump holds no `song meter` line); 3/4 saved is loaded as 3/4 (`song meter 3/4`); the frozen
    dumps hold none"""
    _out, d = run("met1", "wait 300\nrawmeter 9\nprojsave 1\nwait 100\nstoresave @D@/s.bin\n")
    out, d2 = run("met1b", "storeload %s\nprojload 1\nwait 100\nexpect smeter 0\ndump @D@/one.txt 1\n" % (d / "s.bin"))
    assert "FAIL" not in out and "(defaults)" not in out, out[-600:]
    assert not [ln for ln in body(d2 / "one.txt") if ln.startswith("song meter")], "rawmeter 9 loaded as a meter"
    _out, d = run("met2", "wait 300\nmeter 3/4\nprojsave 1\nwait 100\nstoresave @D@/s.bin\n")
    out, d2 = run("met2b", "storeload %s\nprojload 1\nwait 100\nexpect smeter 1\ndump @D@/one.txt 1\n" % (d / "s.bin"))
    assert "FAIL" not in out and "(defaults)" not in out, out[-600:]
    assert "song meter 3/4" in body(d2 / "one.txt"), body(d2 / "one.txt")
    print("  ok    the time signature: a meter byte of 9 saved loads as 4/4 (no dump line); 3/4 saved loads as 3/4 "
          "(song meter 3/4)")


def nopat_case():
    """"-", no pattern (landing 4), patterns_clamp and the dump: scene 1's bytes as a store could hold them (rawscenepat):
    0xFF on T2 ("-") is kept, 0xFF on COND (T9: "-" is tracks 1..8 only) and 9 on T3 load as P1; the dump prints "-"
    for T2"""
    _out, d = run("np1", "wait 300\nrawscenepat 1 2 0xFF\nrawscenepat 1 9 0xFF\nrawscenepat 1 3 9\n"
                  "expect spat1.2 256\nexpect spat1.9 256\nexpect spat1.3 10\nprojsave 1\nwait 100\nstoresave @D@/s.bin\n")
    out, d2 = run("np1b", "storeload %s\nprojload 1\nwait 100\nexpect spat1.2 256\nexpect spat1.9 1\nexpect spat1.3 1\n"
                  "dump @D@/one.txt 1\n" % (d / "s.bin"))
    assert "FAIL" not in out and "(defaults)" not in out, out[-600:]
    sc = [ln for ln in body(d2 / "one.txt") if ln.startswith("scene 1 patterns")]
    assert len(sc) == 1 and " T2 - " in sc[0] and " T3 1 " in sc[0] and " conductor 1 " in sc[0], sc
    print("  ok    \"-\": 0xFF on T2 kept (the dump: T2 -); 0xFF on COND and 9 on T3 load as P1")


MENV_DEF = [("m1tgt", 0), ("m1a", 0), ("m1d", 64), ("m1s", 0), ("m1r", 64), ("m1amt", 64), ("m1loop", 0),
            ("m2tgt", 0), ("m2a", 0), ("m2d", 64), ("m2s", 0), ("m2r", 64), ("m2amt", 64), ("m2loop", 0)]   # synth.c ME_P's defaults


def lengthen_setg(obj):
    """the object with its SETG's stream one match a byte longer (the same bytes, one more out): neither stride's
    length, its CRCs fixed"""
    at, ln, _i = section_body(obj, SETG)
    body = bytearray(obj[at:at + ln])
    q, end = SETG_HEAD + 4, SETG_HEAD + 4 + struct.unpack_from("<I", body, SETG_HEAD)[0]
    while q < end:
        c = body[q]
        if c < 0x80:
            q += c + 2
        elif c != 0xFF:
            body[q] = c + 1
            break
        else:
            q += 3
    assert q < end, "no match to lengthen in the save's stream"
    return with_body(obj, SETG, bytes(body))


def paramno(name):
    """the host's own number for a parameter (its `paramno`: synth.h's TP_*, a kit key's dK.NAME)"""
    out, _d = run("pn", "wait 100\nparamno %s\n" % name)
    m = re.search(r"^pn %s (\d+)$" % re.escape(name), out, re.M)
    assert m, out[-300:]
    return int(m.group(1))


def menv_case():
    """the mod envelopes (landing 6b: TP_ME0 .. NTP, fourteen ids packed in SETG after the low cut):
      1. a round trip: m1tgt 10, m1amt 100 and m2tgt 1, m2loop 1 on T2, an envelope time on T3 -- back, byte for byte
      2. a project this build saved with the parent's track length (setglen TP_ME0, a host-only word beside pattlen)
         is an older project format: the defaults, no slot, and an edit and the autosave's wait leave its objects
         byte for byte as they were (the control: a slot this build saved is written)"""
    me0 = paramno("m1tgt")
    _out, d = run("me1", "wait 300\nparam 2 m1tgt 10\nparam 2 m1amt 100\nparam 2 m2tgt 1\nparam 2 m2loop 1\n"
                         "param 3 m1a 33\nparam 3 m2r 90\nprojsave 1\nwait 100\ndump @D@/before.txt all\n"
                         "storesave @D@/s.bin\n")
    out2, d2 = run("me1b", "storeload %s\npresetsreload\nprojload 1\nwait 300\nexpect projslot 0\n"
                           "expect par2.m1tgt 10\nexpect par2.m1amt 100\nexpect par2.m2tgt 1\nexpect par2.m2loop 1\n"
                           "expect par3.m1a 33\nexpect par3.m2r 90\nexpect par1.m1tgt 0\nexpect par1.m1d 64\n"
                           "dump @D@/after.txt all\n" % (d / "s.bin"))
    assert "FAIL" not in out2, out2[-600:]
    before, after = body(d / "before.txt"), body(d2 / "after.txt")
    assert any(ln.startswith("T2 m1tgt") for ln in after), "T2's m1tgt is not in the dump"
    assert before == after, "a value changed across the load: " + repr(set(before) ^ set(after))[:600]
    print("  ok    m1tgt 10, m1amt 100, m2tgt 1, m2loop 1 on T2 and an attack and a release on T3 save and load back "
          "(the dump's lines identical)")
    # 2. a project landing 6b's parent saved (setglen TP_ME0: TP_ME0 was the end of par[]) loads with
    # both envelopes off at menv_defaults, its own values kept, and saves at this stride
    _out, d3 = run("me2", "wait 300\nbpm 101\nparam 2 lowcut 40\nparam 3 cut 17\nparam 2 m1tgt 10\nsetglen %d\n"
                   "projsave 4\nwait 100\ndump @D@/old.txt 4\nstoresave @D@/s.bin\n" % me0)
    older = (d3 / "s.bin").read_bytes()
    defaults = "".join("expect par%d.%s %d\n" % (t, k, v) for t in range(1, 9) for k, v in MENV_DEF)
    out, d4 = run("me2b", "storeload @D@/in.bin\npresetsreload\nprojload 4\nwait 100\nexpect projslot 3\nexpect tempo10 1010\n"
                  "expect par2.lowcut 40\nexpect par2.m1tgt 0\n" + defaults +
                  "dump @D@/one.txt 4\nparam 2 m1tgt 10\nparam 2 m2loop 1\nprojsave 4\nwait 100\nstoresave @D@/after.bin\n", older)
    assert "FAIL" not in out, out[-800:]
    one = (d4 / "one.txt").read_text()
    assert "unreadable" not in one, one[:300]
    keep = lambda t: [ln for ln in t.splitlines() if ln.startswith("T") and " m1" not in ln and " m2" not in ln]
    assert keep(one) and keep(one) == keep((d3 / "old.txt").read_text()), "a value other than the envelopes moved across the load"
    _o, d5 = run("me2c", "storeload @D@/in.bin\npresetsreload\nprojload 4\nwait 100\nexpect projslot 3\n"
                         "expect par2.m1tgt 10\nexpect par2.m2loop 1\nexpect par2.lowcut 40\nexpect par3.cut 17\n",
                 (d4 / "after.bin").read_bytes())
    assert "FAIL" not in _o, _o[-600:]
    print("  ok    a project saved with the parent's track length (setglen %d) loads with its values and the envelopes off, "
          "and saves back at this stride" % me0)
    # 3. one stride longer than the parent's (a stream one byte longer in one match) is refused whole, never written over
    odd = list(store_objs(older))
    odd[OBJ_PROJ0 + 3 * PROJ_NOBJ] = lengthen_setg(odd[OBJ_PROJ0 + 3 * PROJ_NOBJ])
    oddbin = store_file(odd)
    edit = "storeload @D@/in.bin\npresetsreload\nprojload 4\nwait 100\nexpect projslot 8\ndump @D@/one.txt 4\n" \
           "bpm 140\nknob 2 cut 20\nwait 4500\nstoresave @D@/after.bin\n"
    out, d6 = run("me3", edit, oddbin)
    assert "FAIL" not in out, out[-600:]
    assert "an older project format" in (d6 / "one.txt").read_text()
    after = store_objs((d6 / "after.bin").read_bytes())
    for k in range(PROJ_NOBJ):
        assert after[OBJ_PROJ0 + 3 * PROJ_NOBJ + k] == odd[OBJ_PROJ0 + 3 * PROJ_NOBJ + k], \
            "a project of an unknown stride was written over (object %d)" % k
    print("  ok    a stride one match longer than the parent's is refused as an older project format: no slot, objects unchanged")


DFE_DEF = [("d%d.%s" % (k, w), v) for k in range(1, 12) for w, v in (("fattack", 0), ("fdecay", 127))]   # synth.c dfe_defaults


def dfe_case():
    """the drum filter envelope (TP_DFE0 .. NTP, 22 ids a track packed in SETG after the mod envelopes):
      1. a round trip: d3.fattack 30, d3.fdecay 60 and d9.fdecay 5 on T1's kit, m1tgt 10 on T2 -- back, the dump's
         lines identical
      2. a project the parent saved (setglen TP_DFE0: the mod envelopes are the end of par[]) loads into its slot with
         every drum at attack 0 and decay 127 ("as amp"), its mod envelope (m1tgt 10 on T2) and every other value kept,
         and saves back at this stride
      3. a stride one match longer than the parent's is refused: no slot, its objects unchanged
      4. a stride 22 ids longer than this build's (setglen NTP + 22, a later build's), its stream cut where this build's
         tracks end so a token ends there, is refused: the stream is not used up. No slot, its objects unchanged"""
    me0, dfe0 = paramno("m1tgt"), paramno("d1.fattack")
    assert dfe0 == me0 + 14, (me0, dfe0)
    _out, d = run("dfe1", "wait 300\nparam 1 d3.fattack 30\nparam 1 d3.fdecay 60\nparam 1 d9.fdecay 5\nparam 2 m1tgt 10\n"
                          "projsave 1\nwait 100\ndump @D@/before.txt all\nstoresave @D@/s.bin\n")
    out2, d2 = run("dfe1b", "storeload %s\npresetsreload\nprojload 1\nwait 300\nexpect projslot 0\n"
                            "expect par1.d3.fattack 30\nexpect par1.d3.fdecay 60\nexpect par1.d9.fdecay 5\n"
                            "expect par1.d9.fattack 0\nexpect par1.d1.fdecay 127\nexpect par2.m1tgt 10\n"
                            "dump @D@/after.txt all\n" % (d / "s.bin"))
    assert "FAIL" not in out2, out2[-600:]
    before, after = body(d / "before.txt"), body(d2 / "after.txt")
    assert any(ln.startswith("T1 d3.fattack") for ln in after), "T1's d3.fattack is not in the dump"
    assert before == after, "a value changed across the load: " + repr(set(before) ^ set(after))[:600]
    print("  ok    d3.fattack 30, d3.fdecay 60, d9.fdecay 5 on T1's kit and m1tgt 10 on T2 save and load back "
          "(the dump's lines identical)")
    # 2. the parent's stride (setglen TP_DFE0): the drums' envelopes at dfe_defaults, the mod envelopes as saved
    _out, d3 = run("dfe2", "wait 300\nbpm 101\nparam 1 d1.decay 40\nparam 2 m1tgt 10\nsetglen %d\n"
                   "projsave 4\nwait 100\ndump @D@/old.txt 4\nstoresave @D@/s.bin\n" % dfe0)
    older = (d3 / "s.bin").read_bytes()
    defaults = "".join("expect par1.%s %d\n" % kv for kv in DFE_DEF)
    out, d4 = run("dfe2b", "storeload @D@/in.bin\npresetsreload\nprojload 4\nwait 100\nexpect projslot 3\n"
                  "expect tempo10 1010\nexpect par1.d1.decay 40\nexpect par2.m1tgt 10\n" + defaults +
                  "dump @D@/one.txt 4\nparam 1 d3.fattack 30\nparam 1 d3.fdecay 60\nprojsave 4\nwait 100\n"
                  "storesave @D@/after.bin\n", older)
    assert "FAIL" not in out, out[-800:]
    one = (d4 / "one.txt").read_text()
    assert "unreadable" not in one, one[:300]
    keep = lambda t: [ln for ln in t.splitlines() if ln.startswith("T") and ".fattack" not in ln and ".fdecay" not in ln]
    assert keep(one) and keep(one) == keep((d3 / "old.txt").read_text()), "a value other than the drums' envelopes moved across the load"
    _o, d5 = run("dfe2c", "storeload @D@/in.bin\npresetsreload\nprojload 4\nwait 100\nexpect projslot 3\n"
                          "expect par1.d3.fattack 30\nexpect par1.d3.fdecay 60\nexpect par1.d1.decay 40\nexpect par2.m1tgt 10\n",
                 (d4 / "after.bin").read_bytes())
    assert "FAIL" not in _o, _o[-600:]
    print("  ok    a project saved with the parent's track length (setglen %d) loads with every drum's filter envelope "
          "as its amp envelope, m1tgt and its other values kept, and saves back at this stride" % dfe0)
    # 3. one stride longer than the parent's (a stream one byte longer in one match) is refused whole, never written over
    odd = list(store_objs(older))
    odd[OBJ_PROJ0 + 3 * PROJ_NOBJ] = lengthen_setg(odd[OBJ_PROJ0 + 3 * PROJ_NOBJ])
    edit = "storeload @D@/in.bin\npresetsreload\nprojload 4\nwait 100\nexpect projslot 8\ndump @D@/one.txt 4\n" \
           "bpm 140\nknob 2 cut 20\nwait 4500\nstoresave @D@/after.bin\n"
    out, d6 = run("dfe3", edit, store_file(odd))
    assert "FAIL" not in out, out[-600:]
    assert "an older project format" in (d6 / "one.txt").read_text()
    after = store_objs((d6 / "after.bin").read_bytes())
    for k in range(PROJ_NOBJ):
        assert after[OBJ_PROJ0 + 3 * PROJ_NOBJ + k] == odd[OBJ_PROJ0 + 3 * PROJ_NOBJ + k], \
            "a project of an unknown stride was written over (object %d)" % k
    print("  ok    a stride one match longer than the parent's (TP_DFE0) is refused as an older project format: no slot, "
          "objects unchanged")
    # 4. a later build's stride: this build's length is a prefix of its stream, ending on a token
    n = ntp()
    assert n == dfe0 + 22 + 6, (n, dfe0)                # (then Insert 1's six: s1_case)
    _out, d7 = run("dfe4", "wait 300\nparam 1 d1.decay 40\nsetglen %d\nprojsave 4\nwait 100\nstoresave @D@/s.bin\n" % (n + 22))
    later = store_objs((d7 / "s.bin").read_bytes())
    out, d8 = run("dfe4b", edit, store_file(later))
    assert "FAIL" not in out, out[-600:]
    assert "an older project format" in (d8 / "one.txt").read_text(), (d8 / "one.txt").read_text()[:300]
    after = store_objs((d8 / "after.bin").read_bytes())
    for k in range(PROJ_NOBJ):
        assert after[OBJ_PROJ0 + 3 * PROJ_NOBJ + k] == later[OBJ_PROJ0 + 3 * PROJ_NOBJ + k], \
            "a project of a longer stride was written over (object %d)" % k
    print("  ok    a stride 22 ids longer than this build's (setglen %d), its stream ending on a token there, is refused: "
          "no slot, objects unchanged" % (n + 22))


def s1_case():
    """Insert 1's six (TP_S1MODE .. NTP, landing 3 of 90, appended after the drums' filter envelopes):
      1. a round trip: Insert 1 a delay on T2 (ctype 11, s1k3 90, s1x3 40) saves and loads back
      2. a project the parent saved (setglen TP_S1MODE: the drums' filter envelopes are the end of par[]) loads with
         the six at 0, the drums' envelopes as saved (not laid at their defaults again) and every other value kept"""
    s10, dfe0 = paramno("s1mode"), paramno("d1.fattack")
    assert s10 == dfe0 + 22, (s10, dfe0)
    _out, d = run("s1a", "wait 300\nparam 2 ctype 11\nparam 2 cmix 100\nparam 2 s1k3 90\nparam 2 s1x3 40\n"
                         "projsave 2\nwait 100\nstoresave @D@/s.bin\n")
    out, _d2 = run("s1b", "storeload %s\npresetsreload\nprojload 2\nwait 300\nexpect projslot 1\n"
                          "expect par2.ctype 11\nexpect par2.s1k3 90\nexpect par2.s1x3 40\n" % (d / "s.bin"))
    assert "FAIL" not in out, out[-600:]
    print("  ok    Insert 1 a delay with its third knob and an extra saves and loads back")
    _out, d3 = run("s1c", "wait 300\nparam 1 d3.fattack 30\nparam 1 d3.fdecay 60\nparam 2 m1tgt 10\nsetglen %d\n"
                   "projsave 4\nwait 100\nstoresave @D@/s.bin\n" % s10)
    out, _d4 = run("s1d", "storeload @D@/in.bin\npresetsreload\nprojload 4\nwait 100\nexpect projslot 3\n"
                   "expect par1.d3.fattack 30\nexpect par1.d3.fdecay 60\nexpect par2.m1tgt 10\n"
                   "expect par2.s1mode 0\nexpect par2.s1k3 0\nexpect par2.s1x4 0\n", (d3 / "s.bin").read_bytes())
    assert "FAIL" not in out, out[-800:]
    print("  ok    a project saved with the parent's track length (setglen %d) loads with Insert 1's six at 0 and the "
          "drums' filter envelopes as saved" % s10)


def main():
    save = "--save" in sys.argv[1:]
    loads_case(save)
    round_trip_case()
    converted = convert_case()
    version_key_case(converted)
    engine_order_case()
    song_ends_case()
    octup_case()
    convert_round_trip()
    half_read_case()
    trailing_case()
    backup_version_case()
    missing_section_case()
    newer_case()
    newer_slot_case()
    restore_case()
    mixer_case()
    lowcut_case()
    menv_case()
    dfe_case()
    s1_case()
    mstx_case()
    raw = raw_len()
    mod_round_trip_case()
    mod_picked_case()
    p64_case()
    clamp_case()
    mod_unknown_case(raw)
    mod_unknown_dispute_case(raw)
    mod_torn_case()
    mod_clamp_case()
    meter_case()
    nopat_case()
    shutil.rmtree(TMP, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
