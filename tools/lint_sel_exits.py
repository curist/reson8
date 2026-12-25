#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A SEL list closes through its caller, never inside the row's own dispatch, its question or a save helper, in app/.

What failed, and when: 2026-12-14, the SEL exits (docs/superpowers/specs/2026-12-14-sel-list-exits-design.md). SEL on a
row that could not do what it was asked closed every list: `action_run` ended in one `list_end()`, the settings and the
saves each closed the list themselves, and `ask_end(1)` closed it before running the operation the question was about.
A refused paste, a full lane pool, a write that failed and a slot left alone by STOP FIRST all lost the rows they were
picked from, so the player had to find them again; and a completed load could not land where its own rule says.
The rule: `list_end()` is the caller's, and only the caller knows what the row did (ui/keys.c list_done). So it is not called
inside `action_run` (the row dispatch), `ask_end` (the confirmation: the operation runs first), or the save helpers
(`save_user_preset`, `do_save_preset`, `act_save_preset`, `do_save_kit`, `act_save_kit`, `do_save_slot`, `act_save_slot`,
`save_project`). A list that a change of context does close (a page button, the route leaving Bluetooth) is another
function's, not one of these. An exception says why on the line or the one before: `/* sel-exits: own -- why */`.
The check reads the code, not comments. Each finding is one line: file:line: what failed. Exit 1 with them; quiet when
clean.

    tools/lint_sel_exits.py [--root DIR] [FILE ...]   (make lint; the default is app/ui/*.c)
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WAIVER = re.compile(r"sel-exits:\s*own\s*--\s*\S")
# the functions whose row's result is the caller's to act on
GUARDED = ("action_run", "ask_end", "save_user_preset", "do_save_preset", "act_save_preset", "do_save_kit",
           "act_save_kit", "do_save_slot", "act_save_slot", "save_project")
CALL = re.compile(r"\blist_end\s*\(")


def blank_comments(text):
    """The code with each comment's and literal's characters blanked: offsets and line numbers kept, prose never read as code"""
    out, i = [], 0
    for m in re.finditer(r"/\*.*?\*/|//[^\n]*|\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'", text, re.S):
        out.append(text[i:m.start()])
        out.append(re.sub(r"[^\n]", " ", m.group(0)))
        i = m.end()
    out.append(text[i:])
    return "".join(out)


def functions(code):
    """(name, first line, last line) of each function: its header's lines since the previous top-level `}`, cut at the
    `{` that opens its body, and the body's own range. A header may span lines (the name is on its last one), and what
    precedes this construct (a struct, an enum) is not part of it"""
    depth, last, open_at, out = 0, -1, None, []
    for n, line in enumerate(code):
        for i, c in enumerate(line):
            if c == "{":
                if depth == 0:
                    open_at = (n, i)
                depth += 1
            elif c == "}":
                depth -= 1
                if depth <= 0 and open_at:
                    depth = 0
                    h, i = open_at
                    header = "\n".join(code[last + 1:h] + [code[h][:i]])   # (the `{` and its line's tail are the body's)
                    name = re.search(r"\b(\w+)\s*\([^;{}]*\)\s*$", header, re.S)
                    out.append((name.group(1) if name else "", last + 1, n))
                    last, open_at = n, None
    return out


def check(path, shown):
    raw = path.read_text(errors="replace").split("\n")
    code = blank_comments("\n".join(raw)).split("\n")
    found = []
    for name, a, b in functions(code):
        if name not in GUARDED:
            continue
        for n in range(a, b + 1):
            if WAIVER.search(raw[n]) or (n and WAIVER.search(raw[n - 1])):
                continue
            if CALL.search(code[n]):
                found.append(f"{shown}:{n + 1}: {name} closes the SEL list itself: its row's result (a refusal, a "
                             f"question's answer, a project's landing) is the caller's to act on (ui/keys.c list_done); a "
                             f"change of context closes lists elsewhere, or waive it with /* sel-exits: own -- why */")
    return found


def main(argv):
    root = ROOT
    args = list(argv)
    if args[:1] == ["--root"]:
        root = Path(args[1])
        args = args[2:]
    files = [Path(a) for a in args] or sorted((root / "app/ui").glob("*.c"))
    found = []
    for f in files:
        found += check(f, str(f.relative_to(root)) if f.is_absolute() and root in f.parents else str(f))
    for line in found:
        print(line)
    if not found:
        print("SEL exits: no row closes its own list (the caller decides from the row's result)")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
