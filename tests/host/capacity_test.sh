#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# A project whose packed tracks do not fit the SETG section (format v1): SAVE says MEMORY FULL, and the store is
# exactly as it was -- a capacity refusal writes nothing (app/project.c project_write, app/ui/saves.c save_project). The hook
# (host.c paramfill) fills the tracks' saved parameters, because a real project reaches the ceiling only there.
#
# Then the room a save keeps for the sections it does not know. A kept section is admitted only while SETG's head and
# CT_SLOT's body still fit behind it (project.c SETG_RESERVE); a section too large for that is dropped from the save,
# not turned into MEMORY FULL -- the alternative is a project that cannot be saved because a section this build does
# not even read is in the way. An unknown inline section of 3,700 B is injected into the open project's object: it is
# past the reserve (3,840 - 134 - the frame) and would take the object past its 3,840 B, so a save must drop it, keep
# the project whole and write CT_SLOT. With the reserve short by CT_SLOT's 80 B the section is admitted and the save
# refuses (MEMORY FULL), which is what this phase is here to catch.
set -eu
cd "$(dirname "$0")/../.."
H=build/app/host/reson8_host
PY="${PYTHON:-python3}"
D=build/app/tests/capacity
rm -rf "$D"
mkdir -p "$D"
printf 'wait 300\nlisten\ntap SEQ\nbpm 100\nwait 50\ntap SAVE\nwait 100\nexpect dirty 0\nstoresave %s/a.bin\nparamfill 1\nwait 50\ntap SAVE\nwait 100\nsaid MEMORY FULL\nstoresave %s/b.bin\n' "$D" "$D" > "$D/c.xy"
"$H" "$D/c.xy" "$D" > "$D/out.txt" 2>&1 || { tail -20 "$D/out.txt"; exit 1; }
cmp "$D/a.bin" "$D/b.bin" || { echo "capacity: the refused save wrote to the store"; exit 1; }
echo "  ok    capacity: MEMORY FULL, and no object written"

# ---- the ceiling with a section this build does not know: the object lands exactly on PLAT_STORE_MAX, CT_SLOT and the
# section both whole. This is the accounting SETG_RESERVE is for -- a save writes SETG's head and its length word,
# CT_SLOT's body and the tracks, and a kept section is admitted only while the first three still fit behind it.
# Measured first: a project loaded and saved again re-packs (settings_valid clamps what a load brings), so the ceiling
# is sized from the object this build writes for *this* project, not from the file it came in.
printf 'wait 300\nstoreload %s/a.bin\nprojload 1\nwait 100\nbpm 140\ntap SAVE\nwait 100\nexpect dirty 0\nstoresave %s/p.bin\n' \
    "$D" "$D" > "$D/m.xy"
"$H" "$D/m.xy" "$D" > "$D/mout.txt" 2>&1 || { tail -20 "$D/mout.txt"; exit 1; }
"$PY" - "$D/p.bin" "$D/in.bin" <<'PY'
import struct, sys, zlib
from pathlib import Path

CT_HEAD, CT_ENT, ARENA, MAGIC_PROJ, STORE_MAX = 20, 16, 0x80000000, 0x384E5352, 3840
SETG, PATT, SLOT, UNKNOWN = 0x47544553, 0x54544150, 0x534C4F54, 0x5A5A5A5A

data = Path(sys.argv[1]).read_bytes()
objs, pos = [], 0
while pos < len(data):
    n = struct.unpack_from("<i", data, pos)[0]
    pos += 4
    objs.append(data[pos:pos + max(n, 0)])
    pos += max(n, 0)


def parse(obj):
    magic, version, count = struct.unpack_from("<IHH", obj, 0)
    assert magic == MAGIC_PROJ, hex(magic)
    arena_len, arena_crc, hdr = struct.unpack_from("<III", obj, 8)
    table = obj[CT_HEAD:CT_HEAD + CT_ENT * count]
    assert hdr == zlib.crc32(obj[:16] + table) & 0xFFFFFFFF, "hdr_crc"
    return count, arena_len, arena_crc, [struct.unpack_from("<IIII", table, CT_ENT * i) for i in range(count)]


k = next(i for i, o in enumerate(objs) if o[:4] == struct.pack("<I", MAGIC_PROJ))
obj = objs[k]
count, arena_len, arena_crc, ents = parse(obj)
tags = [e[0] & ~ARENA for e in ents]
assert SETG in tags and SLOT in tags and PATT in tags and UNKNOWN not in tags, [hex(t) for t in tags]
S = STORE_MAX - len(obj) - CT_ENT          # (the object is exactly the ceiling once this section is in it)
assert S > 1000, (S, len(obj))
body_at = CT_HEAD + CT_ENT * count
inline_end = max([off + ln for tag, off, ln, _c in ents if not tag & ARENA] + [0])
body = bytes((i * 7 + 3) & 0xFF for i in range(S))
table = b"".join(struct.pack("<IIII", *e) for e in ents) + struct.pack("<IIII", UNKNOWN, inline_end, S,
                                                                       zlib.crc32(body) & 0xFFFFFFFF)
head = bytearray(obj[:20])
struct.pack_into("<H", head, 6, count + 1)
struct.pack_into("<II", head, 8, arena_len, arena_crc)
struct.pack_into("<I", head, 16, zlib.crc32(bytes(head[:16]) + table) & 0xFFFFFFFF)
objs[k] = bytes(head) + table + obj[body_at:] + body
assert len(objs[k]) == STORE_MAX, len(objs[k])
Path(sys.argv[2]).write_bytes(b"".join(struct.pack("<i", len(o)) + o for o in objs))
print("  injected %d B of an unknown section: the project's object is exactly %d B" % (S, STORE_MAX))
PY

printf 'wait 300\nstoreload %s/in.bin\nprojload 1\nwait 100\nbpm 141\ntap SAVE\nwait 100\nexpect dirty 0\nstoresave %s/c.bin\n' \
    "$D" "$D" > "$D/k.xy"
"$H" "$D/k.xy" "$D" > "$D/kout.txt" 2>&1 || { tail -20 "$D/kout.txt"; exit 1; }
"$PY" - "$D/c.bin" "$D/in.bin" <<'PY'
import struct, sys, zlib
from pathlib import Path

CT_HEAD, CT_ENT, ARENA, MAGIC_PROJ, STORE_MAX = 20, 16, 0x80000000, 0x384E5352, 3840
SLOT, UNKNOWN = 0x534C4F54, 0x5A5A5A5A


def objects(path):
    data = Path(path).read_bytes()
    out, pos = [], 0
    while pos < len(data):
        n = struct.unpack_from("<i", data, pos)[0]
        pos += 4
        out.append(data[pos:pos + max(n, 0)])
        pos += max(n, 0)
    return out


objs, nobjs = objects(sys.argv[1]), objects(sys.argv[2])
k = next(i for i, o in enumerate(objs) if o[:4] == struct.pack("<I", MAGIC_PROJ))
obj = objs[k]
assert obj != nobjs[k], "the store is the one that was loaded: SAVE wrote nothing"
magic, version, count = struct.unpack_from("<IHH", obj, 0)
table = obj[CT_HEAD:CT_HEAD + CT_ENT * count]
assert struct.unpack_from("<I", obj, 16)[0] == zlib.crc32(obj[:16] + table) & 0xFFFFFFFF, "hdr_crc"
tags = [struct.unpack_from("<I", table, CT_ENT * i)[0] & ~ARENA for i in range(count)]
assert UNKNOWN in tags, "the kept section was dropped although the object is exactly its ceiling"
assert SLOT in tags, "the save lost CT_SLOT: " + ", ".join(hex(t) for t in tags)
i = tags.index(UNKNOWN)
off, ln, crc = struct.unpack_from("<III", table, CT_ENT * i + 4)
body_at = CT_HEAD + CT_ENT * count
body = obj[body_at + off:body_at + off + ln]
assert zlib.crc32(body) & 0xFFFFFFFF == crc, "the kept section's bytes changed"
assert body == bytes((j * 7 + 3) & 0xFF for j in range(ln)), "the kept section's bytes are not the ones injected"
assert len(obj) <= STORE_MAX, "the saved object is %d B (PLAT_STORE_MAX 3,840)" % len(obj)
print("  ok    capacity: an object at the ceiling keeps CT_SLOT and the %d B section whole and stays %d B" %
      (ln, len(obj)))
PY
