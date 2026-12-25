#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A par[] range is bounded by the ids that are its own: NTP_ME / TP_DFE0, never NTP; a kit key's test is tp_dkey; in app/,
tests/host/*.c, tests/host/*.py and tools/*.c.

What failed, and when: 2026-12-16, landing 2 (the drum filter envelope appended 22 ids per track past the mod envelopes, so
NTP grew past them) -- three places that had read "everything from TP_ME0 up" as "the mod envelopes" each took the new ids in:
  * a range, a byte count or a loop from TP_ME0 to NTP (`NTP - TP_ME0`; the host tests' `range(T["TP_ME0"], NTP)`) reached
    past the mod envelopes' fourteen bytes: user_menv, the preset copy and the store's PRME would have carried a kit's
    envelopes into a synth's preset, and the MOD target test would have refused a kit's own ids on a kit;
  * an unbounded `>= TP_ME0` (or `> TP_HPF`; either way round) took the drum filter envelope for a mod envelope: xl_dead
    dropped a kit's lane when ENGINE turned to a synth and back, mod_target_ok refused it on a kit, and dump_in_sound put it
    in a preset;
  * `tp_is_dkey(p) || tp_is_dknob2(p)` listed the kit's ids by kind and left the third kind (the filter envelope's) out of
    the test: tp_dkey(p) >= 0 is the one test for a kit key's id, of any kind.
The fourth rule is the one the zero-built kit made: a function that copies DL_DEFAULT_KIT[s][k] into a par over two variable
indices builds a kit from zeros past the keys' own bytes, so each drum's filter envelope has decay 0 (a 1 ms envelope) and
every filtered dsp_hash case moves. Such a function calls dfe_defaults, sound_default or kit_default. Writing one element back
to its default (DL_DEFAULT_KIT[1][DP_K2]) is no whole-table copy and is not flagged.
The rules (one line a finding, file:line: what failed; exit 1; quiet when clean):
  1. `NTP - TP_ME0`, and a range or loop from TP_ME0 to NTP: use NTP_ME (the mod envelopes' bytes) or TP_DFE0.
  2. `>= TP_ME0` or `TP_ME0 <=` (or `> TP_HPF`, `TP_HPF <`) with no `< TP_DFE0` in the same expression (the enclosing
     parentheses, else the line): the host tests' chained `T["TP_ME0"] <= p < T["TP_DFE0"]` is bounded, `T["TP_ME0"] <= p`
     alone is not.
  3. `tp_is_dkey(..) || tp_is_dknob2(..)`, either order: use tp_dkey(p) >= 0.
  4. a DL_DEFAULT_KIT[s][k] copy (both indices variables) in a function calling none of dfe_defaults(, sound_default( or
     kit_default(.
The check reads the code, not comments or strings (a Python name is read through its T["TP_ME0"] string, so those stay). An
exception says why where it stands, on the line or the one before: `/* param-range: own -- why */`
(`# param-range: own -- why` in Python).

    tools/lint_param_ranges.py [--root DIR] [FILE ...]   (make lint; the default is app/, tests/host/*.c, tests/host/*.py, tools/*.c)
"""
import io
import re
import sys
import tokenize
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WAIVER = re.compile(r"param-range:\s*own\s*--\s*\S")
ME0 = r'(?:T\[\s*"TP_ME0"\s*\]|\bTP_ME0\b)'
HPF = r'(?:T\[\s*"TP_HPF"\s*\]|\bTP_HPF\b)'
NTP = r"\bNTP\b"
RULE1 = re.compile(rf"{NTP}\s*-\s*{ME0}|\brange\s*\(\s*{ME0}\s*,\s*{NTP}\s*\)|=\s*{ME0}\s*;\s*\w+\s*<\s*{NTP}")
OPEN2 = re.compile(rf"(?<![<>=\-])>=\s*{ME0}|(?<![<>=\-])>(?![>=])\s*{HPF}|{ME0}\s*<=(?!=)|{HPF}\s*<(?![<=])")
BOUND2 = re.compile(r'<\s*(?:T\[\s*"TP_DFE0"\s*\]|\bTP_DFE0\b)')
RULE3 = re.compile(r"\btp_is_dkey\s*\([^()]*\)\s*\|\|\s*tp_is_dknob2\s*\(|\btp_is_dknob2\s*\([^()]*\)\s*\|\|\s*tp_is_dkey\s*\(")
COPY4 = re.compile(r"\bDL_DEFAULT_KIT\s*\[\s*([A-Za-z_]\w*)\s*\]\s*\[\s*([A-Za-z_]\w*)\s*\]")
CALLS4 = re.compile(r"\b(?:dfe_defaults|sound_default|kit_default)\s*\(")
MSG1 = ("a range from TP_ME0 to NTP reaches past the mod envelopes (the drum filter envelope's ids follow them): "
        "use NTP_ME (the envelopes' bytes) or TP_DFE0, or waive it with {w}")
MSG2 = ("`>= TP_ME0` or `TP_ME0 <=` (or `> TP_HPF`, `TP_HPF <`) with no `< TP_DFE0` takes the drum filter envelope's ids "
        "for a mod envelope's: bound it, or waive it with {w}")
MSG3 = "a kit key's id tested by kind, which leaves the filter envelope's out: use tp_dkey(p) >= 0, or waive it with {w}"
MSG4 = ("a whole-table copy of DL_DEFAULT_KIT into a par, in a function that calls none of dfe_defaults(, sound_default( or "
        "kit_default(: the kit's filter envelopes are built from zeros; or waive it with {w}")


def blank_c(text):
    """the C code with each comment's and literal's characters blanked: offsets and line numbers kept"""
    out, i = [], 0
    for m in re.finditer(r"/\*.*?\*/|//[^\n]*|\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'", text, re.S):
        out.append(text[i:m.start()])
        out.append(re.sub(r"[^\n]", " ", m.group(0)))
        i = m.end()
    out.append(text[i:])
    return "".join(out)


def blank_py(text):
    """the Python code with its comments and its triple-quoted strings blanked (a T["TP_ME0"] string is how a test names an id)"""
    lines = text.split("\n")
    try:
        for t in tokenize.generate_tokens(io.StringIO(text).readline):
            if t.type == tokenize.COMMENT or (t.type == tokenize.STRING and t.string[-3:] in ('"""', "'''")):
                (r0, c0), (r1, c1) = t.start, t.end
                for r in range(r0, r1 + 1):
                    a = c0 if r == r0 else 0
                    b = c1 if r == r1 else len(lines[r - 1])
                    lines[r - 1] = lines[r - 1][:a] + " " * (b - a) + lines[r - 1][b:]
    except (tokenize.TokenError, IndentationError):
        pass
    return "\n".join(lines)


def waived(raw, n):
    return bool(WAIVER.search(raw[n]) or (n and WAIVER.search(raw[n - 1])))


def line_of(code, off):
    return code.count("\n", 0, off)


def expression(code, off):
    """the text round an offset: its enclosing brackets, else its line"""
    depth, a = 0, None
    for i in range(off - 1, -1, -1):
        c = code[i]
        if c in ")]":
            depth += 1
        elif c in "([":
            if depth == 0:
                a = i
                break
            depth -= 1
        elif c == "\n" and depth == 0:
            break
    if a is None:
        a = code.rfind("\n", 0, off) + 1
        b = code.find("\n", off)
        return code[a:b if b >= 0 else len(code)]
    depth = 0
    for i in range(a, len(code)):
        if code[i] in "([":
            depth += 1
        elif code[i] in ")]":
            depth -= 1
            if depth == 0:
                return code[a:i + 1]
    return code[a:]


def bodies(code):
    """(first, last) offsets of each top-level brace block: a function's body"""
    depth, start = 0, 0
    for i, c in enumerate(code):
        if c == "{":
            if depth == 0:
                start = i
            depth += 1
        elif c == "}" and depth:
            depth -= 1
            if depth == 0:
                yield start, i


def check(path, shown):
    raw = path.read_text(errors="replace").split("\n")
    py = path.suffix == ".py"
    code = blank_py("\n".join(raw)) if py else blank_c("\n".join(raw))
    w = "# param-range: own -- why" if py else "/* param-range: own -- why */"
    found = []

    def add(off, msg):
        n = line_of(code, off)
        if not waived(raw, n):
            found.append(f"{shown}:{n + 1}: {msg.format(w=w)}")

    for m in RULE1.finditer(code):
        add(m.start(), MSG1)
    for m in OPEN2.finditer(code):
        if not BOUND2.search(expression(code, m.start())):
            add(m.start(), MSG2)
    if not py:
        for m in RULE3.finditer(code):
            add(m.start(), MSG3)
        for a, b in bodies(code):
            body = code[a:b + 1]
            if CALLS4.search(body):
                continue
            for m in COPY4.finditer(body):
                if not any(re.fullmatch(r"[A-Z][A-Z0-9_]*|\d+", g) for g in m.groups()):
                    add(a + m.start(), MSG4)
    return found


def default_files(root):
    files = sorted(p for p in (root / "app").rglob("*") if p.suffix in (".c", ".h") and "build" not in p.relative_to(root).parts)
    for pat in ("tests/host/*.c", "tests/host/*.py", "tools/*.c"):
        files += sorted(root.glob(pat))
    return files


def main(argv):
    root = ROOT
    args = list(argv)
    if args[:1] == ["--root"]:
        root = Path(args[1])
        args = args[2:]
    files = [Path(a) for a in args] or default_files(root)
    found = []
    for f in files:
        found += check(f, str(f.relative_to(root)) if f.is_absolute() and root in f.parents else str(f))
    found = list(dict.fromkeys(found))              # (a line with two sites reads once)
    for line in found:
        print(line)
    if not found:
        print("param ranges: every range bounded by the ids that are its own, every kit key tested by tp_dkey")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
