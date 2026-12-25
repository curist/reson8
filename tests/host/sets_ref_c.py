#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Every region set's committed reference fixture as a C header for the voice's test (tests/host/hybrid_test.c), so the
C renderer is compared against the numbers tools/hybrid_cal.py committed for that set, never against numbers transcribed
by hand — the same gate the builtin piano gets from tests/host/hybrid_ref_c.py, and the design's "the C voice against
the Python reference per set" (docs/superpowers/specs/2026-11-18-hybrid-held-instruments-design.md §9).

A set is one of tools/instruments.py's that is not builtin and whose `ref` fixture exists; its cases are the fixture's
(tools/hybrid_cal.reference): a note's 10 ms windows either side of the crossfade, and 50 ms from each of `at`.

  tests/host/sets_ref_c.py OUT.h      (tests/host/hybrid_test.sh runs it; Python's standard library only)"""
import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import instruments  # noqa: E402


def cfloat(v):
    """a C float literal (a bare 1f is not one)"""
    s = f"{float(v):.6g}"
    return s + "f" if ("." in s or "e" in s or "E" in s) else s + ".0f"


def main(out):
    sets, missing = [], []
    for spec in instruments.SETS:
        if spec["builtin"]:
            continue
        p = ROOT / "tests" / "fixtures" / spec["ref"]
        if not p.exists():                            # (a region set without a fixture is outside the gate: refuse, never skip)
            missing.append(p.relative_to(ROOT))
            continue
        sets.append((spec, json.loads(p.read_text())))
    if missing:
        sys.exit(f"sets_ref: {len(missing)} region set(s) have no fixture: {', '.join(map(str, missing))} -- run "
                 f"tools/hybrid_cal.py --set <name> for each (the voice's test would otherwise pass without them)")
    lines = ["/* SPDX-License-Identifier: MPL-2.0 */",
             "/* Generated from tests/fixtures/<set>_ref.json by tests/host/sets_ref_c.py: tools/hybrid_cal.py's",
             " * render_record windows for every region set, for the voice's test. Do not edit. */",
             "#ifndef SETS_REF_H",
             "#define SETS_REF_H",
             "typedef struct { int identity; const char *name; int midi, vel, root, x0, x1; float before_db, after_db;",
             "                 int n_at; float at[8], at_db[8]; } set_ref_case_t;",
             "static const set_ref_case_t SET_REF_CASES[] = {"]
    n = 0
    for spec, ref in sets:
        for c in ref["cases"]:
            at = ", ".join(cfloat(v) for v in c["at"])
            at_db = ", ".join(cfloat(v) for v in c["at_db"])
            lines.append(f"    {{{spec['identity']}, \"{spec['name']}\", {c['midi']}, {c['vel']}, {c['root']}, "
                         f"{c['x0']}, {c['x1']}, {cfloat(c['before_db'])}, {cfloat(c['after_db'])}, {len(c['at'])}, "
                         "{" + at + "}, {" + at_db + "}},")
            n += 1
    lines += ["};", f"#define SET_REF_NCASES {n}", f"#define SET_REF_NSETS {len(sets)}", "#endif"]
    pathlib.Path(out).write_text("\n".join(lines) + "\n")
    print(f"sets_ref.h: {n} cases over {len(sets)} sets: {', '.join(s['name'] for s, _ in sets)}")


if __name__ == "__main__":
    main(sys.argv[1])
