#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Every demo song builds, and its score is the one tools/demos/scores.sha256 names.

Why: a song is its script (tools/demos/<name>.py); its .xy score is made when something needs it, into
build/demos/scores/ (tools/demo_scores.py), and is not committed: two committed sources of truth were one too many.
What committing them caught, this keeps: a change that moves what a song plays -- the song's own edit, or songkit's,
or the host's names and numbers it writes -- changes the score's line in scores.sha256, so it shows in review, and a
song that no longer builds fails here, not on the way to a unit. 2026-12-06, the tidy-up after the review, had found
songkit_test pinning seven of the sixteen committed scores and the rest nothing; 2026-12-18 the scores left git.

Songs are found without importing them (demo_scores.discover). A band (tools/demos/bands/*.py: the tracks several
songs share) builds no Song. Discovery reads tools/demos/*.py and tools/demos/stress_test/*.py.
The inventory is checked even without a current host. With one, each script runs in its own directory and
its scores' hashes are compared. Selecting either score of a pair checks both. --update writes the selected songs'
hashes (a song added, or a change whose new scores are meant).

    make lint-demos                                  # every demo, also run by make lint
    make lint-demos DEMOS="harbor tirta"              # names, scripts, scores or globs
    python3 tools/lint_demos_xy.py --update harbor   # harbor's new hash, to commit
"""
import argparse
import concurrent.futures
import hashlib
import os
import subprocess
import sys
from fnmatch import fnmatchcase
from pathlib import Path

import demo_scores
from demo_scores import BY_HAND, discover

HASHES = "scores.sha256"                          # in tools/demos: `<sha256>  <score>.xy` a line, sorted


def tracked(root: Path) -> set[str]:
    """the files of tools/demos git holds, named from that directory (no git: what is there)"""
    r = subprocess.run(["git", "ls-files", "--", "tools/demos"], cwd=root, capture_output=True, text=True)
    if r.returncode:
        demos = root / "tools/demos"
        return {p.relative_to(demos).as_posix() for p in demos.rglob("*") if p.suffix in (".py", ".xy")}
    return {l[len("tools/demos/"):] for l in r.stdout.splitlines() if l.startswith("tools/demos/")}


def select(ap, args, demos, candidates):
    """Accept a quoted glob or the shell's expansion of it, which can include non-song helper scripts."""
    if not args:
        return candidates
    selected = set()
    for arg in args:
        path = Path(arg)
        pattern = path.name
        matches = {x for x in candidates if fnmatchcase(Path(x).name, pattern) or fnmatchcase(Path(x).stem, pattern)}
        if path.parent.name == "stress_test" and pattern.endswith(".py"):
            matches = {x for x in matches if x.startswith("stress_test/")}
        if not matches and not (pattern.endswith(".py") and (demos / pattern).is_file()):
            ap.error(f"no demo matches {arg!r}")
        selected.update(matches)
    if not selected:
        ap.error("no demos selected")
    return selected


def read_hashes(f: Path) -> dict[str, str]:
    if not f.is_file():
        return {}
    return {name: h for h, name in (ln.split(None, 1) for ln in f.read_text().splitlines() if ln.strip())}


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="every demo song builds, and its score's hash is the committed one")
    ap.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    ap.add_argument("--update", action="store_true", help="write the selected songs' hashes into scores.sha256")
    ap.add_argument("demos", nargs="*", help="demo names, .py or .xy files, or globs (default: all)")
    args = ap.parse_args(argv)
    root = args.root.resolve()
    demos = root / "tools/demos"
    sys.path.insert(0, str(demos))
    import songkit as sk

    have = tracked(root)
    scripts, bad = discover(demos)
    owners = demo_scores.score_owners(scripts, bad)
    hashes = read_hashes(demos / HASHES)

    selected = select(ap, args.demos, demos, scripts.keys() | owners.keys() | BY_HAND)
    scripts = {py: outputs for py, outputs in scripts.items() if py in selected or outputs & selected}
    for name in sorted((selected & BY_HAND) - {n for n in have if (demos / n).is_file()}):
        bad.append(f"tools/demos/{name}: hand-written score is not committed")
    if not args.demos:
        files = {p.relative_to(demos).as_posix() for p in demos.rglob("*")
                 if p.is_file() and p.suffix in (".py", ".xy")}
        nested = files | {n for n in have if "/" in n}
        allowed = {n for n in nested if Path(n).parent.as_posix() in ("bands", "stress_test") and n.endswith(".py")}
        for name in sorted(n for n in nested - allowed if "/" in n):
            bad.append(f"tools/demos/{name}: expected *.py, stress_test/*.py or bands/*.py")
        band_songs, band_bad = discover(demos / "bands", "tools/demos/bands", include_stress=False)
        bad += band_bad
        for py in sorted(band_songs):
            bad.append(f"tools/demos/bands/{py}: builds a Song: a song goes in tools/demos, where its score is checked")
        for name in sorted(n for n in files | have if n.endswith(".xy") and "/" not in n and n not in BY_HAND):
            bad.append(f"tools/demos/{name}: scores are made into build/demos/scores (tools/demo_scores.py), not "
                       "kept here: delete it" + (" (git rm)" if name in have else ""))
        for name in sorted(n for n in have if n.endswith(".py") and not (demos / n).is_file()):
            bad.append(f"tools/demos/{name}: git has it and it is not there")
        if not args.update:
            for name in sorted(hashes.keys() - owners.keys()):
                bad.append(f"tools/demos/{HASHES}: {name}, which no script writes (--update drops it)")

    for py in sorted(scripts):
        if py not in have:
            bad.append(f"tools/demos/{py}: demo script is not committed")
        if not args.update:
            for name in sorted(scripts[py] - hashes.keys()):
                bad.append(f"tools/demos/{name}: no hash in {HASHES} -- `python3 tools/lint_demos_xy.py --update "
                           f"{Path(name).stem}` and commit it")

    host = root / "build/app/host/reson8_host"
    if not host.exists():
        print("  tools/demos: no host (make host): the scores were not made")
    elif sk.stale(host):
        print(f"  tools/demos: {sk.shown(host)} is older than the app's source (./build.sh --host): the scores were "
              "not made")
    else:
        def score(py: str) -> tuple[list[str], dict[str, str]]:
            """what is wrong with py's scores, and their hashes now"""
            try:
                got = demo_scores.run(demos / py, root)
            except RuntimeError as e:
                return [f"tools/demos/{e}"], {}
            out = [f"tools/demos/{py}: wrote {sorted(got)}, expected {sorted(scripts[py])}"] \
                if got.keys() != scripts[py] else []
            now = {x: hashlib.sha256(data).hexdigest() for x, data in got.items() if x in scripts[py]}
            for x in sorted(now):
                if x in hashes and hashes[x] != now[x] and not args.update:
                    out.append(f"tools/demos/{py}: its score {x} changed ({now[x][:12]}, was {hashes[x][:12]}): if "
                               f"that is meant, `python3 tools/lint_demos_xy.py --update {Path(x).stem}` and commit "
                               f"tools/demos/{HASHES}")
            return out, now
        # (in parallel, the findings in filename order: one at a time the demos were 4 s of make lint's 5)
        new = dict(hashes)
        if args.update and not args.demos:
            new = {}
        with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as ex:
            for found_bad, now in ex.map(score, sorted(scripts.keys() & have if not args.update else scripts)):
                bad += found_bad
                new.update(now)
        if args.update:
            for name in sorted(new.keys() | hashes.keys()):
                if new.get(name) != hashes.get(name):
                    print(f"  {name}: {(hashes.get(name) or 'none')[:12]} -> {(new.get(name) or 'dropped')[:12]}")
            (demos / HASHES).write_text("".join(f"{new[n]}  {n}\n" for n in sorted(new)))
    if args.update and (not host.exists() or sk.stale(host)):
        bad.append("--update needs a current host (make host): nothing written")
    for line in bad:
        print(line)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
