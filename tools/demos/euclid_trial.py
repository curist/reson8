#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The Euclid trial's scores (landing 5 of 81, plan Task 8): harbor-euc and harbor-hits from harbor.xy (made now).

  python3 tools/demos/euclid_trial.py [--out DIR]      (default build/euclid-trial)

harbor-euc adds Euclid entries on every T1 pattern harbor uses and on T6's non-empty patterns (5/16 scaled to each
pattern's length, at that pattern's first note); harbor-hits writes the same hits into the steps (`hits` strings for the
kit, `notes` at 100 for T6's empty steps). The added lines sit in the project part, immediately before `song`:
song_to_unit.project() takes a score only up to its first `# ----` or `tap`, so a line after them never reaches the unit.

The densities are the plan's per 16 steps, scaled to each pattern's own length from harbor.xy (`pat T P LEN`):
closed hat 7/16, open hat 3/8, rim 5/16, clap 2/16 offset 4, low tom 3/16, high tom 5/16 offset 2; T6 5/16. Every
entry has LENGTH "pattern" and VELOCITY none. harbor-hits uses `x` (100) on an empty step and `1` (14, under any step's
velocity) on a step with sounds, so a step keeps its velocity and the added hit plays at it, as Euclid's none does; a
step whose velocity is under 14 stops the script."""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(HERE))
import demo_scores  # noqa: E402
import song_to_unit as su  # noqa: E402
import songkit  # noqa: E402

DEFAULT_OUT = ROOT / "build/euclid-trial"
PROJECT_LINE = su.PROJECT

# (sound, name, pulses per 16 steps, offset in 16-steps)
T1_DENSITY = (
    (3, "closed hat", 7, 0),
    (4, "open hat", 6, 0),                    # 3/8
    (8, "rim", 5, 0),
    (5, "clap", 2, 4),
    (6, "low tom", 3, 0),
    (7, "high tom", 5, 2),
)
T6_PER_16 = 5
KEEP = ("euc", "hits", "notes")


class Refused(Exception):
    pass


def scaled(per16: int, length: int) -> int:
    """n per 16 steps, rounded to the pattern's length"""
    return (length * per16 + 8) // 16


def t1_set(length: int) -> list[tuple[int, str, int, int]]:
    """the T1 kit sounds' Euclid entries for a pattern of `length` steps: (sound, name, pulses, offset)"""
    return [(snd, name, max(1, min(length, scaled(p, length))), (length * off + 8) // 16 % length)
            for snd, name, p, off in T1_DENSITY]


def t6_pulses(length: int) -> int:
    return max(1, min(length, scaled(T6_PER_16, length)))


def eu_hit(k: int, n: int, rot: int, i: int) -> bool:
    """pattern.h eu_hit: hit i (0..n-1) of k pulses over n steps, turned rot to the right"""
    if k <= 0 or n <= 0:
        return False
    k = min(k, n)
    i = ((i - rot) % n + n) % n
    return i * k % n < k


def song_index(lines: list[str]) -> int:
    """the project's song line, before the first `# ----` or `tap`"""
    for i, line in enumerate(lines):
        w = line.split()
        if line.startswith("# ----") or (w and w[0] == "tap"):
            break
        if w and w[0] == "song":
            return i
    raise Refused("the score has no song line before its first # ---- or tap")


def _project_named(lines: list[str], name: str) -> list[str]:
    for i, line in enumerate(lines):
        if line.startswith(PROJECT_LINE):
            out = lines.copy()
            out[i] = PROJECT_LINE + name
            return out
    raise Refused(f"the score has no {PROJECT_LINE.strip()!r} line")


def _harbor_state(lines: list[str]):
    """harbor's T1 hits by pattern, its T6 notes by pattern, the lengths and the patterns its scenes use"""
    lengths: dict[tuple[int, int], int] = {}
    hits: dict[int, dict[int, set[int]]] = {}      # T1: pattern -> step -> sounds
    vel: dict[int, dict[int, int]] = {}            # T1: pattern -> step -> step velocity
    notes: dict[int, set[int]] = {}                # T6: pattern -> steps with notes
    first_note: dict[int, str] = {}                # T6: pattern -> its first note
    used: dict[int, set[int]] = {1: set(), 6: set()}
    for raw in lines:
        w = raw.split()
        if not w:
            continue
        if w[0] == "pat" and len(w) >= 4:
            lengths[(int(w[1]), int(w[2]))] = int(w[3])
        elif w[0] == "scenedef" and len(w) >= 8:
            used[1].add(int(w[2]))
            used[6].add(int(w[7]))
        elif w[0] == "hits" and len(w) >= 5 and w[1] == "1":
            p, snd = int(w[2]), int(w[3])
            st = hits.setdefault(p, {})
            sv = vel.setdefault(p, {})
            i = 0
            for ch in "".join(w[4:]):
                if ch == "|":
                    continue
                v = {"x": 100, "X": 127, "o": 80, "g": 45}.get(ch, (int(ch) * 14 if ch in "123456789" else 0))
                if v:
                    st.setdefault(i, set()).add(snd)
                    sv[i] = max(sv.get(i, 0), v)
                i += 1
        elif w[0] == "notes" and len(w) >= 7 and w[1] == "6":
            p, s = int(w[2]), int(w[3]) - 1
            notes.setdefault(p, set()).add(s)
            if p not in first_note:
                first_note[p] = w[6]
    return lengths, hits, vel, notes, first_note, used


def make_scores(text: str) -> tuple[str, str, list[str]]:
    """harbor-euc and harbor-hits from a score's text, with the lines printed by the script"""
    for w in KEEP:
        if w in su.LEAVE:
            raise Refused(f"song_to_unit.LEAVE takes out {w!r}, so the trial's lines would not reach the unit")
    lines = text.splitlines()
    song_index(lines)                             # (refuses a score with no song before its first # ---- / tap)
    lengths, hits, vel, notes, first_note, used = _harbor_state(lines)

    t1 = sorted(p for p in used[1] if (1, p) in lengths)
    t6 = sorted(p for p in used[6] if (6, p) in lengths and notes.get(p))
    t6_empty = sorted(p for p in used[6] if (6, p) in lengths and not notes.get(p))

    def added_hits(p: int) -> int:
        """the Euclid hits that add a sound the step does not have (as eu_at does)"""
        step_sounds = hits.get(p, {})
        return sum(1 for snd, _name, pu, off in t1_set(lengths[(1, p)])
                   for i in range(lengths[(1, p)])
                   if eu_hit(pu, lengths[(1, p)], off, i) and snd not in step_sounds.get(i, set()))

    report = ["T1 Euclid set (LENGTH pattern, VELOCITY none), scaled to each pattern's length:"]
    for p in t1:
        L = lengths[(1, p)]
        before = sum(len(s) for s in hits.get(p, {}).values())
        entries = t1_set(L)
        added = added_hits(p)
        report.append(f"  T1 P{p} len {L}: {before} written hits + {added} = {before + added} "
                      + (f"({(before + added) / before:.2f}x)" if before else ""))
        report.append("    " + ", ".join(f"sound {snd} {name} {pu} pulses offset {off}" for snd, name, pu, off in entries))
    total_before = sum(sum(len(s) for s in hits.get(p, {}).values()) for p in t1)
    total_added = sum(added_hits(p) for p in t1)
    report.append(f"  T1 total: {total_before} -> {total_before + total_added} hits"
                  + (f" ({(total_before + total_added) / total_before:.2f}x)" if total_before else ""))

    for p in t6:
        report.append(f"  T6 P{p} len {lengths[(6, p)]}: {t6_pulses(lengths[(6, p)])} pulses at first note {first_note[p]}")
    for p in t6_empty:
        report.append(f"  T6 P{p} skipped: no notes (empty pattern)")

    for p in t1:
        if any(v < 14 for v in vel.get(p, {}).values()):
            raise Refused(f"T1 P{p}: a step's velocity is under 14: an added '1' (14) would raise it")

    euc_lines: list[str] = []
    for p in t1:
        L = lengths[(1, p)]
        for snd, _name, pu, off in t1_set(L):
            euc_lines.append(f"euc 1 {p} {snd} {pu} 0 {off} 0")
    for p in t6:
        L = lengths[(6, p)]
        euc_lines.append(f"euc 6 {p} 1 {t6_pulses(L)} 0 0 0 {songkit.midi(first_note[p])}")

    hit_lines: list[str] = []
    for p in t1:
        L = lengths[(1, p)]
        step_sounds = {s: set(v) for s, v in hits.get(p, {}).items()}
        step_vel = {s: v for s, v in vel.get(p, {}).items()}
        for snd, _name, pu, off in t1_set(L):
            steps = [i for i in range(L) if eu_hit(pu, L, off, i) and snd not in step_sounds.get(i, set())]
            if not steps:
                continue
            chars = ["."] * L
            for i in steps:
                if step_sounds.get(i):
                    if step_vel[i] < 14:
                        raise Refused(f"T1 P{p} step {i + 1}: velocity {step_vel[i]} is under 14")
                    chars[i] = "1"
                    step_sounds[i].add(snd)
                else:
                    chars[i] = "x"
                    step_sounds[i] = {snd}
                    step_vel[i] = 100
            hit_lines.append(f"hits 1 {p} {snd} {''.join(chars)}")
    for p in t6:
        L = lengths[(6, p)]
        occupied = notes.get(p, set())
        for i in range(L):
            if eu_hit(t6_pulses(L), L, 0, i) and i not in occupied:
                hit_lines.append(f"notes 6 {p} {i + 1} 0.4 100 {first_note[p]}")

    def insert(named: str, added: list[str]) -> str:
        out = _project_named(lines, named)
        at = song_index(out)                        # (the same line: the header is before song)
        return "\n".join(out[:at] + added + out[at:]) + "\n"

    return insert("harbor-euc", euc_lines), insert("harbor-hits", hit_lines), report


def write_scores(out: Path, src: Path | None = None) -> tuple[Path, Path, list[str]]:
    euc, hit, report = make_scores((src or demo_scores.score("harbor")).read_text())
    out.mkdir(parents=True, exist_ok=True)
    euc_path, hit_path = out / "harbor-euc.xy", out / "harbor-hits.xy"
    euc_path.write_text(euc)
    hit_path.write_text(hit)
    return euc_path, hit_path, report


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", type=Path, default=DEFAULT_OUT, help=f"the scores' directory (default {DEFAULT_OUT})")
    a = ap.parse_args(argv)
    try:
        euc, hit, report = write_scores(a.out)
    except (Refused, OSError) as e:
        print(f"euclid_trial: {e}", file=sys.stderr)
        return 1
    for line in report:
        print(line)
    print(f"wrote {euc} and {hit}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
