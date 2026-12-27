#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A millisecond deadline in app/ is never compared with the clock as a plain number, nor its age taken as signed.

Why (2026-12-26): `plat_ms() < ui.msg_until` showed an old header message again after the clock's 49.7-day wrap and hid
a new one set just before it; `(int32_t)(ui.undo_tip - plat_ms()) > 0` brought the undo hint back after 24.8 days; an
Envelope page's sustain dot had a negative age past that. Use pages/state.c's to_come (and clear the deadline once
passed); take an age unsigned, `plat_ms() - t`.

A finding:
  - the clock as a direct operand of < > <= >=: alone, or a term of a sum, through parentheses and casts. An age,
    `plat_ms() - t < N`, passes, whichever side it is on.
  - (int32_t) on a parenthesised difference that reads the clock. to_come is the one that needs it, and says so.
"The clock" is plat_ms(), or a name the same function assigns plainly from it (`now = plat_ms();`).

What it does not see: a clock kept in a struct member or a global, passed in as an argument, returned by another
function, or assigned from an expression (`now = plat_ms() + 1`); fm1_ms, ticks and other clocks; an (int32_t) applied
to a difference already stored in a local; `until - plat_ms()` compared unsigned. A local is followed through its whole
function, so a later reassignment from something else still counts.

Only app/: base/'s sample apps (base/template, base/examples, base/bsp/examples) compare this way as upstream wrote
them, and none of them is in RESON-8's build.

A site that means it says so on the line: `lint_deadline: <why>`; a waiver with no reason fails, and so does one on a
line with nothing to waive. It reads the code, not comments or strings. Each finding is file:line: what failed. Exit 1
with them.

    tools/lint_deadline.py [--root DIR]      (make lint)
"""
import argparse
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from csrc import blank, functions, line_of  # noqa: E402

CLOCK = r"\bplat_ms\s*\(\s*\)"
PLAIN = re.compile(rf"(?<![\w.>])([A-Za-z_]\w*)\s*=\s*{CLOCK}\s*(?=[,;])")
RELATION = re.compile(r"(?<![<>-])(?:<=|>=|<(?![<=])|>(?![>=]))")
CAST = re.compile(r"^\(\s*(?:(?:const|volatile|unsigned|signed)\s+)*(?:u?int\d+_t|int|long|short|char|float|double|"
                  r"unsigned|signed|size_t)(?:\s+(?:int|long))*\s*\)\s*")
DIFFERENCE = re.compile(r"\(\s*int32_t\s*\)\s*\(")


def closing(code, at):
    """the offset after the parenthesis that closes the one opened just before `at`"""
    depth = 1
    while at < len(code) and depth:
        depth += {"(": 1, ")": -1}.get(code[at], 0)
        at += 1
    return at


def operand(code, at, step):
    """the side of a comparison starting at `at`, outwards (step -1 before it, +1 after it) to a looser operator, the
    statement's bounds or the parenthesis the comparison itself is in"""
    depth, i = 0, at
    while 0 <= i < len(code):
        c, two = code[i], code[i:i + 2] if step > 0 else code[max(i - 1, 0):i + 1]
        if c in ("([" if step > 0 else ")]"):
            depth += 1
        elif c in (")]" if step > 0 else "(["):
            if depth == 0:
                break
            depth -= 1
        elif depth == 0 and (c in ",;{}?:" or two in ("&&", "||", "==", "!=")
                             or (c == "=" and two not in ("<=", ">="))):
            break
        i += step
    return code[at:i] if step > 0 else code[i + 1:at + 1]


def terms(s):
    """(terms, has a minus): s split at its top-level + and -"""
    parts, minus, depth, cur, i = [], False, 0, "", 0
    while i < len(s):
        c = s[i]
        if s[i:i + 2] == "->":
            cur, i = cur + "->", i + 2
            continue
        depth += {"(": 1, "[": 1, ")": -1, "]": -1}.get(c, 0)
        if depth == 0 and c in "+-":
            parts.append(cur)
            cur, minus = "", minus or c == "-"
        else:
            cur += c
        i += 1
    return parts + [cur], minus


def direct(s, clock):
    """the clock itself: alone, or a term of a sum"""
    s = s.strip()
    while True:
        m = CAST.match(s)
        if m and m.end() < len(s):
            s = s[m.end():]
        elif s.startswith("(") and closing(s, 1) == len(s):
            s = s[1:-1].strip()
        else:
            break
    parts, minus = terms(s)
    if minus:
        return False
    if len(parts) > 1:
        return any(direct(p, clock) for p in parts)
    return re.fullmatch(clock, s) is not None


def scan(code, start, end, clock):
    """the findings' offsets in code[start:end]"""
    body = code[start:end]
    for m in RELATION.finditer(body):
        left = re.sub(r"^\s*return\b", "", operand(body, m.start() - 1, -1))
        if direct(left, clock) or direct(operand(body, m.end(), 1), clock):
            yield start + m.start(), "compared"
    for m in DIFFERENCE.finditer(body):
        inner = body[m.end():closing(body, m.end()) - 1]
        if terms(inner)[1] and re.search(clock, inner):
            yield start + m.start(), "signed"


def findings(code):
    """{line: kind}"""
    code = re.sub(r"(?m)^[ \t]*#[ \t]*include.*$", "", code)
    out = {line_of(code, at): kind for at, kind in scan(code, 0, len(code), CLOCK)}
    for _, start, end in functions(code).values():
        names = set(PLAIN.findall(code[start:end]))
        if names:
            local = rf"(?:{CLOCK}|(?<![\w.>])(?:{'|'.join(sorted(names))})(?![\w(\[.]|\s*->))"
            out.update((line_of(code, at), kind) for at, kind in scan(code, start, end, local))
    return out


WHAT = {"compared": "the millisecond clock compared with a number: past the 32-bit wrap it answers wrong (2026-12-26): "
                    "a deadline is to_come's (app/pages/state.c), an age is `plat_ms() - t`",
        "signed": "a signed difference of the millisecond clock turns over after 24.8 days (2026-12-26): take an age "
                  "unsigned; a deadline is to_come's (app/pages/state.c)"}


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=str(Path(__file__).resolve().parents[1]))
    root = Path(ap.parse_args(argv).root)
    out, n = [], 0
    for p in sorted((root / "app").rglob("*")):
        if p.suffix not in (".c", ".h", ".inc") or not p.is_file():
            continue
        n += 1
        rel = p.relative_to(root)
        text = p.read_text(errors="replace")
        hit = findings(blank(text))
        for i, line in enumerate(text.split("\n"), 1):
            w = re.search(r"lint_deadline:[ \t]*(.*?)[ \t]*(?:\*/|$)", line)
            if w and i not in hit:
                out.append(f"{rel}:{i}: a lint_deadline waiver on a line with nothing to waive: drop it")
            elif w and not w.group(1):
                out.append(f"{rel}:{i}: a lint_deadline waiver with no reason")
            elif not w and i in hit:
                out.append(f"{rel}:{i}: {WHAT[hit[i]]}")
    if not n:
        out.append("app/: no source found (the rule cannot check itself)")
    for o in out:
        print(f"lint_deadline: {o}")
    print(f"lint_deadline: {n} files, {len(out)} findings")
    return 1 if out else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
