#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Henri David
"""fm1.toml bt_audio_jobs as tools/build.py reads it (bta_jobs_flags), and as a build is refused for it: off gives no
flag; on stops the build, with the reason (local fork, 2026-11-28: refused -- bt/br/bt_handoff.h already encodes the
Bluetooth stream off the first core, at block granularity, so the flag's per-frame keep would add the keep ring's
1,280 B of pool for no CPU and no latency: docs/upstream/SYNC.md, round 2026-11-24). The cases under the refusal keep
each shape of the setting, so a narrowed refusal still says which one it lets through, and the CLI cases run a real
build of tests/bta_app: the refusal sits in the common validation, so `bt_audio = false` or a `--host` build cannot
slip past it. Run from the repo root:
  python3 tests/bta_jobs_flags_test.py"""
import importlib
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
build = importlib.import_module("build")

failed = 0


def ok(cond, what):
    global failed
    print(("  ok   " if cond else "  FAIL ") + what)
    failed += not cond


def flags(conf):
    """-> the flags for the fm1.toml settings conf, or the build's stop message"""
    build.CONF = conf
    try:
        return build.bta_jobs_flags()
    except SystemExit as e:
        return f"stop: {e}"


def buffer(v):
    build.CONF = {"bt_audio": True, **({} if v is None else {"bt_audio_buffer": v})}
    try:
        return build.bta_buffer_flags()
    except SystemExit:
        return "stopped"


ok(buffer(None) == [] and buffer(0) == [], "no bt_audio_buffer, or 0: no flag")
ok(buffer(12) == ["-DFM1B_BTA_BUFFER=12"], "bt_audio_buffer = 12: the flag")
ok(buffer(25) == buffer(-1) == buffer("12") == buffer(True) == "stopped", "bt_audio_buffer out of range or not a number: the build stops")

ok(flags({}) == [], "no bt_audio_jobs: no flag")
ok(flags({"cpu2": True, "cpu2_fallback": True}) == [], "bt_audio_jobs off: cpu2 and cpu2_fallback leave the build as it was")
REFUSED = "not taken in this fork"
for conf in ({"bt_audio_jobs": True},
             {"bt_audio_jobs": True, "cpu2": True},
             {"bt_audio_jobs": True, "cpu2": True, "cpu2_fallback": True},
             {"bt_audio_jobs": True, "cpu2": True, "cpu2_fallback": False}):
    got = flags(conf)
    ok(isinstance(got, str) and REFUSED in got,
       f"bt_audio_jobs on {sorted(conf.items())}: the build stops and says why ({got})")
ok(flags({"bt_audio_jobs": False, "cpu2": True}) == [], "bt_audio_jobs = false: no flag, no stop")

# the CLI: a real build of tests/bta_app (its own app.c/app.h), refused before it compiles anything. Both shapes that
# once slipped past the branch-local check: the flag beside bt_audio = false, and a --host build (which never compiles
# the flag at all).
for label, edits in (("bt_audio = false", [("bt_audio = true", "bt_audio = false"), ("licence", "bt_audio_jobs = true\nlicence")]),
                     ("bt_audio = true", [("licence", "bt_audio_jobs = true\nlicence")])):
    d = Path(tempfile.mkdtemp()) / "app"
    shutil.copytree(ROOT / "tests/bta_app", d, ignore=shutil.ignore_patterns("build"))
    t = (d / "fm1.toml").read_text()
    for a, b in edits:
        t = t.replace(a, b, 1)
    (d / "fm1.toml").write_text(t)
    r = subprocess.run([sys.executable, str(ROOT / "tools/build.py"), str(d), "--host"], capture_output=True, text=True,
                       cwd=str(ROOT), env={**os.environ, "PI32V2_LLVM": os.environ.get("PI32V2_LLVM", "")})
    got = (r.stderr or r.stdout).strip().splitlines()[-1] if (r.stderr or r.stdout).strip() else ""
    ok(r.returncode != 0 and REFUSED in got, f"a --host build with bt_audio_jobs and {label}: refused ({got[:60]}...)")

print("bta-jobs-flags: " + ("FAILED" if failed else "all passed"))
sys.exit(1 if failed else 0)
