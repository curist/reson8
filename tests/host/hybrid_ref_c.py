#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tests/fixtures/hybrid_ref.json as a C header for the voice's test (tests/host/hybrid_test.c): the Python twin's
windows, so the C renderer is compared against the numbers the calibration tool committed, never against numbers
transcribed by hand.
  tests/host/hybrid_ref_c.py OUT.h      (tests/host/hybrid_test.sh runs it; Python's standard library only)"""
import json
import pathlib
import sys

REF = pathlib.Path(__file__).resolve().parents[2] / "tests" / "fixtures" / "hybrid_ref.json"


def cfloat(v):
    """a C float literal (a bare 1f is not one)"""
    s = f"{float(v):.6g}"
    return s + "f" if ("." in s or "e" in s or "E" in s) else s + ".0f"


def main(out):
    ref = json.loads(REF.read_text())
    cases = ref["cases"]
    lines = ["/* SPDX-License-Identifier: MPL-2.0 */",
             "/* Generated from tests/fixtures/hybrid_ref.json by tests/host/hybrid_ref_c.py: tools/hybrid_cal.py's",
             " * render_record windows for the voice's test. Do not edit. */",
             "#ifndef HYBRID_REF_H",
             "#define HYBRID_REF_H",
             "typedef struct { int midi, vel, root, x0, x1; float before_db, after_db; int n_at;"
             " float at[8], at_db[8]; } ref_case_t;",
             "static const ref_case_t REF_CASES[] = {"]
    for c in cases:
        at = ", ".join(cfloat(v) for v in c["at"])
        at_db = ", ".join(cfloat(v) for v in c["at_db"])
        row = (f"    {{{c['midi']}, {c['vel']}, {c['root']}, {c['x0']}, {c['x1']}, {cfloat(c['before_db'])}, "
               f"{cfloat(c['after_db'])}, {len(c['at'])}, ")
        lines.append(row + "{" + at + "}, {" + at_db + "}},")
    lines += ["};", f"#define REF_NCASES {len(cases)}", "#endif"]
    pathlib.Path(out).write_text("\n".join(lines) + "\n")
    print(f"hybrid_ref.h: {len(cases)} cases")


if __name__ == "__main__":
    main(sys.argv[1])
