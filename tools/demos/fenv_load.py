#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The drum-filter-envelope landing's load fixture (docs/superpowers: 2026-12-16-drum-filter-envelope): the two scores.

  python3 tools/demos/fenv_load.py score
      writes two variants of harbor.xy (made now) into the MAIN checkout's build/fenv/ (so a unit run from either
      tree finds them): every drum of T1's kit (keys 1..11) gets a low-pass filter, d.ftype 1, cut 70, res 40, fenv 100.
        harbor_fenv_amp.xy  (project "harborfamp"): the filter envelope decays "as amp" (the keys' default)
        harbor_fenv_own.xy  (project "harborfown"): also d.fattack 10, d.fdecay 45; only a host that knows those
                            names (this landing's) takes it, the parent's host refuses it
      The lines sit before the score's cut, so song_to_unit saves them into the slot; the same values are checked by
      expect right after its first tap. A and B differ only by the envelope, so B - A is its cost.

It builds no Song (no Song constructor), so tools/lint_demos_xy.py leaves it alone."""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/demos"))
sys.path.insert(0, str(ROOT / "tools"))
import demo_scores  # noqa: E402

HARBOR = ROOT / "build/demos/scores/harbor.xy"        # (made when it is read: demo_scores)
# the main checkout's build/ (this file may run from a worktree: .../reson8/.claude/worktrees/<name>)
MAIN = ROOT.parents[2] if ROOT.parent.name == "worktrees" else ROOT
OUT = MAIN / "build/fenv"
PROJECT = "# songkit project: "
NDRUM = 11
COMMON = (("ftype", 1), ("cut", 70), ("res", 40), ("fenv", 100))
OWN = (("fattack", 10), ("fdecay", 45))
VARIANTS = (("harbor_fenv_amp.xy", "harborfamp", COMMON), ("harbor_fenv_own.xy", "harborfown", COMMON + OWN))


def build(name, project, params):
    text = demo_scores.score("harbor").read_text().splitlines()
    for i, l in enumerate(text):
        if l.startswith(PROJECT):
            text[i] = PROJECT + project
            break
    else:
        raise SystemExit(f"fenv_load: {HARBOR.relative_to(ROOT)} has no project line ({PROJECT!r})")
    try:
        tap_i = next(i for i, l in enumerate(text) if l.split()[:1] == ["tap"])
    except StopIteration:
        raise SystemExit(f"fenv_load: {HARBOR.relative_to(ROOT)} has no tap") from None
    # song_to_unit cuts a score's project at its first `# ----` comment or tap (tools/song_to_unit.py project())
    cut = next((i for i in range(tap_i, -1, -1) if text[i].startswith("# ----")), tap_i)
    lines = [f"param 1 d{k}.{p} {v}" for k in range(1, NDRUM + 1) for p, v in params]
    expects = [f"expect par1.d{k}.{p} {v}" for k in range(1, NDRUM + 1) for p, v in params]
    text[cut:cut] = lines
    tap_i += len(lines)
    text[tap_i + 1:tap_i + 1] = expects
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / name).write_text("\n".join(text) + "\n")
    print(f"fenv_load: wrote {OUT / name} (project {project}, {len(lines)} param lines before the cut, "
          f"{len(expects)} expects after the first tap)")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_subparsers(dest="cmd", required=True).add_parser("score", help="write build/fenv/harbor_fenv_{amp,own}.xy")
    ap.parse_args()
    for v in VARIANTS:
        build(*v)


if __name__ == "__main__":
    main()
