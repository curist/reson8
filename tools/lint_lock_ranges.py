#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A lock's value is ranged through lock_range (app/project.c), never off a tp_info_t's lo / hi, in app/.

What failed, and when: 2026-12-04, a reviewer's finding. patterns_clamp (the store's load) held each lane to
tp_info_par(param, par)->hi. tp_info_par reads an instrument's par: an aux track's (the conductor, the throws, FX I, FX II)
TP_ENGINE is no engine number -- an effect track's is a catalog id -- so it ranged FX I's delay time by the hybrid's set list
and a load cut a lock of 120 to 5, where the panel's set_tp holds an aux knob to 0..127. The lock editor (lock_knob), the
pattern paste (act_paste_pat) and the step paste (paste_steps) ranged their lanes the same way, and the host's lanefill too.
The rule: a function that writes a lane's value (`.val[i] =` / `->val[i] =`) reads no `->lo` / `->hi` (a tp_info_t's range);
it asks lock_range(t, p, &lo, &hi), which knows an aux track. An exception says why where it stands, on the line or the one
before: `/* lock-range: own -- why */`.
The second rule, 2026-12-05: lock_range still held a conductor lock to 0..127 -- a key of 100 survived a load -- because
the conductor's knob tops (key 0..11, scale, link, SNAP, the shared LFO's shape and target) and THROW's and WEAVE's latch
lived inline in three knob turns (aux_knob, glfo_knob, throws_knob), where lock_range could not read them. Now one table,
aux_top (app/project.c), holds them for both. The rule: a set_tp call that writes an aux track's knob through a clamp --
its track AUX_BRAIN, AUX_PUNCH or AUX_WEAVE, or it stands in a function named aux_* -- takes the top from aux_top(t, p),
never a number or a table of its own. The same waiver, on the call's first line or the one before.
The check reads the code, not comments. Each finding is one line: file:line: what failed. Exit 1 with them; quiet when clean.

    tools/lint_lock_ranges.py [--root DIR] [FILE ...]   (make lint; the default is every .c under app/)
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WRITE = re.compile(r"(?:\.|->)val\s*\[[^\]]*\]\s*=(?!=)")
RANGE = re.compile(r"->\s*(lo|hi)\b")
SET_TP = re.compile(r"\bset_tp\s*\(")
AUX_TRK = re.compile(r"\s*AUX_(BRAIN|PUNCH|WEAVE)\b")
FUNC = re.compile(r"\b([A-Za-z_]\w*)\s*\([^;{]*\)\s*$")
WAIVER = re.compile(r"lock-range:\s*own\s*--\s*\S")


def blank_comments(text):
    """The code with each comment's and literal's characters blanked: offsets and line numbers kept, prose never read as code"""
    out, i = [], 0
    for m in re.finditer(r"/\*.*?\*/|//[^\n]*|\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'", text, re.S):
        out.append(text[i:m.start()])
        out.append(re.sub(r"[^\n]", " ", m.group(0)))
        i = m.end()
    out.append(text[i:])
    return "".join(out)


def bodies(code):
    """(first line, last line) of each top-level brace block, 0-based: a function's body (or an initializer's, which writes no lane)"""
    depth, start = 0, None
    for n, line in enumerate(code):
        for c in line:
            if c == "{":
                if depth == 0:
                    start = n
                depth += 1
            elif c == "}":
                depth -= 1
                if depth == 0 and start is not None:
                    yield start, n
                    start = None


def check(path, shown):
    raw = path.read_text(errors="replace").split("\n")
    code = blank_comments("\n".join(raw)).split("\n")
    found = []
    for a, b in bodies(code):
        if not any(WRITE.search(code[n]) for n in range(a, b + 1)):
            continue
        for n in range(a, b + 1):
            for m in RANGE.finditer(code[n]):
                if WAIVER.search(raw[n]) or (n and WAIVER.search(raw[n - 1])):
                    continue
                found.append(f"{shown}:{n + 1}: a lane is written here and `{m.group(0).strip()}` ranges by a tp_info_t, which "
                             f"knows no aux track (an effect's id read as an engine): use lock_range(t, p, &lo, &hi), or "
                             f"waive it with /* lock-range: own -- why */")
    found += check_aux_tops(raw, code, shown)
    return found


def call_text(code, n, col):
    """The text of the call whose '(' is at code[n][col - 1], to its matching ')' (across lines)"""
    depth, out = 1, []
    for m in range(n, len(code)):
        line = code[m][col:] if m == n else code[m]
        for i, c in enumerate(line):
            depth += c == "("
            depth -= c == ")"
            if depth == 0:
                out.append(line[:i])
                return "\n".join(out)
        out.append(line)
    return "\n".join(out)


def check_aux_tops(raw, code, shown):
    """set_tp on an aux track's knob through a clamp: its top from aux_top, the one table lock_range reads"""
    found = []
    for a, b in bodies(code):
        head = next((code[m] for m in range(a, max(a - 3, -1), -1) if FUNC.search(code[m])), "")
        fn = FUNC.search(head)
        in_aux = bool(fn and fn.group(1).startswith("aux_"))
        for n in range(a, b + 1):
            for m in SET_TP.finditer(code[n]):
                args = call_text(code, n, m.end())
                if "clampi" not in args or "aux_top" in args or not (in_aux or AUX_TRK.match(args)):
                    continue
                if WAIVER.search(raw[n]) or (n and WAIVER.search(raw[n - 1])):
                    continue
                found.append(f"{shown}:{n + 1}: an aux track's knob is clamped to a top of its own: take it from "
                             f"aux_top(t, p) (app/project.c), the table lock_range reads, or waive it with "
                             f"/* lock-range: own -- why */")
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
        print("lock ranges: every lane write ranged through lock_range, every aux knob top from aux_top")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
