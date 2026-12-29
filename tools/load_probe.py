#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""One minute of music on an attached FM-1, its audio load read from LOOM's own profiler.

  uv run --with mido --with python-rtmidi python tools/load_probe.py --slot N --name "song" --label jieli \\
      [--out build/llvm-2315] [--frames 2646000] [--interval 1.0] [--cap 240] [--song]
  uv run --with mido --with python-rtmidi python tools/load_probe.py --no-load --name "song, T2 mono" --label jieli
      [--audio BT|USB|FM-1] [--no-guard] [--clock-in BPM]

Plays a saved project (HOME's list: its PROJECT N row) until `--frames` of audio have been rendered — the songs do not
loop, so PLAY is tapped again each time the transport stops — and writes <out>/summary.json: the stages' shares as
a frame-weighted mean over exactly those frames (tools/perf_read.py's counters and formula), the slowest block since
the first snapshot (stage percentages except subs, the stretch count), plus guard trips and dropouts from before
PLAY to the last snapshot. Guard diagnostics give the run and rolling-average trip counts and the last trip's inputs.
Each measured window also records guard, drop and steal deltas and the trace around the peak. Use the same project,
host and polling for both builds. The summary records the interval and project for comparison.

Before PLAY, once the slot is loaded (AUTOSAVE is the open project's byte), the guard (tools/unit_guard.py, over
RESON-8's settings frame, never the panel) sets the unit for the run: AUDIO TO as `--audio` (BT by default), AUTOSAVE
off, and for BT the stream confirmed; it fails the run loudly with what it found. It writes only when something was
not as wanted (AUTOSAVE off saves the open project, as the SETTINGS row does): a unit already set keeps its store byte
for byte. It never saves edits the open project held before it (`--no-load` with a knob set by hand): with something
to change it refuses instead. `--no-guard` leaves the unit as it is.

The store is read, never trusted: `build/backups/` cannot tell whether a run wrote it, so the probe backs the store up
just before PLAY (after the load and the guard, with its own link closed: a guard's save is not the run's) and again
after the last snapshot, compares the two reads byte for byte, and says what changed — with the
pre-run copy's path, whether the guard was on and what it changed, and the one command that puts it back (no SEL press:
the restore's proof). Setup's autosave saves the open project when it is stopped and quiet, which is what wrote 30
bytes of two project objects during a --song run on 2026-12-07; the guard turns it off. Nothing else is written by the
probe: both reads are base/tools/fm1_backup.py's. --no-store-check skips them (a unit
whose store is already the owner's to spend); a run that finds a difference exits 3, with the measurement still in
`summary.json` (`store.changed`).

The mean is over audio frames, not the wall clock: a window that took two seconds because a USB read stalled counts
for its frames, and the silence between passes counts for nothing.

`--clock-in BPM` sends a MIDI clock (24 ticks a beat, 0xF8) on a port of its own from just before PLAY to the last
snapshot, so the run is measured with the FM-1 following a clock in (its CLOCK setting must be receive, the default).
The ticks come from a thread on the host's timer, as a DAW's over USB would; the summary records the tempo.

`--no-load` measures the project already open instead (no `--slot`, no PROJECT row's load, which would discard a knob set
by hand): it taps PLAY and reads the same counters, and the summary says "no load".

Refuses to measure unless the diagnostics log says `no crash recorded`, `clock boot sys 02` and
`rails boot 0B 1B now 0B 1B x0` before it starts (the bootloader's rated clock and rails), and fails if a crash is
recorded afterwards. Needs mido + python-rtmidi and a LOOM-8 FM-1 on USB-MIDI."""

import argparse
import json
import re
import statistics
import subprocess
import sys
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TICK = 24e6  # the profiler's timer (perf_read.py: the 24 MHz timer)
SR = 44100.0
TARGET_FRAMES = 2_646_000  # 60 s of audio
WALL_CAP = 240.0
RAILS = ["no crash recorded", "clock boot sys 02", "rails boot 0B 1B now 0B 1B x0"]


def counter_delta(before, after):
    return (after - before) & 0xFFFFFFFF


def trail_delta(first, last):
    """the perf trailer's heal and saturation-trip counts over a run: the end value minus the start value (16-bit
    counters), or None for a build whose reply is shorter and does not carry them"""
    out = {}
    for k in ("heals", "trips"):
        out[k] = (last[k] - first[k]) & 0xFFFF if k in first and k in last else None
    return out


def heal_cyc(last):
    """the slowest heal since the start (engine.c eng_heal_cyc, 24 MHz ticks): a maximum the device keeps, so the last
    snapshot's value as read, not end minus start; None for a build whose reply is shorter and does not carry it"""
    return last.get("heal_cyc")


def count_text(n):
    return "n/a" if n is None else str(n)


def tl_gap(tl_text):
    """one window's gap: the time one core idles waiting for the other at each stretch's join, whichever core is late: the
    absolute end-time difference |c1 end - c0 end| (% of a block), summed over the stretches tl_text printed for its
    slowest block (signed terms would let opposite stretches cancel); None without a timeline"""
    g = re.findall(r"c1 ends ([+-]\d+(?:\.\d+)?) vs c0", tl_text or "")
    return sum(abs(float(x)) for x in g) if g else None


def gap_median(windows):
    """the run's gap (spec 2): the median over each window's slowest block, the windows with a timeline"""
    gs = [g for g in (tl_gap(w.get("tl_text")) for w in windows) if g is not None]
    return statistics.median(gs) if gs else None


def guard_record(before, after):
    if not before and not after:
        return None  # older builds reply with an empty PROF part 6
    record = {
        "run": counter_delta(before[0], after[0]),
        "average": counter_delta(before[1], after[1]),
    }
    if record["run"] or record["average"]:
        pct, avg_q8, ahead_plus_one, run, frame, steals = after[2:]
        record["last_trip"] = {
            "load": pct, "average": avg_q8 / 256, "ahead": ahead_plus_one - 1,
            "run": run, "frame": frame, "steals": steals,
        }
    return record


def load_counts(first, last):
    """Counter deltas for a window or the entire run. Older devices omit the steal count, the over-run high-water and
    the trims (None then).
    over_run is not a delta: the engine resets it on a read with the reset bit (every snap of a run), so the last reply's value is the longest run of
    over-budget blocks since the previous snapshot (None when the reply does not carry it)"""
    return {
        "guard": counter_delta(first["guard"], last["guard"]),
        "drops": counter_delta(first["drops"], last["drops"]),
        "steals": counter_delta(first["steals"], last["steals"])
        if "steals" in first and "steals" in last else None,
        "trims": counter_delta(first["trims"], last["trims"])
        if first.get("trims") is not None and last.get("trims") is not None else None,
        "over_run": last.get("over_run"),
    }


def summarize(snaps, target_frames, counters_before=None):
    """the frame-weighted mean over the first target_frames of audio between snaps (perf_read.snap dicts)"""
    if len(snaps) < 2:
        raise ValueError("load_probe: two snaps at least")
    acc = {k: 0.0 for k in snaps[0]["stage"]}
    taken = 0
    peak = None
    for a, b in zip(snaps, snaps[1:]):
        fr = (b["frames"] - a["frames"]) & 0xFFFFFFFF
        if not fr:
            continue
        take = min(fr, target_frames - taken)
        if take <= 0:
            break
        # The first snapshot resets the peak. Each subsequent reply has all the stages of one block.
        if peak is None or b["worst"]["all"] > peak["all"]:
            peak = b["worst"]
        for k in acc:
            d = (b["stage"][k] - a["stage"][k]) & 0xFFFFFFFF
            # a stage's share of the window it was measured in (subs: stretches a block, not a percentage)
            acc[k] += (
                d / (fr / 256.0) if k == "subs" else 100.0 * d / (fr / SR * TICK)
            ) * take
        taken += take
    if not taken:
        raise ValueError("load_probe: no audio frames between the snaps")
    if counters_before is None:
        counters_before = snaps[0]
    last = snaps[-1]
    over = [s.get("over_run") for s in snaps if s.get("over_run") is not None]
    return {
        "frames": taken,
        "stage": {k: v / taken for k, v in acc.items()},
        "worst": {k: v if k == "subs" else block_pct(v) for k, v in peak.items()},
        **load_counts(counters_before, last),
        "over_run": max(over) if over else None,
        "voices_max": max((s.get("voices") or 0) for s in snaps),
    }


def block_pct(ticks, frames=256):
    """the slowest block's stages as a share of one block's budget (a block lasts frames / 44.1 kHz)"""
    return 100.0 * ticks / (frames / SR * TICK)


def should_restart(advanced, playing):
    """the transport keeps the pattern looping by itself; a window with no frames is either the end of a pass (PLAY
    starts it again) or a missed snapshot while it plays on (a tap would STOP it), so the screen decides"""
    return advanced == 0 and not playing


def silent(summary):
    """nothing sounded: no voice was ever on, and neither the voices' nor the drums' code did any work (an empty
    song's or pattern's run costs the transport, the master and the radio's encoder, which is not a measurement)"""
    st = summary["stage"]
    return (
        summary["voices_max"] == 0 and st.get("synth0", 0.0) + st.get("drum", 0.0) < 1.0
    )


def load_record(a):
    """how the project came to be playing, for the summary: the slot its PROJECT row opened, or "no load" (as set by hand)"""
    return "no load" if a.no_load else f"slot {a.slot}"


STORE_PART = 256  # the store's objects are a part each (fm1_backup's sections: 57 of them, 37,444 B in all)


def store_drift(before, after, part=STORE_PART):
    """what two reads of the store differ in: the bytes that changed, the parts (256-byte objects) they sit in, and
    the runs they form, as offsets into the read. The bytes one read is missing are a difference too (its size says
    how many); a run that crosses a part is in both"""
    n = min(len(before), len(after))
    runs = []
    i = 0
    while i < n:
        if before[i] == after[i]:
            i += 1
            continue
        j = i
        while j + 1 < n and before[j + 1] != after[j + 1]:
            j += 1
        runs.append([i, j])
        i = j + 1
    parts = sorted({q for a, b in runs for q in range(a // part, b // part + 1)})
    return {
        "changed": sum(b - a + 1 for a, b in runs) + abs(len(before) - len(after)),
        "parts": parts,
        "runs": runs,
        "size": [len(before), len(after)],
    }


def store_message(drift, before_path, after_path, magic="R8BK", guard=None):
    """what a run owes when it wrote the store, and the way back: the pre-run copy, the one command (no SEL press: the
    tool's proof). guard: tools/unit_guard.py's record (None: --no-guard). Empty when nothing changed"""
    if not drift["changed"]:
        return ""
    n, np = drift["changed"], len(drift["parts"])
    parts = ", ".join(str(p) for p in drift["parts"][:12]) + (", ..." if np > 12 else "")
    if guard is None:
        why = ("  the guard was off (--no-guard): Setup's autosave saves the open project when it is stopped and quiet;\n"
               "  the guard (tools/unit_guard.py) turns it off before PLAY. Put the pre-run copy back")
    else:
        did = "; ".join(guard.get("changed") or []) or "changed nothing"
        why = (f"  the guard was on (tools/unit_guard.py, before PLAY: {did}): the autosave was off for the run, and\n"
               "  the pre-run copy was read after the guard, so this is the run's own write. Put the pre-run copy back")
    return (
        f"load_probe: the store changed during the run -- {n} byte{'s' if n != 1 else ''} in "
        f"{np} part{'s' if np != 1 else ''} ({parts}), of two reads of {drift['size'][0]} and "
        f"{drift['size'][1]} B.\n"
        f"  the pre-run copy is {before_path}; the read-back after the run, {after_path}\n"
        f"{why} (the tool backs the unit up first and sends that copy's proof, so no SEL press is\n"
        f"  needed; if the store changed in between or the unit holds unsaved edits, it asks RESTORE FROM USB: SEL yes):\n"
        f"    uv run --with mido --with python-rtmidi python base/tools/fm1_backup.py restore {before_path} "
        f"--magic {magic}"
    )


def take_store_backup(path):
    """the store, by base/tools/fm1_backup.py in a process of its own (the probe's own links stay in this one, and a
    transfer must not race them): {path, magic, identity} or {path: ""} when it could not be read. The magic is the
    running firmware's APP_BACKUP_MAGIC: ours, or a LOOM build's on a unit being installed over"""
    path = Path(path)
    for magic in ("R8BK", "LM8B"):
        try:
            r = subprocess.run(
                [sys.executable, str(ROOT / "base/tools/fm1_backup.py"), "backup", str(path), "--magic", magic],
                cwd=ROOT, capture_output=True, text=True)
        except OSError:
            return {"path": ""}
        if r.returncode == 0 and path.is_file():
            ident = next((ln.strip() for ln in r.stdout.splitlines() if ln.startswith("device:")), "")
            return {"path": _rel(path), "magic": magic, "identity": ident, "bytes": path.stat().st_size}
    return {"path": ""}


def store_check(out, before, guard=None):
    """the store the run left: a second read, the drift against the pre-run copy, and (when it changed) the way back
    (guard: unit_guard's record, None with --no-guard); the record the summary keeps. changed is None when a read was
    not wanted or did not happen"""
    if not before.get("path"):
        return {"before": before.get("path", ""), "after": "", "changed": None}
    after = take_store_backup(Path(out) / "store-after.bin")
    if not after.get("path"):
        return {"before": before["path"], "after": "", "changed": None}
    d = store_drift(Path(ROOT / before["path"]).read_bytes(), Path(ROOT / after["path"]).read_bytes())
    msg = store_message(d, before["path"], after["path"], before.get("magic", "R8BK"), guard)
    if msg:
        print(msg, flush=True)
    return {"before": before["path"], "after": after["path"], "magic": before.get("magic", "R8BK"),
            "changed": d["changed"], "parts": d["parts"], "runs": d["runs"], "size": d["size"]}


class ClockIn:
    """a MIDI clock to the FM-1 at bpm, 24 ticks a beat, on its own output port (the probe's own link stays free for
    its SysEx); each tick at its own time from the start, so a late one does not push the rest"""

    def __init__(self, port_name, bpm):
        import mido

        self.out = mido.open_output(port_name)
        self.msg = mido.Message("clock")
        self.period = 60.0 / (bpm * 24.0)
        self.halt = threading.Event()
        self.ticks = 0
        self.thread = threading.Thread(target=self._run, daemon=True)

    def _run(self):
        t0 = time.perf_counter()
        while not self.halt.is_set():
            self.out.send(self.msg)
            self.ticks += 1
            wait = t0 + self.ticks * self.period - time.perf_counter()
            if wait > 0:
                self.halt.wait(wait)

    def start(self):
        self.thread.start()
        time.sleep(1.0)   # (a beat or two in: the FM-1's loop has locked before PLAY)

    def stop(self):
        self.halt.set()
        self.thread.join()
        self.out.close()


def _rel(path):
    """a path as the summary should name it: from the repository's root when it is under it"""
    try:
        return str(Path(path).resolve().relative_to(ROOT))
    except ValueError:
        return str(path)


def parse_args(argv=None):
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    ap.add_argument(
        "--slot", type=int, help="the project's slot in HOME's list (its PROJECT row opens it)"
    )
    ap.add_argument(
        "--no-load",
        action="store_true",
        help="measure the project already open (as set by hand): no PROJECT row, no --slot",
    )
    ap.add_argument(
        "--name",
        required=True,
        help="what the project holds (recorded, not the stored project name)",
    )
    ap.add_argument(
        "--label", required=True, help="this build (jieli, llvm, …): names the summary"
    )
    ap.add_argument("--out", default="build/llvm-2315")
    ap.add_argument(
        "--frames",
        type=int,
        default=TARGET_FRAMES,
        help="audio frames to cover (44100 a second)",
    )
    ap.add_argument(
        "--interval", type=float, default=1.0, help="seconds between snapshots"
    )
    ap.add_argument(
        "--cap", type=float, default=WALL_CAP, help="give up after this many seconds"
    )
    ap.add_argument(
        "--no-store-check",
        action="store_true",
        help="do not read the store before and after the run (the check is two 37 KB backups, ~6 s)",
    )
    ap.add_argument(
        "--audio",
        default="BT",
        choices=("BT", "USB", "FM-1"),
        help="AUDIO TO for the run, set and checked by the guard (tools/unit_guard.py; BT: the stream confirmed)",
    )
    ap.add_argument(
        "--no-guard",
        action="store_true",
        help="leave the unit's AUTOSAVE and AUDIO TO as they are (no tools/unit_guard.py before PLAY)",
    )
    ap.add_argument(
        "--song",
        action="store_true",
        help="play the whole song from the Song page (PLAY on Arrange loops the open scene only)",
    )
    ap.add_argument(
        "--clock-in",
        type=float,
        metavar="BPM",
        help="send a MIDI clock at BPM (24 ppqn) from before PLAY to the last snapshot: the FM-1 follows a clock in",
    )
    a = ap.parse_args(argv)
    if a.no_load == (a.slot is not None):
        ap.error("give --slot N (its PROJECT row opens it) or --no-load (the open project), not both or neither")
    return a


def main():
    a = parse_args()
    sys.path.insert(0, str(ROOT / "tools/demos"))
    sys.path.insert(0, str(ROOT / "tools"))
    import device_load as dl
    import perf_read as pr
    import unit_guard as ug

    out = Path(a.out)
    out = out if out.is_absolute() else ROOT / out
    out.mkdir(parents=True, exist_ok=True)
    store_before = {"path": ""}
    s = None
    guard = None
    clock = None
    dl.connect()
    try:
        before = dl.crash_log()
        missing = [n for n in RAILS if not any(n in s for s in before)]
        if missing:
            raise SystemExit(
                f"load_probe: the log does not say {missing}: only the bootloader's rated clock and "
                f"rails may be measured\n  " + "\n  ".join(before)
            )
        dl.stop()
        if not a.no_load:
            dl.load_slot(a.slot, a.name)
        if not a.no_guard:  # (after the load: AUTOSAVE is the open project's byte)
            try:
                guard = ug.prepare(dev=dl.d, audio=a.audio)
            except ug.GuardFailed as e:
                did = "; ".join(getattr(e, "changed", [])) or "nothing"
                raise SystemExit(f"load_probe: {e}\n  (the guard had changed: {did}; no pre-run read was taken)") from None
        if not a.no_store_check:
            # the pre-run read: the store as the run starts, after the load and the guard (a guard that saved is not
            # the run's drift), with the probe's link closed (the transfer is a process of its own); it is also the
            # copy a run that wrote the store is put back from
            dl.disconnect()
            store_before = take_store_backup(out / "store-before.bin")
            if store_before.get("path"):
                print(f"  store: {store_before['path']} ({store_before.get('bytes', 0)} B, "
                      f"{store_before.get('identity', '?')})", flush=True)
            dl.connect()
        dl.arrange()  # (back from the Song page: PLAY here plays the pattern, which loops)
        if a.song:  # (SELECT on Arrange to Song, whose PLAY plays the song's slots in order)
            dl.run("turn", "SELECT", 1, "wait", 400)
            screen = dl.where()
            if not dl.is_song_page(screen):
                raise SystemExit(f"load_probe: no Song page: {screen!r}")
        dl.release_all()
        time.sleep(0.2)
        if a.clock_in:
            clock = ClockIn(dl.d.name, a.clock_in)
            clock.start()
            print(f"  clock in: {a.clock_in:g} BPM", flush=True)
        guard_before = pr.ask(dl.d, 6)
        counters_before = pr.snap(dl.d)   # (resetting: the over-run high-water and the slowest block start at
        #  PLAY, not at the last resetting read -- a slot load's stall is not the run's)
        dl.run("tap", "PLAY", "wait", 600)
        print(f"  playing: {dl.where()}", flush=True)
        time.sleep(
            1.5
        )  # (the transport's first blocks are not music: measure past them)
        first = pr.snap(
            dl.d
        )  # (this one resets the slowest block and the engine profiles)
        snaps = [first]
        t0 = time.monotonic()
        wall = 0.0
        while wall < a.cap:
            time.sleep(a.interval)
            cur = pr.snap(dl.d)  # (each window resets the slowest block: that one block is the window's)
            wall = time.monotonic() - t0
            frames = (cur["frames"] - first["frames"]) & 0xFFFFFFFF
            advanced = (cur["frames"] - snaps[-1]["frames"]) & 0xFFFFFFFF
            snaps.append(cur)
            print(
                f"  {a.label} {wall:5.1f}s {frames / SR:5.1f}s of audio"
                f"{'' if advanced else ' (stopped: PLAY)'}",
                flush=True,
            )
            if frames >= a.frames:
                break
            if should_restart(advanced, dl.is_playing(dl.where())):
                dl.run("tap", "PLAY", "wait", 600)
        if clock:
            clock.stop()
            clock = None
        guard_after = pr.ask(dl.d, 6)
        after = dl.crash_log()
        if not any("no crash recorded" in line for line in after):
            raise SystemExit(
                "load_probe: a crash was recorded during the probe\n  "
                + "\n  ".join(after)
            )
        s = summarize(snaps, a.frames, counters_before)
        s["guard_reasons"] = guard_record(guard_before, guard_after)
        s.update(trail_delta(counters_before, snaps[-1]))   # (heals, trips: a run with one is void, spec 2)
        s["heal_cyc"] = heal_cyc(snaps[-1])
        s.update(
            {
                "label": a.label,
                "slot": a.slot,
                "load": load_record(a),
                "name": a.name,
                "song": a.song,
                "clock_in": a.clock_in,   # (None: the FM-1's own clock)
                "unit_guard": guard,   # (None: --no-guard)
                "interval": a.interval,
                "wall": round(wall, 2),
                "prof_start_frame": first["frames"],
                "before": before,
                "after": after,
                "windows": [
                    {
                        "frames": (b["frames"] - c["frames"]) & 0xFFFFFFFF,
                        "all": pr.diff(c, b)["stage"]["all"]
                        if b["frames"] != c["frames"]
                        else None,
                        "at": round(((c["frames"] - first["frames"]) & 0xFFFFFFFF) / SR, 2),   # (s into the run)
                        "worst": round(block_pct(b["worst"]["all"]), 1),   # (the window's slowest block)
                        **load_counts(c, b),
                        # Part 3 is read separately and lags the peak by four blocks. Check the trace
                        # against the block before attributing a run of overruns to that peak.
                        "trace": b.get("trace"),
                        **({"eng0": (d := pr.diff(c, b))["eng0"], "eng1": d["eng1"],   # (each core's engines, and the
                            "block": d["worst"]} if b["frames"] != c["frames"] else {}),   # slowest block's stages)
                        # the slowest block's queue (which voices each core took, the first and last stretch) and its
                        # timeline (each core's start and end, the join), raw and as perf_read prints them: where a trip
                        # falls, which item the first core held while the second ran dry
                        **({k: d[k] for k in ("ins", "insw") if k in d}   # (an XY_INSPROF=1 build's: perf_read.ins_rows)
                           if b["frames"] != c["frames"] else {}),
                        "vblk": b.get("vblk"), "vblk_text": pr.vblk_text(b.get("vblk")) if b.get("vblk") else "",
                        "tl": b.get("tl"), "tl_text": pr.tl_text(b.get("tl")) if b.get("tl") else "",
                    }
                    for c, b in zip(snaps, snaps[1:])
                ],
            }
        )
        s["gap"] = gap_median(s["windows"])
        gap = "n/a" if s["gap"] is None else f"{s['gap']:.1f} %"
        print(f"  gap {gap} heals {count_text(s['heals'])} trips {count_text(s['trips'])}"
              f" heal_cyc {count_text(s['heal_cyc'])}", flush=True)
        if silent(s):
            raise SystemExit(
                f"load_probe: nothing sounded ({s['voices_max']} voices, synth0 {s['stage']['synth0']:.2f} %, "
                f"drum {s['stage']['drum']:.2f} %): PLAY was not on a pattern or song with notes. "
                f"That run is not a measurement; the summary is left in {out} as evidence."
            )
        print(
            f"{a.label}: {s['frames']} frames ({s['frames'] / SR:.1f} s) mean {s['stage']['all']:.2f} % "
            f"worst {s['worst']['all']:.1f} % guard {s['guard']} drops {s['drops']} steals {count_text(s['steals'])}"
            f" trims {count_text(s['trims'])} over_run {count_text(s['over_run'])}"
            f" -> {out / 'summary.json'}"
        )
        # (Part 2: fxj times the lagged sends' pieces wherever they run; a block's tl_text "fx end" is the first
        # stretch's due done, not the whole job -- the remainder is in the stretch's c1 span and in fxj)
        for k in (
            "synth0",
            "synth1",
            "fxj",
            "drum",
            "seq",
            "prep",
            "wait",
            "mix",
            "master",
            "out",
        ):
            if k in s["stage"]:
                print(f"    {k:7} {s['stage'][k]:6.2f}")
    finally:
        if clock:   # (a run that failed mid-way: the clock stops before the store is read)
            clock.stop()
        dl.stop()
        dl.disconnect()
        # (the read-back after the last snapshot, once the probe's links are closed: the store is compared byte for
        # byte with the pre-run copy, and a difference is said out loud with the way back)
        store = store_check(out, store_before, guard)
        if s is not None:
            s["store"] = store
            (out / "summary.json").write_text(json.dumps(s, indent=2) + "\n")   # (also for a silent run: evidence)
    if s is not None and s["store"].get("changed"):
        sys.exit(3)   # (the measurement is good; the store is not, and the message above says what to restore)


if __name__ == "__main__":
    main()
