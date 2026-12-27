#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/lint_ms_stamp.py: a millisecond clock ORed with 1 fails; ms_stamp, flag bits and the tree pass.

  uv run --no-project python tests/lint_ms_stamp_test.py
"""
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools/lint_ms_stamp.py"


def lint(root):
    r = subprocess.run([sys.executable, str(TOOL), "--root", str(root)], stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT, text=True)
    return r.returncode, r.stdout


def fixture(line, rel="app/x.c"):
    with tempfile.TemporaryDirectory() as d:
        p = Path(d) / rel
        p.parent.mkdir(parents=True)
        p.write_text(f"void f(void)\n{{\n    {line}\n}}\n")
        return lint(d)


BAD = ("t = plat_ms() | 1u;", "t = fm1_ms | 1u;", "t = fm1_ms|1;", "t = (plat_ms() + ms) | 1u;",
       "t = plat_ms() + ms | 1u;", "t = ((uint32_t)fm1_ms) | 0x1u;", "t = x ? x : plat_ms() | 1u;",
       "t = (plat_ms() | (1u));", "t = 1u | plat_ms();", "t = 1 | (fm1_ms + 5u);", "f(a, plat_ms() | 1U);",
       "t = plat_ms() |\n        1u;", "fm1_ms |= 1u;")
GOOD = ("t = ms_stamp(plat_ms());", "t = ms_stamp(fm1_ms + ms);", "t = (ms - 1u) | 1u;", "bits = 1u << a | 1u;",
        "bits = 1u | 1u << a;", "t = plat_ms(), bits = a | 1u;", "if (fm1_ms > t || 1) f();",
        "if (plat_ms() - t > 9u && (a | 1u)) f();", "t = plat_ms() | 10u;", "t = plat_ms() | 2u;",
        "/* plat_ms() | 1u */ t = 0;", 'say("fm1_ms | 1u");',
        "seed = plat_ms() | 1u;   /* lint_ms: a random seed, never compared with the clock */")

bad = []
for rel in ("app/x.c", "base/lib/x.h"):
    rc, out = fixture("t = plat_ms() | 1u;", rel)
    if rc != 1 or f"{rel}:3:" not in out or "ms_stamp" not in out:
        bad.append(f"{rel}: rc {rc}, output {out!r}")
for line in BAD:
    rc, out = fixture(line)
    if rc != 1 or "app/x.c:3:" not in out:
        bad.append(f"passed {line!r}: rc {rc}, output {out!r}")
for line in GOOD:
    rc, out = fixture(line)
    if rc != 0:
        bad.append(f"failed {line!r}: {out!r}")
for line, needle in (("seed = plat_ms() | 1u;   /* lint_ms: */", "no reason"), ("t = 0;   /* lint_ms: old */", "drop it")):
    rc, out = fixture(line)
    if rc != 1 or needle not in out:
        bad.append(f"waiver {line!r}: rc {rc}, output {out!r}")
rc, out = lint(ROOT)
if rc != 0:
    bad.append(f"the tree: {out!r}")

if bad:
    sys.exit("lint_ms_stamp_test: " + "\n".join(bad))
print("lint_ms_stamp_test: ok")
