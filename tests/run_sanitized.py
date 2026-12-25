#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""make test-san: every scenario in a simulator built with AddressSanitizer and UndefinedBehaviorSanitizer.

    tests/run_sanitized.py            every scenario (tests/scenarios/*.xy)
    tests/run_sanitized.py NAME...    those alone

It fails on a sanitizer's report, a crash or a hang, and on nothing else. What a scenario expects is make test's to
check: this simulator is several times slower, the engine's overload guard reads the host's own clock, and so some
expectations of load do not hold here. Alignment is left out: the pools are aligned for the FM-1's 4-byte pointers, and
a 64-bit host wants 8.

The simulator is build/san/host/reson8_host, beside make test's and never in its place; outputs in build/san/out/.
TEST_JOBS: how many at once (default: every core but one)."""
import os
import re
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SAN = ROOT / "build/san"
HOST = SAN / "host/reson8_host"
FLAGS = "-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize=alignment"
REPORT = re.compile(r"runtime error: .*|ERROR: AddressSanitizer.*")
TIMEOUT = 180


def build():
    SAN.mkdir(parents=True, exist_ok=True)
    cc = SAN / "cc"
    cc.write_text('#!/bin/sh\nexec %s "$@" %s\n' % (os.environ.get("HCC_CC", "cc"), FLAGS))
    cc.chmod(0o755)
    env = dict(os.environ, CC=str(cc), FM1B_OUT=str(SAN))
    r = subprocess.run([os.environ.get("PYTHON", "python3"), "base/tools/build.py", "app", "--host"], cwd=ROOT, env=env,
                       capture_output=True, text=True)
    if r.returncode or not HOST.exists():
        sys.exit("run_sanitized: the simulator did not build\n" + (r.stdout + r.stderr)[-3000:])


def fixtures():
    """the backups two scenarios restore (tests/run_tests.sh makes the same)"""
    (ROOT / "build/gen").mkdir(parents=True, exist_ok=True)
    for name, more in (("empty.bkp", []), ("backup_v1.bkp", ["1"])):
        subprocess.run([sys.executable, "tools/loom_empty_backup.py", "build/gen/" + name, *more], cwd=ROOT, check=True,
                       capture_output=True)


def run(xy):
    out = SAN / "out" / xy.stem
    out.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, ASAN_OPTIONS="detect_leaks=0", UBSAN_OPTIONS="print_stacktrace=1")
    try:
        r = subprocess.run([str(HOST), str(xy), str(out)], cwd=ROOT, env=env, capture_output=True, text=True,
                           errors="replace", timeout=TIMEOUT)
    except subprocess.TimeoutExpired:
        return xy.stem, ["no end after %d s" % TIMEOUT]
    text = r.stdout + r.stderr
    (SAN / "out" / (xy.stem + ".log")).write_text(text)
    bad = sorted({ln.replace(str(ROOT) + "/", "") for ln in text.splitlines() if REPORT.search(ln)})
    if not bad and r.returncode < 0:
        bad = ["killed by signal %d" % -r.returncode]
    return xy.stem, bad


def main():
    names = sys.argv[1:]
    xys = [ROOT / "tests/scenarios" / (n + ".xy") for n in names] or sorted((ROOT / "tests/scenarios").glob("*.xy"))
    missing = [x.stem for x in xys if not x.exists()]
    if missing or not xys:
        sys.exit("run_sanitized: no scenario " + " ".join(missing))
    t0 = time.time()
    build()
    fixtures()
    t1 = time.time()
    failed = {}
    with ThreadPoolExecutor(int(os.environ.get("TEST_JOBS") or max(1, (os.cpu_count() or 2) - 1))) as ex:
        for name, bad in ex.map(run, xys):
            if bad:
                failed[name] = bad
                print("  FAIL %s (build/san/out/%s.log)\n       %s" % (name, name, "\n       ".join(bad[:5])))
    print("  sanitized: %d scenarios, %d with a report; built in %.0f s, run in %.0f s"
          % (len(xys), len(failed), t1 - t0, time.time() - t1))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
