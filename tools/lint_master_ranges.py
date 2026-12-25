#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""No open-ended range on the master's value indexes (MS_*, app/dsp/fx.h) in app/.

What failed, and when: landing 5b (2026-12-04) appended four values after MS_CX4 (the master filters'). Two conditions written as
`p >= MS_CK3` ("the slot's values": fx.c master_set, engine.c drain) had no upper bound, so master_set and drain would have sent
the four filter values down the slot's path (mst_slot_set on every filter turn, the values swallowed as the slot's). Both were
found in review, and the same mistake had stood in two places.
The rule: a condition that tests an MS_* index from below (`>= MS_x` or `> MS_x`, or reversed, `MS_x <= p` or `MS_x < p`) also
bounds it from above on the same condition (`<= MS_y`, `< MS_y` or `< NMS`, or reversed, `MS_y >= p`, `MS_y > p` or `NMS > p`),
so a value appended later falls into no branch that was not written for it. A condition over several lines is read whole,
whether a line ends with the && or || or the next one starts with it. A value constant (MS_FILT_OFF, the dead zone's centre) is
not an index and is left alone. Not checked: that the upper bound is on the same variable as the lower one.
An exception says why where it stands, on the line or the one before: `/* master-range: open -- why */`.
The check reads the code, not comments. Each finding is one line: file:line: what failed. Exit 1 with them; quiet when clean.

    tools/lint_master_ranges.py [--root DIR] [FILE ...]   (make lint; the default is every .c and .h under app/)
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LOWER = re.compile(r"(?:>=|(?<![-<>=!])>(?![>=]))\s*(MS_[A-Z0-9_]+)\b"     # p >= MS_x, p > MS_x
                   r"|\b(MS_[A-Z0-9_]+)\s*(?:<=|(?<![-<>=!])<(?![<=]))")      # MS_x <= p, MS_x < p (reversed)
UPPER = re.compile(r"(?:<=|(?<![-<>=!])<(?![<=]))\s*(?:MS_[A-Z0-9_]+|NMS)\b"   # p <= MS_y, p < MS_y, p < NMS
                   r"|\b(?:MS_[A-Z0-9_]+|NMS)\s*(?:>=|(?<![-<>=!])>(?![>=]))")   # MS_y >= p, MS_y > p, NMS > p
AND_OR_END = re.compile(r"(&&|\|\|)\s*$")
AND_OR_START = re.compile(r"^\s*(&&|\|\|)")
VALUES = {"MS_FILT_OFF", "MS_HEAD", "MS_NKNOB", "MS_PUMP_REL_DEF"}   # constants, not indexes
WAIVER = re.compile(r"master-range:\s*open\s*--\s*\S")


def blank_comments(text):
    """The code with each comment's characters blanked: offsets and line numbers kept, prose never read as code"""
    out, i = [], 0
    for m in re.finditer(r"/\*.*?\*/|//[^\n]*", text, re.S):
        out.append(text[i:m.start()])
        out.append(re.sub(r"[^\n]", " ", m.group(0)))
        i = m.end()
    out.append(text[i:])
    return "".join(out)


def clause(cond, at):
    """The &&-joined clause around offset `at`: out to the nearest || or unmatched bracket on each side, so that an upper bound
    belongs to the lower one only when the two are and-ed (`p <= MS_a || p >= MS_b` bounds nothing)"""
    lo, depth = at, 0
    while lo > 0:
        c = cond[lo - 1]
        if c == ")":
            depth += 1
        elif c == "(":
            if depth == 0:
                break
            depth -= 1
        elif depth == 0 and cond[lo - 2:lo] == "||":
            break
        lo -= 1
    hi, depth = at, 0
    while hi < len(cond):
        c = cond[hi]
        if c == "(":
            depth += 1
        elif c == ")":
            if depth == 0:
                break
            depth -= 1
        elif depth == 0 and cond[hi:hi + 2] == "||":
            break
        hi += 1
    return cond[lo:hi]


def check(path, shown):
    raw = path.read_text(errors="replace").split("\n")
    code = blank_comments("\n".join(raw)).split("\n")
    found = []
    for n, line in enumerate(code):
        for m in LOWER.finditer(line):
            if (m.group(1) or m.group(2)) in VALUES:
                continue
            a = b = n                                # (a condition over lines: joined at an && or || that ends a line
            while a > 0 and (AND_OR_END.search(code[a - 1]) or AND_OR_START.search(code[a])):   # or starts the next)
                a -= 1
            while b + 1 < len(code) and (AND_OR_END.search(code[b]) or AND_OR_START.search(code[b + 1])):
                b += 1
            cond = " ".join(code[a:b + 1])
            at = sum(len(code[i]) + 1 for i in range(a, n)) + m.start()
            if UPPER.search(clause(cond, at)):
                continue
            if WAIVER.search(raw[n]) or (n and WAIVER.search(raw[n - 1])):
                continue
            found.append(f"{shown}:{n + 1}: open-ended range `{m.group(0).strip()}` on a master value index: bound it above "
                         f"(&& <= MS_x, < MS_x or < NMS) or waive it with /* master-range: open -- why */")
    return found


def main(argv):
    root = ROOT
    args = list(argv)
    if args[:1] == ["--root"]:
        root = Path(args[1])
        args = args[2:]
    files = [Path(a) for a in args] or sorted(p for p in (root / "app").rglob("*") if p.suffix in (".c", ".h")
                                                and "build" not in p.relative_to(root).parts)
    found = []
    for f in files:
        found += check(f, str(f.relative_to(root)) if f.is_absolute() and root in f.parents else str(f))
    for line in found:
        print(line)
    if not found:
        print("master ranges: no open-ended range on an MS_* index")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
