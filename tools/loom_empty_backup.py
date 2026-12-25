#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""(local fork, rated-320: RATED-320.md, the upstream sync) a LOOM-8 backup with nothing in it: restored, it empties the
user presets and all eight project slots (an empty object gives its sectors back to the pool, fm1-base's storage.c). Once,
after the install that takes a unit from the eight slots' old layout to the pool: that layout's saves are not this
firmware's, and left alone they would hold the pool's room. The sample bank and the resources are not touched.

  uv run python tools/loom_empty_backup.py OUT [VERSION]

VERSION (default: app/app.h's APP_BACKUP_VERSION) is for the tests: an image of the container's version 1 is a backup
taken before format v1, which the restore refuses at its head without erasing anything (tests/scenarios/backup_v1.xy).

  base/tools/fm1_backup.py restore OUT --magic LM8B
"""
import re
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def define(name):
    m = re.search(rf"^#define {name} (\S+?)u?\s", (ROOT / "app/app.h").read_text(), re.M)
    return int(m[1], 0)


def image(version=None):
    up0 = 2 + define("NPROJ") * define("PROJ_NOBJ")
    objs = [1] + list(range(2, up0)) + [up0, up0 + 1]   # OBJ_PRESETS, the projects', OBJ_UP0, OBJ_UP1 (APP_BACKUP_OBJS)
    head = struct.pack("<IHHI", define("APP_BACKUP_MAGIC"),
                       define("APP_BACKUP_VERSION") if version is None else version, len(objs), 0)
    out = bytearray(head + struct.pack("<I", zlib.crc32(head)))
    for o in objs:
        out += struct.pack("<HHI", o, 0, zlib.crc32(b""))
    return bytes(out + struct.pack("<I", zlib.crc32(out)))


def main(argv):
    if len(argv) not in (2, 3):
        raise SystemExit(__doc__)
    version = int(argv[2]) if len(argv) == 3 else None
    Path(argv[1]).parent.mkdir(parents=True, exist_ok=True)
    Path(argv[1]).write_bytes(image(version))
    print(f"  ok    {argv[1]}: an empty backup, version {version if version is not None else 'the build\'s'}, {len(image(version))} B")


if __name__ == "__main__":
    main(sys.argv)
