#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/lint_deadline.py: a millisecond deadline compared with the clock, or a signed age of it, fails in app/; ages,
to_come and the tree pass.

  uv run --no-project python tests/lint_deadline_test.py
"""
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools/lint_deadline.py"


def lint(root):
    r = subprocess.run([sys.executable, str(TOOL), "--root", str(root)], stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT, text=True)
    return r.returncode, r.stdout


def fixture(line, rel="app/x.c"):
    with tempfile.TemporaryDirectory() as d:
        p = Path(d) / rel
        p.parent.mkdir(parents=True)
        p.write_text(f"static void f(void)\n{{\n    {line}\n}}\n")
        (Path(d) / "app").mkdir(exist_ok=True)
        (Path(d) / "app/y.c").write_text("int y;\n")
        return lint(d)


BAD = ("t = plat_ms() < ui.msg_until;", "if (plat_ms() >= s->until) t = 0;", "t = until > plat_ms();",
       "t = ui.until <= plat_ms();", "t = (plat_ms()) < until;", "t = (uint32_t)plat_ms() < until;",
       "t = plat_ms() + 5u < until;", "t = until > (plat_ms() + 5u);", "return plat_ms() < until;",
       "t = a && plat_ms() < u[1] ? 1 : 0;", "if (plat_ms() <\n        until) t = 0;",
       "t = (int32_t)(until - plat_ms()) > 0;", "x = (float)(int32_t)(plat_ms() - mv_sus) * 2.0f;",
       "uint32_t now = plat_ms(); t = now < until;", "uint32_t now = plat_ms(), dt = 0; t = (int32_t)(until - now) > 0;",
       "uint32_t now; now = plat_ms(); if (until >= now) t = 0;")
GOOD = ("t = plat_ms() - t0 < 100u;", "t = 100u > plat_ms() - t0;", "t = plat_ms() - s->t0 >= N_MS;",
        "t = (uint32_t)(plat_ms() - t0) < 100u;", "uint32_t now = plat_ms(); t = now - t0 < 100u;",
        "t = plat_ms() % 600u >= 400u;", "t = to_come(ui.msg_until);", "ui.t = plat_ms(); t = ui.t < 3;",
        "uint32_t now = plat_ms(); t = s->now < 3;", "t = (int32_t)(a - b) > 0; u = plat_ms();",
        "t = (int32_t)plat_ms();", "t = a << plat_ms();", "t = f(plat_ms()) < 3;", "uint32_t now = other(); t = now < u;",
        "/* plat_ms() < until */ t = 0;", 'say("plat_ms() < until");',
        "t = plat_ms() < 5000u;   /* lint_deadline: the first five seconds, and each wrap's: a hint only */")

bad = []
for rel in ("app/x.c", "app/pages/x.h"):
    rc, out = fixture("t = plat_ms() < until;", rel)
    if rc != 1 or f"{rel}:3:" not in out or "to_come" not in out:
        bad.append(f"{rel}: rc {rc}, output {out!r}")
for line in BAD:
    rc, out = fixture(line)
    if rc != 1 or "app/x.c:3:" not in out:
        bad.append(f"passed {line!r}: rc {rc}, output {out!r}")
for line in GOOD:
    rc, out = fixture(line)
    if rc != 0:
        bad.append(f"failed {line!r}: {out!r}")
for line, needle in (("t = plat_ms() < u;   /* lint_deadline: */", "no reason"),
                     ("t = 0;   /* lint_deadline: old */", "drop it")):
    rc, out = fixture(line)
    if rc != 1 or needle not in out:
        bad.append(f"waiver {line!r}: rc {rc}, output {out!r}")
rc, out = fixture("t = plat_ms() < until;", "base/template/x.c")   # (the samples are upstream's: not this rule's)
if rc != 0:
    bad.append(f"base/: rc {rc}, output {out!r}")
with tempfile.TemporaryDirectory() as d:
    rc, out = lint(d)
    if rc != 1:
        bad.append(f"no source: rc {rc}, output {out!r}")
rc, out = lint(ROOT)
if rc != 0:
    bad.append(f"the tree: {out!r}")

if bad:
    sys.exit("lint_deadline_test: " + "\n".join(bad))
print("lint_deadline_test: ok")
