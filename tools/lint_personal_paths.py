#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""No tracked file names a home directory (a path under /Users or /home).

53 files carried the maintainer's absolute paths when the tree was prepared for publication (2026-12-24). They tell a
reader nothing and expose an account name: write $WORKSPACE (the folder above the repository), ~ or a path from the
repository's root. A line that must name one says why with "lint_paths: <reason>".

    tools/lint_personal_paths.py            (make lint)"""
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HOME = re.compile(r"(?<![\w.~])/(?:Users|home)/[A-Za-z0-9_]")
WAIVED = re.compile(r"lint_paths: \S")


def main() -> int:
    bad = []
    for name in subprocess.check_output(["git", "ls-files", "-z"], cwd=ROOT, text=True).split("\0"):
        path = ROOT / name
        if not name or not path.is_file():
            continue
        data = path.read_bytes()
        if b"\0" in data:
            continue
        for n, line in enumerate(data.decode("utf-8", "replace").splitlines(), 1):
            if HOME.search(line) and not WAIVED.search(line):
                bad.append(f"{name}:{n}: a home directory's path")
    print("\n".join(bad) if bad else "lint_personal_paths: ok")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
