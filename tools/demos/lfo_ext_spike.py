#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The LFO past a module's four knobs on the unit (the 2026-12-06 sync round, upstream LOOM 78bd10d; the to-do's row):
eight scores for tools/song_to_unit.py, in pairs -- the same song and LFO, its control inside the four or past them --
so tools/load_probe.py --song reads what the new route costs against the route it sits beside.

  uv run python tools/demos/lfo_ext_spike.py [OUTDIR]     writes build/lfo-ext/NN-<project>.xy, then checks them
  uv run python tools/song_to_unit.py --port 'LOOM-8 FM-1' 1=build/lfo-ext/01-hb-e1.xy ... 8=...

Every synth track whose engine has a control past four gets a wave LFO, sine, a fast free rate, amount +100 %, regular
(each note restarts it): on the synth module's first knob (E1) or its fifth control (the engine's first past four:
hybrid stretch on a keyed set, pm fm hold, pulse ring, lofi crush, frames scan env); and on the filter's cutoff or its
fifth, the low cut. A track with nothing past four (h1, lofi's STEP chip) keeps its own LFO in both of a pair. The
songs: harbor (pulse, pm), porchlight (hybrid, pm, lofi; its frames has nothing past four), rubber_squelch (pulse,
hybrid); not whale, all h1, whose default instrument has nothing past four.

verify() runs each score's project on the host and reads the dump back: a control past four that reads anything but a
second-page name or "low cut" raises (it would measure nothing)."""
from __future__ import annotations

import re
import runpy
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(ROOT / "tools"))
import songkit  # noqa: E402
import song_to_unit as su  # noqa: E402

HOST = su.HOST
LFO = {"ltype": 1, "lspeed": 40, "lamt": 127, "lx2": 1}    # wave, ~free rate, +100 %, sine
SYNTH, FILTER = 0, 2                                       # (TP_LDEST: the module, regular)
FIRST = {"hybrid": "set", "pm": "bright", "pulse": "width", "lofi": "chip", "frames": "table"}   # (lx 0's name, for the check)

PROJECTS = [                                               # (slot, name, the song's script, module, lx)
    (1, "hb-e1", "harbor", SYNTH, 0),
    (2, "hb-x", "harbor", SYNTH, 4),
    (3, "hb-cut", "harbor", FILTER, 0),
    (4, "hb-lowcut", "harbor", FILTER, 4),
    (5, "pl-e1", "porchlight", SYNTH, 0),
    (6, "pl-x", "porchlight", SYNTH, 4),
    (7, "rs-e1", "rubber_squelch", SYNTH, 0),
    (8, "rs-x", "rubber_squelch", SYNTH, 4),
]


def engine_of(t: songkit.Track) -> str | None:
    if songkit.is_kit(t) or t.preset is None:
        return None
    e = songkit.preset_engine(t.preset)
    return "hybrid" if e == "felt" else e


def song_of(script: str, name: str, module: int, lx: int, skip: set[int]) -> songkit.Song:
    """the song its own script builds (run fresh), named `name`, its synth tracks' LFO set (not the tracks in skip)"""
    song = runpy.run_path(str(HERE / f"{script}.py"), run_name="lfo_ext_spike_source")["song"]
    song.project = song.name = name
    for t in song.tracks:
        if t.n <= songkit.NTRK and engine_of(t) in FIRST and t.n not in skip:
            t.params.update({**LFO, "ldest": module, "lx": lx})
    return song


def dump_of(score: Path, slot: int, work: Path) -> str:
    s = su.project(score, slot)
    script = "\n".join(["wait 300", *s.lines, f"projsave 1 {s.name}", "wait 200", f"dump {work / (s.name + '.txt')} 1"])
    (work / f"{s.name}.xy").write_text(script + "\n")
    r = subprocess.run([str(HOST), str(work / f"{s.name}.xy"), str(work)], capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError(f"{s.name}: the host failed: {(r.stdout + r.stderr)[-400:]}")
    return (work / f"{s.name}.txt").read_text()


def write(out: Path) -> dict[int, Path]:
    """the eight scores: first with every candidate track, then each pair without the tracks whose 'past four' reads
    nothing on the host (so both of a pair keep the same tracks' own LFOs)"""
    out.mkdir(parents=True, exist_ok=True)
    work = out / "verify"
    work.mkdir(exist_ok=True)
    paths: dict[int, Path] = {}
    skip: dict[str, set[int]] = {}
    for slot, name, script, module, lx in PROJECTS:
        key = f"{script}/{module}"
        if lx == 4 and key not in skip:                    # (find the tracks with nothing past four on this module)
            probe = out / f"probe-{name}.xy"
            probe.write_text(song_of(script, name, module, lx, set()).score())
            text = dump_of(probe, slot, work)
            skip[key] = {int(n) for n, v in re.findall(r"^T(\d) lx \(control\) (.+)$", text, re.M) if v.strip() == "-"}
            probe.unlink()
    for slot, name, script, module, lx in PROJECTS:
        p = out / f"{slot:02d}-{name}.xy"
        p.write_text(song_of(script, name, module, lx, skip.get(f"{script}/{module}", set())).score())
        paths[slot] = p
    return paths


def verify(scores: dict[int, Path], work: Path) -> list[str]:
    rows = []
    for slot, name, *_ in PROJECTS:
        text = dump_of(scores[slot], slot, work)
        eng = dict(re.findall(r"^T(\d) engine (\S+)$", text, re.M))
        lx = dict(re.findall(r"^T(\d) lx \(control\) (.+)$", text, re.M))
        lt = dict(re.findall(r"^T(\d) ltype \(\S+\) (.+)$", text, re.M))
        for t in sorted(eng):
            if eng[t] in FIRST and lt.get(t, "").strip() == "wave":
                rows.append(f"{slot} {name:10} T{t} {eng[t]:7} lx {lx.get(t, '?')}")
                if lx.get(t, "-").strip() in ("-", "?"):
                    raise RuntimeError(f"{name} T{t} ({eng[t]}): the control reads {lx.get(t)!r}: it would measure nothing")
    return rows


def main(argv: list[str]) -> int:
    out = Path(argv[1]) if len(argv) > 1 else ROOT / "build/lfo-ext"
    scores = write(out)
    for row in verify(scores, out / "verify"):
        print(row)
    print(f"{len(scores)} scores in {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
