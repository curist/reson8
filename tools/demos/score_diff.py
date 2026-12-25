#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Two .xy scores compared as music, not as text: is a rewrite of a song the same song?

What is compared:
  setup     each track's preset and the final value of each knob and parameter it sets (a later line overrides)
  project   the tempo, the groove type, the master knobs
  timeline  song slot by song slot, each track's pattern there: its notes (pitches as numbers, so Eb3 = D#3), drum
            hits, locks, conditions, nudges and tricks, its pattern options, or that it is muted
What is not: pattern and scene numbers, the order lines come in, comments, and the lines after the song's (saving,
playing, checks). Two scores that differ only there play the same.

  score_diff.py OLD.xy NEW.xy [--preset OLD=NEW ...] [--kit-swap T ...]

--preset counts OLD's preset as NEW's (a song moved to other sounds on purpose); --kit-swap T leaves out track T's
kit keys (dK.model, .kN, .volume, .pan, .mode, .decay: another kit on purpose). Exit 0: the same music; 1: what
differs, printed. tools/demos/melodic_pair.py's port was checked with it (melodic_pair.md)."""
from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path
from typing import NamedTuple

sys.path.insert(0, str(Path(__file__).resolve().parent))
from songkit import midi  # noqa: E402

KIT_KEY = re.compile(r"^d\d+\.(model|k\d|volume|pan|mode|decay)$")
MARKS = ("notes", "hits", "trick", "chance", "nudge", "lock")
NSEQ = 10                                          # tracks a scene sets: 1-8, the conductor, the throws

Setup = dict[int, dict[tuple[str, ...], str]]


class Part(NamedTuple):
    """what one track does in one song slot"""
    track: int
    muted: bool
    lines: tuple[tuple[str, ...], ...] = ()       # its pattern's notes, hits and marks, sorted, steps from 1
    options: tuple[str, ...] = ()                 # its pattern's length and options (pat's words after the number)


Slot = tuple[Part, ...]


def parse(text: str, presets: dict[str, str] | None = None,
          kit_swap: frozenset[int] = frozenset()) -> tuple[Setup, dict[str, str], list[tuple[int, Slot]]]:
    """a score's (setup, project, timeline)"""
    presets = presets or {}
    setup: Setup = {}
    project: dict[str, str] = {}
    pats: dict[tuple[int, int], list[tuple[str, ...]]] = {}
    opts: dict[tuple[int, int], tuple[str, ...]] = {}
    scenes: dict[int, list[int]] = {}
    mutes: dict[int, str] = {}
    song: list[tuple[int, int]] = []
    for line in text.splitlines():
        w = line.split()
        if not w or w[0].startswith("#"):
            continue
        c = w[0]
        if c == "song":
            song = [(int(x.split(":")[0]), int(x.split(":")[1]) if ":" in x else 1) for x in w[1:]]
            break                                  # (what follows saves, plays and checks)
        if c == "preset":
            name = " ".join(w[2:])
            setup.setdefault(int(w[1]), {})[("preset",)] = presets.get(name, name)
        elif c in ("knob", "param"):
            t = int(w[1])
            if not (t in kit_swap and KIT_KEY.match(w[2])):
                setup.setdefault(t, {})[(c, w[2])] = w[3]
        elif c in ("projnew", "bandnew"):
            project["new project"] = " ".join(w)   # (projnew: a band drawn at random)
        elif c == "bpm":
            project["bpm"] = w[1]
        elif c == "groove":
            project["groove"] = w[1]
        elif c == "mst":
            project[f"mst {w[1]}"] = w[2]
        elif c == "pat":
            opts[int(w[1]), int(w[2])] = tuple(w[3:])
        elif c in MARKS:
            args = w[3:]
            if c == "notes":
                args = args[:3] + [str(midi(n)) for n in args[3:]]
            pats.setdefault((int(w[1]), int(w[2])), []).append((c, *args))
        elif c == "scenedef":
            scenes[int(w[1])] = [int(x) for x in w[2:]]
        elif c == "scenemute":
            mutes[int(w[1])] = w[2]
    timeline: list[tuple[int, Slot]] = []
    for sc, bars in song:
        slot: list[Part] = []
        for t in range(1, NSEQ + 1):
            p = max(1, scenes.get(sc, [])[t - 1] if t <= len(scenes.get(sc, [])) else 1)
            if t <= len(mutes.get(sc, "")) and mutes[sc][t - 1] == "x":
                slot.append(Part(t, True))
            elif (t, p) in pats:
                slot.append(Part(t, False, tuple(sorted(pats[t, p])), opts.get((t, p), ())))
        timeline.append((bars, tuple(slot)))
    return setup, project, timeline


def diff(a: str, b: str, presets: dict[str, str] | None = None, kit_swap: frozenset[int] = frozenset()) -> list[str]:
    """what differs between scores a and b as music, a line each; [] when nothing does"""
    sa, pa, ta = parse(a, presets, kit_swap)
    sb, pb, tb = parse(b, None, kit_swap)
    out: list[str] = []
    for t in sorted(set(sa) | set(sb)):
        x, y = sa.get(t, {}), sb.get(t, {})
        for k in sorted(set(x) | set(y)):
            if x.get(k) != y.get(k):
                out.append(f"T{t} {' '.join(k)}: {x.get(k)} -> {y.get(k)}")
    for key in sorted(set(pa) | set(pb)):
        if pa.get(key) != pb.get(key):
            out.append(f"{key}: {pa.get(key)} -> {pb.get(key)}")
    if [n for n, _ in ta] != [n for n, _ in tb]:
        out.append(f"the song's slots: {[n for n, _ in ta]} -> {[n for n, _ in tb]} bars")
    bar = 0
    for i, ((bars, slot_a), (_, slot_b)) in enumerate(zip(ta, tb), 1):
        xs, ys = {e.track: e for e in slot_a}, {e.track: e for e in slot_b}
        for t in sorted(set(xs) | set(ys)):
            ex, ey = xs.get(t), ys.get(t)
            if ex == ey:
                continue
            where = f"song slot {i} (bar {bar + 1}), T{t}"
            if ex and ey and not ex.muted and not ey.muted:
                gone = sorted(set(ex.lines) - set(ey.lines))
                new = sorted(set(ey.lines) - set(ex.lines))
                if ex.options != ey.options:
                    out.append(f"{where}: pattern options {' '.join(ex.options) or '-'} -> "
                               f"{' '.join(ey.options) or '-'}")
                out += [f"{where}: only in the old: {' '.join(g)}" for g in gone[:3]]
                out += [f"{where}: only in the new: {' '.join(n)}" for n in new[:3]]
                if len(gone) > 3 or len(new) > 3:
                    out.append(f"{where}: ... ({len(gone)} lines only in the old, {len(new)} only in the new)")
            else:
                out.append(f"{where}: {_what(ex)} -> {_what(ey)}")
        bar += bars
    return out


def _what(e: Part | None) -> str:
    if e is None:
        return "nothing"
    return "muted" if e.muted else f"a pattern of {len(e.lines)} lines"


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("old")
    ap.add_argument("new")
    ap.add_argument("--preset", action="append", default=[], metavar="OLD=NEW")
    ap.add_argument("--kit-swap", action="append", type=int, default=[], metavar="T")
    a = ap.parse_args(argv)
    presets = dict(p.split("=", 1) for p in a.preset)
    out = diff(Path(a.old).read_text(), Path(a.new).read_text(), presets, frozenset(a.kit_swap))
    print("\n".join(out) if out else "the same music")
    return 1 if out else 0


if __name__ == "__main__":
    sys.exit(main())
