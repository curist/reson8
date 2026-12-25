#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# RESON-8's storage identity. A save from LOOM -- a project with the "LOM8" magic (settings AND its pattern stream),
# a presets object with format word 11 (user presets AND kits), a backup with "LM8B" -- reads as absent, not as
# something half-imported under defaults. The constants are app/app.h's PROJ_MAGIC/PROJ_FORMAT/APP_BACKUP_MAGIC (and
# app/container.h's CT_VERSION and magics, which the containers carry). From the repository, after `./build.sh --host`:
#   sh tests/host/identity_test.sh
set -eu
cd "$(dirname "$0")/../.."
H=build/app/host/reson8_host
PY="${PYTHON:-python3}"
CC="${CC:-cc}"
D=build/app/tests/identity
rm -rf "$D"
mkdir -p "$D"
[ -x "$H" ] || { echo "identity: no $H (./build.sh --host)"; exit 1; }
fail() { echo "identity: FAIL: $*"; exit 1; }

# ---- 1. the constants this build stamps, and no LOOM value left where it would be stamped again
"$PY" - <<'PY' || exit 1
import re, sys
from pathlib import Path

def define(text, name):
    m = re.search(r"#\s*define\s+%s\s+(0[xX][0-9A-Fa-f]+|\d+)[uU]?" % name, text)
    return int(m.group(1), 0) if m else None

app = Path("app/app.h").read_text()
proj = Path("app/project.c").read_text()
want = {"PROJ_MAGIC": 0x384E5352, "PROJ_FORMAT": 1, "APP_BACKUP_MAGIC": 0x4B423852}
got = {k: define(app, k) for k in want}
bad = [k for k in want if got[k] != want[k]]
if bad:
    print("identity: FAIL: " + ", ".join("%s is %s, not %s" % (k, got[k] if got[k] is None else hex(got[k]), hex(want[k]))
                                         for k in bad))
    sys.exit(1)
PY
if grep -rn "0x384D4F4C\|0x42384D4C" app tools base/tools --include='*.c' --include='*.h' --include='*.py'; then
    fail "a LOOM magic is still stamped above"
fi
# ours first, the running LOOM unit's second (a first install backs up before it installs, and a LOOM unit
# answers only "LM8B"); the demo has no such fallback and must not name a LOOM backup
grep -q "for magic in ('R8BK', 'LM8B')" tools/device.py || fail "tools/device.py: the backup magics are not (R8BK, LM8B)"
if grep -n "LM8B" tools/demos/device_load.py; then fail "a demo still asks a RESON-8 unit for a LOOM backup"; fi
echo "  ok    identity: the constants, and no LOOM stamp left"

# ---- 2. the control: a project with patterns of its own, a user preset, a user kit, and a slot that opens
printf 'wait 300\nusersave 1 1\ntap EDIT\ntap SEL\nrow SAVE KIT\ntap SEL\nwait 40\nstep 2 1 1 60 100\nnotes 2 1 1 16 100 48 52\nprojsave 1 legacy\nstoresave %s/store.bin\npresetsreload\ndump %s/c.txt all\n' \
    "$D" "$D" > "$D/control.xy"
"$H" "$D/control.xy" "$D" > "$D/control.out" 2>&1 || { tail -5 "$D/control.out"; fail "the control run failed"; }
[ -s "$D/store.bin" ] || fail "the control wrote no store"
grep -q '^user U1 "' "$D/c.txt" || fail "the control's user preset is not in the dump"
grep -q '^slot 1 (open)$' "$D/c.txt" || fail "the control's slot 1 is not the open project"
grep -q '^projsave: slot 1 "legacy"' "$D/control.out" || fail "the control's project was not saved"
grep -qx 'format 3' "$D/c.txt" || fail "the control's dump does not say format 3 (the container's version)"
grep -q '^presetsreload: 1$' "$D/control.out" || fail "the control's presets do not reload"
echo "  ok    identity: the control (a project with notes, a user preset, slot 1 open)"

# ---- 3. LOOM's project: settings AND its pattern stream read as absent
"$PY" - "$D/store.bin" "$D/store_lom8.bin" <<'PY' || exit 1
import re, struct, sys
from pathlib import Path
app = Path("app/app.h").read_text()
enum = re.search(r"enum\s*\{([^}]*)\}", app).group(1)
objs = [n.strip() for n in enum.replace("\n", " ").split(",") if n.strip()]
idx = next(i for i, n in enumerate(objs) if n.startswith("OBJ_PROJ0"))   # (OBJ_PROJ0 = the first project slot)
data = bytearray(Path(sys.argv[1]).read_bytes())
off, k = 0, 0
while off < len(data):
    n = struct.unpack_from("<i", data, off)[0]
    if k == idx:
        if n < 8:
            sys.exit("identity: the control's slot 1 object is %d B: nothing to patch" % n)
        struct.pack_into("<I", data, off + 4, 0x384D4F4C)                # LOOM's magic, this build's layout
        break
    off += 4 + max(n, 0)
    k += 1
else:
    sys.exit("identity: the control's store has no object %d" % idx)
Path(sys.argv[2]).write_bytes(data)
PY
printf 'wait 300\nstoreload %s/store_lom8.bin\nprojload 1\nprojsave 3 probe\ndump %s/lom8.txt 3\n' "$D" "$D" > "$D/legacy.xy"
"$H" "$D/legacy.xy" "$D" > "$D/legacy.out" 2>&1 || { tail -5 "$D/legacy.out"; fail "the LOOM-project run failed"; }
grep -q 'projload: slot 1 "NEW"' "$D/legacy.out" || fail "a LOOM project loaded instead of the defaults"
if grep -q legacy "$D/legacy.out"; then fail "a LOOM project's name survived"; fi
# the stream: re-saving the loaded project writes the live patterns, so LOOM's notes would appear here
if grep -q '^T2 P1 S1 notes' "$D/lom8.txt"; then fail "a LOOM project's pattern stream loaded"; fi
echo "  ok    identity: LOOM's project settings and patterns are absent"

# ---- 4. LOOM's presets objects (a format word, 11, where the magic is): the user presets and kits read as absent
"$PY" - "$D/store.bin" "$D/store_p11.bin" 11 <<'PY' || exit 1
import re, struct, sys
from pathlib import Path
app = Path("app/app.h").read_text()
enum = re.search(r"enum\s*\{([^}]*)\}", app).group(1)
objs = [n.strip() for n in enum.replace("\n", " ").split(",") if n.strip()]
want, fmt = Path(sys.argv[2]), int(sys.argv[3])
data = bytearray(Path(sys.argv[1]).read_bytes())
define = lambda name: int(re.search(r"^#define %s (\d+)" % name, app, re.M).group(1))
up0 = objs.index("OBJ_PROJ0") + define("NPROJ") * define("PROJ_NOBJ")   # (OBJ_UP0's id: the enum names its value)
for name, idx in (("OBJ_PRESETS", objs.index("OBJ_PRESETS")), ("OBJ_UP0", up0)):   # (the kits' object, and U1's)
    off, k = 0, 0
    while off < len(data):
        n = struct.unpack_from("<i", data, off)[0]
        if k == idx:
            if n < 8:
                sys.exit("identity: the control's %s is %d B" % (name, n))
            struct.pack_into("<I", data, off + 4, fmt)
            break
        off += 4 + max(n, 0)
        k += 1
    else:
        sys.exit("identity: the control's store has no object %d" % idx)
want.write_bytes(data)
PY
printf 'wait 300\nstoreload %s/store_p11.bin\npresetsreload\ndump %s/p11.txt all\n' "$D" "$D" > "$D/p11.xy"
"$H" "$D/p11.xy" "$D" > "$D/p11.out" 2>&1 || { tail -5 "$D/p11.out"; fail "the format-11 presets run failed"; }
grep -q '^presetsreload: 0$' "$D/p11.out" || fail "a format-11 presets object loaded"
grep -q '^user U1 empty$' "$D/p11.txt" || fail "a format-11 presets object's user preset is in the dump"
grep -q '^kit K1 empty$' "$D/p11.txt" || fail "a format-11 presets object's user kit is in the dump"
echo "  ok    identity: LOOM's user presets and kits are absent"

# ---- 5. LOOM's kits: the KITS section is not carried across a format change, and a same-format one is kept. The
# container's frame and the KITS section's CRC are re-stamped after the marker, so the only difference between the two
# copies is the version: 11 (LOOM's presets format, which this build does not read) and 1 (this build's)
"$PY" - "$D/store.bin" "$D" <<'PY5' || exit 1
import re, struct, subprocess, sys, zlib
from pathlib import Path
D, app = Path(sys.argv[2]), Path("app/app.h")
src = D / "kitsz.c"
src.write_text('#include <stdio.h>\n#include "app.h"\nint main(void) { printf("%u %u\\n", (unsigned)NUSER_KITS, '
               '(unsigned)KIT_LEN); return 0; }\n')
exe = D / "kitsz"
import os
r = subprocess.run([os.environ.get("CC", "cc"), "-DPLAT_HOST", "-Iapp", "-Iapp/dsp", "-Iapp/seq",
                    "-Ibase/include", "-Ibuild/gen", "-o", str(exe), str(src)], capture_output=True, text=True)
if r.returncode:
    sys.exit("identity: the kit-size probe did not compile:\n" + r.stderr)
nuser_kits, kit_len = (int(x) for x in subprocess.run([str(exe)], capture_output=True, text=True).stdout.split())
text = app.read_text()
enum = re.search(r"enum\s*\{([^}]*)\}", text).group(1)
objs = [n.strip() for n in enum.replace("\n", " ").split(",") if n.strip()]
idx = next(i for i, n in enumerate(objs) if n.startswith("OBJ_PRESETS"))
CT_HEAD, CT_ENT, ARENA, KITS = 20, 16, 0x80000000, 0x5354494B
version = int(re.search(r"#\s*define\s+CT_VERSION\s+(\d+)u?", Path("app/container.h").read_text()).group(1))
data = bytearray(Path(sys.argv[1]).read_bytes())
off, k = 0, 0
while off < len(data):
    n = struct.unpack_from("<i", data, off)[0]
    if k == idx:
        if n < CT_HEAD:
            sys.exit("identity: the presets object is %d B" % n)
        start = off + 4
        magic, ver = struct.unpack_from("<IH", data, start)
        if magic != 0x52505352 or ver != version:
            sys.exit("identity: the presets object is not this build's container (magic %08x version %d)"
                     % (magic, ver))
        count = struct.unpack_from("<H", data, start + 6)[0]
        body_at = start + CT_HEAD + CT_ENT * count
        table = [struct.unpack_from("<IIII", data, start + CT_HEAD + CT_ENT * i) for i in range(count)]
        ki = next(i for i, e in enumerate(table) if e[0] & ~ARENA == KITS)
        _tag, koff, klen, _kcrc = table[ki]
        if klen != nuser_kits * kit_len:
            sys.exit("identity: the KITS section is %d B, the kits %d" % (klen, nuser_kits * kit_len))
        marker = bytes((0xA5,)) * klen                  # a marker no bookkeeping writes
        data[body_at + koff:body_at + koff + klen] = marker
        crc = zlib.crc32(marker) & 0xFFFFFFFF           # (the section stays valid: the CRC follows the marker)
        struct.pack_into("<I", data, start + CT_HEAD + CT_ENT * ki + 12, crc)
        struct.pack_into("<I", data, start + 16,
                         zlib.crc32(bytes(data[start:start + 16]) + bytes(data[start + CT_HEAD:body_at])) & 0xFFFFFFFF)
        for name, word in (("k11", 11), ("k21", version)):
            copy = bytearray(data)
            struct.pack_into("<H", copy, start + 4, word)
            (D / ("store_%s.bin" % name)).write_bytes(copy)
        break
    off += 4 + max(n, 0)
    k += 1
else:
    sys.exit("identity: the control's store has no object %d" % idx)
PY5
for k in k11 k21; do
    printf 'wait 300\nstoreload %s/store_%s.bin\ntap EDIT\ntap SEL\nrow SAVE KIT\nturn ALGO 1\ntap SEL\nwait 40\nstoresave %s/s2_%s.bin\n' \
        "$D" "$k" "$D" "$k" > "$D/$k.xy"
    "$H" "$D/$k.xy" "$D" > "$D/$k.out" 2>&1 || { tail -5 "$D/$k.out"; fail "the $k kits run failed"; }
done
"$PY" - "$D" <<'PYK' || exit 1
import re, struct, sys, zlib
from pathlib import Path
D = Path(sys.argv[1])
enum = re.search(r"enum\s*\{([^}]*)\}", Path("app/app.h").read_text()).group(1)
objs = [n.strip() for n in enum.replace("\n", " ").split(",") if n.strip()]
idx = next(i for i, n in enumerate(objs) if n.startswith("OBJ_PRESETS"))
nuser_kits, kit_len = (int(x) for x in __import__("subprocess").run([str(D / "kitsz")], capture_output=True,
                                                                   text=True).stdout.split())
CT_HEAD, CT_ENT, ARENA, KITS = 20, 16, 0x80000000, 0x5354494B


def presets(path):
    data, off, k = Path(path).read_bytes(), 0, 0
    while off < len(data):
        n = struct.unpack_from("<i", data, off)[0]
        if k == idx:
            return data[off + 4:off + 4 + max(n, 0)]
        off += 4 + max(n, 0)
        k += 1
    raise SystemExit("identity: %s has no presets object" % path)


def kit_body(obj):
    count = struct.unpack_from("<H", obj, 6)[0]
    body_at = CT_HEAD + CT_ENT * count
    for i in range(count):
        tag, off, ln, crc = struct.unpack_from("<IIII", obj, CT_HEAD + CT_ENT * i)
        if tag & ~ARENA == KITS:
            body = obj[body_at + off:body_at + off + ln]
            if zlib.crc32(body) & 0xFFFFFFFF != crc:
                raise SystemExit("identity: the KITS section does not match its CRC")
            return body
    raise SystemExit("identity: no KITS section")


for name, want_marker in (("k11", False), ("k21", True)):
    body = kit_body(presets(D / ("s2_%s.bin" % name)))[:kit_len]    # (K1: the save wrote K2)
    is_marker = body == bytes((0xA5,)) * len(body)
    print("       %s: kit section %d B, marker %s" % (name, len(body), is_marker))
    if want_marker and not is_marker:
        raise SystemExit("identity: FAIL: a same-format kit section was not kept")
    if not want_marker and is_marker:
        raise SystemExit("identity: FAIL: a LOOM-format kit section was carried across a save")
PYK
echo "  ok    identity: LOOM's kits are not adopted, this build's are kept"

# ---- 6. another firmware's project leaves no slot (format v1): its slot is not the open one, so a change is not
# autosaved over it (project.c project_load: proj_slot = NPROJ; ui/frame.c autosave skips when there is no slot)
printf 'wait 300\nstoreload %s/store_lom8.bin\nprojload 1\nexpect projslot >7\nbpm 111\nwait 3500\nstoresave %s/kept.bin\n' \
    "$D" "$D" > "$D/foreign.xy"
"$H" "$D/foreign.xy" "$D" > "$D/foreign.out" 2>&1 || { tail -5 "$D/foreign.out"; fail "the foreign slot's run failed"; }
"$PY" - "$D" <<'PYOBJ' || exit 1
import re, struct, sys
from pathlib import Path
D = Path(sys.argv[1])
enum = re.search(r"enum\s*\{([^}]*)\}", Path("app/app.h").read_text()).group(1)
objs = [n.strip() for n in enum.replace("\n", " ").split(",") if n.strip()]
idx = next(i for i, n in enumerate(objs) if n.startswith("OBJ_PROJ0"))

def payload(path):
    data, off, k = Path(path).read_bytes(), 0, 0
    while off < len(data):
        n = struct.unpack_from("<i", data, off)[0]
        if k == idx:
            return data[off + 4:off + 4 + max(n, 0)]
        off += 4 + max(n, 0)
        k += 1
    raise SystemExit("identity: %s has no object %d" % (path, idx))

before, after = payload(D / "store_lom8.bin"), payload(D / "kept.bin")
if before != after:
    raise SystemExit("identity: FAIL: a save wrote over another firmware's project (was %s, now %s)" %
                     (hex(struct.unpack_from("<I", before)[0]), hex(struct.unpack_from("<I", after)[0])))
PYOBJ
echo "  ok    identity: another firmware's project leaves no slot, and is not written over"
echo "identity: 6 checks, all ok"
