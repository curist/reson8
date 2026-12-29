#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A count or a place written into a pattern-wide lane (LANE_DLEN, LANE_EUC) goes through lane_byte() (pattern.h): a
255- or 256-step loop's count or offset written as it comes is 255 (LOCK_NONE) or 0, so turning a knob up switched the
feature off or read back 0.

What failed, and when: DRUM LEN at PAT LEN 255/256 (2026-12-14, loom-v035-seq's K2 clamp: the second click down was
255 or 256, which drum_len_put turned back into PAT); Euclid's PULSES and OFFSET (2026-12-16, the landing 5 design
review: PULSES 255 stored as none, OFFSET 255 read back as 0). A second instance is a rule.

The rule: every step_val_put() call in app/ outside host.c whose parameter argument names LANE_EUC or LANE_DLEN passes
its value through lane_byte(), or writes LOCK_NONE, or carries the waiver `/* lane-byte: own -- why */` on its line or
the line before. host.c is out of its reach on purpose: a score's byte over LANE_BYTE_MAX dies there (host_die).
Comments and strings don't count. Each finding is one line: file:line: what failed. Exit 1 with them; quiet when clean.

    tools/lint_lane_bytes.py [--root DIR] [FILE ...]   (make lint; the default is every .c/.h under app/)
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CALL = re.compile(r"\bstep_val_put\s*\(")
WAIVER = re.compile(r"lane-byte:\s*own\s*--\s*\S")
LANE = re.compile(r"\b(LANE_EUC|LANE_DLEN)\b")


def blank_comments(text):
    """The code with each comment's and literal's characters blanked: offsets and line numbers kept, prose never read as code"""
    out, i = [], 0
    for m in re.finditer(r"/\*.*?\*/|//[^\n]*|\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'", text, re.S):
        out.append(text[i:m.start()])
        out.append(re.sub(r"[^\n]", " ", m.group(0)))
        i = m.end()
    out.append(text[i:])
    return "".join(out)


def split_args(s):
    """Top-level comma-separated arguments of a call's inner text"""
    args, depth, start = [], 0, 0
    for i, c in enumerate(s):
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
        elif c == "," and depth == 0:
            args.append(s[start:i])
            start = i + 1
    args.append(s[start:])
    return args


def check(path, shown):
    raw = path.read_text(errors="replace").split("\n")
    text = blank_comments("\n".join(raw))
    found = []
    for m in CALL.finditer(text):
        n = text.count("\n", 0, m.start())
        if WAIVER.search(raw[n]) or (n and WAIVER.search(raw[n - 1])):
            continue
        i, depth = m.end(), 1
        while i < len(text) and depth:
            depth += (text[i] == "(") - (text[i] == ")")
            i += 1
        if depth:
            continue
        args = split_args(text[m.end():i - 1])
        if len(args) < 5:
            continue
        param = re.sub(r"\s+", " ", args[2]).strip()
        val = re.sub(r"\s+", " ", args[4]).strip()
        if not LANE.search(param):
            continue
        if re.search(r"\blane_byte\s*\(", val) or val == "LOCK_NONE":
            continue
        found.append(f"{shown}:{n + 1}: a count or place written into {LANE.search(param).group(1)} passes neither "
                     f"lane_byte() nor LOCK_NONE: a 255- or 256-step loop's would read back as none or 0; use "
                     f"lane_byte(), or waive it with /* lane-byte: own -- why */")
    return found


def main(argv):
    root = ROOT
    args = list(argv)
    if args[:1] == ["--root"]:
        root = Path(args[1])
        args = args[2:]
    if args:
        files = [Path(a) for a in args]
    else:
        files = sorted(p for ext in ("*.c", "*.h") for p in (root / "app").rglob(ext)
                       if "build" not in p.relative_to(root / "app").parts
                       and "web" not in p.relative_to(root / "app").parts
                       and p.name != "host.c")
    found = []
    for f in files:
        found += check(f, str(f.relative_to(root)) if f.is_absolute() and root in f.parents else str(f))
    for line in found:
        print(line)
    if not found:
        print("lane bytes: every count and place into LANE_DLEN / LANE_EUC goes through lane_byte or LOCK_NONE")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
