#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A track pattern (tpat_t) is copied with pat_copy, never assigned or memcpy'd whole, in app/.

What failed, and when: 2026-12-06, the variable patterns' landing (docs/superpowers/specs/2026-12-06-variable-patterns-
design.md 4.5). A pattern's steps live on pages of a shared pool and the pattern names them (pg[]). Before the pool a
pattern held its 64 steps and copied with an assignment (PASTE PATTERN, KEEP AS PATTERN, COPY TO EMPTY did); the same
line now makes two patterns name one page, an edit of either changes the other, and no compiler, sanitizer or test of the
other pages sees it. Three sites did it, all correct then: the rule makes a fourth fail the build instead.
The rule: no `tpat_t` value assigned (`pats.pat[t][p] = ...`, `x = pats.pat[t][p]`, `*tp = ...`, `... = *tp`, a `tpat_t`
variable assigned), and no memcpy / memmove / memset of `sizeof(tpat_t)` or `sizeof *tp` of one, in app/ outside
pattern.c's pat_copy (which copies the settings and gives the copy pages of its own). An exception says why on the line or
the one before: `/* pattern-copy: own -- why */`.
The check reads the code, not comments. Each finding is one line: file:line: what failed. Exit 1 with them; quiet when clean.

    tools/lint_pattern_copy.py [--root DIR] [FILE ...]   (make lint; the default is every .c under app/)
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WAIVER = re.compile(r"pattern-copy:\s*own\s*--\s*\S")
# a tpat_t named by a declaration: `tpat_t *a, *b` (pointers) or `tpat_t out` (a value)
DECL = re.compile(r"\btpat_t\b([^;(){}=]*)")
# a pattern spelled out: pats.pat[t][p] / P->pat[t][p] / s->P->pat[..][..] / tpat(...) / tpat_of(...) before an operator
ELEM = r"(?:\w+(?:\.|->))*pat\[[^\]]*\]\[[^\]]*\]"
CALL = r"tpat\s*\([^()]*(?:\([^()]*\)[^()]*)*\)"
FUNC_PAT_COPY = re.compile(r"^\s*int\s+pat_copy\s*\(")


def blank_comments(text):
    """The code with each comment's and literal's characters blanked: offsets and line numbers kept, prose never read as code"""
    out, i = [], 0
    for m in re.finditer(r"/\*.*?\*/|//[^\n]*|\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'", text, re.S):
        out.append(text[i:m.start()])
        out.append(re.sub(r"[^\n]", " ", m.group(0)))
        i = m.end()
    out.append(text[i:])
    return "".join(out)


def names(code):
    """the identifiers a file declares as a tpat_t: (pointers, values)"""
    ptrs, vals = set(), set()
    for m in DECL.finditer(code):
        for part in m.group(1).split(","):
            part = part.strip()
            mm = re.match(r"(const\s+)?(\*+)?\s*(\w+)\s*(\[[^\]]*\])?\s*$", part.replace("PLAT_POOL", "").strip())
            if not mm:
                continue
            if mm.group(2):
                ptrs.add(mm.group(3))
            elif not mm.group(4):
                vals.add(mm.group(3))
    ptrs -= {"const"}
    return ptrs, vals


def patterns(ptrs, vals):
    """regexes for what is a whole pattern: as an lvalue and as a source"""
    one = [ELEM, r"\*\s*" + CALL] + [r"\*\s*" + re.escape(n) for n in sorted(ptrs)] + [re.escape(n) for n in sorted(vals)]
    return one


def chunks(code):
    """(first line, last line) of each function: from the line after the previous top-level `}` (its header, parameters)
    to its closing brace, 0-based; and the lines outside every function (file-level declarations)"""
    depth, last, out = 0, -1, []
    for n, line in enumerate(code):
        for c in line:
            if c == "{":
                depth += 1
            elif c == "}":
                depth -= 1
                if depth == 0:
                    out.append((last + 1, n))
                    last = n
    return out


def check(path, shown):
    raw = path.read_text(errors="replace").split("\n")
    code = blank_comments("\n".join(raw)).split("\n")
    spans = chunks(code)
    inside = {n for a, b in spans for n in range(a, b + 1)}
    gptrs, gvals = names("\n".join(code[n] if n not in inside else "" for n in range(len(code))))
    found = []
    for a, b in spans:
        ptrs, vals = names("\n".join(code[a:b + 1]))
        one = patterns(ptrs | gptrs, vals | gvals)
        lhs = re.compile(r"(?:^|[;{}]|\))\s*(?:" + "|".join(one) + r")\s*=(?!=)")
        rhs = re.compile(r"[^=!<>]=(?!=)\s*(?:" + "|".join(one) + r")\s*[;,)]")
        cpy = re.compile(r"\b(?:memcpy|memmove|memset)\s*\(.*sizeof\s*\(?\s*(?:tpat_t\b|\*\s*(?:" +
                         "|".join(re.escape(n) for n in sorted(ptrs | gptrs) or ["\0"]) + r")\b)")
        if FUNC_PAT_COPY.match(code[a]) or any(FUNC_PAT_COPY.match(code[m]) for m in range(a, min(a + 3, b + 1))):
            continue
        for n in range(a, b + 1):
            if WAIVER.search(raw[n]) or (n and WAIVER.search(raw[n - 1])):
                continue
            if lhs.search(code[n]) or rhs.search(code[n]) or cpy.search(code[n]):
                found.append(f"{shown}:{n + 1}: a track pattern is copied whole: its pages would be named by two patterns (an "
                             f"edit of one changes the other): use pat_copy(&pats, dst, src), or waive it with "
                             f"/* pattern-copy: own -- why */")
    return found


def main(argv):
    root = ROOT
    args = list(argv)
    if args[:1] == ["--root"]:
        root = Path(args[1])
        args = args[2:]
    files = [Path(a) for a in args] or sorted(p for p in (root / "app").rglob("*.c")
                                                if "build" not in p.relative_to(root).parts)
    found = []
    for f in files:
        found += check(f, str(f.relative_to(root)) if f.is_absolute() and root in f.parents else str(f))
    for line in found:
        print(line)
    if not found:
        print("pattern copies: no track pattern assigned or memcpy'd whole")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
