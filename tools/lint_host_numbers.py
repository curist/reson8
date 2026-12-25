#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The host simulator reads every number of its script through one helper, never atoi / strtol / strtoul / atof.

Why: those store 0 for a word they cannot read. 2026-12-04 (S3): `param 1 d3.ftype lp` stored 0 -- the kit key's filter
off -- with no error, in a demo song being composed. app/host.c's hnum / hnumx / hnumpre / hflt end the run on a token
that is not a number, and are the only callers of strtol and strtod. This rule fails any other call in these files (comments
and string literals are blanked first, so a mention is not a call). A call that is legitimate says why on its own line
with the marker `host-numbers:` in a comment (the helpers' two calls do).

    tools/lint_host_numbers.py [--root DIR]      (make lint; app/host.c and app/dump.c under the repo or --root)
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
# what the host compiles from app/ and parses score text with (host.c includes dump.c)
FILES = ["app/host.c", "app/dump.c"]
CALL = re.compile(r"\b(atoi|atol|atoll|atof|strtol|strtoul|strtoll|strtoull|strtod|strtof|sscanf_num)\s*\(")


def blank(text):
    """text with comments and string/char literals turned to spaces (newlines kept), and the lines that carry the waiver"""
    out, i, n = [], 0, len(text)
    waived = set()
    line = 1
    while i < n:
        c = text[i]
        if text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            if "host-numbers:" in text[i:j]:
                waived.add(line)
            seg = text[i:j]
        elif text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            if "host-numbers:" in text[i:j]:
                waived.add(line)
            seg = text[i:j]
        elif c in "\"'":
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == "\\" else 1
            j = min(j + 1, n)
            seg = text[i:j]
        else:
            out.append(c)
            line += c == "\n"
            i += 1
            continue
        out.append("".join("\n" if ch == "\n" else " " for ch in seg))
        line += seg.count("\n")
        i = j
    return "".join(out), waived


def main(argv):
    root = ROOT
    if "--root" in argv:
        root = Path(argv[argv.index("--root") + 1])
    bad = []
    for name in FILES:
        code, waived = blank((root / name).read_text())
        for m in CALL.finditer(code):
            no = code.count("\n", 0, m.start()) + 1
            if no not in waived:
                bad.append(f"{name}:{no}: {m.group(1)}( reads a word it cannot parse as 0")
    if bad:
        print("\n".join(bad))
        print("lint_host_numbers: read a script's number with hnum / hnumx / hnumpre / hflt (app/host.c), which end the run\n"
              "on a word; atoi and its kin store 0 silently (S3, 2026-12-04: `param 1 d3.ftype lp` stored the filter off).\n"
              "A legitimate call carries a /* host-numbers: why */ comment on its line.")
        return 1
    print("lint_host_numbers: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
