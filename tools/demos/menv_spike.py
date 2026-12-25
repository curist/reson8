#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The mod envelopes' spike projects (landing 6b, spec 8): eight scores for tools/song_to_unit.py, so a unit run
measures what the envelopes cost on each firmware (S0, S1, S2) with the same projects.

  uv run python tools/demos/menv_spike.py [OUTDIR]       writes build/menv-spike/NN-<project>.xy, then checks them
  uv run python tools/song_to_unit.py --port 'LOOM-8 FM-1' 1=build/menv-spike/01-hb-off.xy ... 8=...

Harbor, whale and rubber_squelch are built by their own scripts (each run fresh, so one song can be two projects) and
each synth track gets the envelopes set through songkit's `params` with the fourteen names (m1tgt .. m2loop), as stored.
The stress setting moves each envelope on every chunk of every note's life: attack 10, decay 100, sustain 0, release
100, amount 100 (+56 %), loop on; env 1 on the cutoff, env 2 on the engine's costliest continuous knob. The targets are
numbers: 0 off, else 1 + the index in {pitch E1 E2 E3 E4 X1 X2 X3 X4 CUT RES FENV KTRK PAN HPF}.

verify() runs each score's project on the host and reads the dump back: a target the track's engine does not take
shows "-" (menv_target_ok said no) and would measure nothing, so it raises."""
from __future__ import annotations

import re
import runpy
import subprocess
import sys
from pathlib import Path
from typing import NamedTuple

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(ROOT / "tools"))
import songkit  # noqa: E402
import song_to_unit as su  # noqa: E402

T = {n: i + 1 for i, n in enumerate("pitch E1 E2 E3 E4 X1 X2 X3 X4 CUT RES FENV KTRK PAN HPF".split())}
# env 2's stress target by engine (the engine's costliest continuous knob): frames E2 scan, pm E1 bright, pulse E1
# width, hybrid E2 tone, lofi E4 tone, h1 E1. Hybrid X2 (keyed sets) and lofi X1 (STEP) are refused by
# menv_target_ok and avoided.
KNOB = {"frames": T["E2"], "pm": T["E1"], "pulse": T["E1"], "hybrid": T["E2"], "lofi": T["E4"], "h1": T["E1"]}
STRESS = {"a": 10, "d": 100, "s": 0, "r": 100, "amt": 100, "loop": 1}      # (an envelope's times, level, amount, loop)
MUSIC = {"a": 0, "d": 60, "s": 40}                                          # (slot 8; release, amount: see below)
MUSIC_AMT = 100                                                             # (the stress amount: the byte 100)

HOST = su.HOST


def engine_of(t: songkit.Track) -> str | None:
    """a synth track's engine (its preset's), None for a kit or a track with no preset"""
    if songkit.is_kit(t) or t.preset is None:
        return None
    e = songkit.preset_engine(t.preset)
    return "hybrid" if e == "felt" else e                   # (the presets' table says "felt": LOOM's name for the hybrid)


def env(k: int, target: int, times: dict[str, int]) -> dict[str, int]:
    """envelope k (1, 2)'s fourteen-name params"""
    p = {f"m{k}tgt": target}
    for f, v in times.items():
        p[f"m{k}{f}"] = v
    return p


# a project: (slot, name, the song's script, what each synth track's envelopes are: (engine) -> (env 1, env 2))
# each envelope is (target, times) with target 0 for off
Env = tuple[int, dict[str, int]]
OFF: Env = (0, {})


def stress(target: int) -> Env:
    return (target, STRESS)


PROJECTS = [
    (1, "hb-off", "harbor", lambda e: (OFF, OFF)),
    (2, "hb-stress", "harbor", lambda e: (stress(T["CUT"]), stress(KNOB[e]))),
    (3, "hb-cut", "harbor", lambda e: (stress(T["CUT"]), OFF)),
    (4, "hb-knob", "harbor", lambda e: (OFF, stress(KNOB[e]))),
    (5, "hb-pitch", "harbor", lambda e: (stress(T["pitch"]), stress(T["HPF"]))),
    (6, "wh-stress", "whale", lambda e: (stress(T["CUT"]), stress(KNOB[e]))),
    (7, "rs-stress", "rubber_squelch", lambda e: (stress(T["CUT"]), stress(KNOB[e]))),
    (8, "hb-music", "harbor", lambda e: ((T["CUT"], {**MUSIC, "amt": MUSIC_AMT}), OFF)),
]


def song_of(script: str, name: str, setting) -> songkit.Song:
    """the song its own script builds (run fresh), named `name`, its synth tracks' envelopes set"""
    song = runpy.run_path(str(HERE / f"{script}.py"), run_name="menv_spike_source")["song"]
    song.project = song.name = name
    for t in song.tracks:
        eng = engine_of(t)
        if t.n <= songkit.NTRK and eng:
            for k, (target, times) in enumerate(setting(eng), 1):
                t.params.update(env(k, target, times))
    return song


def write(out: Path) -> dict[int, Path]:
    """the eight scores into `out`: slot -> path"""
    out.mkdir(parents=True, exist_ok=True)
    paths = {}
    for slot, name, script, setting in PROJECTS:
        p = out / f"{slot:02d}-{name}.xy"
        p.write_text(song_of(script, name, setting).score())
        paths[slot] = p
    return paths


class Row(NamedTuple):
    slot: int
    project: str
    track: int
    engine: str
    m1: str                                        # env 1's target as the screen shows it: off, pitch, a knob's name
    m2: str


def verify(scores: dict[int, Path], work: Path) -> list[Row]:
    """each score's project on the host: its synth tracks' engines and targets as the dump reads them. A target set
    that reads "-" (the engine does not take it) or "off" raises: it would measure nothing"""
    work.mkdir(parents=True, exist_ok=True)
    rows = []
    for slot, project_name, _script, setting in PROJECTS:
        s = su.project(scores[slot], slot)
        script = "\n".join(["wait 300", *s.lines, f"projsave 1 {s.name}", "wait 200", f"dump {work / (s.name + '.txt')} 1"])
        (work / f"{s.name}.xy").write_text(script + "\n")
        r = subprocess.run([str(HOST), str(work / f"{s.name}.xy"), str(work)], capture_output=True, text=True)
        if r.returncode:
            raise RuntimeError(f"{s.name}: the host failed: {(r.stdout + r.stderr)[-400:]}")
        text = (work / f"{s.name}.txt").read_text()
        eng = dict(re.findall(r"^T(\d) engine (\S+)$", text, re.M))
        tgt = {(m[0], m[1]): m[2] for m in re.findall(r"^T(\d) m([12])tgt \(target\) (.+)$", text, re.M)}
        song = song_of(_script, project_name, setting)
        for t in song.tracks:
            e = engine_of(t)
            if t.n > songkit.NTRK or not e:
                continue
            row = Row(slot, project_name, t.n, eng[str(t.n)], tgt[(str(t.n), "1")], tgt[(str(t.n), "2")])
            if row.engine != e:
                raise RuntimeError(f"{project_name} T{t.n}: the host plays {row.engine}, the preset table says {e}")
            for k, shown in ((1, row.m1), (2, row.m2)):
                want = t.params[f"m{k}tgt"]
                if (want == 0) != (shown == "off") or shown == "-":
                    raise RuntimeError(f"{project_name} T{t.n} ({row.engine}): env {k} target {want} reads {shown!r}: "
                                       "the engine does not take it, so it would measure nothing")
            rows.append(row)
    return rows


def main(argv: list[str]) -> int:
    out = Path(argv[1]) if len(argv) > 1 else ROOT / "build/menv-spike"
    scores = write(out)
    for row in verify(scores, out / "verify"):
        print(f"{row.slot} {row.project:10} T{row.track} {row.engine:7} env1 {row.m1:8} env2 {row.m2}")
    print(f"{len(scores)} scores in {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
