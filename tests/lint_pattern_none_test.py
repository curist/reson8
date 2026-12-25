#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/lint_pattern_none.py: a UI edit writes a track's pattern only through pat_edit() (2026-12-17, R11: a stopped
track's cur_pat() is pattern 1; four ways in wrote it). The cases are the shapes the reviews found, spelled as they
were, a waiver, and the waivers that must fail (no reason, nothing to waive)."""
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import lint_pattern_none as L  # noqa: E402

CASES = [
    # a kit sound page's tap (step_toggle): the step written through tpat()
    ("static void f(int s)\n{\n    int trk = sel_trk();\n    step_t *st = pat_stw(&pats, tpat(trk), s);\n    st->vel = 1;\n}", 1),
    # lock_knob: the lane's pattern from cur_pat(), no gate
    ("static void f(int s)\n{\n    int trk = sel_trk(), pt = cur_pat(trk);\n    lane_alloc(pats.lane, trk, pt, 3, s);\n}", 1),
    # a write primitive given cur_pat() itself, and a store into its field
    ("static void f(void)\n{\n    hit_sound_off(1, cur_pat(1), 2, 3);\n}", 1),
    ("static void f(void)\n{\n    pats.pat[1][cur_pat(1)].groove = 3;\n}", 1),
    # KEEP AS PATTERN's stage: undo_pat called directly
    ("static void f(int to)\n{\n    undo_pat(1, to, 0);\n}", 1),
    # midicc's velocity: pat_stw(&pats, tpat(trk), ...)->vel
    ("static void f(int trk)\n{\n    pat_stw(&pats, tpat(trk), ui.cursor)->vel = 3;\n}", 1),
    # through the gate: the pattern it returns, and a local read before it in a function that calls it
    ("static void f(int s)\n{\n    int trk = sel_trk(), pt = pat_edit(trk, 0);\n    if (pt < 0)\n        return;\n"
     "    pat_stw(&pats, &pats.pat[trk][pt], s);\n}", 0),
    ("static void f(int s)\n{\n    int trk = sel_trk(), pt = cur_pat(trk);\n    if (pat_edit(trk, 0) < 0)\n        return;\n"
     "    lane_alloc(pats.lane, trk, pt, 3, s);\n}", 0),
    # reads: a display through tpat()/cur_pat(), no write; a source argument
    ("static void f(void)\n{\n    int pt = cur_pat(1);\n    draw(tp_len(tpat(1)), pt);\n}", 0),
    ("static void f(int to)\n{\n    pattern_woven(&pats, &pats.pat[1][to], tpat(1), 0, 0, 0, 0);\n"
     "    undo_pat(1, to, 0); /* lint_none: the destination, empty */\n}", 0),
    # the gate's own undo_pat, waived
    ("static int pat_edit(int trk, uint32_t ms)\n{\n    undo_pat(trk, cur_pat(trk), ms); /* lint_none: the gate itself */\n"
     "    return cur_pat(trk);\n}", 0),
    # a waiver with its reason
    ("static void f(void)\n{\n    undo_pat(1, cur_pat(1), 0); /* lint_none: a take's stage, the sequencer's gate */\n}", 0),
    # a waiver with no reason, and a stale one
    ("static void f(void)\n{\n    undo_pat(1, cur_pat(1), 0); /* lint_none: */\n}", 1),
    ("static void f(void)\n{\n    int pt = 3; /* lint_none: nothing here */\n    use(pt);\n}", 1),
    # (re-review 1, I-A) the writes rule (b) did not count: a lane value stored, a store through a pattern pointer, a
    # move helper -- each with its pattern taken from cur_pat() and no gate
    ("static void f(int s, int p)\n{\n    int trk = sel_trk(), pt = cur_pat(trk), ln = lane_find(pats.lane, trk, pt, p, s);\n"
     "    pats.lane[ln].val[LV(s)] = 3;\n}", 1),
    ("static void f(void)\n{\n    int trk = sel_trk();\n    tpat_t *tp = &pats.pat[trk][cur_pat(trk)];\n    tp->groove = 3;\n}", 1),
    ("static void f(void)\n{\n    int trk = sel_trk(), pt = cur_pat(trk);\n    tpat_t *tp = &pats.pat[trk][pt];\n"
     "    tp->groove = 3;\n}", 1),
    ("static void f(void)\n{\n    int trk = sel_trk(), pt = cur_pat(trk);\n    (void)mv_apply(trk, pt, 1, 1);\n}", 1),
    # (m-e) a pattern number read straight from seq.ppat, and one taken through another call's arguments
    ("static void f(int s)\n{\n    int trk = sel_trk(), pt = seq.ppat[trk] % NPATT;\n    hit_sound_off(trk, pt, s, 0);\n}", 1),
    ("static void f(int s)\n{\n    int trk = sel_trk(), pt = clampi(0, cur_pat(trk), 7);\n    hit_sound_off(trk, pt, s, 0);\n}", 1),
    # a pattern pointer only read, in a function that writes nothing
    ("static int f(void)\n{\n    const tpat_t *tp = &pats.pat[1][cur_pat(1)];\n    return tp->groove;\n}", 0),
    # prose is not code
    ("static void f(void)\n{\n    /* pat_stw(&pats, tpat(trk), s) */\n    g();\n}", 0),
]
bad = 0
with tempfile.TemporaryDirectory() as d:
    for i, (src, want) in enumerate(CASES):
        f = Path(d) / f"c{i}.c"
        f.write_text(src + "\n")
        got = len(L.check(f, f.name))
        if got != want:
            print(f"case {i}: {src!r}: {got} finding(s), wanted {want}")
            bad += 1
print("lint_pattern_none_test:", "FAILED" if bad else "ok")
sys.exit(1 if bad else 0)
