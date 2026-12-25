#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/measure_load.sh's cases for the shared voice path (docs/superpowers/plans/2026-11-18-shared-voice-path.md),
with no FM-1 attached, on measure_load_sixteen_test.py's stubbed clock and screen.

A new project draws a random band (tools/bands.py), and `engine()` keeps a track's sound when its engine is already
the one asked for, so a case measures whatever the draw left unless it loads its sound by name. Checked here:
- the engine cases are the three engines RESON-8 has, each loading its named sound (preset() refuses a name the
  list does not have; the Engine page does not show the preset's name, so nothing after it can check);
- `--only sixteen` loads its engine's sound on each of its four tracks, and with a list each sound in turn on the
  same tracks, written once;
- `--only chordstart` runs: four tracks on the sound, a chord each at step 0 (every chord starts in the same block),
  PLAY held for --seconds, a row named `chordstart <engine> <bpm> bpm`.

    tests/measure_load_cases_test.py        exit 0 when every check holds
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import measure_load_sixteen_test as ml  # noqa: E402  (its body reader, clock and screen)

SECONDS = 30


def build(case_head, argv, where=None):
    """the script's shared setup, then the case starting at CASE_HEAD as a function `case`, against stubs; returns
    (namespace, screen, rows, preset calls)"""
    body = ml.python_body()
    setup = ml.cut(body, "args = sys.argv[2:]", "def run(*cmds):")
    clock = ml.Clock()
    rows, last = [], {}
    screen = ml.Screen(clock, rows, last)
    presets = []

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
    sys.argv = ["measure_load", "tools/fm1_remote.py"] + argv
    exec(compile(setup, "<measure_load setup>", "exec"), ns)
    a = body.index(case_head)                       # (to the next case, or the finish after the last one)
    block = body[a:min(i for i in (body.find("\nif only", a), body.find("\ntry:\n    finish()", a)) if i >= 0)]
    lines = block.splitlines()[1:]
    while lines and not lines[-1].strip():
        lines.pop()
    text = "def case():\n" + "\n".join(lines) + "\n"

    def preset(name):
        presets.append(name)

    def set_x2(want):
        presets.append(("x2", want))

    def set_air(want):
        presets.append(("air", want))

    def set_knob(enc, name, want):
        if (enc, name) == ("K1", "inst"):
            presets.append(("x1", want))

    def where_named():
        named = [p for p in presets if isinstance(p, str)]
        return screen.where() + ", " + (named[-1] if named else "")

    ns.update({
        "run": screen.run, "where": where or where_named, "num": screen.num, "status": screen.status,
        "read_status": screen.read_status, "log_ok": screen.log_ok, "crash_log": screen.crash_log,
        "track": screen.nothing, "engine": screen.nothing, "mode_poly": screen.nothing, "preset": preset,
        "set_x2": set_x2, "set_air": set_air,
        "steps_on": screen.nothing, "chord": lambda *a, **k: screen.calls.append(["chord", a]),
        "busy_chords": lambda *a, **k: screen.calls.append(["busy_chords", a]),
        "glo": screen.nothing, "arrange": screen.nothing, "set_knob": set_knob, "slowest": screen.nothing,
        "stop_playback": screen.nothing, "release_all": screen.nothing, "on_edit": screen.nothing,
        "hold": screen.nothing, "eng_split": screen.nothing, "retrig": screen.nothing, "vprof_line": screen.nothing,
        "time": clock, "LAST": last, "rows": rows,
    })
    exec(compile(text, "<measure_load case>", "exec"), ns)
    return ns, screen, rows, presets


def check_engines():
    bad = []
    ns, screen, rows, presets = build('if only in (None, "engines"):', ["--only", "engines", "--quick"])
    eng = [(e[0], e[1], e[2]) for e in ns["ENGINES"]]
    want = [("hybrid", "hybrid", [("PRESET", "grand", 0)]), ("pm", "pm", [("PRESET", "e-piano", 0)]),
            ("pulse", "pulse", [("PRESET", "reed", 0)])]
    if eng != want:
        bad.append(f"ENGINES is {eng}, not {want}")
    for gone in ("sample", "slice", "cane", "voile"):
        if any(gone in (e[0], e[1]) for e in ns["ENGINES"]) or gone in str(ns.get("LFO_CASES", "")):
            bad.append(f"a removed engine's case is still listed: {gone}")
    # every engine a case picks, anywhere in the script (engine("x"), synth("x"), a (track, "x") pair), is one SEL's
    # list offers: the kit, stacked, session, busy and stress cases picked cane and voile months after they went
    body = ml.python_body()
    picked = set(re.findall(r'\b(?:engine|synth)\("(\w+)"', body)) | set(re.findall(r'\(\d, "(\w+)"\)', body))
    for e in sorted(picked - set(ns["EG"])):
        bad.append(f"a case picks the engine {e!r}, which is not in EG {ns['EG']}")
    if not {"hybrid", "pm", "pulse"} <= picked:
        bad.append(f"the engine scan found {sorted(picked)}: its patterns no longer match the script")
    ns["case"]()
    if presets != ["grand", "e-piano", "reed"]:
        bad.append(f"the engine cases loaded {presets}")
    return bad


def check_sixteen():
    ns, screen, rows, presets = build('if only == "sixteen":', ["--only", "sixteen", "--engine16", "pulse",
                                                                "--seconds", "5", "--tempos", "120"])
    ns["case"]()
    return [] if presets == ["reed"] * 4 else [f"--only sixteen loaded {presets}, not reed on four tracks"]


def check_sixteen_x2():
    """--x2: an algorithm with no preset (h1's ECLIPSE, AURORA), set on each track after its preset"""
    ns, screen, rows, presets = build('if only == "sixteen":', ["--only", "sixteen", "--engine16", "h1", "--sound16",
                                                                "moon", "--x2", "2", "--seconds", "5", "--tempos",
                                                                "120"])
    ns["case"]()
    want = ["moon", ("x2", "2")] * 4
    bad = [] if presets == want else [f"--only sixteen --x2 2 did {presets}, not {want}"]
    names = ns["NAMES"]["algo"]
    if names["tide"][2] != "eclipse" or names["tide"][3] != "aurora" or len(names["knot"]) != 8:
        bad.append(f"NAMES['algo'] is not h1's X2 lists: {names}")
    return bad


def check_sixteen_list():
    """--sound16 A,B@X2: the four tracks written once (their steps read back), then each sound's preset (and X2) on
    them, a row each named by its sound"""
    ns, screen, rows, presets = build('if only == "sixteen":', ["--only", "sixteen", "--engine16", "h1", "--sound16",
                                                                "pip pulse,pip stairs,pip pulse@leap", "--seconds",
                                                                "5", "--tempos", "120"])
    ns["case"]()
    want = ["pip pulse"] * 4 + ["pip stairs"] * 4 + ["pip pulse", ("x2", "leap")] * 4
    bad = [] if presets == want else [f"--sound16 list did {presets}, not {want}"]
    written = [c[1][0] for c in screen.calls if c[0] == "busy_chords"]
    if written != [1, 2, 3, 4]:
        bad.append(f"the tracks' chords were written for {written}, not once each through busy_chords")
    for tag in ("pip pulse", "pip stairs", "pip pulse@leap"):
        if not any(r[0].startswith(f"sixteen 120 bpm {tag} ") for r in rows):
            bad.append(f"no row for {tag}: {[r[0] for r in rows]}")
    if ns["NAMES"]["algo"].get("pip", [None] * 5)[4] != "leap":
        bad.append(f"NAMES['algo'] has no PIP list: {ns['NAMES']['algo']}")
    return bad


def check_sixteen_air():
    """--engine16 vox --air 64: each of the four tracks loads its preset, then sets the Sub page's air"""
    ns, screen, rows, presets = build('if only == "sixteen":', ["--only", "sixteen", "--engine16", "vox",
                                                               "--air", "64", "--seconds", "5", "--tempos", "120"])
    ns["case"]()
    want = ["aah pad", ("air", 64)] * 4
    return [] if presets == want else [f"--engine16 vox --air 64 did {presets}, not {want}"]


def check_air_helper():
    """the script's own set_air / on_sub (the helper the sixteen case calls): EDIT, three SELECT turns to Sub, then
     KNOB 1 by its name"""
    body = ml.python_body()
    text = ml.cut(body, "def on_sub():", "def track(t):")
    calls, knobs, stage = [], [], [0]

    def where():
        return "Sub, page 4 of 4, air 0" if stage[0] >= 3 else "Engine, page 1 of 4, air 0"

    def run(*cmds):
        cmds = [str(c) for c in cmds]
        calls.append(cmds)
        for i, c in enumerate(cmds):
            if c == "turn" and i + 1 < len(cmds) and cmds[i + 1] == "SELECT":
                stage[0] += 1

    ns = {"on_edit": lambda: calls.append(["on_edit"]), "run": run, "where": where,
          "set_knob": lambda enc, name, want: knobs.append((enc, name, want)), "re": re}
    exec(compile(text, "<measure_load air>", "exec"), ns)
    ns["set_air"](64)
    bad = []
    turns = [c for c in calls if c[0] == "turn"]
    if len(turns) != 3 or any(c != ["turn", "SELECT", "1", "wait", "350"] for c in turns):
        bad.append(f"set_air turned {turns}, not three SELECT turns to Sub")
    if ["on_edit"] not in calls or calls[0] != ["on_edit"]:
        bad.append(f"set_air did not start on_edit: {calls}")
    if knobs != [("K1", "air", 64)]:
        bad.append(f"set_air set {knobs}, not K1 air 64")
    return bad


def check_chordstart():
    bad = []
    ns, screen, rows, presets = build('if only == "chordstart":', ["--only", "chordstart", "--engine16", "pm",
                                                                   "--seconds", str(SECONDS)])
    ns["case"]()
    if presets != ["e-piano"] * 4:
        bad.append(f"chordstart loaded {presets}")
    chords = [c[1] for c in screen.calls if c[0] == "chord"]
    if len(chords) != 4 or any(c[1:3] != (0, 4) or len(c[0]) != 4 for c in chords):
        bad.append(f"chordstart's chords: {chords}")
    names = [r[0] for r in rows]
    if not any(n.startswith("chordstart pm 60 bpm") for n in names):
        bad.append(f"no chordstart row at 60 bpm: {names}")
    if screen.clock.played < SECONDS:
        bad.append(f"chordstart stood in PLAY {screen.clock.played:.1f} s, not {SECONDS}")
    return bad


def check_lava_x1():
    ns, _, _, presets = build('if only == "sixteen":', ["--only", "sixteen", "--engine16", "h1",
        "--sound16", "pure@acid,pure@hoover", "--x1", "lava", "--seconds", "5", "--tempos", "120"])
    ns["case"]()
    want = ["pure", ("x1", "lava"), ("x2", "acid")] * 4 + ["pure", ("x1", "lava"), ("x2", "hoover")] * 4
    return [] if presets == want else [f"LAVA preset/X1/X2 order was {presets}, expected {want}"]

def main():
    bad = []
    for check in (check_engines, check_sixteen, check_sixteen_x2, check_sixteen_air, check_air_helper, check_lava_x1,
                  check_sixteen_list, check_chordstart):
        try:
            bad += check()
        except Exception as e:                         # noqa: BLE001 (a case that does not run is the finding)
            bad.append(f"{check.__name__}: {type(e).__name__}: {e}")
    for b in bad:
        print("FAIL: " + b)
    if not bad:
        print("ok: the engine cases, sixteen (and its --x2) and chordstart load their sounds; chordstart measures its window")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
