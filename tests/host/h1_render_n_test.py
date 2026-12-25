#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""URCHIN's 32-frame contract: every call of an h1 kernel's render is a whole control block (H1_CTRL frames).

app/dsp/h1/urchin.c's loops take H1_CTRL as their bound and its two per-block steps multiply by 1.0f / 32.0f -- exact,
because 32 is a power of two, so it is h1's (x) / (f32)n bit for bit. That is only sound while no caller passes any
other length, so this test reads every `->render(` call site in the tree and requires its last argument to be H1_CTRL:
the adapter (app/dsp/h1/h1_eng.h h1_render_block, which serves eng_run's 16-sample chunks and remainders from the
voice's buffer and never calls a short block), the kernel gate (tests/host/h1_match.c) and the voice-path driver
(tests/host/synth_test.c). A new caller with a different length fails here; a site whose last argument it cannot read
fails too, so nothing is skipped silently. (The census of this round's levers: the block's length as a live value kept
the loops' bounds dynamic, worth 128 B.)
   tests/host/h1_render_n_test.py [ROOT]"""
import re
import sys
from pathlib import Path

ROOT = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2]
# the call sites there are today, each the reason it passes a whole block
EXPECTED = {
    "app/dsp/h1/h1_eng.h": 1,      # the adapter: the voice's own buffer, a whole block at a time
    "tests/host/h1_match.c": 1,    # the kernel gate: 32-frame blocks, every row
    "tests/host/synth_test.c": 1,  # the voice-path driver: the kernel against the engine's path
}
# call sites that are not an h1 kernel's render, each with the reason (they are checked like the rest, so a stale entry
# fails too)
REVIEWED = {
    "tools/fe_render.c": 1,    # the frames engine's render (app/dsp/frames.h): its own interface, not h1's
    "tools/h1_phrase.c": 1,    # h1's frozen reference through h1's own InstDef, whose CTRL is 32 (h1_ref/h1/internal.h:15)
}
CALL = re.compile(r"->render\s*\(")
SCAN = ("app/**/*.c", "app/**/*.h", "tests/host/*.c", "tests/host/*.h", "tools/*.c")


def code_only(s):
    """comments, strings and characters as spaces, the lines kept"""
    pat = re.compile(r"/\*.*?\*/|//[^\n]*|\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'", re.S)
    return pat.sub(lambda m: re.sub(r"[^\n]", " ", m.group(0)), s)


def args_of(text, open_at):
    """the call's argument list, from just after its '(' to its matching ')' -> [arguments]"""
    depth, i = 1, open_at
    while i < len(text) and depth:
        depth += {"(": 1, ")": -1}.get(text[i], 0)
        i += 1
    if depth:
        return None
    inner = text[open_at:i - 1]
    out, d, cur = [], 0, ""
    for ch in inner:
        if ch in "([{":
            d += 1
        elif ch in ")]}":
            d -= 1
        if ch == "," and d == 0:
            out.append(cur)
            cur = ""
        else:
            cur += ch
    out.append(cur)
    return [a.strip() for a in out]


def main():
    bad, sites, seen = 0, 0, {}
    for pat in SCAN:
        for f in sorted(ROOT.glob(pat)):
            rel = str(f.relative_to(ROOT))
            text = code_only(f.read_text())
            for m in CALL.finditer(text):
                sites += 1
                seen[rel] = seen.get(rel, 0) + 1
                args = args_of(text, m.end())
                last = args[-1] if args else None
                if rel in REVIEWED:
                    continue
                if last != "H1_CTRL":
                    line = text.count("\n", 0, m.start()) + 1
                    print(f"h1-render-n: {rel}:{line}: render called with {last!r}, not H1_CTRL")
                    bad += 1
    for rel, n in {**EXPECTED, **REVIEWED}.items():
        got = seen.get(rel, 0)
        if got != n:
            print(f"h1-render-n: {rel}: {got} render call(s), expected {n}")
            bad += 1
    for rel in sorted(set(seen) - set(EXPECTED) - set(REVIEWED)):
        print(f"h1-render-n: {rel}: a new render call site -- check its length and add it here")
        bad += 1
    # the kernel's half of the contract: the constant bound and the exact reciprocal
    src = code_only((ROOT / "app/dsp/h1/urchin.c").read_text())
    if "_Static_assert(H1_CTRL == 32" not in (ROOT / "app/dsp/h1/urchin.c").read_text():
        print("h1-render-n: app/dsp/h1/urchin.c: no _Static_assert(H1_CTRL == 32, ...)")
        bad += 1
    if re.search(r"/\s*\(f32\)\s*n\b", src):
        print("h1-render-n: app/dsp/h1/urchin.c: a step still divides by n")
        bad += 1
    loops = len(re.findall(r"i\s*<\s*H1_CTRL\s*;", src))
    if loops != 6:
        print(f"h1-render-n: app/dsp/h1/urchin.c: {loops} loops bound by H1_CTRL, expected 6")
        bad += 1
    if bad:
        print(f"h1-render-n: {bad} FAILED")
        return 1
    print(f"h1-render-n: {sites} render call(s): every h1 kernel's a whole block (H1_CTRL), {len(REVIEWED)} reviewed;"
          f" urchin's 6 loops bound by H1_CTRL")
    return 0


if __name__ == "__main__":
    sys.exit(main())
