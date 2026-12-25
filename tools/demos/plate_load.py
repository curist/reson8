#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The plate-tail landing's load fixture (docs/reson8/82-plate-tail.md): the scratch score and the idle reading.

  python3 tools/demos/plate_load.py score
      writes build/plate-tail/harbor_plate.xy: harbor.xy (made now) with project "harborplate", T1's Insert 2 the
      plate at its defaults and mix 64, every Insert 2 value written outright before the score's cut, and the same
      values checked by expect right after its first tap.

  uv run --with mido --with python-rtmidi python tools/demos/plate_load.py idle --slot 2 --name harborplate \\
      --play 20 --after 30 --every 0.5 --out build/plate-tail/<dir>/idle.json
      one link: the same rails check as tools/load_probe.py, load the slot, back to Arrange (PLAY loops the pattern),
      read perf_read.snap every --every seconds while it plays --play seconds, send Stop (device_load.stop) and log
      that moment, then keep reading --after seconds. Each line carries its seconds since Stop and perf_read.diff's
      stages. Neither saves nor loads over the store, so it takes no store check.

It builds no Song (no Song constructor), so tools/lint_demos_xy.py leaves it alone; what it writes goes under build/."""

import argparse
import json
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/demos"))
sys.path.insert(0, str(ROOT / "tools"))
import demo_scores  # noqa: E402

HARBOR = ROOT / "build/demos/scores/harbor.xy"        # (made when it is read: demo_scores)
SCORE = ROOT / "build/plate-tail/harbor_plate.xy"
PROJECT = "# songkit project: "
PROJECT_NAME = "harborplate"
# T1's kit, Insert 2 the plate at its defaults (size 100, motion 40, tone 44, damp 72), mix 64; every value written
# outright, not left to the knob path's defaults
KNOBS = (
    "knob 1 i2ef reverb",
    "knob 1 i2mode 0",
    "knob 1 i2k1 100",
    "knob 1 i2k2 40",
    "knob 1 i2k3 44",
    "knob 1 i2x2 72",
    "knob 1 i2mix 64",
)
# the reverb's catalog number is 12 (app/dsp/synth.h); checked on the whole score against P's host build
EXPECTS = (
    "expect par1.i2ef 12",
    "expect par1.i2mode 0",
    "expect par1.i2k1 100",
    "expect par1.i2k2 40",
    "expect par1.i2k3 44",
    "expect par1.i2x2 72",
    "expect par1.i2mix 64",
)


def score():
    text = demo_scores.score("harbor").read_text().splitlines()
    for i, l in enumerate(text):
        if l.startswith(PROJECT):
            text[i] = PROJECT + PROJECT_NAME
            break
    else:
        raise SystemExit(f"plate_load: {HARBOR.relative_to(ROOT)} has no project line ({PROJECT!r})")
    try:
        tap_i = next(i for i, l in enumerate(text) if l.split()[:1] == ["tap"])
    except StopIteration:
        raise SystemExit(f"plate_load: {HARBOR.relative_to(ROOT)} has no tap") from None
    # song_to_unit cuts a score's project at its first `# ----` comment or tap (tools/song_to_unit.py project()): the
    # knobs must sit before either so they are saved into the slot
    cut = next((i for i in range(tap_i, -1, -1) if text[i].startswith("# ----")), tap_i)
    text[cut:cut] = list(KNOBS)
    tap_i += len(KNOBS)
    text[tap_i + 1:tap_i + 1] = list(EXPECTS)
    SCORE.parent.mkdir(parents=True, exist_ok=True)
    SCORE.write_text("\n".join(text) + "\n")
    print(f"plate_load: wrote {SCORE.relative_to(ROOT)} (project {PROJECT_NAME}, {len(KNOBS)} Insert 2 knobs before the "
          f"first tap, {len(EXPECTS)} expects after it)")


def parse_args(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("score", help="write build/plate-tail/harbor_plate.xy")
    p = sub.add_parser("idle", help="play the slot's pattern and read the profiler through Stop")
    p.add_argument("--slot", type=int, required=True)
    p.add_argument("--name", required=True)
    p.add_argument("--play", type=float, default=20.0)
    p.add_argument("--after", type=float, default=30.0)
    p.add_argument("--every", type=float, default=0.5)
    p.add_argument("--out", required=True)
    return ap.parse_args(argv)


def idle(a):
    import device_load as dl
    import load_probe as lp
    import perf_read as pr

    out = Path(a.out)
    out = out if out.is_absolute() else ROOT / out
    out.parent.mkdir(parents=True, exist_ok=True)
    result = {"slot": a.slot, "name": a.name, "play": a.play, "after": a.after, "every": a.every}
    dl.connect()
    try:
        before = dl.crash_log()
        missing = [n for n in lp.RAILS if not any(n in s for s in before)]
        if missing:
            raise SystemExit(
                f"plate_load: the log does not say {missing}: only the bootloader's rated clock and "
                f"rails may be measured\n  " + "\n  ".join(before)
            )
        result["before"] = before
        result["rails_ok"] = True
        dl.stop()
        dl.load_slot(a.slot, a.name)
        dl.arrange()
        dl.release_all()
        time.sleep(0.2)
        prev = pr.snap(dl.d, reset_worst=False)
        dl.run("tap", "PLAY", "wait", 600)
        t0 = time.monotonic()
        print(f"  idle: slot {a.slot} {a.name}: playing {a.play:g} s, then Stop, then {a.after:g} s", flush=True)
        records = []                      # (monotonic time, {"stage": ...})
        next_t = t0 + a.every
        while True:
            now = time.monotonic()
            if now < next_t:
                time.sleep(next_t - now)
            cur = pr.snap(dl.d)
            tm = time.monotonic()
            d = pr.diff(prev, cur)
            prev = cur
            rec = {"frames": d["frames"] if d else 0, "stage": d["stage"] if d else {},
                   "worst_all": d["worst"]["all"] if d else None,
                   "guard": d.get("guard") if d else None, "drops": d.get("drops") if d else None}
            records.append((tm, rec))
            if tm - t0 >= a.play:
                break
            next_t = t0 + (len(records) + 1) * a.every
        # Stop; its moment is taken just before device_load.stop() sends the tap
        stop_wall = time.time()
        stop_mono = time.monotonic()
        dl.stop()
        result["stop_wall"] = stop_wall
        post_end = stop_mono + a.after
        next_t = stop_mono + max(a.every, ((time.monotonic() - stop_mono) // a.every + 1) * a.every)
        while next_t <= post_end + 1e-6:
            now = time.monotonic()
            if now < next_t:
                time.sleep(next_t - now)
            cur = pr.snap(dl.d)
            tm = time.monotonic()
            d = pr.diff(prev, cur)
            prev = cur
            rec = {"frames": d["frames"] if d else 0, "stage": d["stage"] if d else {},
                   "worst_all": d["worst"]["all"] if d else None,
                   "guard": d.get("guard") if d else None, "drops": d.get("drops") if d else None}
            records.append((tm, rec))
            next_t += a.every
        result["crash_after"] = dl.crash_log()
    finally:
        dl.stop()
        dl.disconnect()
    lines = []
    for tm, rec in records:
        since = tm - stop_mono if stop_mono is not None else None
        line = {"since_stop": None if since is None else round(since, 3), **rec}
        lines.append(line)
        st = rec.get("stage") or {}
        stages = " ".join(f"{k} {v:.2f}" for k, v in st.items())
        print(f"  idle t {since:+5.2f} s since Stop: {stages}" if since is not None else f"  idle: {stages}", flush=True)
    result["lines"] = lines
    out.write_text(json.dumps(result, indent=2) + "\n")
    print(f"plate_load: wrote {out.relative_to(ROOT) if out.is_relative_to(ROOT) else out} ({len(lines)} lines)")


def main(argv=None):
    a = parse_args(argv)
    if a.cmd == "score":
        score()
    else:
        idle(a)


if __name__ == "__main__":
    main()
