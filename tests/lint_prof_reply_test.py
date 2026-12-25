#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/lint_prof_reply.py: a tool reads PROF part 0 through perf_read.split_part0, never by STAGES-length offsets.

Fixtures are small trees: a tool indexing the reply by `2 + 2 * len(pr.STAGES)` fails at its line; the same line
with a reasoned waiver passes, and with a bare waiver fails; perf_read.py's own split_part0 may use len(STAGES) while
another function in perf_read.py may not. Then the tree's own tools/ passes.

  uv run --no-project python tests/lint_prof_reply_test.py
"""
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools/lint_prof_reply.py"

PERF_READ = '''\
STAGES = ["seq"]


def split_part0(a):
    n = len(STAGES)
    return a[2:2 + n]
'''


def lint(files):
    with tempfile.TemporaryDirectory() as d:
        for name, text in files.items():
            p = Path(d) / name
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text(text)
        r = subprocess.run([sys.executable, str(TOOL), "--root", d], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           text=True)
        return r.returncode, r.stdout


bad = []
rc, out = lint({"tools/perf_read.py": PERF_READ,
                "tools/probe.py": "import perf_read as pr\nv = pr.ask(p, 0)[2 + 2 * len(pr.STAGES) + 1]\n"})
if rc != 1 or "tools/probe.py:2:" not in out:
    bad.append(f"an offset read passed or was misplaced: {rc} {out!r}")
rc, out = lint({"tools/perf_read.py": PERF_READ,
                "tools/probe.py": "v = a[len(STAGES)]  # lint_prof_reply: waived -- a fixture's length, not a reply\n"})
if rc != 0:
    bad.append(f"a reasoned waiver failed: {out!r}")
rc, out = lint({"tools/perf_read.py": PERF_READ, "tools/probe.py": "v = a[len(STAGES)]  # lint_prof_reply: waived\n"})
if rc != 1 or "reason" not in out:
    bad.append(f"a bare waiver passed: {rc} {out!r}")
rc, out = lint({"tools/perf_read.py": PERF_READ + "\n\ndef other(a):\n    return a[2 + len(STAGES)]\n"})
if rc != 1 or "tools/perf_read.py:10:" not in out:
    bad.append(f"perf_read.py outside split_part0 passed: {rc} {out!r}")
rc, out = lint({"tools/perf_read.py": PERF_READ})
if rc != 0:
    bad.append(f"split_part0's own use failed: {out!r}")
r = subprocess.run([sys.executable, str(TOOL)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
if r.returncode != 0:
    bad.append(f"the tree's tools/ fails: {r.stdout!r}")
if bad:
    sys.exit("lint_prof_reply_test: " + "; ".join(bad))
print("lint_prof_reply_test: ok")
