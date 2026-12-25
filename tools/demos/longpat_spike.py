#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Variable patterns on the unit (the 2026-12-06 variable-patterns landing, spec 11): two scores of harbor for
tools/song_to_unit.py -- harbor, and harbor long, the same music with its three busiest tracks' patterns of scenes 5 and
6 at 256 steps (their four bars written four times), a cutoff lock crossing pages (steps 60-70 and 188-196) and a MOD
pattern of 256 steps with a smooth lane -- so tools/load_probe.py --song reads what playing past the first page costs.

  uv run python tools/demos/longpat_spike.py [OUTDIR]
      writes build/varpat/01-harbor.xy, 02-harbor-long.xy, then checks them on the host
  uv run python tools/song_to_unit.py --port 'LOOM-8 FM-1' 1=build/varpat/01-harbor.xy 2=build/varpat/02-harbor-long.xy
  uv run python tools/load_probe.py --slot 1 --song ...      (then --slot 2)

Both scores play scenes 5 and 6 for 16 bars each (harbor's busiest stretch, so 60 s of --song stays inside it), so a
256-step pattern plays all its pages while the 64-step one loops four times: the same notes. harbor's own MOD pattern of
64 steps carries the same smooth lane in the first score, so the two differ only in lengths, pages and the lock's second
crossing. verify() runs each project on the host and reads the dump back: the long patterns are 256 steps, the others
64, and the lock reaches a step past 64."""
from __future__ import annotations

import collections
import re
import runpy
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(ROOT / "tools"))
import song_to_unit as su  # noqa: E402

HOST = su.HOST
SCENES = (5, 6)                                            # harbor's busiest scenes, the song's middle
SONG = "song 5:16 6:16"
LOCKS = (range(60, 71), range(188, 197))                   # (1-based steps: the first and third page boundaries)


def harbor(name: str = "harbor") -> list[str]:
    song = runpy.run_path(str(HERE / "harbor.py"), run_name="longpat_spike_source")["song"]
    song.project = song.name = name
    return song.score().splitlines()


def plan(lines: list[str]) -> tuple[list[tuple[int, int]], int]:
    """the patterns to lengthen (track, pattern), and the track the lock goes on"""
    count = collections.Counter(int(l.split()[1]) for l in lines if l.split()[:1] == ["notes"])
    busy = [t for t, _ in count.most_common(3)]
    scenes = {int(w[1]): [int(x) for x in w[2:]] for w in (l.split() for l in lines) if w[:1] == ["scenedef"]}
    pats = sorted({(t, scenes[s][t - 1]) for s in SCENES for t in busy})
    return pats, busy[0]


def score_of(name: str, long: bool) -> str:
    lines = harbor(name)
    pats, lock_trk = plan(lines)
    n = 256 if long else 64
    out = []
    for l in lines:
        w = l.split()
        if w[:1] == ["song"]:
            l = SONG
        elif long and w[:1] == ["pat"] and (int(w[1]), int(w[2])) in pats:
            l = " ".join(["pat", w[1], w[2], "256", *w[4:]])
        out.append(l)
        if long and w[:1] == ["notes"] and (int(w[1]), int(w[2])) in pats:
            for k in (1, 2, 3):                            # (its four bars again, three times)
                out.append(" ".join(["notes", w[1], w[2], songkit_num(float(w[3]) + 64 * k), *w[4:]]))
    lt, lp = next(p for p in pats if p[0] == lock_trk)
    extra = []
    for r in LOCKS[: 2 if long else 1]:
        for i, s in enumerate(r):
            if s <= n:
                extra.append(f"lock {lt} {lp} {s} cut {40 + 6 * i}")
    extra += [f"modpat 1 {n}", f"modlane 1 {lock_trk} x1 smooth",
              f"modval 1 {lock_trk} x1 1 20 {n // 2 + 1} 110 {n} 20"] + [f"scenemod {s} 1" for s in SCENES]
    at = next(i for i, l in enumerate(out) if l.split()[:1] == ["song"])
    out[at:at] = extra
    return "\n".join(out) + "\n"


def songkit_num(x: float) -> str:
    return str(int(x)) if x == int(x) else str(x)


def dump_of(score: Path, slot: int, work: Path) -> tuple[str, su.Song]:
    s = su.project(score, slot)
    script = "\n".join(["wait 300", *s.lines, f"projsave 1 {s.name}", "wait 200", f"dump {work / (s.name + '.txt')} 1"])
    (work / f"{s.name}.xy").write_text(script + "\n")
    r = subprocess.run([str(HOST), str(work / f"{s.name}.xy"), str(work)], capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError(f"{s.name}: the host failed: {(r.stdout + r.stderr)[-400:]}")
    return (work / f"{s.name}.txt").read_text(), s


def main(argv: list[str]) -> int:
    out = Path(argv[1]) if len(argv) > 1 else ROOT / "build/varpat"
    out.mkdir(parents=True, exist_ok=True)
    pats, lock_trk = plan(harbor())
    for slot, name, long in ((1, "harbor", False), (2, "harbor-long", True)):
        p = out / f"{slot:02d}-{name}.xy"
        p.write_text(score_of(name, long))
        (out / "verify").mkdir(exist_ok=True)
        text, _s = dump_of(p, slot, (out / "verify").resolve())
        for t, pt in pats:
            got = re.search(rf"^T{t} P{pt} len (\d+)", text, re.M)
            want = 256 if long else 64
            if not got or int(got.group(1)) != want:
                raise RuntimeError(f"{name}: T{t} P{pt} reads {got and got.group(1)}, want {want}")
        past = re.search(rf"^T{lock_trk} P\d+ S(19\d) lock", text, re.M)
        if long and not past:
            raise RuntimeError(f"{name}: no lock past step 64 in the dump")
        print(f"{slot} {name:12} {len(pats)} patterns at {256 if long else 64} steps "
              f"({', '.join(f'T{t} P{p}' for t, p in pats)}); lock on T{lock_trk}{' to S' + past.group(1) if past else ''}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
