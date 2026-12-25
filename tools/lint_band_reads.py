#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A banded page draws the render's state through a once-a-frame copy, never live.

Why: a page taller than the drawing strip is drawn in 40-row bands, and `gfx_bands` runs the page's draw once per band
(app/gfx_loom.c) -- three times for the main band. The audio render writes the player's note state and the drum and MIDI
hit moments from the render itself (engine_render -> seq_advance, s_midi), i.e. from the interrupt, mid-draw. A page
that reads them straight draws one moment's top third and another's bottom third, and its band key changes under its own
draw, so the region is drawn again (a half-lit key, a wave torn across the bands). The same failure, five times:

  * 2026-10-24 the waveforms: read again in each 40-row band, the wave tore across them (begin_main_wave reads it once);
  * 2026-10-24 the kit's pads: the flash level fell 10 per draw, so it fell three times a frame and blinked dark between
    fast hits (drawn holds the hit and its moment, pad_lvl eases it by age; its ink -- pad_a -- is what the key holds);
  * 2026-11-30 the Players page: the arp's note is zeroed at each note's gate and set at the next, and the page read it
    live (pl_drawn_t is the frame's copy);
  * 2026-11-30 the MIDI page: its port light fell 20 a draw and was aged from when the page last drew, which is no age
    at all (eng_midi_hit_ms carries the hit's own moment);
  * 2026-12-05 the Steps page: the playhead (eng_step) read in each pass, so a step landing between them drew the old
    cell lit above and the new one below, a flicker at the playhead (drawn.step is the frame's copy; Arrange, Bar, the
    header and WEAVE's Steps, which reads seq.step_tick, draw it too).

The MOD track's sequencer state (seq.mod_pat, mod_pos, mod_n, mod_own, mod_tgt) is written by the same interrupt, and
the Lanes page, Arrange's MD row and MOD VIEW draw it (landing 6, S27).

Since 2026-12-05 the copies are one: `drawn`, taken once a frame by drawn_take (ui.c, before the frame's draws) under
the lock, and what fades (the pads, the MIDI light) worked out from the hit's own moment and the frame's clock, never
eased by writing the render's value back. So in `app/pages/` these values may be read only by drawn_take's statements,
and MOD VIEW's lanes by mv_take's (their values and targets one moment's, at MOD VIEW's own pace), each listed below
with the reason. This is read on the code, not the text: comments and string literals are blanked first, the code is
tokenised, and a *statement* (the tokens between `;`, `{` and `}`) must equal an entry's statement token for token -- so
a name split across lines, reached through another expression, or altered by a `++` is a read without a site. The list
is exact both ways (an entry that finds no statement fails), and one statement found twice is a site twice, which fails.

    tools/lint_band_reads.py [--root DIR]      (make lint; the default is app/pages/pages.c with its parts under the repo, or under --root
                                                for a test's copy)
"""
import re
import sys
from collections import namedtuple
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import csrc  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
TREE = "app/pages/pages.c"                      # (read whole, its parts in their places: csrc.unit)

# what the render writes, as tokens: a page that names these names it in code
NAMES = [("seq", ".", "player"), ("eng_drum_hit",), ("eng_midi_hit_ms",),
         ("seq", ".", "mod_pat"), ("seq", ".", "mod_pos"), ("seq", ".", "mod_n"), ("seq", ".", "mod_own"),
         ("seq", ".", "mod_tgt"), ("eng_step",), ("seq", ".", "step_tick"), ("eng_drum_hit_ms",)]

# (file, function, the value, the whole statement it may be read in, why that statement is legitimate)
Site = namedtuple("Site", "file func name code why")
OK = [
    Site(TREE, "drawn_take", "seq.player", "const player_t *pr = &seq.player[trk < NTRK ? trk : 0];",
         "the selected track's player, copied into drawn.pl (the arp's note and its attack under the lock as one)"),
    Site(TREE, "drawn_take", "eng_step", "drawn.step[t] = eng_step[t];", "the frame's copy: the render writes it mid-draw"),
    Site(TREE, "drawn_take", "seq.step_tick", "drawn.tick = seq.step_tick;", "the frame's copy: the render writes it mid-draw"),
    Site(TREE, "drawn_take", "seq.mod_pat", "drawn.mod_pat = seq.mod_pat;", "the frame's copy: the render writes it mid-draw"),
    Site(TREE, "drawn_take", "seq.mod_pos", "drawn.mod_pos = seq.mod_pos;", "the frame's copy: the render writes it mid-draw"),
    Site(TREE, "drawn_take", "eng_drum_hit", "drawn.drum_lvl[k] = eng_drum_hit[k];",
         "the frame's copy of a pad's hit level, eased out by its age (pad_lvl), never written back"),
    Site(TREE, "drawn_take", "eng_drum_hit_ms", "drawn.drum_ms[k] = eng_drum_hit_ms[k];",
         "the frame's copy of a pad's hit moment, the age pad_lvl eases by"),
    Site(TREE, "drawn_take", "eng_midi_hit_ms", "drawn.midi_ms = eng_midi_hit_ms[trk < NTRK ? trk : 0];",
         "the frame's copy of the selected track's last note out, the age midi_lit eases by"),
    Site(TREE, "mv_take", "seq.mod_n", "drawn.mod_n = seq.mod_n;",
         "MOD VIEW's moment (S27): the lanes' count with their values"),
    Site(TREE, "mv_take", "seq.mod_own", "drawn.mod_own = seq.mod_own;",
         "MOD VIEW's moment (S27): the lanes' owners with their values"),
    Site(TREE, "mv_take", "seq.mod_tgt", "drawn.mod_tgt[i] = seq.mod_tgt[i];",
         "MOD VIEW's moment (S27): the lanes' targets with their values"),
]

FUNC = re.compile(r"^[A-Za-z_][\w \t\*]*\b(\w+)\s*\(")


def blank(text):
    """The code alone: comments and string/char literals replaced by spaces, newlines kept (so the braces and the tokens
    found are the code's, not a comment's)"""
    out, i, n, mode = [], 0, len(text), None
    while i < n:
        c, two = text[i], text[i:i + 2]
        if mode is None:
            if two in ("/*", "//"):
                mode = "block" if two == "/*" else "line"
                out.append("  ")
                i += 2
                continue
            if c in "\"'":
                mode = "str" if c == '"' else "chr"
                out.append(" ")
                i += 1
                continue
            out.append(c)
            i += 1
            continue
        if mode == "line":
            mode = None if c == "\n" else mode
            out.append("\n" if c == "\n" else " ")
            i += 1
            continue
        if mode == "block":
            if two == "*/":
                mode = None
                out.append("  ")
                i += 2
                continue
            out.append("\n" if c == "\n" else " ")
            i += 1
            continue
        if c == "\\":                                 # an escaped character in a string or a char literal
            out.append("  ")
            i += 2
            continue
        if (mode == "str" and c == '"') or (mode == "chr" and c == "'"):
            mode = None
        out.append("\n" if c == "\n" else " ")
        i += 1
    return "".join(out)


def tokens(text):
    """[(token, line)] -- identifiers and numbers whole, everything else a character at a time"""
    out, i, n, line = [], 0, len(text), 1
    while i < n:
        c = text[i]
        if c == "\n":
            line, i = line + 1, i + 1
        elif c.isspace():
            i += 1
        elif c.isalpha() or c == "_":
            j = i
            while j < n and (text[j].isalnum() or text[j] == "_"):
                j += 1
            out.append((text[i:j], line))
            i = j
        elif c.isdigit():
            j = i
            while j < n and (text[j].isalnum() or text[j] == "."):
                j += 1
            out.append((text[i:j], line))
            i = j
        else:
            out.append((c, line))
            i += 1
    return out


def statements(toks):
    """[(line, [token texts], [token lines])] -- the code split at ';', '{' and '}'"""
    out, cur, lines = [], [], []
    for t, ln in toks:
        if t in "{};":
            if cur:
                out.append((lines[0], cur, lines))
            cur, lines = [], []
            continue
        cur.append(t)
        lines.append(ln)
    if cur:
        out.append((lines[0], cur, lines))
    return out


def functions(text):
    """(line number, function) for every line: the definition the line is inside, by brace depth"""
    out, cur, depth, seen = [], "", 0, False
    for n, line in enumerate(text.splitlines(), 1):
        if depth == 0 and not seen:
            m = FUNC.match(line)
            if m and not line.rstrip().endswith(";"):
                cur, seen = m.group(1), True
        out.append((n, cur))
        depth += line.count("{") - line.count("}")
        if depth <= 0:
            depth, seen = 0, False
    return out


def find_seq(seq, pat):
    """The token indices where `pat` occurs"""
    n = []
    for i in range(len(seq) - len(pat) + 1):
        if list(seq[i:i + len(pat)]) == list(pat):
            n.append(i)
    return n


def entry_tokens(code):
    """A statement's tokens without its separator"""
    return [t for t, _ in tokens(code) if t not in "{};"]


def check(src, text):
    code = blank(text)
    owner = functions(code)
    stmts = statements(tokens(code))
    bad, used, found = [], set(), 0
    for line, toks, lines in stmts:
        names = ["".join(p) for p in NAMES if find_seq(toks, p)]
        if not names:
            continue
        found += len(names)
        func = owner[lines[0] - 1][1]
        for name in names:
            hit = [i for i, e in enumerate(OK)
                   if e.file == src and e.func == func and e.name == name and entry_tokens(e.code) == toks]
            if not hit:
                bad.append(f"{src}:{line}: {name} read in a statement that is no sanctioned site "
                           f"(\"{' '.join(toks)[:90]}\") in {func}: a banded page draws it three times a frame and "
                           f"the render writes it mid-draw -- take it into a once-a-frame copy (see this lint's header)")
            elif hit[0] in used:
                bad.append(f"{src}:{line}: the allowlist's {OK[hit[0]].func} entry for {name} ({OK[hit[0]].code}) "
                           f"found twice: one statement, one site")
            else:
                used.add(hit[0])
    for i, e in enumerate(OK):
        if e.file == src and i not in used:
            bad.append(f"{src}: the allowlist's {e.func} entry for {e.name} ({e.code}) found no statement: the entry "
                       f"or the code moved, and what it sanctioned is {e.why}")
    return found, bad


def main(argv):
    args = list(argv)
    root = ROOT
    if args[:1] == ["--root"]:
        root, args = Path(args[1]), args[2:]
    files = args or [str(root / TREE)]
    findings = 0
    for f in files:
        p = Path(f)
        src = str(p.relative_to(root)) if root in p.parents else f
        found, bad = check(src, csrc.unit(p))
        for b in bad:
            print(csrc.placed(root, src, b) if root in p.parents else b)
        findings += len(bad)
        print(f"Banded reads: {src}: {found} read(s) of the render's state, {found - len(bad) if found >= len(bad) else 0}"
              f" in a sanctioned statement.")
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
