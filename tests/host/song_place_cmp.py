#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The song's place (engine.c song_place, the gate's and jet's feed) with the look-ahead off and on: two LOOM_SONG_LOG=1
runs of one script, compared stretch by stretch up to its "place: " echo (the tempo change after it lands a block later
with the look-ahead: Task 0's rule, spec 2026-12-16 section 1.2).

Only the stretches whose place the transport gave (T) are compared; the rest run on from wherever the last one ended.
The transport's runs (T lines with no R between) pair up in order, and each pair holds the same floats, bit for bit, at
the same frames -- with two differences the look-ahead has by design and nothing else:
  * a stop reaches the sequencer a block later with it (lookahead_test.sh's FC), so its run may go on for one more
    block: the extra stretches lie in the block after the live run's last;
  * REC's first key starts the transport at the block its pass begins (spec 1.2): the run named by --late may start a
    block later, and its stretches then sit that block on, the same places.
A run the "place: " echo cuts (the transport still running there) is compared as far as both logs have it.
A log with no "place: " line, no transport run, or a different count of runs fails: the comparison could not be made.
--mid: a stretch with place 0 that starts inside a block (a count-in's downbeat) must be among those compared.

    song_place_cmp.py OFF.txt ON.txt [--late N] [--mid]     (N: that run, from 1)"""
import sys

BLOCK = 256


def runs(path):
    """the log's transport runs before its "place: " echo: lists of (frame, place bits, increment bits), and whether
    the echo cut the last"""
    out, cur, ended = [], None, False
    with open(path) as f:
        for line in f:
            if line.startswith("place: "):
                ended = True
                break
            w = line.split()
            if len(w) != 7 or w[0] != "song":
                continue
            if w[6] == "T":
                if cur is None:
                    cur = []
                    out.append(cur)
                cur.append((int(w[1]), w[4], w[5]))
            else:
                cur = None
    if not ended:
        sys.exit(f"FAIL {path}: no \"place: \" line (the comparison's end): nothing compared")
    if not out:
        sys.exit(f"FAIL {path}: no stretch with the transport's place before the end: nothing compared")
    return out, cur is not None


def main(argv):
    late = 0
    need_mid = "--mid" in argv
    argv = [a for a in argv if a != "--mid"]
    if "--late" in argv:
        i = argv.index("--late")
        late = int(argv[i + 1])
        argv = argv[:i] + argv[i + 2:]
    if len(argv) != 3:
        sys.exit(__doc__.splitlines()[-1].strip())
    (off, cut), (on, cut_on) = runs(argv[1]), runs(argv[2])
    if len(off) != len(on) or cut != cut_on:
        sys.exit(f"FAIL the transport ran {len(off)} times with the look-ahead off, {len(on)} with it on"
                 " (or the echo cut a run in one log only)")
    n = extra = 0
    mid = []
    for k, (a, b) in enumerate(zip(off, on), 1):
        d = b[0][0] - a[0][0]
        if d != 0 and not (k == late and d == BLOCK):
            sys.exit(f"FAIL run {k}: starts at {a[0][0]} off, {b[0][0]} on")
        if k == len(off) and cut:                      # (the echo cut both: as far as both go)
            a, b = a[:len(b)], b[:len(a)]
        if len(b) < len(a):
            sys.exit(f"FAIL run {k}: {len(a)} stretches off, {len(b)} on (the look-ahead's ended first)")
        for x, y in zip(a, b):
            if (x[0] + d, x[1], x[2]) != y:
                sys.exit(f"FAIL run {k}: off {x[0]} place {x[1]} inc {x[2]}, on {y[0]} place {y[1]} inc {y[2]}")
            if x[1] == "00000000" and x[0] % BLOCK:
                mid.append(x[0])
        end = (a[-1][0] + d) // BLOCK * BLOCK + 2 * BLOCK   # (the block after the live run's last)
        for y in b[len(a):]:
            if y[0] >= end:
                sys.exit(f"FAIL run {k}: the look-ahead's run goes on past a block after the stop (frame {y[0]})")
        n += len(a)
        extra += len(b) - len(a)
    if need_mid and not mid:
        sys.exit("FAIL no stretch with place 0 inside a block among those compared (the count-in's downbeat)")
    print(f"  ok   the song's place, look-ahead off and on: {len(off)} transport runs, {n} stretches the same bits"
          f" (place 0 mid-block at {', '.join(map(str, mid)) or 'none'}); {extra} more with it on, in its stops' block")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
