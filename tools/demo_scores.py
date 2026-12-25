#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The demo songs' scores, made from their scripts into build/demos/scores/ when something needs them.

A song lives in tools/demos/<name>.py or tools/demos/stress_test/<name>.py. Its script generates the .xy
the host plays on the way to a unit (tools/song_to_unit.py), a render (render.sh) or a test
that plays every demo. tools/lint_demos_xy.py keeps each score's sha256 in tools/demos/scores.sha256, so a change
that moves a song's score still shows in review. engines_song.xy, written by hand before songkit, stays committed.

    python3 tools/demo_scores.py [SONG ...]      # prints each score's path, one a line

SONG is a song's name (harbor), its script or score path (tools/demos/harbor.py, harbor.xy), or a script elsewhere
(a variant in a scratch directory: whatever scores it writes); with none, every song and engines_song.xy. Making a
score needs the host (make host): songkit checks every name a song writes against it.
"""
import ast
import concurrent.futures
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DEMOS = ROOT / "tools/demos"
SCORES = ROOT / "build/demos/scores"
BY_HAND = {"engines_song.xy"}                    # written by hand before songkit: no script, committed


def discover(demos: Path, where: str = "tools/demos", *,
             include_stress: bool = True) -> tuple[dict[str, set[str]], list[str]]:
    """the song scripts in demos and the scores each writes, read without importing them: a script that calls Song
    (an alias, a subclass) writes its stem's .xy, or each name of a literal DEMO_NAMES tuple beside its music; and
    what is wrong with them"""
    scripts = {}
    bad = []
    paths = list(demos.glob("*.py"))
    if include_stress:
        paths.extend(demos.glob("stress_test/*.py"))
    for p in sorted(paths):
        script = p.relative_to(demos).as_posix()
        tree = ast.parse(p.read_text(), filename=str(p))
        constructors = {"Song"}
        for n in ast.walk(tree):
            if isinstance(n, ast.ImportFrom) and (n.module or "").rsplit(".", 1)[-1] == "songkit":
                constructors.update(a.asname or a.name for a in n.names if a.name == "Song")

        def is_song(expr: ast.expr) -> bool:
            return ((isinstance(expr, ast.Name) and expr.id in constructors)
                    or (isinstance(expr, ast.Attribute) and expr.attr == "Song"))

        for n in tree.body:
            if isinstance(n, ast.ClassDef) and any(is_song(base) for base in n.bases):
                constructors.add(n.name)
        calls = [n for n in ast.walk(tree) if isinstance(n, ast.Call)]
        if not any(is_song(c.func) for c in calls):
            continue
        if any(isinstance(c.func, ast.Name) and c.func.id == "getattr" for c in calls):
            bad.append(f"{where}/{script}: builds with getattr: this rule reads the written calls, so write them out")

        names = (p.stem,)
        for n in tree.body:
            if isinstance(n, ast.Assign) and any(isinstance(t, ast.Name) and t.id == "DEMO_NAMES" for t in n.targets):
                try:
                    names = ast.literal_eval(n.value)
                except (ValueError, SyntaxError):
                    names = ()
        if (not isinstance(names, tuple) or not names
                or not all(isinstance(x, str) and x and Path(x).name == x for x in names)
                or len(set(names)) != len(names)):
            bad.append(f"{where}/{script}: DEMO_NAMES must be a literal tuple of distinct song names")
            continue
        scripts[script] = {f"{name}.xy" for name in names}
    return scripts, bad


def score_owners(scripts: dict[str, set[str]], bad: list[str]) -> dict[str, str]:
    """Both song directories write into one flat score directory. Each output needs a unique owner."""
    owners = {}
    for py, scores in scripts.items():
        for name in sorted(scores):
            if name in BY_HAND or name in owners:
                bad.append(f"tools/demos/{name}: claimed by {owners.get(name, 'BY_HAND')} and {py}")
            owners[name] = py
    return owners


def run(script: Path, root: Path = ROOT) -> dict[str, bytes]:
    """the scores a script writes now, by name, made in a directory of its own (scripts run side by side)"""
    with tempfile.TemporaryDirectory() as d:
        r = subprocess.run([sys.executable, str(script), "--out", d], cwd=root, capture_output=True, text=True,
                           timeout=600, close_fds=False)
        if r.returncode:
            raise RuntimeError(f"{script.name} writes no score: {(r.stdout + r.stderr).strip()[-500:]}")
        return {p.name: p.read_bytes() for p in Path(d).glob("*.xy")}


def make(songs=(), out: Path = SCORES, demos: Path = DEMOS) -> list[Path]:
    """the songs' scores made into out (every song when none is named, the by-hand scores with them), in the order
    asked; a by-hand score is its committed file"""
    scripts, bad = discover(demos)
    owner = score_owners(scripts, bad)
    if bad:
        raise RuntimeError("\n".join(bad))
    asks: list[tuple[Path | None, str | None]] = []   # (the script to run, the score wanted: None for all it writes)
    for s in songs or [*sorted(scripts), *sorted(BY_HAND)]:
        p = Path(s)
        if p.as_posix() in scripts and not p.is_file():
            asks.append((demos / p, None))
            continue
        if p.suffix == ".py" and (p.is_file() or (demos / p.name).is_file()):
            asks.append((p if p.is_file() else demos / p.name, None))
            continue
        name = f"{p.stem}.xy"
        if name in BY_HAND:
            asks.append((None, name))
        elif name in owner:
            asks.append((demos / owner[name], name))
        else:
            raise RuntimeError(f"no song {s!r}: a name of tools/demos (harbor), its script or a script's path")
    todo = sorted({a for a, _ in asks if a}, key=str)
    out.mkdir(parents=True, exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as ex:
        made = dict(zip(todo, ex.map(run, todo)))
    for got in made.values():
        for name, data in got.items():
            tmp = out / f".{name}.{os.getpid()}"
            tmp.write_bytes(data)
            os.replace(tmp, out / name)               # (whole or not at all: another run may be reading it)
    paths: list[Path] = []
    for py, name in asks:
        if py is None:
            paths.append(demos / name)
        elif name is None:
            paths += [out / n for n in sorted(made[py])]
        elif name in made[py]:
            paths.append(out / name)
        else:
            raise RuntimeError(f"{py.name} did not write {name} (it wrote {sorted(made[py])})")
    return paths


def score(song: str) -> Path:
    """one song's score, made now (make): a tool built on a demo (harbor) reads it from here"""
    return make([song])[0]


if __name__ == "__main__":
    try:
        for path in make(sys.argv[1:]):
            print(path)
    except RuntimeError as e:
        sys.exit(f"demo_scores: {e}")
