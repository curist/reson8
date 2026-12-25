#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/perf_read.py's part 0 split refuses a reply whose stage count is not its STAGES': a firmware with more or
fewer profiler stages than this checkout's perf_read would otherwise be read with every later field shifted (the
2026-12-17 probe run read worst 183,879 % and trims 47,763 that way). Its length must be exact: a few stages fewer
would otherwise fit inside a shorter trail's room. An older firmware's shorter trail is read only when declared
(trail=, or PERF_READ_TRAIL).
    tests/perf_read_part0_test.py      exit 0 when it holds"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
import perf_read as pr  # noqa: E402

n, t = len(pr.STAGES), len(pr.TRAIL)
bad = []
whole = [7, 44100] + list(range(1, n + 1)) + list(range(101, 101 + n)) + list(range(201, 201 + t))
s = pr.split_part0(whole)
if s["frames"] != 44100 or s["stage"][pr.STAGES[-1]] != n or s["worst"][pr.STAGES[0]] != 101:
    bad.append(f"whole reply split wrong: {s['frames']} {s['stage'][pr.STAGES[-1]]} {s['worst'][pr.STAGES[0]]}")
if s[pr.TRAIL[-1]] != 200 + t:
    bad.append(f"trail split wrong: {s[pr.TRAIL[-1]]}")
older = pr.split_part0(whole[:-1], trail=t - 1)     # a firmware before the trail's last field, declared: read
if pr.TRAIL[-1] in older or older[pr.TRAIL[0]] != 201:
    bad.append("an older firmware's declared shorter trail is not read as it was")
cases = [(f"{d:+d} stages", [7, 44100] + [0] * (2 * (n + d)) + [0] * t) for d in (13, 1, -1, -6, -13)]
cases.append(("a short trail not declared", whole[:-1]))   # (one word short: as a firmware of another layout would be)
for label, words in cases:
    try:
        pr.split_part0(words)
        bad.append(f"{label}: read without complaint")
    except ValueError as e:
        if "STAGES" not in str(e):
            bad.append(f"{label}: the error does not name STAGES: {e}")
if bad:
    sys.exit("perf_read_part0_test: " + "; ".join(bad))
print("perf_read_part0_test: ok")
