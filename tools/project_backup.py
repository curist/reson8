#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""One project of a backup by itself: saved to a file, or restored to the slot you choose, everything else on the FM-1
as it is (after LOOM 23536289 and fm1-base 0dfb143, whose web page does it; the page is base/web/backup with
app/web/backup/parts.js, and its files are these).

  python3 tools/project_backup.py list FILE
  uv run --with mido --with python-rtmidi python tools/project_backup.py save FILE --project 3 --port 'RESON-8 FM-1'
  python3 tools/project_backup.py save FILE --project 3 --from BACKUP                 (out of a backup already held)
  uv run --with mido --with python-rtmidi python tools/project_backup.py restore FILE --to 5 --port 'RESON-8 FM-1' \\
      [--project 3] [--yes] [--ask]

FILE to restore from is a project's own file or a whole backup, of any version the firmware restores: --project says
which of its projects (a file with one needs none). Its parts go to the FM-1 as they are, so an older project converts
when the FM-1 opens it, as one from a whole backup does. The project in slot --to is replaced; when that slot is the
open one, the FM-1 opens what was restored.

A restore sends a whole backup image of this tree's version (app/app.h APP_BACKUP_VERSION) with every other part marked
as left out (fm1_backup.py only), so it is checked, asked for and committed as any restore is: the FM-1 backed up first
(build/backups/<time>/, the way back), its proof sent, no question on the FM-1 unless it holds edits not saved yet or
--ask is given. A firmware from before parts could be left out refuses it, and nothing changes."""
import argparse
import json
import re
import struct
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "base/tools"))
sys.path.insert(0, str(ROOT / "tools"))
import fm1_backup as B  # noqa: E402
import fm1_install as I  # noqa: E402
from device import CT_MAGIC_PROJ, NPROJ, OBJ_PRESETS, OBJ_PROJ0, OBJ_UP0, PROJ_NOBJ, ct_version  # noqa: E402

MAGIC, TAG = b"R8BK", "LPRJ"                       # (app/app.h APP_BACKUP_MAGIC; a one-project file's section)
IDS = [OBJ_PRESETS, *range(OBJ_PROJ0, OBJ_UP0 + 2)]   # (APP_BACKUP_OBJS)
SETG, CT_HEAD, CT_ENT = 0x47544553, 20, 16         # (app/container.h)
NAME_LEN, TEMPO_AT, SCENES_AT = 12, 12, 32         # (SETG's head: settings_t past its first 8 bytes, project.c)


def backup_version():
    return int(re.search(r"^#define APP_BACKUP_VERSION (\d+)u", (ROOT / "app/app.h").read_text(), re.M)[1])


def objects(slot):
    """slot 1..8's objects"""
    return range(OBJ_PROJ0 + (slot - 1) * PROJ_NOBJ, OBJ_PROJ0 + slot * PROJ_NOBJ)


def describe(data):
    """a project's first object (a container of any version) -> (what it is, its container's version), or None: empty"""
    if not data or data[:4] != CT_MAGIC_PROJ or len(data) < CT_HEAD:
        return None
    ver, count = struct.unpack_from("<HH", data, 4)
    for i in range(count):
        if CT_HEAD + CT_ENT * count > len(data):
            break
        tag, off = struct.unpack_from("<II", data, CT_HEAD + CT_ENT * i)
        g = data[CT_HEAD + CT_ENT * count + off:]
        if tag == SETG and len(g) > SCENES_AT:
            name = g[:NAME_LEN].split(b"\0")[0].decode("utf-8", "replace")
            bpm, scenes = struct.unpack_from("<H", g, TEMPO_AT)[0] / 10, g[SCENES_AT]
            return ", ".join(([name] if name and name != "NEW" else []) + [f"{bpm:g} BPM"] +
                             ([f"{scenes} scene{'' if scenes == 1 else 's'}"] if scenes else [])), ver
    return "saved by another version", ver


def read(path):
    """a backup file -> (its image, {slot: (what it is, container version)}); a slot left out or empty is not there"""
    image, _sections = B.split(Path(path).read_bytes())
    _flags, objs = B.parse(image)
    if B.magic_of(image) != MAGIC:
        raise B.BackupError(f"{path}: not a RESON-8 backup (its magic {B.magic_of(image)!r})")
    have, out = dict(objs), {}
    for s in range(1, NPROJ + 1):
        if all(have.get(o) is not None for o in objects(s)) and (d := describe(have[objects(s)[0]])):
            out[s] = d
    return image, out


def pick(path, found, project):
    """the project to take: --project, or a file's only one"""
    if project is None:
        if len(found) != 1:
            raise B.BackupError(f"{path} holds {len(found)} projects: say which with --project")
        return next(iter(found))
    if project not in found:
        raise B.BackupError(f"{path}: project {project} is empty or not in it")
    return project


def one(image, src, dst):
    """project src of a backup, for slot dst, everything else left out"""
    return B.only(image, IDS, dict(zip(objects(dst), objects(src))), backup_version())


def save(args, out, backend=None):
    if args.source:
        image, found = read(args.source)
    else:
        with tempfile.TemporaryDirectory() as d:
            whole = str(Path(d) / "whole.bin")
            rc = B.backup(backend or I.MidoBackend(), whole, args.port, out, magic=MAGIC)
            if rc:
                return rc
            image, found = read(whole)
    k = pick(args.source or "the FM-1", found, args.project)
    data = B.join(one(image, k, k), [(TAG, json.dumps({"from": k}, separators=(",", ":")).encode())])
    Path(args.file).write_bytes(data)
    print(f"done: {args.file}: project {k} ({found[k][0]}), {len(data)} bytes", file=out)
    return 0


def restore(args, out, backend=None):
    image, found = read(args.file)
    k = pick(args.file, found, args.project)
    said, ver = found[k]
    print(f"project {k} of {args.file} ({said}) to slot {args.to}, the rest left as it is", file=out)
    if ver > ct_version():
        print(f"WARNING: a newer build saved it (container version {ver}; this tree reads {ct_version()}): a firmware "
              "of this tree will not open it", file=out)
    with tempfile.TemporaryDirectory() as d:
        path = Path(d) / f"project-{k}-to-{args.to}.bin"
        path.write_bytes(one(image, k, args.to))
        return B.restore(backend or I.MidoBackend(), str(path), args.port, args.yes, out=out, ask_fm1=args.ask)


def main(argv=None, backend=None, out=sys.stdout):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("command", choices=["list", "save", "restore"])
    ap.add_argument("file")
    slot = dict(type=int, choices=range(1, NPROJ + 1), metavar=f"1..{NPROJ}")
    ap.add_argument("--project", **slot, help="the project to take")
    ap.add_argument("--to", **slot, help="restore: the slot it goes to")
    ap.add_argument("--from", dest="source", metavar="BACKUP", help="save: out of this backup, not the FM-1")
    ap.add_argument("--port", help="the FM-1's MIDI port")
    ap.add_argument("--yes", action="store_true", help="restore: do not ask here")
    ap.add_argument("--ask", action="store_true", help="restore: no backup first and no proof, so the FM-1 asks")
    args = ap.parse_args(argv)
    if args.command == "save" and (args.project is None or bool(args.source) == bool(args.port)):
        ap.error("save needs --project, and --port or --from")
    if args.command == "restore" and (args.to is None or not args.port):
        ap.error("restore needs --to and --port")
    try:
        if args.command == "list":
            _image, found = read(args.file)
            for s in range(1, NPROJ + 1):
                print(f"project {s}: " + (f"{found[s][0]} (container version {found[s][1]})" if s in found
                                          else "empty or not in it"), file=out)
            return 0
        return (save if args.command == "save" else restore)(args, out, backend)
    except (OSError, B.BackupError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 2
    except ImportError:
        print("error: needs mido and python-rtmidi (uv run --with mido --with python-rtmidi python ...)", file=sys.stderr)
        return 2
    except I.InstallError as e:
        print(f"error: {e}", file=sys.stderr)
        return B.EXIT.get(e.code, 1)


if __name__ == "__main__":
    sys.exit(main())
