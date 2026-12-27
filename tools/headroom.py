#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The integer sinks' headroom (data-centric render spec 1.4 and 5): each contribution kind's largest peak, over every
peaks file given (LOOM_PEAKS: dsp_hash's cases and the demo scores through the simulator), against its sink's limit.

A sink at Q8.q holds a sample times 2^q in an int32; its contribution limit is just under range / 24 = 2^(26.41 - q) in samples (fixq.h
FQ_LIM_RAW: 24 contributions within it cannot wrap). The check fails when a kind's peak passes a quarter of its sink's
limit (12 dB of margin), or half on a sink marked finer (fixq.h `#define FQ_<SINK>_FINER 1`: the sends' path when a
recursive effect needs it, spec 1.4). The pick, printed for each kind and sink, is spec 1.4's rule: the finest Q, on the
ladder Q7.25 .. Q12.20, whose limit is at least four times the peak; kinds into one sink share the sink's pick (the
coarsest of theirs). A kind with no notes is not measured (its sink is not integer yet) and is only said so.

    tools/headroom.py PEAKS...        (tests/host/headroom_test.sh: dsp_hash and the worst cases, make test's headroom;
                                       every demo song with make lint-headroom)
"""
import math
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FIXQ = ROOT / "app/dsp/fixq.h"
EXIT_MARGIN = 3                                  # (a kind past its margin: distinct from usage and file errors, 2, and a crash, 1)
LADDER = range(25, 19, -1)                       # Q7.25 (limit 4) .. Q12.20 (limit 128), finest first
SINK = {"trk": "FQ_TRK", "grp": "FQ_GRP", "snd": "FQ_SND"}


def scales(text):
    """{sink: (q, finer)} from fixq.h's enum and its FQ_<SINK>_FINER marks"""
    out = {}
    for sink, name in SINK.items():
        m = re.search(rf"\b{name}\s*=\s*(\d+)", text)
        if not m:
            raise SystemExit(f"headroom: {FIXQ}: no {name} = N (the sinks' scales are read from it)")
        finer = re.search(rf"^\s*#\s*define\s+{name}_FINER\s+1\b", text, re.M) is not None
        out[sink] = (int(m.group(1)), finer)
    return out


def limit(q):
    return 89478400.0 * 2.0 ** -q      # (FQ_LIM_RAW)


def pick(peak):
    """the finest q whose limit is at least four times the peak (None: past Q12.20's)"""
    for q in LADDER:
        if limit(q) >= 4.0 * peak:
            return q
    return None


def qname(q):
    return f"Q{32 - q}.{q}" if q is not None else "none (past Q12.20)"


def main(argv):
    if not argv:
        print(__doc__.strip().splitlines()[-1])
        return 2
    sc = scales(FIXQ.read_text())
    peaks = {}                                    # (kind, sink) -> (peak, notes, the file it came from)
    for p in argv:
        try:
            lines = Path(p).read_text().splitlines()
        except OSError as e:
            print(f"headroom: {e}")
            return 2
        for ln in lines:
            w = ln.split()
            if len(w) != 4:
                print(f"headroom: {p}: not a peaks line: {ln!r}")
                return 2
            key, pk, n = (w[0], w[1]), float(w[2]), int(w[3])
            was = peaks.get(key, (0.0, 0, ""))
            if not (pk <= was[0]):                # (a NaN is a peak: it fails below)
                was = (pk, was[1], Path(p).name)
            peaks[key] = (was[0], was[1] + n, was[2])
    bad, sink_pick = 0, {}
    print(f"headroom: {len(argv)} peaks file(s)")
    for (kind, sink), (pk, n, src) in sorted(peaks.items(), key=lambda kv: (list(SINK).index(kv[0][1]), kv[0][0])):
        if sink not in sc:
            print(f"headroom: {kind}->{sink}: no such sink in fixq.h")
            return 2
        q, finer = sc[sink]
        if n == 0:
            print(f"  {kind}->{sink}: not measured (no contribution noted: the sink is not integer here)")
            continue
        share = 0.5 if finer else 0.25
        lim = limit(q)
        ok = pk <= share * lim and not math.isnan(pk)
        pq = pick(pk) if not math.isnan(pk) else None
        sink_pick.setdefault(sink, []).append(pq)   # (one kind past Q12.20 is the sink's pick too: kept, not min'd away)
        print(f"  {kind}->{sink}: peak {pk:.4f} ({src}, {n} notes) -- {qname(q)}'s limit {lim:g}, "
              f"{'half' if finer else 'a quarter'} {share * lim:g}: {'ok' if ok else 'FAIL'}; "
              f"{20 * math.log10(share * lim / pk) if pk > 0 and ok else 0:.1f} dB under it; the rule picks "
              f"{qname(pq)}")
        bad += not ok
    for sink, pqs in sink_pick.items():
        pq = None if None in pqs else min(pqs)       # (the coarsest of its kinds')
        q = sc[sink][0]
        print(f"  sink {sink}: the rule picks {qname(pq)}; fixq.h has {qname(q)}"
              f"{'' if pq == q else ' -- a different pick: set it in fixq.h, in a commit of its own'}")
    if bad:
        print(f"headroom: {bad} kind(s) past their margin")
        return EXIT_MARGIN
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
