#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""One reader of the firmware's C for the lints that walk calls (lint_fq, lint_split_ready, lint_voice_path).

Why one: each lint read functions and calls with a reader of its own, and the two differed -- lint_split_ready's
function finder named `__attribute__((noinline)) static void f(...) {` `__attribute__`, so a noinline function was
never in its call closure and a use of the drums' scratch inside one passed. Here:

  blank(text, defines=None)  comments and string/character literals blanked (offsets and line numbers kept); with
                             `defines`, also the arms of the conditional compilation the build does not compile
  functions(code)            {name: (params, body_start, body_end)} for each function defined at the top level
  calls(body)                (callee, [argument texts], offset) for each call in a body
  holds, aliases, line_of, split_top   the helpers the lints share
  unit(path)                 a file in parts (app/pages/pages.c, app/ui/ui.c) as the compiler reads it: each part beside
                             it that it includes in its place; placed(root, rel, text) turns `rel:line` of a finding
                             in that text into the part's own file and line

`defines` is a dict NAME -> 0|1, a build's view (the device's: PLAT_HOST 0, SYNTH_QUICK_CHECK 0, SYNTH_COUNT 0,
XY_VPROF 0, XY_INSPROF 0, XY_BENCH 0, AUDIT_ON 0 -- DEVICE_DEFINES). A listed name at 0 is not defined (`#ifdef` false, defined() 0, 0 in `#if`).
`#if`/`#ifdef`/`#ifndef`/`#elif`/`#else`/`#endif` nest. A condition is evaluated three-valued (true, false, unknown)
with short-circuit &&, || and !: one naming no listed define (`__clang__`, `WT_NLEVEL > 1`, `__has_include`, an include
guard) is unknown, and so is one the listed names cannot decide; an unknown condition keeps every arm and prints a
note (stderr, or into `notes` when given), never a failure. Directive lines stay in the code; only the arms' lines
between them go.
"""
import re
import sys
from pathlib import Path

DEVICE_DEFINES = {"PLAT_HOST": 0, "SYNTH_QUICK_CHECK": 0, "SYNTH_COUNT": 0, "XY_VPROF": 0, "XY_INSPROF": 0, "XY_BENCH": 0,
                  "AUDIT_ON": 0}

HEAD = re.compile(r"\b(?P<name>[A-Za-z_]\w*)\s*\((?P<params>[^;{}()]*(?:\([^()]*\)[^;{}()]*)*)\)\s*\{")
KEYWORDS = {"if", "for", "while", "switch", "return", "sizeof", "do", "else"}

_TOKEN = re.compile(r"\s*(?:(?P<num>0[xX][0-9a-fA-F]+|\d+)[uUlL]*|(?P<id>[A-Za-z_]\w*)|(?P<op>&&|\|\||==|!=|<=|>=|<<|>>|[-+*/%<>!~&|^?:(),]))")


def _cond_value(expr, defines):
    """an #if expression's value under `defines`: 0/1/int, or None (unknown). Short-circuit, three-valued"""
    toks, pos = [], 0
    expr = expr.strip()
    while pos < len(expr):
        m = _TOKEN.match(expr, pos)
        if not m:
            return None
        toks.append((m.lastgroup, m.group(m.lastgroup)))
        pos = m.end()
    i = [0]

    def peek():
        return toks[i[0]][1] if i[0] < len(toks) else None

    def take():
        i[0] += 1
        return toks[i[0] - 1][1]

    def skip_parens():                      # an unknown function-like call's arguments
        if peek() == "(":
            d = 0
            while i[0] < len(toks):
                t = take()
                d += (t == "(") - (t == ")")
                if d == 0:
                    break

    def primary():
        k = toks[i[0]][0] if i[0] < len(toks) else None
        t = take()
        if k == "num":
            return int(t, 0)
        if t == "(":
            v = ternary()
            take()
            return v
        if t in ("!", "~", "-", "+"):
            v = primary()
            if v is None:
                return None
            return {"!": int(not v), "~": ~v, "-": -v, "+": v}[t]
        if t == "defined":
            paren = peek() == "("
            if paren:
                take()
            name = take()
            if paren:
                take()
            return int(bool(defines[name])) if name in defines else None
        if k == "id":
            if peek() == "(":
                skip_parens()
                return None
            return defines.get(t)
        raise ValueError(t)

    def binary(level):
        ops = [("*", "/", "%"), ("+", "-"), ("<<", ">>"), ("<", ">", "<=", ">="), ("==", "!="), ("&",), ("^",), ("|",)]
        if level < 0:
            return primary()
        v = binary(level - 1)
        while peek() in ops[level]:
            op = take()
            w = binary(level - 1)
            if v is None or w is None:
                v = None
                continue
            v = {"*": lambda: v * w, "/": lambda: v // w if w else None, "%": lambda: v % w if w else None,
                 "+": lambda: v + w, "-": lambda: v - w, "<<": lambda: v << w, ">>": lambda: v >> w,
                 "<": lambda: int(v < w), ">": lambda: int(v > w), "<=": lambda: int(v <= w),
                 ">=": lambda: int(v >= w), "==": lambda: int(v == w), "!=": lambda: int(v != w),
                 "&": lambda: v & w, "^": lambda: v ^ w, "|": lambda: v | w}[op]()
        return v

    def land():
        v = binary(7)
        while peek() == "&&":
            take()
            w = binary(7)
            v = 0 if (v == 0 or w == 0) else (None if v is None or w is None else 1)
        return v

    def lor():
        v = land()
        while peek() == "||":
            take()
            w = land()
            v = 1 if (v not in (None, 0) or w not in (None, 0)) else (None if v is None or w is None else 0)
        return v

    def ternary():
        c = lor()
        if peek() == "?":
            take()
            a = ternary()
            take()
            b = ternary()
            return a if c not in (None, 0) else (b if c == 0 else (a if a == b else None))
        return c

    try:
        v = ternary()
        return v if i[0] == len(toks) else None
    except (ValueError, IndexError):
        return None


def _directive(line):
    """(name, rest) of a preprocessor line, or None"""
    m = re.match(r"\s*#\s*(\w+)\s*(.*)", line)
    return (m.group(1), m.group(2)) if m else None


def _conditional(code, defines, notes):
    """code with the lines of the arms `defines` rules out blanked"""
    lines = code.split("\n")
    out = list(lines)
    stack = []          # per #if: [parent_kept, a_prior_arm_true, a_prior_arm_unknown, current_arm_kept]
    kept = True
    i = 0
    while i < len(lines):
        d = _directive(lines[i])
        j = i                                       # a directive's continuation lines are its own
        while d and lines[j].rstrip().endswith("\\") and j + 1 < len(lines):
            j += 1
        rest = " ".join(l.rstrip("\\") for l in lines[i:j + 1])
        if d:
            d = _directive(rest)
        name = d[0] if d else None

        def arm(cond_text, is_ifdef=None):
            if is_ifdef is None:
                v = _cond_value(cond_text, defines)
            else:
                nm = cond_text.split()[0] if cond_text.split() else ""
                v = (int(bool(defines[nm])) if nm in defines else None)
                if v is not None and is_ifdef == "ifndef":
                    v = 1 - v
            if v is None and notes is not None:
                notes.append(f"csrc: line {i + 1}: #{name} {cond_text.strip()}: not decided by the listed defines; "
                             f"every arm kept")
            return None if v is None else bool(v)

        if name in ("if", "ifdef", "ifndef"):
            v = arm(d[1], name if name != "if" else None)
            stack.append([kept, v is True, v is None, kept and v is not False])
            kept = stack[-1][3]
        elif name in ("elif", "else") and stack:
            top = stack[-1]
            if name == "else":
                v = False if top[1] else (None if top[2] else True)
            elif top[1]:
                v = False
            else:
                v = arm(d[1])
                if top[2] and v is not False:
                    v = None                        # an earlier arm may have been the one compiled
            top[1] = top[1] or v is True
            top[2] = top[2] or v is None
            top[3] = top[0] and v is not False
            kept = top[3]
        elif name == "endif" and stack:
            kept = stack.pop()[0]
        elif not kept:
            for k in range(i, j + 1):
                out[k] = ""
        i = j + 1
    return "\n".join(out)


def blank(text, defines=None, notes=None):
    """The code with each comment's and each string's characters blanked: offsets and line numbers kept. With
    `defines`, the arms of the conditional compilation those do not select are blanked too (the lines emptied)"""
    out, i = [], 0
    for m in re.finditer(r"/\*.*?\*/|//[^\n]*|\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'", text, re.S):
        out.append(text[i:m.start()])
        out.append(re.sub(r"[^\n]", " ", m.group(0)))
        i = m.end()
    out.append(text[i:])
    code = "".join(out)
    if defines is None:
        return code
    notes_out = [] if notes is None else notes
    code = _conditional(code, defines, notes_out)
    if notes is None:
        for n in notes_out:
            print(n, file=sys.stderr)
    return code


def line_of(code, offset):
    return code.count("\n", 0, offset) + 1


def functions(code):
    """{name: (params, body_start, body_end)} for every function defined at the file's top level"""
    out, depth, i = {}, 0, 0
    n = len(code)
    while i < n:
        c = code[i]
        if c == "{":
            if depth == 0:
                m = None
                for m in HEAD.finditer(code, max(0, code.rfind(";", 0, i), code.rfind("}", 0, i)) + 1, i + 1):
                    pass
                if m and m.end() == i + 1 and m.group("name") not in KEYWORDS:
                    j, d = i, 0
                    while j < n:
                        d += {"{": 1, "}": -1}.get(code[j], 0)
                        if d == 0:
                            break
                        j += 1
                    params = []
                    for p in split_top(m.group("params")):
                        ids = re.findall(r"[A-Za-z_]\w*", p.split("[")[0])
                        params.append(ids[-1] if ids and ids[-1] != "void" else "")
                    out[m.group("name")] = (params, i, j + 1)
                    i = j + 1
                    continue
            depth += 1
        elif c == "}":
            depth -= 1
        i += 1
    return out


def split_top(s):
    """s split at its top-level commas"""
    parts, d, cur = [], 0, []
    for c in s:
        if c in "([{":
            d += 1
        elif c in ")]}":
            d -= 1
        if c == "," and d == 0:
            parts.append("".join(cur))
            cur = []
        else:
            cur.append(c)
    if "".join(cur).strip():
        parts.append("".join(cur))
    return parts


def calls(body):
    """(callee, [argument texts], offset) for each call in a body"""
    for m in re.finditer(r"\b([A-Za-z_]\w*)\s*\(", body):
        if m.group(1) in KEYWORDS:
            continue
        j, d = m.end(), 1
        while j < len(body) and d:
            d += {"(": 1, ")": -1}.get(body[j], 0)
            j += 1
        yield m.group(1), split_top(body[m.end():j - 1]), m.start()


def holds(text, names, expr):
    """1: an expression names the sink (one of its expressions, expr_re's, or a name holding it)"""
    if expr and re.search(expr, text):
        return True
    return any(re.search(rf"(?<![\w>.]){re.escape(n)}\b", text) for n in names)


ALIAS = re.compile(r"(?<![\w>.\]])(?P<n>[A-Za-z_]\w*)\s*=(?!=)\s*(?P<rhs>[^;,]*)")


def aliases(body, names, expr):
    """the locals a function points at the sink (`bl = s->bus[c][0]`, `float *pl = l + i`), to a fixed point"""
    names = set(names)
    while True:
        got = {m.group("n") for m in ALIAS.finditer(body) if holds(m.group("rhs"), names, expr)} - names
        if not got:
            return names
        names |= got


_PART = re.compile(r'#include "([^"/]+\.c)"')


def _unit(path):
    """[(line, file, its line number)] of a file and the parts beside it that it includes"""
    path, out = Path(path), []
    for n, line in enumerate(path.read_text(errors="replace").split("\n"), 1):
        m = _PART.match(line)
        if m and (path.parent / m[1]).is_file():
            out += _unit(path.parent / m[1])[:-1]   # (its last line's end is this line's)
        else:
            out.append((line, path, n))
    return out


def unit(path):
    """a file's text with the parts beside it (#include "part.c") in their places: what the compiler reads"""
    return "\n".join(line for line, _, _ in _unit(path))


def placed(root, rel, text):
    """a finding's `rel:line`, a line of unit(root / rel), as the part's own file and line"""
    at = _unit(Path(root) / rel)

    def there(m):
        n = int(m[1])
        return f"{at[n - 1][1].relative_to(root)}:{at[n - 1][2]}" if 0 < n <= len(at) else m[0]
    return re.sub(rf"{re.escape(rel)}:(\d+)", there, text)
