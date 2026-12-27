#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A millisecond clock is never ORed with 1: a "since when" stamp is ms_stamp's (base/include/ms_stamp.h).

Why: `stamp = plat_ms() | 1u` kept 0 for "not set", but on an even ms the stamp was 1 ms ahead of the clock, so a test
in that same millisecond, `plat_ms() - stamp >= N` unsigned, got 0xFFFFFFFF and passed at once (2026-12-26: the 1 s wait
for a Bluetooth device's authentication skipped, plat_midi_ago "never" just after a message, the SD card's plain reads
cancelled). ms_stamp(ms) is never 0 and never ahead.

A finding: a `| 1` whose other side reads plat_ms() or fm1_ms, however deep in parentheses -- `(plat_ms() + ms) | 1u`
too -- in app/ or base/. Flag bits (`1u << a | 1u`) read no clock. A site that wants the clock's bit 0 set for another
reason says so on the line: `lint_ms: <why>`; a waiver with no reason fails, and so does one on a line with nothing to
waive. It reads the code, not comments or strings. Each finding is file:line: what failed. Exit 1 with them.

    tools/lint_ms_stamp.py [--root DIR]      (make lint)
"""
import argparse
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from csrc import blank, line_of  # noqa: E402

CLOCK = re.compile(r"\bplat_ms\s*\(|\bfm1_ms\b")
ONE = r"(?:0[xX]0*1|0*1)[uUlL]*(?![\w.])"
OR_ONE = re.compile(rf"(?<!\|)\|(?!\|)=?\s*\(*\s*{ONE}\s*\)*")       # x | 1u, x |= 1
ONE_OR = re.compile(rf"(?<![\w.]){ONE}\s*\|(?![|=])")                 # 1u | x
def operand(code, at, step):
    """the other side of a | at `at`: from there outwards (step -1 before it, +1 after it) to a looser operator, the
    statement's bounds or the parenthesis the | itself is in"""
    depth, i = 0, at
    while 0 <= i < len(code):
        c = code[i]
        if c in "([" if step > 0 else c in ")]":
            depth += 1
        elif c in ")]" if step > 0 else c in "([":
            if depth == 0:
                break
            depth -= 1
        elif depth == 0 and (c in ",;{}?:" or code[i:i + 2] in ("&&", "||")
                             or (c == "=" and code[i - 1] not in "=!<>" and code[i + 1:i + 2] != "=")):
            break
        i += step
    return code[at:i] if step > 0 else code[i + 1:at + 1]


def left_of_assign(code, at):
    """the assigned name of `x |= 1u`"""
    m = re.search(r"[\w.\[\]>\-]+(?:\s*\(\s*\))?\s*$", code[:at])
    return m.group(0) if m else ""


def findings(code):
    out = {}
    for m in OR_ONE.finditer(code):
        left = left_of_assign(code, m.start()) if "=" in m.group(0) else operand(code, m.start() - 1, -1)
        if CLOCK.search(left):
            out[line_of(code, m.start())] = True
    for m in ONE_OR.finditer(code):
        before = code[:m.start()].rstrip()
        if before.endswith(("<<", ">>")):              # (a shift count of 1, not the 1 ORed in)
            continue
        if CLOCK.search(operand(code, m.end(), 1)):
            out[line_of(code, m.start())] = True
    return sorted(out)


def files(root):
    for top in ("app", "base"):
        for p in sorted((root / top).rglob("*")):
            if p.suffix in (".c", ".h", ".inc") and "build" not in p.relative_to(root).parts and p.is_file():
                yield p


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=str(Path(__file__).resolve().parents[1]))
    root = Path(ap.parse_args(argv).root)
    out, n = [], 0
    for p in files(root):
        n += 1
        rel = p.relative_to(root)
        text = p.read_text(errors="replace")
        hit = findings(blank(text))
        for i, line in enumerate(text.split("\n"), 1):
            w = re.search(r"lint_ms:[ \t]*(.*?)[ \t]*(?:\*/|$)", line)
            if w and i not in hit:
                out.append(f"{rel}:{i}: a lint_ms waiver on a line with no clock ORed with 1: drop it")
            elif w and not w.group(1):
                out.append(f"{rel}:{i}: a lint_ms waiver with no reason")
            elif not w and i in hit:
                out.append(f"{rel}:{i}: a millisecond clock ORed with 1 is 1 ms ahead on an even ms, and an unsigned "
                           f"\"how long ago\" test then wraps (2026-12-26): use ms_stamp(ms), base/include/ms_stamp.h")
    if not n:
        out.append("app/, base/: no source found (the rule cannot check itself)")
    for o in out:
        print(f"lint_ms_stamp: {o}")
    print(f"lint_ms_stamp: {n} files, {len(out)} findings")
    return 1 if out else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
