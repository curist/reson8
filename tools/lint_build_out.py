#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Every build output lives under the repository's build/ (build/app: what base/tools/build.py makes, through
tools/build.sh's FM1B_OUT), never under app/. Fails when app/build exists, or when a script in tools/, tests/ or the
Makefile names app/build as a path. Why: app/build held 9.4 GB on 2026-12-18 (8.8 GB of it the tests' outputs), and
every grep of the app's sources waded through it; the owner moved it out that day. A line that must name app/build (an
older commit's or another repository's tree, which still builds there) says why with `lint_build_out: <why>`.
    tools/lint_build_out.py"""
import re
import sys
from pathlib import Path

R = Path(__file__).resolve().parents[1]
PATH = re.compile(r"(?:(?<![\w.-])|(?<=-I))app/build\b|[\"']app[\"']\s*/\s*[\"']build[\"']")   # (-Iapp/build too)
WAIVER = re.compile(r"lint_build_out:\s*\S")
SUFFIXES = {".py", ".sh", ".xy", ".c", ".h", ".mk", ".mjs", ".js", ""}


def scripts():
    yield R / "Makefile"
    yield R / "build.sh"
    for top in ("tools", "tests"):
        for p in sorted((R / top).rglob("*")):
            if p.is_file() and p.suffix in SUFFIXES and "__pycache__" not in p.parts:
                yield p


def main():
    bad = []
    if (R / "app/build").exists():
        bad.append("app/build exists: builds write to build/app (tools/build.sh sets FM1B_OUT); remove app/build")
    n = 0
    for p in scripts():
        try:
            text = p.read_text()
        except (OSError, UnicodeDecodeError):
            continue
        n += 1
        for no, line in enumerate(text.splitlines(), 1):
            if PATH.search(line) and not WAIVER.search(line) and p != Path(__file__).resolve():
                bad.append(f"{p.relative_to(R)}:{no}: names app/build (build/app is the build's directory): {line.strip()}")
    for b in bad:
        print(f"lint_build_out: {b}")
    if not bad:
        print(f"build out: no app/build, and {n} scripts name none.")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
