#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A UI edit writes a track's pattern only through pat_edit(), never through cur_pat() or tpat() (app/ui/*.c, app/pages/*.c,
midicc.c).

What failed, and when: 2026-12-17, landing 4 ("-", no pattern in a scene). A stopped track still has a playing pattern
by the sequencer's mapping (cur_pat() is pattern 1), so every editor that reached its pattern through cur_pat()/tpat()
wrote into a pattern the track does not play. A deny-list of pat_none() tests at the entry points was "complete" and
still leaked: the reviews of 2026-12-17 found four ways in that no one had listed -- a kit's sound pages' white keys
(a tap toggled pattern 1's step), a held key + a knob there (lock_knob wrote a lock), PRESET over a held key
(held_sounds read pattern 1's sounds), and Weave's KEEP AS PATTERN (it wove pattern 1) -- besides seq.c's rec_key_off
and midicc's step-record velocity. The rule's first form counted only primitives and field stores as writes, and its
re-review found it blind to lane values, pointer stores and the move helpers, with mv_trial a live case. The owner's ruling (R11): safe by construction. pat_edit(trk, ms) is the one gate:
it refuses "-" (NO PATTERN) and returns -1, else opens the U_PAT stage and returns the only pattern the caller may
write; tpat() is const, so a write through it does not compile. This rule holds the part the compiler cannot see:
  * a write primitive (WRITES below: pat_stw, tp_len_set, lane_alloc, hit_put, step_val_put, paste_steps, undo_pat,
    the move helpers mv_apply / mv_reset / step_back / mv_restore_lanes, ...) given cur_pat(), tpat() or seq.ppat[]
    as the pattern it writes, or a store `pats.pat[t][cur_pat(t)].field = ...`;
  * a `tpat_t *` / `step_t *` local pointed into that pattern and written through (`tp->groove = ...`, memset, a step
    mutator);
  * in a function that writes (a primitive, a field store, a lane value stored `pats.lane[ln].val[..] = ...`, a store
    through a pointer) and never calls pat_edit, a local assigned from cur_pat(), tpat() or seq.ppat[] -- anywhere in
    its expression, inside another call's arguments too (the pattern number that would reach the write);
  * undo_pat() called directly (a stage is pat_edit's): the legitimate ones -- a take's stage, an explicit destination
    (COPY TO EMPTY, KEEP AS PATTERN), the selection's pattern ed_check guards -- say why.
A waiver says why on the line itself: `/* lint_none: <why> */`. One with no reason fails, and so does one on a line
with nothing to waive (a stale waiver). The check reads the code, not comments. Each finding is one line:
file:line: what failed. Exit 1 with them; quiet when clean.

    tools/lint_pattern_none.py [--root DIR] [FILE ...]   (make lint; the default is app/ui/*.c, app/pages/*.c and midicc.c)
"""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import csrc  # noqa: E402
from csrc import line_of  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
FILES = ("app/ui/*.c", "app/pages/*.c", "app/midicc.c")   # (globs: a new part of ui/ or pages/ is read too)
GATE = "pat_edit"
# each primitive that writes a pattern, and the argument naming the pattern it writes (0-based)
WRITES = {
    "pat_stw": 1, "pat_free": 1, "pat_free_q": 1, "pat_copy": 1, "pattern_woven": 1, "tp_len_set": 0, "step_put": 0,
    "lane_alloc": 2, "lane_alloc_at": 3, "lane_pool_set": 2, "step_clear_locks": 2, "step_clear_notes": 2,
    "pattern_clear_locks": 2, "hit_put": 1, "hit_sound_off": 1, "step_val_put": 1, "step_add": 1, "step_add_core": 1,
    "step_wipe": 1, "step_vals_off": 1, "paste_steps": 1, "mv_restore": 1, "kit_pitch": 1, "kit_vel": 1,
    "step_pitch": 1, "drum_len_put": 0, "undo_pat": 1,
    # the move helpers (re-review 1, I-A: mv_trial wrote pattern 1 through them) and the undo's own apply
    "mv_apply": 1, "mv_reset": 1, "step_back": 1, "mv_restore_lanes": 1, "lanes_set": 1, "undo_img_put": 1,
}
# the pattern a track plays, as the screen names it: cur_pat(), tpat(), or seq.ppat[] read straight
SHOWN = re.compile(r"\b(?:cur_pat|tpat)\s*\(|\bseq\s*\.\s*ppat\s*\[")
ASSIGN = re.compile(r"(?<![\w>.\]=!<>])(?P<n>[A-Za-z_]\w*)\s*=(?!=)")
OP = r"(?:[-+*/|&^]|<<|>>)?=(?!=)"
# a lane's value stored (a lock, a kit's own velocity or pitch): `pats.lane[ln].val[LV(s)] = ...`
LANE_STORE = re.compile(r"\bpats\s*\.\s*lane\s*\[(?:[^\[\]]|\[[^\]]*\])*\]\s*\.\s*val\s*\[(?:[^\[\]]|\[[^\]]*\])*\]\s*"
                        + OP)
# a pattern or step pointer a function may write through: `tpat_t *tp = ...`, `step_t *st = ...` (not const)
PTR = re.compile(r"(?<!const )\b(?:tpat_t|step_t)\s*\*\s*(?P<n>[A-Za-z_]\w*)")
# what changes a step or pattern through a pointer passed to it
MUTATORS = ("memset", "memcpy", "kit_toggle", "kit_add", "step_toggle_note", "step_set_notes", "step_fresh_if_empty")
# a store into a pattern's field, `pats.pat[t][p].groove = ...` (+=, |= ...): its pattern subscript
STORE = re.compile(r"\bpats\s*\.\s*pat\s*\[[^\]]*\]\s*\[(?P<pi>[^\]]*)\]\s*\.\s*\w+(?:\s*\[[^\]]*\])?\s*"
                   r"(?:[-+*/|&^]|<<|>>)?=(?!=)")
WAIVER = re.compile(r"/\*\s*lint_none:(?P<why>[^*]*)\*/")


def rhs_of(body, at):
    """the expression assigned from offset at: up to its `;` or a comma outside parentheses and brackets"""
    d, j = 0, at
    while j < len(body):
        c = body[j]
        if c in "([":
            d += 1
        elif c in ")]":
            d -= 1
            if d < 0:
                break
        elif c == ";" or (c == "," and d == 0):
            break
        j += 1
    return body[at:j]


def check(path, shown):
    raw = path.read_text(errors="replace")
    code = csrc.blank(raw)
    lines = raw.split("\n")
    hits = {}                                       # line -> what failed
    for name, (_params, b0, b1) in csrc.functions(code).items():
        body = code[b0:b1]
        calls = list(csrc.calls(body))
        names = {c for c, _a, _o in calls}
        stores = list(STORE.finditer(body))
        ptrs = {m.group("n") for m in PTR.finditer(body)}
        through = set()                             # the pointers the function writes through
        for p in ptrs:
            if re.search(rf"\b{p}\s*->\s*\w+(?:\s*\[[^\]]*\])?\s*{OP}", body) or any(
                    c in MUTATORS and a and re.match(rf"\s*{p}\s*$", a[0]) for c, a, _o in calls):
                through.add(p)
        writes = (any(c in WRITES for c in names) or bool(stores) or bool(through)
                  or bool(LANE_STORE.search(body)))
        assigned = [(m, rhs_of(body, m.end())) for m in ASSIGN.finditer(body)]
        for m, rhs in assigned:
            if m.group("n") in through and SHOWN.search(rhs):
                hits.setdefault(line_of(code, b0 + m.start()), f"'{m.group('n')}' points into the pattern cur_pat() "
                                f"names and {name}() writes through it: a stopped track's (\"-\") is pattern 1, which it "
                                f"does not play; take the pattern from pat_edit()")
        for m in stores:
            if SHOWN.search(m.group("pi")):
                hits.setdefault(line_of(code, b0 + m.start()), "a store into the pattern cur_pat() names: a stopped "
                                "track's (\"-\") is pattern 1, which it does not play; take the pattern from pat_edit()")
        for callee, args, off in calls:
            if callee not in WRITES:
                continue
            n = line_of(code, b0 + off)
            i = WRITES[callee]
            if i < len(args) and SHOWN.search(args[i]):
                hits.setdefault(n, f"{callee}() writes the pattern cur_pat()/tpat() name: a stopped track's (\"-\") is "
                                   f"pattern 1, which it does not play; take the pattern from pat_edit()")
            elif callee == "undo_pat" and name != GATE:
                hits.setdefault(n, "undo_pat() called directly: a pattern's stage is pat_edit()'s (it refuses \"-\"); "
                                   "a stage that must bypass it says why")
            elif callee == "undo_pat":
                hits.setdefault(n, "the gate's own undo_pat(): waive it with its reason")
        if writes and GATE not in names:
            for m, rhs in assigned:
                if SHOWN.search(rhs) and m.group("n") not in through:
                    n = line_of(code, b0 + m.start())
                    hits.setdefault(n, f"'{m.group('n')}' is taken from cur_pat()/tpat()/seq.ppat in {name}(), which "
                                       f"writes a pattern without pat_edit(): a stopped track's (\"-\") would be written")
    found = []
    for n in sorted(set(hits) | {k + 1 for k, ln in enumerate(lines) if WAIVER.search(ln)}):
        w = WAIVER.search(lines[n - 1])
        if w and not w.group("why").strip():
            found.append(f"{shown}:{n}: a lint_none waiver with no reason: say why the write may bypass pat_edit()")
        elif w and n not in hits:
            found.append(f"{shown}:{n}: a stale lint_none waiver: nothing on this line to waive")
        elif not w:
            found.append(f"{shown}:{n}: {hits[n]} (or waive it: /* lint_none: why */)")
    return found


def main(argv):
    root = ROOT
    args = list(argv)
    if args[:1] == ["--root"]:
        root = Path(args[1])
        args = args[2:]
    files = [Path(a) for a in args] or [p for f in FILES for p in sorted(root.glob(f))]
    found = []
    for f in files:
        found += check(f, str(f.relative_to(root)) if f.is_absolute() and root in f.parents else str(f))
    for line in found:
        print(line)
    if not found:
        print("pattern writes: every one through pat_edit() or waived with its reason")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
