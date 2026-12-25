#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/lint_master_ranges.py: an MS_* index tested from below is bounded above on the same condition (landing 5b's trap)."""
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import lint_master_ranges as L  # noqa: E402

CASES = [
    ("else if (p >= MS_CK3) {", 1),                                       # the trap, as master_set had it
    ("else if (p <= MS_CMIX || p >= MS_CK3) {", 1),                       # an upper bound on the other branch bounds nothing
    ("else if (p <= MS_CMIX || (p >= MS_CK3 && p <= MS_CX4)) {", 0),
    ("if (a > MS_CX4 && a < NMS)", 0),
    ("if (a >= MS_CK3 ||\n    a == 3)", 1),
    ("if (v > MS_FILT_OFF + 2)", 0),                                      # a value constant, not an index
    ("/* a >= MS_CK3 in prose */ x = 1;", 0),
    ("if (p >= MS_DFILT) { /* master-range: open -- the last group, by design */", 0),
    # the reversed forms (69 §5b.6: the lint passed them before)
    ("else if (MS_CK3 <= p) {", 1),                                       # the trap, written the other way round
    ("else if (MS_CX4 < p) {", 1),
    ("else if (MS_CK3 <= p && p <= MS_CX4) {", 0),
    ("else if (p >= MS_CK3 && MS_CX4 >= p) {", 0),                        # a reversed upper bound
    ("else if (MS_CX4 < p && NMS > p) {", 0),
    ("else if (p <= MS_CMIX || MS_CK3 <= p) {", 1),
    ("if (v << MS_SHIFT_BITS)", 0),                                       # a shift, not a comparison
    # a continuation line that starts with the operator (the lint joined only a line ending with one)
    ("if (a >= MS_CK3\n    || a == 3)", 1),
    ("if (a >= MS_CK3\n    && a <= MS_CX4)", 0),
    ("if (a <= MS_CX4\n    && a >= MS_CK3)", 0),                          # the bound on the line before
    ("if (a <= MS_CX4 &&\n    a >= MS_CK3)", 0),
    ("if (a <= MS_CX4\n    || a >= MS_CK3)", 1),
    ("if (a >= MS_CK3 && a <= MS_CX4\n    || a >= MS_DFILT)", 1),            # the second branch's own: open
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
print("lint_master_ranges_test:", "FAILED" if bad else "ok")
sys.exit(1 if bad else 0)
