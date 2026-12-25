#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The factory presets' sound gate: tools/render_presets.sh into a directory this run makes, then
tools/preset_check.py's rules (rasp, boom, level, peak, TWIN, sampler) over exactly the presets the recipes hold, and
the failing (preset, rule) set compared with the one recorded before the frames engine's presets landed
(tests/fixtures/preset_gate_baseline.txt). That baseline used the common phrase. Until 2026-12-20 the shell
consumed --roles for the directory name alone. Use render_presets.sh --roles separately for role-specific levels.
  uv run --offline --no-project --with numpy python tools/preset_gate.py [--record] [--dir DIR] [--render PROG]
     --record   write this run as the baseline (a deliberate change, with its reason in the commit)
     --dir      render into DIR, which must not exist yet (default: build/presets-roles-<stamp>, made fresh)
     --render   the renderer to run (default tools/render_presets.sh; tests/preset_gate_test.sh passes a shim)
Why it is baseline-relative rather than green: the tree's own renders failed before the frames engine existed, on five
presets' dry peaks (the voices' own level, before the FX and the master) and not on a wet clip or a silence. Those five
are waived **by name, in the levels stage** (tools/preset_levels.py --baseline), so the renderer this gate runs exits 0
only when every other render check passed -- and this gate then requires that 0: any nonzero renderer exit stops it,
whatever it wrote. The failing set may also hold a (preset, rule) the baseline holds; anything else is the gate's
failure. Comparing sets, not counts: one preset gaining a failure while another loses one is not a pass.
What it will not do: it does not waive a wet clip (CLIPS), a quiet or silent render, a missing render, or a rule that
did not run. Each expected preset must have a WAV in the fresh directory with signal in it, the distance step must
have exited 0, and tools/preset_distance.py must have produced a distance for every preset before TWIN is judged
(preset_check.py exits 2 when it has not)."""
import json
import subprocess
import sys
import time
import wave
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import gen_presets  # noqa: E402     (the tags: the render's engine word is gen_presets.ENUM's, not the recipe file's)

BASE = ROOT / "tests" / "fixtures" / "preset_gate_baseline.txt"
DRY = "dry"
OTHER = ("clips", "silent", "missing")


def tags():
    """every factory preset's render tag, in the table's order (tools/preset_check.py's own spelling)"""
    ps = json.loads(subprocess.run([sys.executable, str(ROOT / "tools" / "gen_presets.py"), "--json"], check=True,
                                   capture_output=True, text=True).stdout)
    return [f"{k + 1:02d}-{gen_presets.ENUM.get(p['engine'], p['engine'])}-{p['name'].replace(' ', '_')}"
            for k, p in enumerate(ps)]


def peak(path):
    with wave.open(str(path), "rb") as w:
        a = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2")
    return int(np.max(np.abs(a))) if a.size else 0


def levels(d):
    """levels.txt's flags by tag: {'dry'}, or one of clips/silent/missing"""
    flags = {}
    for ln in (d / "levels.txt").read_text().splitlines():
        p = ln.split()
        if not p or not p[0][:2].isdigit():
            continue
        f = set()
        if "DRY OVER" in ln:
            f.add(DRY)
        if "CLIPS" in ln:
            f.add("clips")
        if "SILENT" in ln:
            f.add("silent")
        if "missing" in ln:
            f.add("missing")
        flags[p[0]] = frozenset(f)
    return flags


def run_baseline():
    """the recorded baseline: its dry-over tags and its failing (tag, rule) set (a missing file is named, never read
    as a baseline that holds nothing)"""
    if not BASE.is_file():
        sys.exit(f"preset_gate: no baseline at {BASE} (record one with --record)")
    dry, fails, note = set(), set(), []
    for ln in BASE.read_text().splitlines():
        ln = ln.rstrip("\n")
        if ln.startswith("#") or not ln:
            continue
        w = ln.split()
        if w[0] == "dry":
            dry.add(w[1])
        elif w[0] == "fail":
            fails.add((w[1], w[2]))
        else:
            note.append(ln)
    if note:
        sys.exit(f"preset_gate: {BASE}: {len(note)} line(s) it does not know, the first: {note[0]}")
    return dry, fails


def reserve(path, given):
    """the directory this run renders into, made here with mkdir -- the call that reserves it is also the one that
    fails if the directory is already there, so no directory can appear between a check and its use (a WAV in it could
    stand in for one that was never rendered). A default stamp that is taken moves on to the next suffix"""
    if not given:
        base, n = path, 1
        while True:
            try:
                path.mkdir(parents=True)
                return path
            except FileExistsError:          # (another run of this second: its own directory, not this one's)
                n += 1
                path = Path(f"{base}-{n}")
    try:
        path.mkdir(parents=True)
    except FileExistsError:
        sys.exit(f"preset_gate: {path} exists: give a directory this run makes (a WAV there could stand in for one "
                 f"that was never rendered)")
    return path


def main(argv):
    record = "--record" in argv
    rest = [a for a in argv if a != "--record"]
    d = render = None
    while rest:
        if rest[0] in ("--dir", "--render") and len(rest) > 1:
            if rest[0] == "--dir":
                d = Path(rest[1]).resolve()
            else:
                render = Path(rest[1]).resolve()
            rest = rest[2:]
        else:
            sys.exit(f"preset_gate: unknown argument(s): {' '.join(rest)}")
    given = d is not None
    if d is None:
        d = ROOT / "build" / f"presets-roles-{time.strftime('%Y%m%dT%H%M%SZ', time.gmtime())}"
    render = render or ROOT / "tools" / "render_presets.sh"
    if not render.is_file():
        sys.exit(f"preset_gate: no renderer at {render}")
    want = tags()
    dry_waiver, base_fails = run_baseline() if not record else (set(), set())
    d = reserve(d, given)                       # (before any renderer runs: the directory is this run's alone)

    print(f"preset_gate: {len(want)} presets into {d}")
    cmd = ["sh", str(render), "--out", str(d)]
    cmd += ["--dry-ok"] if record else ["--baseline", str(BASE)]
    run = subprocess.run(cmd, capture_output=True, text=True)
    sys.stdout.write(run.stdout)
    sys.stderr.write(run.stderr)
    if run.returncode != 0:                     # (no reading of what it wrote: the waiver is the levels step's)
        sys.exit(f"preset_gate: the renderer failed (exit {run.returncode}): {cmd[1]}")
    if not (d / "levels.txt").exists():
        sys.exit("preset_gate: the renderer exited 0 and wrote no levels.txt")

    flags = levels(d)
    stops = []
    for tag in want:
        wav = d / f"{tag}.wav"
        f = flags.get(tag, frozenset())
        if tag not in flags:                    # (no row is no measurement: the levels step writes one a preset)
            stops.append(f"{tag}: levels.txt has no row for it")
        elif not wav.exists() or peak(wav) == 0:
            stops.append(f"{tag}: no render with signal in it")
        elif f & set(OTHER):
            stops.append(f"{tag}: {' '.join(sorted(f & set(OTHER)))}")
    for tag in flags:
        if tag not in want:
            stops.append(f"{tag}: a render no recipe asks for")
    dry_now = {tag for tag, f in flags.items() if DRY in f}
    if not record and dry_now - dry_waiver:     # (the levels step already refused these: a second check, never a waiver)
        stops.append("dry over, and not a recorded one: " + " ".join(sorted(dry_now - dry_waiver)))
    if stops:
        sys.exit("preset_gate: the renders did not stand up:\n  " + "\n  ".join(stops))

    dist = d / "preset_distance.json"
    dis = subprocess.run([sys.executable, str(ROOT / "tools" / "preset_distance.py"), str(d), "--json", str(dist)],
                         capture_output=True, text=True)
    if dis.returncode != 0:
        sys.stderr.write(dis.stderr)
        sys.exit(f"preset_gate: the distance step failed (exit {dis.returncode})")
    missing = [t for t in want if t not in json.loads(dist.read_text())]
    if missing:
        sys.exit(f"preset_gate: no distance for {len(missing)} preset(s), the first {missing[0]}")

    fails_file = d / "failures.txt"
    ck = subprocess.run([sys.executable, str(ROOT / "tools" / "preset_check.py"), str(d), "--report", "--failures",
                         str(fails_file)], capture_output=True, text=True)
    sys.stdout.write(ck.stdout)
    if ck.returncode != 0:
        sys.stderr.write(ck.stderr)
        sys.exit(f"preset_gate: the checks did not run (preset_check.py exit {ck.returncode}: the distance step?)")
    fails = set()
    for ln in fails_file.read_text().splitlines():
        p = ln.split("\t")
        fails.add((p[0], p[1]))

    print(f"preset_gate: dry over {len(dry_now)}: " + (" ".join(sorted(dry_now)) or "none"))
    print(f"preset_gate: failing set {len(fails)}: " + ("; ".join(f"{t} {r}" for t, r in sorted(fails)) or "none"))
    if record:
        lines = ["# SPDX-License-Identifier: MPL-2.0",
                 "# the factory presets' sound gate's baseline (tools/preset_gate.py: the failing (preset, rule) set and",
                 "# the dry-peak overs the render pipeline already had), recorded on the presets that existed before the",
                 "# frames recipes landed: 37, 2026-11-23, Task 6 of the frames engine's landing. A (preset, rule) this",
                 "# run has and the baseline does not is new (the gate fails); one the baseline has and the run does not",
                 "# is printed and is not a failure. Re-record a deliberate change with --record."]
        lines += [f"dry {t}" for t in sorted(dry_now)]
        lines += [f"fail {t} {r}" for t, r in sorted(fails)]
        BASE.write_text("\n".join(lines) + "\n")
        print(f"preset_gate: recorded {len(dry_now)} dry over and {len(fails)} failures in "
              f"{BASE.relative_to(ROOT)}")
        return 0
    print(f"preset_gate: baseline {len(base_fails)}: " + ("; ".join(f"{t} {r}" for t, r in sorted(base_fails)) or
                                                        "none"))
    new, gone = fails - base_fails, base_fails - fails
    print(f"preset_gate: new {len(new)}: " + ("; ".join(f"{t} {r}" for t, r in sorted(new)) or "none"))
    print(f"preset_gate: not failing now {len(gone)}: " + ("; ".join(f"{t} {r}" for t, r in sorted(gone)) or "none"))
    if new:
        print("preset_gate: FAILED")
        return 1
    print("preset_gate: ok (no failure this run does not record)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
