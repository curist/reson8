#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A song's load and its guard, on the project the FM-1 already has open: nothing is created and nothing is written.

    tools/song_load.py [--port NAME] [--idle 10] [--window 5] [--windows 6] [--no-play]

One idle window (stopped, 0 voices) and then windows while the song plays, each printing `all`, `seq`, `fxj`, `prep`
and `master` as shares of the 5,805 µs block. Trips and dropouts are window deltas. Voices and cap are the
ending snapshot. Start with the transport stopped. The full-take totals include idle, startup, every playing
window, and the interval through the confirmed stop. Any missing window makes the take incomplete.

This is the probe for comparing two builds on ONE song. `measure_load.sh --only idle` (and every other case of it)
draws a new band by pressing NEW PROJECT, so it measures two different projects across two builds; that is what made
the `prep` difference of record 58 unattributable. Load the song you mean (its row on HOME's list, `PROJ N`), stop it, and run
this on both builds instead.

The project matters as much as the firmware: a song at 78 % of the block with the sends holding effects is where the
effects runner's per-block cost shows, and a project at 35 % (muted tracks, another scene) shows nothing. Check the
Status page or the Arrange page's header before trusting a run, and check which scene is current: the scene's mutes
change the load by tens of points.

Exit: 0 clean, 1 incomplete, 2 bad arguments, 3 the FM-1 was not found, 4 guard trips or dropouts.

Needs mido with python-rtmidi, like tools/perf_read.py (run it through uv: see ../../../AGENTS.md).
"""
import argparse
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "base", "tools"))
import fm1_remote as fr          # noqa: E402  (the screen, the buttons, the frames)
import perf_read as pr           # noqa: E402  (the profiler's frames: stages, load, guard, drops)


def row(tag, d):
    st = d["stage"]
    return ("  %-14s all %5.1f%% (%4.0f us)  seq %5.1f  fxj %5.1f  prep %5.1f  mst %5.1f | guard %+d  drops %+d  "
            "voices %s/%s" % (tag, st["all"], st["all"] * 58.05, st["seq"], st["fxj"], st["prep"], st["master"],
                              d["guard"], d["drops"], d["voices"], d["cap"]))


def window(d, a, secs, tag):
    time.sleep(secs)
    b = pr.snap(d, reset_worst=False)
    s = pr.diff(a, b)
    if s is None:
        raise SystemExit("song_load: no audio frames in " + tag)
    s["guard"] = b["guard"] - a["guard"]
    s["drops"] = b["drops"] - a["drops"]
    s["voices"], s["cap"] = b["voices"], b["cap"]
    line = row(tag, s)
    print(line, flush=True)
    return b, s


def status_text(d):
    """the Status/Arrange line the reader answers first (its first frame holds the page and the transport's word)"""
    for m in d.inp.iter_pending():                     # (a stale frame from an earlier read is not this read's)
        pass
    d.sysex(fr.SR + [1, 1])                            # HELLO: say each change from now on
    time.sleep(0.2)
    for m in d.inp.iter_pending():
        pass
    d.sysex(fr.SR + [3])                               # where am I
    got = []
    for f in d.frames(fr.SR, 1.0):
        if f and f[0] == 16:
            got.append(f[2:].decode("latin1", "replace"))
    return got[0] if got else ""


def playing(d):
    state = status_text(d)
    print(state, flush=True)
    if "stopped, tempo" in state:
        return False
    if "playing, tempo" in state:
        return True
    raise SystemExit("song_load: transport state unavailable")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", default=None, metavar="NAME", help="the FM-1's port, as make info's PORT names it")
    ap.add_argument("--idle", type=float, default=10.0, help="seconds of the stopped window (default 10)")
    ap.add_argument("--window", type=float, default=5.0, help="seconds of each playing window (default 5)")
    ap.add_argument("--windows", type=int, default=6, help="playing windows (default 6)")
    ap.add_argument("--no-play", action="store_true", help="idle only: never start the transport")
    a = ap.parse_args(argv)
    if not (a.idle > 0 and a.window > 0 and a.windows > 0):
        ap.error("window counts and durations must be positive")

    d = fr.FM1(a.port)
    print("port: %s" % d.name, flush=True)
    if playing(d):
        sys.exit("song_load: stop the transport before the idle window")

    print("idle window (%g s), as it stands" % a.idle, flush=True)
    start = pr.snap(d, reset_worst=False)
    prev, idle = window(d, start, a.idle, "idle")
    if a.no_play:
        return 4 if idle["drops"] or idle["guard"] else 0
    d.run(["tap", "PLAY"])
    try:
        if not playing(d):
            sys.exit("song_load: playback did not start")
        print("playing windows (%d x %g s)" % (a.windows, a.window), flush=True)
        for i in range(a.windows):
            prev, _ = window(d, prev, a.window, "window %d" % (i + 1))
        if not playing(d):
            sys.exit("song_load: playback ended before the take finished")
    finally:
        if playing(d):
            d.run(["tap", "PLAY"])
    if playing(d):
        sys.exit("song_load: playback did not stop")
    end = pr.snap(d, reset_worst=False)
    tripped = end["guard"] - start["guard"]
    dropped = end["drops"] - start["drops"]
    print("total: %d trip(s), %d dropout(s)%s" % (tripped, dropped,
                                                  "" if (tripped or dropped) else "  (clean)"), flush=True)
    return 4 if (tripped or dropped) else 0


if __name__ == "__main__":
    sys.exit(main())
