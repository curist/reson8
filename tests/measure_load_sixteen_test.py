#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The `--only sixteen` acceptance case, with no FM-1 attached.

It exists because nothing else can see the two ways that case broke: `sh -n` and a Python compile check both pass while
the branch names a variable only another case's body defines (`tempos`: the first real run would replace the owner's
unsaved project and measure nothing), and a compile check cannot see that the case never honours --seconds.

How it works: the case is a block of Python inside tools/measure_load.sh (the shell part only picks the tool and the
interpreter). This test takes the script's own shared setup lines and the case's own text, and runs them against a
stubbed clock and stubbed screen helpers. It asserts the case runs at all, that it still records the occupancy row
(16 voices in every read), and that it stands in PLAY for at least --seconds and records that window.

Not covered here: the screen helpers themselves (`track`, `engine`, `chord`, read_status's parsing), which need the
device. Stubbing them is what keeps this runnable in CI; the case's own text is what it checks.

    tests/measure_load_sixteen_test.py        exit 0 when the case runs and measures for --seconds
"""
import os
import pathlib
import re
import sys
import time as real_time

ROOT = pathlib.Path(__file__).resolve().parent.parent
SCRIPT = ROOT / "tools" / "measure_load.sh"
BPM = 120
SECONDS = 60


def python_body():
    """the Python the shell part pipes to the interpreter (`exec "$PY" - "$REMOTE" "$@" <<'PY'`)"""
    text = SCRIPT.read_text()
    start = text.index("<<'PY'\n") + len("<<'PY'\n")
    end = text.index("\nPY\n", start)
    return text[start:end]


def cut(body, first, until):
    a = body.index(first)
    b = body.index(until, a)
    return body[a:b]


def case_text(body):
    """the `--only sixteen` case as a function: its own lines, unchanged (the helpers are stubbed, not this text)"""
    block = cut(body, 'if only == "sixteen":', '\nif only == "')
    lines = block.splitlines()[1:]                     # (the body: the `if` line holds only the case's comment)
    while lines and not lines[-1].strip():
        lines.pop()
    return "def case():\n" + "\n".join(lines) + "\n"


class Clock:
    """time, for a case that measures a window: sleeps land on the clock, so a 60 s window is instant here"""

    def __init__(self):
        self.now = 0.0
        self.playing = False
        self.played = 0.0

    def sleep(self, s):
        s = float(s)
        self.now += s
        if self.playing:
            self.played += s

    def time(self):
        return self.now

    @staticmethod
    def strftime(fmt):
        return real_time.strftime(fmt)


class Screen:
    """the helpers the case calls, stubbed: no MIDI, and every wait lands on the clock"""

    def __init__(self, clock, rows, last):
        self.clock = clock
        self.rows = rows
        self.last = last
        self.calls = []

    def run(self, *cmds):
        cmds = [str(c) for c in cmds]
        self.calls.append(cmds)
        for i, c in enumerate(cmds):
            if c == "wait" and i + 1 < len(cmds):
                self.clock.sleep(float(cmds[i + 1]) / 1000.0)
            if c == "tap" and i + 1 < len(cmds) and cmds[i + 1] == "PLAY":
                self.clock.playing = True

    def where(self):
        return ("Debug, page 3 of 4, audio load 42 percent, voices 16 of 16, peak 71, guard trips 0, dropouts 0, "
                "playing, tempo" if self.clock.playing else
                "Debug, page 3 of 4, audio load 0 percent, voices 0 of 16, peak 0, guard trips 0, dropouts 0, "
                "stopped, tempo")

    def num(self, text, name):
        m = re.search(r"\b%s (-?\d+)" % re.escape(name), text)
        return int(m.group(1)) if m else None

    def status(self):
        return self.where()

    def nothing(self, *a, **k):
        return self.where()

    def read_status(self, name, want=None, want_all=False):
        """the real one's shape: a settle, four reads, LAST, one row (its parsing is the device's, not this test's)"""
        self.clock.sleep(2.0)
        for _ in range(4):
            self.clock.sleep(0.6)
        reads = [16, 16, 16, 16]
        self.last.clear()
        self.last.update(reads=reads, min=min(reads), max=max(reads), load=42, peak=71, guard=0, drop=0)
        self.rows.append((name, 42, 71, min(reads), 9, 16, 0, 0))
        return max(reads)

    def log_ok(self, block):
        self.calls.append(["log_ok", block])

    def crash_log(self):
        return ["no crash recorded"]


def build(argv=None):
    body = python_body()
    setup = cut(body, "args = sys.argv[2:]", "def run(*cmds):")     # the shared options and lists, and nothing else
    clock = Clock()
    rows, last = [], {}
    screen = Screen(clock, rows, last)

    class FakeFr:
        class FM1:
            def __init__(self, *a):
                pass

    class FakeFaulthandler:
        @staticmethod
        def dump_traceback_later(*a, **k):
            pass

    ns = {"sys": sys, "os": os, "time": clock, "re": re, "fr": FakeFr(), "faulthandler": FakeFaulthandler(),
          "csv": None, "statistics": None}
    sys.argv = ["measure_load", "tools/fm1_remote.py", "--only", "sixteen", "--seconds", str(SECONDS),
                "--tempos", str(BPM)] + list(argv or [])
    exec(compile(setup, "<measure_load setup>", "exec"), ns)
    air_calls = []
    ns.update({
        "run": screen.run, "where": screen.where, "num": screen.num, "status": screen.status,
        "read_status": screen.read_status, "log_ok": screen.log_ok, "crash_log": screen.crash_log,
        "track": screen.nothing, "engine": screen.nothing, "mode_poly": screen.nothing, "preset": screen.nothing,
        "steps_on": screen.nothing, "busy_chords": screen.nothing, "x1": None, "set_x2": screen.nothing, "chord": screen.nothing, "glo": screen.nothing, "arrange": screen.nothing,
        "set_knob": screen.nothing, "set_air": lambda n: air_calls.append(n),
        "slowest": screen.nothing, "stop_playback": screen.nothing,
        "release_all": screen.nothing, "on_edit": screen.nothing, "on_env": screen.nothing,
        "finish": screen.nothing,
        "time": clock, "LAST": last, "rows": rows, "air_calls": air_calls,
    })
    exec(compile(case_text(body), "<measure_load sixteen>", "exec"), ns)
    return ns, screen, rows


def main():
    bad = 0
    for tag, extra, want_air in (("", [], []), (" vox air 64", ["--engine16", "vox", "--air", "64"], [64] * 4)):
        try:
            ns, screen, rows = build(extra)
            ns["case"]()
        except Exception as e:                         # noqa: BLE001 (any failure here is the finding)
            print(f"FAIL: the --only sixteen case{tag} did not run: {type(e).__name__}: {e}")
            return 1

        names = [r[0] for r in rows]
        if not any("sixteen" in n for n in names):
            print(f"FAIL: no sixteen row was recorded{tag}: {names}")
            bad += 1
        if not any("min 16" in n for n in names):      # the occupancy check: the min of the four reads
            print(f"FAIL: the occupancy row (the min of the four reads) is missing{tag}: {names}")
            bad += 1
        if not any(re.search(r"\b%d s\b" % SECONDS, n) for n in names):
            print(f"FAIL: no row records a {SECONDS} s measurement window{tag}: {names}")
            bad += 1
        if screen.clock.played < SECONDS:
            print(f"FAIL: the case{tag} stood in PLAY for {screen.clock.played:.1f} s, not {SECONDS} s")
            bad += 1
        if ns["air_calls"] != want_air:
            print(f"FAIL: --only sixteen{tag} applied --air {ns['air_calls']}, wanted {want_air}")
            bad += 1
    if not bad:
        print(f"ok: --only sixteen ran (plain and --engine16 vox --air 64), held {SECONDS} s of PLAY, rows: {names}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
