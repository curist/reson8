#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/perf_read.py's split of a probe build's part 7 (XY_VPROF=1): [core][engine][bucket] differences, both cores
summed, as % of one core over the frames; an engine with no time is left out; counters wrap.
    tests/perf_read_vprof_test.py      exit 0 when it holds"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
import perf_read as pr  # noqa: E402

E, B = 9, len(pr.VP_BUCKETS)                        # (synth.h NENGINE, VP_N)
frames = 44100                                      # one second: 24e6 ticks a core
a = [0] * (2 * E * B)
b = [0] * (2 * E * B)
b[(0 * E + 3) * B + 0] = 2_400_000                  # pm's engine, core 0: 10 %
b[(1 * E + 3) * B + 0] = 1_200_000                  # and core 1: 5 %
a[(1 * E + 3) * B + 2] = 0xFFFFFF00                 # pm's loop, core 1, across the wrap: 240,256 ticks = 1.0011 %
b[(1 * E + 3) * B + 2] = 240_000
b[(1 * E + 8) * B + 1] = 480_000                   # h1's sub-blocks, core 1: 2 %
b[(0 * E + 6) * B + 3] = 600_000                   # vox's chunk-fresh, core 0: 2.5 %
b[(1 * E + 6) * B + 4] = 360_000                   # vox's chunk-held, core 1: 1.5 %
s = pr.vprof_split(a, b, frames)
bad = []
if set(s) != {"pm", "h1", "vox"}:
    bad.append(f"engines {set(s)}")
if s.get("h1", {}).get("sub") != 2.0:
    bad.append(f"h1 sub {s.get('h1')}")
if abs(s["pm"]["eng"] - 15.0) > 1e-9:
    bad.append(f"pm eng {s['pm']['eng']}")
if abs(s["pm"]["loop"] - 100.0 * 240_256 / 24e6) > 1e-9:
    bad.append(f"pm loop {s['pm']['loop']}")
if s.get("vox", {}).get("chunk-fresh") != 2.5 or s.get("vox", {}).get("chunk-held") != 1.5:
    bad.append(f"vox {s.get('vox')}")
if "pm eng 15.00" not in pr.vprof_text(s):
    bad.append(pr.vprof_text(s))
core0 = [0, 0, 0, 2_400_000, 0, 0, 2_400_000, 0, 480_000, 720_000]
core1 = [0, 0, 0, 1_200_000, 0, 0, 1_200_000, 0, 240_000, 960_000]
end = {"frames": frames, "stage": dict.fromkeys(pr.STAGES, 0), "worst": dict.fromkeys(pr.STAGES, 0),
       "drum": [], **dict.fromkeys(pr.TRAIL, 0)}
start = dict(end, frames=0, eng=[[0] * 10, [0] * 10])
end["eng"], end["vworst"] = pr.engine_profile(core0 + core1 + [1000, 8, 256])
split = pr.diff(start, end)
if split["eng0"] != {"pm": 10.0, "h1": 2.0, "vox": 10.0, "chunk": 3.0}:
    bad.append(f"part 1 core 0 {split['eng0']}")
if split["eng1"] != {"pm": 5.0, "h1": 1.0, "vox": 5.0, "chunk": 4.0}:
    bad.append(f"part 1 core 1 {split['eng1']}")
if split["vworst"][1:] != ("h1", 256):
    bad.append(f"part 1 slowest voice {split['vworst']}")
for x in bad:
    print("FAIL: " + x)
print("ok: perf_read's vprof split" if not bad else "", end="\n" if not bad else "")
sys.exit(1 if bad else 0)
