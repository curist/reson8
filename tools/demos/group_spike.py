#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A track's group on the unit (the 2026-12-06 track-group landing, spec 6): two scores of harbor for
tools/song_to_unit.py -- its heaviest synth track melodic (group 0, the engine's) and in the drums group (Play 2's
GROUP) -- so tools/load_probe.py --song reads what a drums-group synth track's voices cost on the first core, beside
the same track melodic.

  uv run python tools/demos/group_spike.py [OUTDIR]
      writes build/group/01-harbor-mel.xy, 02-harbor-drums.xy, then checks them
  uv run python tools/song_to_unit.py --port 'LOOM-8 FM-1' \
      1=build/group/01-harbor-mel.xy 2=build/group/02-harbor-drums.xy
  uv run python tools/load_probe.py --song 1 ...          (then --song 2: its slots, its flags as the last round's)

The track is harbor's T3, turbo keys (the electric piano, comping voicings in every one of the song's nine scenes). The
host's load model (the "stats" line over the whole song) with each synth track's clips taken out in turn: all eight
39 % mean / 77 % peak; without T3 32 / 65, T4 35 / 71, T7 37 / 74, T5 38 / 76, T8 38 / 77, T6 39 / 76. T3 is the
heaviest by the model and plays through the whole song; the model prices the voices alike in either group, so what
the unit says of the drums group is the round's finding, not this ranking's.

The only difference between the two scores is the project's `group 3 drums` line (before the song line, so the saved
project holds it: wv_plays bits 1-2). verify() runs each project on the host and reads the dump back: T3's group is
what the score says (the dump has no line for group 0), no other track's is set, and the two projects are the same
text but for that line."""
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
TRACK = 3                                                  # harbor's heaviest synth track (above)
SCORES = [                                                 # (slot, project, the track's group)
    (1, "harbor-mel", "melodic"),
    (2, "harbor-drums", "drums"),
]
WORD = {"melodic": None, "drums": "drums"}                 # (the dump's `Tn group` line: none for the engine's own)


def score_of(name: str, group: str) -> str:
    """harbor's own script (run fresh) named `name`; the drums group is set by a line before the song's"""
    song = runpy.run_path(str(HERE / "harbor.py"), run_name="group_spike_source")["song"]
    song.project = song.name = name
    lines = song.score().splitlines()
    if group == "drums":
        at = next(i for i, l in enumerate(lines) if l.split()[:1] == ["song"])
        lines.insert(at, f"group {TRACK} drums")
    return "\n".join(lines) + "\n"


def dump_of(score: Path, slot: int, work: Path) -> tuple[str, su.Song]:
    s = su.project(score, slot)
    script = "\n".join(["wait 300", *s.lines, f"projsave 1 {s.name}", "wait 200", f"dump {work / (s.name + '.txt')} 1"])
    (work / f"{s.name}.xy").write_text(script + "\n")
    r = subprocess.run([str(HOST), str(work / f"{s.name}.xy"), str(work)], capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError(f"{s.name}: the host failed: {(r.stdout + r.stderr)[-400:]}")
    return (work / f"{s.name}.txt").read_text(), s


def write(out: Path) -> dict[int, Path]:
    out.mkdir(parents=True, exist_ok=True)
    paths: dict[int, Path] = {}
    for slot, name, group in SCORES:
        p = out / f"{slot:02d}-{name}.xy"
        p.write_text(score_of(name, group))
        paths[slot] = p
    return paths


def verify(scores: dict[int, Path], work: Path) -> list[str]:
    work.mkdir(parents=True, exist_ok=True)
    rows, lines = [], {}
    for slot, name, group in SCORES:
        text, s = dump_of(scores[slot], slot, work)
        got = {int(n): v.strip() for n, v in re.findall(r"^T(\d) group (\S+)$", text, re.M)}
        if got.get(TRACK) != WORD[group]:
            raise RuntimeError(f"{name}: T{TRACK} reads group {got.get(TRACK)!r}, the score says {group!r}")
        stray = {n: v for n, v in got.items() if n != TRACK}
        if stray:
            raise RuntimeError(f"{name}: another track is in a group: {stray}")
        lines[slot] = [l for l in s.lines if l.split()[:1] != ["group"]]
        rows.append(f"{slot} {name:13} T{TRACK} group {got.get(TRACK, 'engine (melodic)')}")
    if lines[1] != lines[2]:
        raise RuntimeError("the two projects differ in more than the group line")
    return rows


def main(argv: list[str]) -> int:
    out = Path(argv[1]) if len(argv) > 1 else ROOT / "build/group"
    scores = write(out)
    for row in verify(scores, out / "verify"):
        print(row)
    print(f"{len(scores)} scores in {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
