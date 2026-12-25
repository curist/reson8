#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The gate's first open step after a count-in (tests/scenarios/gate_countin.xy; spec 2026-12-16 section 1.2): in a
run's LOOM_SONG_LOG=1 log and its LOOM_MIX_DUMP, the downbeat is the transport's first stretch (its first T line, place
0); the gate's step 1 must rise within a frame of it and the step before it -- the place running on through the
count-in -- must be shut.

The dump is the master's output, which comes out of X0X's limiter MST_LA frames late (dsp/fx.c, read from the source),
so the downbeat's frame d is heard at d + MST_LA. Checked there: the first frame over SHUT (either side, |x|) from the
start of the step before on is within a frame of it, and the sound after it rises past RISE within a step's open part;
every frame of the step before (from where the place enters it, a step being a sixteenth at 1/16) is at most SHUT.
The downbeat must fall inside a block (a count-in's last sixteenth mid-block: the case the place's cut is for).

    gate_edge.py LOG DUMP [LABEL]     (LABEL: named in the result's line, e.g. "look-ahead on")"""
import re
import struct
import sys

BLOCK = 256
SHUT = 1e-6                 # (the gate shut: its one-pole at 0.4 ms has fallen ~30 time constants in a tenth of a step)
RISE = 1e-3


def main(argv):
    if len(argv) not in (3, 4):
        sys.exit(__doc__.splitlines()[-1].strip())
    tag = f" ({argv[3]})" if len(argv) == 4 else ""
    with open("app/dsp/fx.c") as f:
        m = re.search(r"^#define MST_LA (\d+)", f.read(), re.M)
    if not m:
        sys.exit("FAIL no MST_LA in app/dsp/fx.c (the limiter's delay)")
    la = int(m.group(1))
    st = []
    with open(argv[1]) as f:
        for line in f:
            w = line.split()
            if len(w) == 7 and w[0] == "song":
                st.append((int(w[1]), float(w[2]), float(w[3]), w[4], w[6]))
    i = next((k for k, s in enumerate(st) if s[4] == "T"), None)
    if i is None or i == 0:
        sys.exit(f"FAIL gate_countin{tag}: {argv[1]}: no transport stretch after a run-on one"
                 " (the count-in's downbeat)")
    d = st[i][0]
    if st[i][3] != "00000000":
        sys.exit(f"FAIL gate_countin{tag}: the transport's first stretch (frame {d}) has place {st[i][1]}, not 0")
    if d % BLOCK == 0:
        sys.exit(f"FAIL gate_countin{tag}: the downbeat (frame {d}) is a block's first frame: the case wanted is"
                 " inside a block")
    f0, p0, inc, _, _ = st[i - 1]                     # (the run-on stretch the downbeat cuts)
    if st[i - 1][4] != "R":
        sys.exit(f"FAIL gate_countin{tag}: the stretch before the downbeat (frame {f0}) is not a run-on one")
    pd = p0 + (d - f0) * inc                          # (where the run-on place would be at d)
    step = int(pd) % 16
    start = f0 + int((int(pd) - p0) / inc) + 1        # (the first frame in the step before, by the run-on place)
    if pd - int(pd) < 1e-3:
        sys.exit(f"FAIL gate_countin{tag}: the run-on place at the downbeat ({pd:.4f}) is at a step's edge: no step"
                 " before to see")
    with open(argv[2], "rb") as f:
        raw = f.read()
    n = len(raw) // 8
    e = d + la
    if n < e + 2000:
        sys.exit(f"FAIL gate_countin{tag}: the dump ends at frame {n}, before the downbeat's sound ({e}) and a"
                 " step on")
    j = i - 1
    while j > 0 and st[j - 1][4] == "R":
        j -= 1
    if start < st[j][0]:
        sys.exit(f"FAIL gate_countin{tag}: the step before the downbeat starts at {start}, before the place's"
                 f" run on ({st[j][0]})")
    lo = start + la

    def mag(k):
        a, b = struct.unpack_from("<ff", raw, 8 * k)
        return max(abs(a), abs(b))

    loud = max(mag(k) for k in range(lo, e - 1))
    first = next((k for k in range(lo, n) if mag(k) > SHUT), None)
    peak = max(mag(k) for k in range(e, e + 2000))
    if loud > SHUT:
        sys.exit(f"FAIL gate_countin{tag}: the step before the downbeat (step {step + 1}, frames {lo - la}.."
                 f"{d - 2}) not shut: {loud:.3g}")
    if first is None or abs(first - e) > 1:
        sys.exit(f"FAIL gate_countin{tag}: the first open step rises at frame {first and first - la}, not within a"
                 f" frame of the downbeat {d}")
    if peak < RISE:
        sys.exit(f"FAIL gate_countin{tag}: the first open step does not open: its peak {peak:.3g}")
    print(f"  ok   gate_countin{tag}: the downbeat at frame {d} ({d % BLOCK} into its block): the gate's step 1"
          f" rises at {first - la} (heard {first}, the limiter's {la} later), peak {peak:.3f}; the step before"
          f" (step {step + 1}, the place {pd:.4f} run on) shut from {lo - la}, at most {loud:.1g}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
