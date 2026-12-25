#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/lint_pattern_copy.py: a track pattern is never assigned or memcpy'd whole (2026-12-06: two patterns would name one
page of the pool). The cases are the sites the page pool's landing found, spelled as they were."""
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import lint_pattern_copy as L  # noqa: E402

CASES = [
    # PASTE PATTERN, COPY TO EMPTY: a pattern assigned from another
    ("static void f(void)\n{\n    pats.pat[trk][pt] = pats.pat[clip_trk][clip_pat];\n}", 1),
    ("static void f(void)\n{\n    pats.pat[trk][to] = pats.pat[trk][from];\n}", 1),
    # KEEP AS PATTERN: a buffer assigned in
    ("static void f(void)\n{\n    static tpat_t out;\n    pattern_woven(&pats, &out, a, 0, b, 0, 0);\n    pats.pat[trk][to] = out;\n}", 1),
    # the host's weave
    ("static void f(void)\n{\n    static tpat_t out;\n    tpat_t *d = pat_or_die(w[1], w[2]);\n    *d = out;\n}", 1),
    ("void pattern_woven(patterns_t *P, tpat_t *out, const tpat_t *a)\n{\n    *out = *a;\n}", 1),
    # a memcpy of a pattern
    ("void f(tpat_t *tp)\n{\n    memcpy(dst, tp, sizeof(tpat_t));\n}", 1),
    ("void f(tpat_t *tp, tpat_t *u)\n{\n    memcpy(u, tp, sizeof *tp);\n}", 1),
    # not patterns: a step, a lane, a pointer moved, a field, a comparison
    ("void f(step_t *out, const step_t *a)\n{\n    *out = *a;\n}", 0),
    ("void f(void)\n{\n    pats.lane[d] = pats.lane[k];\n}", 0),
    ("void f(void)\n{\n    tpat_t *tp = &pats.pat[t][p];\n    tp->scale = 1;\n    if (tp == &pats.pat[t][q])\n        return;\n}", 0),
    ("void f(tpat_t *tp)\n{\n    int n = tp_len(tp);\n    pats.pat[t][p].nst = 3;\n}", 0),
    ("void weave_step(step_t *out)\n{\n}\nvoid pattern_woven(patterns_t *P, tpat_t *out)\n{\n    zero(out, 4);\n}", 0),
    # prose and a waiver
    ("void f(void)\n{\n    /* pats.pat[a][b] = pats.pat[c][d]; */\n}", 0),
    ("void f(void)\n{\n    /* pattern-copy: own -- a scratch that never names a page */\n    pats.pat[t][p] = zero_pat;\n}", 0),
    # pat_copy itself
    ("int pat_copy(patterns_t *P, tpat_t *dst, const tpat_t *src)\n{\n    *dst = *src;\n    return 0;\n}", 0),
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
print("lint_pattern_copy_test:", "FAILED" if bad else "ok")
sys.exit(1 if bad else 0)
