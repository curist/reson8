#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""(local fork, rated-320) a LOOM-8 backup as text: what the projects hold, in the screen's words, one fact a line in a
fixed order, so `diff` between two dumps says what changed (the learning workshop's baseline and checks;
docs/superpowers/specs/2026-11-05-loom-dump-design.md). The decoding is the firmware's own: the backup's parts go into
the desktop simulator's store and LOOM-8's project_load reads them (app/dump.c, the simulator's dump command).

  uv run python tools/loom_dump.py BACKUP [--slot N | --all] [--host PATH]

BACKUP: base/tools/fm1_backup.py backup FILE --magic LM8B, taken with LOOM-8 stopped and saved (a backup taken while
playing leaves out what is not saved yet; the first line says so). Default: the open project (the one power-on opens:
saved or loaded last); --slot N one slot; --all every slot, then the user presets and kits.

The simulator must be built from the commit the FM-1 runs (./build.sh --host): a backup of another layout is refused
(a newer project format, an engine numbering this build does not know), never decoded as if it were this one's.
--host: another simulator (default build/app/host/reson8_host); one older than the app's source is refused.

Exit codes: 0 done, 2 refused or not a LOOM-8 backup, 3 no simulator or a stale one.
"""
import argparse
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "base/tools"))
import fm1_backup as B  # noqa: E402

HOST = ROOT / "build/app/host/reson8_host"
# what the dump's words come from: the app, its generated tables' scripts (the factory presets, kits ...), the platform
SOURCES = ["app/*.c", "app/*.h", "app/ui/*.c", "app/pages/*.c", "app/fm1.toml", "app/seq/*", "app/dsp/*", "app/dsp/*/*",   # (the engines' own trees)
           "tools/*.py", "tools/presets/*.py", "base/host/*", "base/lib/*", "base/include/*", "base/device/*",
           "tests/host/*.h",                      # (instr_count.h: app/host.c includes it)
           "build/app/gen/*.h"]                   # (the tables the build generates: compiled into both)


def define(name):
    m = re.search(rf"^#define {name} (\S+?)u?\s", (ROOT / "app/app.h").read_text(), re.M)
    return int(m[1], 0)


def objects():
    """APP_BACKUP_OBJS (app.h): the presets object, every slot's, then the user presets' two (OBJ_UP0, OBJ_UP1); the
    store's OBJ_NOBJ has OBJ_PANEL before and OBJ_BLE after them"""
    up0 = 2 + define("NPROJ") * define("PROJ_NOBJ")
    ids = [1] + list(range(2, up0)) + [up0, up0 + 1]
    return ids, ids[-1] + 2


def backup_kind(image, ids):
    """what this build restores (base/device/backup.c): its own version and every older one down to
    APP_BACKUP_VERSION_MIN, an older image holding the list's first objects (version 3 lacks the user presets' two). A
    version outside that range keeps the reader's own refusal"""
    magic = struct.pack("<I", define("APP_BACKUP_MAGIC"))
    ver = define("APP_BACKUP_VERSION")
    if len(image) >= 8 and image[:4] == magic:
        old, n = struct.unpack_from("<HH", image, 4)
        if define("APP_BACKUP_VERSION_MIN") <= old < ver and 0 < n < len(ids):
            ver, ids = old, ids[:n]
    return B.Kind(magic=magic, version=ver, objs=ids, name="LOOM-8")


def store_file(objs, nobj):
    """[(obj, payload)] -> the simulator's storeload file: per object 0..nobj-1 an int32 length, then the bytes; an
    object the backup lacks or holds empty (a backup's length 0: absent) is -1, nothing saved"""
    have = {o: d for o, d in objs if d}
    out = bytearray()
    for o in range(nobj):
        d = have.get(o)
        out += struct.pack("<i", len(d) if d else -1) + (d or b"")
    return bytes(out)


def sources():
    return [p for g in SOURCES for p in ROOT.glob(g) if p.is_file() and p.name != "loom_dump.py"]


def stale(host, paths=None):
    """whether the simulator is older than any of `paths` (default: every source that goes into it)"""
    t = host.stat().st_mtime
    return any(p.stat().st_mtime > t for p in (sources() if paths is None else paths))


def fail(code, msg):
    print(f"loom_dump: {msg}", file=sys.stderr)
    return code


def main(argv=None):
    ap = argparse.ArgumentParser(description="a LOOM-8 backup as text")
    ap.add_argument("backup")
    g = ap.add_mutually_exclusive_group()
    g.add_argument("--slot", type=int, choices=range(1, define("NPROJ") + 1), metavar="N")
    g.add_argument("--all", action="store_true")
    ap.add_argument("--host", type=Path, default=HOST)
    a = ap.parse_args(argv)
    if not a.host.exists():
        return fail(3, f"no simulator at {a.host}: ./build.sh --host")
    if stale(a.host):
        return fail(3, f"{a.host} is older than the app's source: ./build.sh --host (from the commit the FM-1 runs)")
    ids, nobj = objects()
    try:
        image, _sections = B.split(Path(a.backup).read_bytes())
        flags, objs = B.parse(image, backup_kind(image, ids))
    except (OSError, B.BackupError) as e:
        return fail(2, str(e))
    which = "all" if a.all else str(a.slot) if a.slot else "open"
    with tempfile.TemporaryDirectory(prefix="loom_dump_", dir=ROOT / "build/app") as d:
        d = Path(d)
        (d / "store").write_bytes(store_file(objs, nobj))
        (d / "dump.xy").write_text(f"storeload {d / 'store'}\ndump {d / 'out.txt'} {which}\n")
        r = subprocess.run([str(a.host), str(d / "dump.xy"), str(d)], cwd=ROOT, capture_output=True, text=True)
        m = re.search(r"^dump: refused: (.*)$", r.stdout, re.M)
        if m:
            return fail(2, f"refused: {m[1]}: build the simulator from the commit the FM-1 runs")
        if r.returncode != 0 or not (d / "out.txt").exists():
            return fail(2, "the simulator could not read it:\n" + (r.stdout + r.stderr)[-600:])
        text = (d / "out.txt").read_text()
    if flags & 1:
        sys.stdout.write("taken while playing: unsaved changes left out\n")
    sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
