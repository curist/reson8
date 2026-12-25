#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Songs into project slots on a unit, with nothing else on it touched.

  uv run --with mido --with python-rtmidi python tools/song_to_unit.py --port 'LOOM-8 FM-1' \
      4=paper_lantern 5=slow_tide [--dry-run]
  python3 tools/song_to_unit.py --over BACKUP 3=rubber_squelch      (offline: build and check only)

A SONG is a demo's name (its score made now, tools/demo_scores.py: build/demos/scores/), a song script's path, or a
score's path (a variant a tool wrote, build/fenv/harbor_fenv_amp.xy).

A song says what it is, not where it goes (tools/demos/songkit.py: its score names its project); the slot is chosen
here. The steps, each refusing to go on when it fails:
  1. back up the unit (tools/device.py backup: build/backups/<time>/)
  2. build the new store over that backup on the host simulator: the backup restored, each score's project
     (projnew or bandnew to its song, without its checks) saved into its slot under its name, the store written out
  3. compare the two stores part by part: only the chosen slots' parts may differ (app/app.h: slot s owns objects
     OBJ_PROJ(s-1, 0..6)); anything else differing (the open project's slot, the presets) stops it here
  4. restore the new store with step 1's backup as its proof (base/tools/fm1_backup.py restore --proof: a MIDI Stop
     first, then no question on the FM-1 unless its store changed after step 1; if it asks, SEL yes, HOME no)
  5. back up again and compare: the unit must hold exactly the file sent
--dry-run stops after 3. The way back is step 1's backup, printed at the end with the rest of the record.

The host must be built from the firmware the unit runs (./build.sh --host): it writes the store in its own format.
"""
from __future__ import annotations

import argparse
import re
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HOST = ROOT / "build/app/host/reson8_host"
sys.path.insert(0, str(ROOT / "base/tools"))
import fm1_backup as B  # noqa: E402
sys.path.insert(0, str(ROOT / "tools"))
import demo_scores  # noqa: E402
sys.path.insert(0, str(ROOT / "tools/demos"))
from songkit import PROJECT, PROJECT_NAME  # noqa: E402  (the score's project line and the one rule for its name)

NPROJ, PROJ_NOBJ, OBJ_PROJ0 = 8, 7, 2              # app/app.h: the project slots and their objects
LEAVE = ("expect", "projsave", "backup", "dump", "restore", "wav", "wavstop", "stats", "tap", "turn", "bars", "play",
         "throw", "scene", "key", "shot")         # a score's lines that check, save, play or perform: not its project


class Refused(Exception):
    pass


@dataclass(frozen=True)
class Song:
    slot: int                                      # 1..8
    name: str                                      # the project's name on the unit
    lines: tuple[str, ...]                         # projnew (bandnew) .. the song: what the project is
    score: Path


def slot_objects(slot: int) -> frozenset[int]:
    """the store's parts slot 1..8 owns"""
    return frozenset(range(OBJ_PROJ0 + (slot - 1) * PROJ_NOBJ, OBJ_PROJ0 + slot * PROJ_NOBJ))


def project(score: Path, slot: int) -> Song:
    """a score's project: its name (songkit's line, else the file's stem), its lines from projnew (bandnew) to the
    song"""
    text = score.read_text().splitlines()
    names = [l[len(PROJECT):].strip() for l in text if l.startswith(PROJECT)]
    name = names[0] if names else score.stem
    if not re.fullmatch(PROJECT_NAME, name):
        raise Refused(f"{score}: the project's name {name!r} is not one word of 1..15 characters")
    try:
        start = next(i for i, l in enumerate(text) if l.split()[:1] in (["projnew"], ["bandnew"]))
    except StopIteration:
        raise Refused(f"{score}: no projnew or bandnew, so no project to take") from None
    lines = []
    for l in text[start:]:
        w = l.split()
        if l.startswith("# ----") or (w and w[0] == "tap"):
            break                                  # (the score's playing begins)
        if w and not w[0].startswith("#") and w[0] not in LEAVE:
            lines.append(l)
    if not any(l.split()[0] == "song" for l in lines):
        raise Refused(f"{score}: no song line: a project with nothing to play")
    return Song(slot, name, tuple(lines), score)


def host_script(over: Path, songs: list[Song], out: str) -> str:
    w = [f"restore {over.resolve()}", "wait 1000"]
    for s in songs:
        w += [f"# slot {s.slot}: {s.score}", *s.lines, f"projsave {s.slot} {s.name}", "wait 200"]
    w.append(f"backup out:{out}")
    return "\n".join(w) + "\n"


def build(over: Path, songs: list[Song], work: Path) -> Path:
    """the new store: `over` with each song saved into its slot, on the host"""
    if not HOST.exists():
        raise Refused(f"no host simulator at {HOST.relative_to(ROOT)}: ./build.sh --host")
    work.mkdir(parents=True, exist_ok=True)
    (work / "build.xy").write_text(host_script(over, songs, "store.bin"))
    r = subprocess.run([str(HOST), str(work / "build.xy"), str(work)], capture_output=True, text=True)
    (work / "build.log").write_text(r.stdout + r.stderr)
    if r.returncode or "FAIL" in r.stdout or not (work / "store.bin").exists():
        raise Refused(f"the host could not build the store: {(r.stdout + r.stderr)[-600:]}")
    return work / "store.bin"


def parts(path: Path) -> dict[int, bytes]:
    image, _ = B.split(path.read_bytes())         # type: ignore[no-untyped-call]  # (fm1_backup is untyped)
    return dict(B.parse(image)[1])                # type: ignore[no-untyped-call]


def changed(old: Path, new: Path) -> frozenset[int]:
    a, b = parts(old), parts(new)
    return frozenset(k for k in set(a) | set(b) if a.get(k) != b.get(k))


def check(old: Path, new: Path, slots: list[int]) -> frozenset[int]:
    """the parts that differ, all of them the chosen slots'; Refused otherwise"""
    ours = frozenset().union(*(slot_objects(s) for s in slots))
    diff = changed(old, new)
    stray = sorted(diff - ours)
    if stray:
        raise Refused(f"the new store also changes parts outside slots {slots}: objects {stray} "
                      f"(slots {sorted({(o - OBJ_PROJ0) // PROJ_NOBJ + 1 for o in stray if o >= OBJ_PROJ0})}); "
                      "nothing was sent")
    return diff


def parse_args(argv: list[str] | None) -> argparse.Namespace:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("songs", nargs="+", metavar="SLOT=SONG")
    ap.add_argument("--port", help="the unit's MIDI port (steps 1, 4, 5)")
    ap.add_argument("--over", type=Path, help="build over this backup instead of the unit's (offline: no unit)")
    ap.add_argument("--dry-run", action="store_true", help="stop before the restore")
    a = ap.parse_args(argv)
    if not a.over and not a.port:
        ap.error("--port (a unit) or --over (a backup) is needed")
    pairs = []
    for s in a.songs:
        m = re.fullmatch(r"([1-8])=(.+)", s)
        if not m:
            ap.error(f"{s!r}: SLOT=SONG, a slot 1..8")
        pairs.append((int(m[1]), Path(m[2])))
    if len({p[0] for p in pairs}) != len(pairs):
        ap.error("a slot named twice")
    a.pairs = pairs
    return a


def score_of(song: Path) -> Path:
    """a song's score: a score's path as it is, else the demo or script made into build/demos/scores (one score)"""
    if song.suffix == ".xy" and song.is_file():
        return song
    try:
        made = demo_scores.make([str(song)])
    except RuntimeError as e:
        raise Refused(f"{song}: {e}") from e
    if len(made) != 1:
        raise Refused(f"{song} writes {len(made)} scores ({', '.join(p.name for p in made)}): name one")
    return made[0]


def device(action: str, port: str) -> Path:
    """tools/device.py backup: the backup's folder"""
    r = subprocess.run([sys.executable, str(ROOT / "tools/device.py"), action, "--port", port], cwd=ROOT,
                       capture_output=True, text=True)
    m = re.search(r"Backup complete: (\S+)", r.stdout)
    if r.returncode or not m:
        raise Refused(f"the backup failed: {(r.stdout + r.stderr)[-400:]}")
    return Path(m[1])


def main(argv: list[str] | None = None) -> int:
    a = parse_args(argv)
    try:
        songs = [project(score_of(song), slot) for slot, song in a.pairs]
        if a.over:
            before, work = a.over, ROOT / "build/song_to_unit" / a.over.stem
        else:
            folder = device("backup", a.port)
            before, work = folder / "projects.bin", folder / "song_to_unit"
            print(f"1. backed up: {before.relative_to(ROOT)}")
        new = build(before, songs, work)
        print(f"2. built: {new.relative_to(ROOT)}")
        for s in songs:
            print(f"     slot {s.slot}: {s.name} ({s.score})")
        diff = check(before, new, [s.slot for s in songs])
        print(f"3. only the chosen slots differ: objects {sorted(diff)}")
        if a.over or a.dry_run:
            print("   (stopped: nothing sent)")
            return 0
        print("4. restoring, step 1's backup the proof (the FM-1 asks only if its store changed since: then SEL yes)",
              flush=True)
        r = subprocess.run([sys.executable, str(ROOT / "base/tools/fm1_backup.py"), "restore", str(new), "--port",
                            a.port, "--yes", "--proof", str(before)], cwd=ROOT, capture_output=True, text=True)
        tail = re.sub(r".*\x1b\[K", "", (r.stdout + r.stderr).strip().splitlines()[-1])
        print(f"   {tail}")
        if r.returncode:
            raise Refused("the restore did not complete; the unit is as step 1's backup has it")
        after = device("backup", a.port) / "projects.bin"
        if after.read_bytes() != new.read_bytes():
            raise Refused(f"the read-back {after.relative_to(ROOT)} is not the store sent")
        print(f"5. read back, the same as sent: {after.relative_to(ROOT)}")
        print(f"   the way back: restore {before.relative_to(ROOT)}")
        return 0
    except (Refused, B.BackupError, OSError) as e:
        print(f"song_to_unit: {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
