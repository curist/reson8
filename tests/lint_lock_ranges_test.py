#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/lint_lock_ranges.py: a function that writes a lane's value ranges it by lock_range, not a tp_info_t (2026-12-04's trap);
an aux knob's top comes from aux_top, the table lock_range reads (2026-12-05's)."""
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import lint_lock_ranges as L  # noqa: E402

CASES = [
    # the trap, as patterns_clamp had it: two reads of ->hi in a function that writes the lane
    ("void f(lane_t *l)\n{\n    const tp_info_t *i = tp_info_par(l->param, par);\n"
     "    if (l->val[0] > i->hi)\n        l->val[0] = i->hi;\n}", 2),
    ("void f(void)\n{\n    pats.lane[d].val[i] = (uint8_t)clampi(v, in->lo, in->hi);\n}", 2),
    ("void f(lane_t *l)\n{\n    int lo, hi;\n    lock_range(t, p, &lo, &hi);\n    l->val[0] = (uint8_t)clampi(v, lo, hi);\n}", 0),
    ("void f(void)\n{\n    int n = in->hi + 1;\n    if (l->val[0] == 3)\n        x = 1;\n}", 0),   # (a comparison writes nothing)
    ("void f(void)\n{\n    /* in->hi in prose */\n    l->val[0] = 1;\n}", 0),
    ("void f(void)\n{\n    l->val[0] = clampi(v, 0, in->hi);   /* lock-range: own -- an instrument's alone */\n}", 0),
    ("void f(void)\n{\n    return in->hi;\n}\nvoid g(void)\n{\n    l->val[0] = 1;\n}", 0),   # (another function's range)
    # the second rule (2026-12-05): an aux knob's top inline, as aux_knob, glfo_knob and throws_knob had it
    ("static void aux_knob(int trk, int k, int32_t e)\n{\n    if (trk == AUX_BRAIN)\n        hi = 11;\n"
     "    set_tp(trk, p, clampi(par[p] + e, 0, hi));\n}", 1),
    ("void g(int k)\n{\n    set_tp(AUX_BRAIN, P[k],\n           clampi(g[P[k]] + d, 0, HI[k]));\n}", 1),
    ("void g(void)\n{\n    set_tp(AUX_PUNCH, TP_E1, clampi(v, 0, 1));\n}", 1),
    ("void g(void)\n{\n    set_tp(AUX_BRAIN, P[k], clampi(v, 0, aux_top(AUX_BRAIN, P[k])));\n}", 0),
    ("void g(void)\n{\n    set_tp(AUX_BRAIN, TP_P1, w + 1);\n}", 0),   # (no clamp: a key's own value)
    ("void g(void)\n{\n    set_tp(t, q, clampi(v, 0, NPM - 1));\n}", 0),   # (an instrument's, not an aux_* function)
    ("void g(void)\n{\n    /* lock-range: own -- the latch's two states */\n    set_tp(AUX_PUNCH, TP_E1, clampi(v, 0, 1));\n}", 0),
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
print("lint_lock_ranges_test:", "FAILED" if bad else "ok")
sys.exit(1 if bad else 0)
