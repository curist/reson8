#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A tool reads PROF part 0 through perf_read.split_part0, never by offsets built from len(STAGES).

Why: part 0 is the clock, the frames, the stages, the slowest block's stages and the trail, each found by STAGES'
length. A reply read with another checkout's STAGES lands every later field shifted, with nothing to say so: on
2026-12-17 a probe build of 37 stages read by a 24-stage perf_read reported a slowest block of 183,879 % and 47,763
trims (the run was void), and tools/preset_prof.py read the voices the same way. split_part0 refuses a reply of
another stage count; reading it anywhere else skips that check.
The check, over tools/**/*.py (comments stripped): `len(STAGES)` or `len(<module>.STAGES)` appears only inside
tools/perf_read.py's split_part0. A line that has another reason is waived on it with
`lint_prof_reply: waived -- <its reason>`; a waiver with no reason fails; a tools/perf_read.py with no split_part0
fails (the shape this rule reads is gone). Each finding is one line: file:line: what failed. Exit 1 with them.

    tools/lint_prof_reply.py [--root DIR]   (make lint; the default is the repo, --root a test's copy)
"""
import ast
import re
import sys
from pathlib import Path

LEN_STAGES = re.compile(r"\blen\(\s*(?:\w+\.)?STAGES\s*\)")
WAIVER = re.compile(r"#.*lint_prof_reply:\s*waived\b(?:\s*--\s*(?P<why>\S.*?))?\s*$")


def main(argv):
    root = Path(argv[argv.index("--root") + 1]) if "--root" in argv else Path(__file__).resolve().parents[1]
    found = []
    pr = root / "tools/perf_read.py"
    home = range(0)
    if pr.exists():
        fns = [n for n in ast.walk(ast.parse(pr.read_text())) if isinstance(n, ast.FunctionDef) and n.name == "split_part0"]
        if not fns:
            found.append("tools/perf_read.py: no split_part0 (the reader this rule keeps every tool on is gone)")
        else:
            home = range(fns[0].lineno, fns[0].end_lineno + 1)
    for p in sorted((root / "tools").rglob("*.py")):
        rel = p.relative_to(root).as_posix()
        if rel == "tools/lint_prof_reply.py":
            continue
        for i, line in enumerate(p.read_text().splitlines(), 1):
            w = WAIVER.search(line)
            code = line.split("#", 1)[0]
            if not LEN_STAGES.search(code):
                continue
            if rel == "tools/perf_read.py" and i in home:
                continue
            if w and w.group("why"):
                continue
            if w:
                found.append(f"{rel}:{i}: a waiver needs its reason (lint_prof_reply: waived -- <reason>)")
                continue
            found.append(f"{rel}:{i}: PROF part 0 read by len(STAGES) offsets: use perf_read.split_part0")
    for f in found:
        print(f)
    if found:
        return 1
    print("lint_prof_reply: part 0 is read through split_part0 alone")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
