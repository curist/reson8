#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The host tools that walk GLO's pages on a unit name them in a list of their own (GLO = [...]): it must be the
firmware's, the pages app/pages/'s GLP turns through (its P_* entries named by PAGE_NAME, in the page enum's order).
Why: GLO's Tempo page left the firmware (e12c171a, tap tempo on Arrange) and two such lists kept it, so
tools/measure_load.sh counted its turns to Debug one page off and could not reach the load readout on the unit
(2026-11-25, the h1 landing's measurement). Then FX I and FX II joined GLO (the effects list, 2026-11-29) through GLP,
not through the enum's order, and this rule, which read PAGE_NAME from "Mix" on, passed both stale lists: measure_load
could not find Debug on unit 1 (2026-12-02, the bus meter's A/B). A tool with such a list goes in TOOLS.
    tools/lint_glo_pages.py"""
import ast
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import csrc  # noqa: E402

R = Path(__file__).resolve().parents[1]
TOOLS = ["tools/measure_load.sh", "tools/demos/device_load.py"]


def firmware():
    src = csrc.unit(R / "app/pages/pages.c")
    m = re.search(r"PAGE_NAME\[NPAGES\]\s*=\s*\{(.*?)\};", src, re.S)
    names = re.findall(r'"([^"]*)"', m.group(1))
    e = re.search(r"enum\s*\{\s*(P_ARRANGE\b.*?)\bNPAGES\s*\}", src, re.S)
    enum = re.findall(r"\bP_\w+", e.group(1))
    g = re.search(r"\bGLP\[\d+\]\s*=\s*\{(.*?)\};", src, re.S)
    if len(enum) != len(names) or not g:
        raise SystemExit(f"lint_glo_pages: app/pages/ changed shape: {len(enum)} pages in the enum, {len(names)} "
                         f"names, GLP {'found' if g else 'not found'}")
    return [names[enum.index(p)] for p in re.findall(r"\bP_\w+", g.group(1))]


def main():
    want, bad = firmware(), 0
    for t in TOOLS:
        m = re.search(r"^GLO = (\[.*?\])", (R / t).read_text(), re.M)
        got = ast.literal_eval(m.group(1)) if m else None
        if got != want:
            print(f"lint_glo_pages: {t}: GLO = {got}, the firmware's pages are {want}")
            bad = 1
    if not bad:
        print(f"GLO pages: {len(TOOLS)} tools name the firmware's {len(want)}.")
    return bad


if __name__ == "__main__":
    sys.exit(main())
