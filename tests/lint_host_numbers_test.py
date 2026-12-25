#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/lint_host_numbers.py: no bare atoi / strtol / atof in app/host.c outside the helper.

Fixtures are copies of app/host.c with one edit each. The failure it guards, 2026-12-04 (S3): `param 1 d3.ftype lp`
stored 0 (the filter off) because the host read the word with atoi.

  uv run --no-project python tests/lint_host_numbers_test.py
"""
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools/lint_host_numbers.py"
HOST = (ROOT / "app/host.c").read_text()
DUMP = (ROOT / "app/dump.c").read_text()
ANCHOR = "static int hnum(const char *s)"


def lint(text=None, dump=None):
    if text is None:
        r = subprocess.run([sys.executable, str(TOOL)], cwd=ROOT, capture_output=True, text=True)
        return r.returncode, r.stdout + r.stderr
    with tempfile.TemporaryDirectory(prefix="lint_host_numbers_") as d:
        (Path(d) / "app").mkdir()
        (Path(d) / "app/host.c").write_text(text)
        (Path(d) / "app/dump.c").write_text(DUMP if dump is None else dump)
        r = subprocess.run([sys.executable, str(TOOL), "--root", d], capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def main():
    fails = 0

    def check(name, text, want_fail, dump=None):
        nonlocal fails
        rc, out = lint(text, dump)
        ok = (rc != 0) == want_fail
        print(f"  {'ok  ' if ok else 'FAIL'} {name}" + ("" if ok else f"\n{out}"))
        fails += not ok

    check("the tree passes", None, False)
    check("a bare atoi fails", HOST.replace(ANCHOR, "static int bad(const char *s) { return atoi(s); }\n" + ANCHOR, 1), True)
    check("strtol fails", HOST.replace(ANCHOR, "static long bad(const char *s) { return strtol(s, 0, 0); }\n" + ANCHOR, 1), True)
    check("atof fails", HOST.replace(ANCHOR, "static double bad(const char *s) { return atof(s); }\n" + ANCHOR, 1), True)
    check("split across lines fails", HOST.replace(ANCHOR, "static int bad(const char *s) { return atoi\n(s); }\n" + ANCHOR, 1), True)
    check("a comment naming atoi( passes", HOST.replace(ANCHOR, "/* atoi(s) is what stored 0 */\n" + ANCHOR, 1), False)
    check("a string naming atoi( passes", HOST.replace(ANCHOR, 'static const char *w = "atoi(s)";\n' + ANCHOR, 1), False)
    check("a waived call passes",
          HOST.replace(ANCHOR, "static int ok(const char *s) { return atoi(s); } /* host-numbers: a test */\n" + ANCHOR, 1), False)
    check("the helper's waiver removed fails", HOST.replace("/* host-numbers: the helper itself */", "", 1), True)
    check("an atoi in dump.c fails", HOST, True, DUMP + "\nstatic int bad(const char *s) { return atoi(s); }\n")
    print("all lint_host_numbers cases pass" if not fails else f"{fails} FAILED")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
