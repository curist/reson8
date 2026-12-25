# SPDX-License-Identifier: MPL-2.0
"""What each of h1's instruments costs on the host, in the same measure the engine assessments use (46-h1-engines.md
§2, §6: host instructions a voice-sample, the instrument's own code alone, one setting of it).

The instrument's own `render` only, isolated by two runs of one binary (tools/h1_phrase.c, h1's own unchanged code
from tests/host/h1_ref/h1): the whole run's instructions with `render` on, less the same run with it skipped
(H1_PHRASE_NORENDER) — everything else the run does is identical in the two — over the voice-samples it rendered.
So h1's envelope, its note handling and the mix are not in the figure, and neither is our voice path: it is what the
kernel a port would carry costs, h1's sine table and all.

  h1 ...          the eight ported instruments (TIDE, KNOT, PIP, LAVA, TURBO, KOI, URCHIN, INK) on the rounds'
                  phrase, as the baseline the figures in 46 §6 came from;
  ink             INK on the same phrase (a lead, slides between its notes);
  bonk, tilt      the two kits on a twelve-drum phrase (C..B once each, 60 ms apart, overlapping hits), and then
                  each drum alone, because a kick and a crash are two different prices.

  uv run python tools/h1_cost.py [ink bonk tilt ...]        (no argument: all of them)
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

R = Path(__file__).resolve().parents[1]
OUT = R / "build/h1-cost"
REF = R / "tests/host/h1_ref/h1"
CC = os.environ.get("CC", "cc")
SRC = ["inst_tide", "inst_knot", "inst_pip", "inst_lava", "inst_turbo", "inst_koi", "inst_urchin",
       "inst_ink", "inst_bonk", "inst_tilt", "inst_haunt", "inst_orbit"]

PHRASE = ("0:60:127:260 300:64:127:260 600:67:127:260 "
          "900:60:127:1300 900:64:127:1300 900:67:127:1300 900:72:127:1300")
# the twelve drums of a kit, one note each (the octave you play it in tunes it), close enough to overlap
KIT = " ".join(f"{60 * i}:{48 + i}:127:600" for i in range(12))

# (index in tools/h1_phrase.c's REF, label, algorithm names, phrase, h1's default knobs, the default gains row)
INS = {
    "tide": (0, "TIDE", ["moon", "sun", "eclipse", "aurora", "storm", "fog", "comet", "abyss"], PHRASE, (55, 25, 35, 30)),
    "knot": (1, "KNOT", ["pure", "bell", "glass", "organ", "gong", "box", "chime", "void"], PHRASE, (35, 60, 12, 0)),
    "pip": (2, "PIP", ["pulse", "stairs", "pwm", "triad", "leap", "wave", "noise", "duo"], PHRASE, (35, 20, 50, 0)),
    "lava": (3, "LAVA", ["molten", "acid", "square", "growl", "reed", "hollow", "shred", "quake", "hoover"], PHRASE,
             (45, 20, 55, 25)),
    "turbo": (4, "TURBO", ["cruise", "keys", "slap", "brass", "mall", "lead", "arcade", "night"], PHRASE,
              (50, 30, 50, 8)),
    "koi": (5, "KOI", ["pan", "tongue", "kalimba", "marimba", "drops", "gamelan", "bowl", "rain"], PHRASE,
            (35, 50, 0, 30)),
    "urchin": (6, "URCHIN", ["keys", "bell", "bass", "brass", "organ", "glass", "metal", "chaos"], PHRASE,
               (20, 45, 8, 45)),
    "ink": (7, "INK", ["brush", "reed", "flute", "erhu", "whistle", "theremin", "fuzz", "glitch"], PHRASE,
            (35, 30, 50, 10)),
    "bonk": (8, "BONK", ["boom", "snap", "dust", "wood", "tin", "tabla", "zap", "junk"], KIT, (50, 50, 45, 5)),
    "tilt": (9, "TILT", ["8bit", "analog", "house", "fm", "zap", "glitch", "click", "rave"], KIT, (50, 50, 30, 15)),
    "haunt": (10, "HAUNT", ["seance", "crypt", "wraith", "static", "choir", "bells", "deep", "void"], PHRASE,
              (35, 30, 20, 30)),
    "orbit": (11, "ORBIT", ["nebula", "drift", "pulsar", "comet", "quasar", "radio", "warp", "hole"], PHRASE,
              (55, 30, 35, 15)),
}


def build():
    """tools/h1_phrase.c against h1's frozen files, one binary (h1_round.py's flags). BONK, TILT, HAUNT and ORBIT are
    not in the gate's reference yet (they are unported): they are copied out of the pin, ../h1 at c7734d9, into a
    scratch copy of it, so tests/host/h1_ref stays the eight the gate holds."""
    exe = OUT / "bin/h1_phrase"
    exe.parent.mkdir(parents=True, exist_ok=True)
    src = OUT / "src"
    shutil.rmtree(src, ignore_errors=True)
    shutil.copytree(REF, src / "h1")
    h1 = Path(os.environ.get("H1", R.parent / "h1"))
    for f in ("inst_bonk.c", "inst_tilt.c", "inst_haunt.c", "inst_orbit.c"):
        subprocess.run(["git", "-C", str(h1), "show", f"c7734d9:core/{f}"], check=True,
                       stdout=(src / "h1" / f).open("wb"))
    subprocess.run([CC, "-std=gnu99", "-O2", "-ffp-contract=off", "-fno-fast-math", "-w", f"-I{src}",
                    f"-I{R / 'tests/host'}", "-DH1_PHRASE_EXTRA", "-o", str(exe), str(R / "tools/h1_phrase.c"),
                    *[str(src / "h1" / f"{s}.c") for s in SRC], str(src / "h1/gfx.c")], check=True)
    return exe


def run(exe, inst, algo, phrase, k, noren):
    env = dict(os.environ, H1_PHRASE_BENCH="1")
    if noren:
        env["H1_PHRASE_NORENDER"] = "1"
    with tempfile.NamedTemporaryFile(suffix=".f32", dir=OUT) as f:
        args = [str(exe), f.name, str(INS[inst][0]), str(algo), *map(str, k), phrase]
        r = subprocess.run(args, check=True, capture_output=True, text=True, env=env)
    m = re.search(r"bench instr=(\d+) vs=(\d+)", r.stderr)
    if not m:
        sys.exit(f"h1_cost: no bench line from {inst} {algo}")
    return int(m.group(1)), int(m.group(2))


def cost(exe, inst, algo, phrase, k, reps=3):
    """two figures, the best of `reps`, instructions a voice-sample: the whole run's (note handling, block(), the
    envelope, render() and the mix: h1's engine as it stands), and render() alone (the same run with it skipped,
    taken off it: the kernel a port would carry)"""
    best = None
    for _ in range(reps):
        on, vs = run(exe, inst, algo, phrase, k, False)
        off, _ = run(exe, inst, algo, phrase, k, True)
        if not vs:
            continue
        c = ((on - off) / vs, on / vs)
        if best is None:
            best = c
        else:
            best = (min(best[0], c[0]), min(best[1], c[1]))
    return best


def main():
    want = sys.argv[1:] or list(INS)
    for w in want:
        if w not in INS:
            sys.exit(f"h1_cost: no instrument {w!r} ({', '.join(INS)})")
    OUT.mkdir(parents=True, exist_ok=True)
    exe = build()
    rows = []
    for name in want:
        _, label, algos, phrase, k = INS[name]
        per = [cost(exe, name, a, phrase, k) for a in range(len(algos))]
        alone = [c[0] for c in per]
        total = [c[1] for c in per]
        med = sorted(alone)[len(alone) // 2]
        rows.append((label, med, alone, total))
        print(f"{label:6s} alone {med:6.1f} ({min(alone):.0f}-{max(alone):.0f})   "
              f"in h1's engine {sorted(total)[len(total) // 2]:6.1f}   " +
              "  ".join(f"{a} {c[0]:.0f}" for a, c in zip(algos, per)), flush=True)
        if name in ("bonk", "tilt"):            # each drum alone: a kit's price is its hits'
            drums = ["kick", "rim", "snare", "clap", "low tom", "mid tom", "hat", "high tom", "shaker", "cowbell",
                     "open hat", "crash"]
            for i, drum in enumerate(drums):
                v = max(cost(exe, name, algo, f"0:{48 + i}:127:600", k)[0] for algo in (0, 3))
                print(f"       {drum:9s} {v:6.1f}", flush=True)
    (OUT / "cost.txt").write_text("\n".join(f"{r[0]}\t{r[1]:.1f}\t{','.join(f'{c:.1f}' for c in r[2])}"
                                          f"\t{','.join(f'{c:.1f}' for c in r[3])}" for r in rows) + "\n")


if __name__ == "__main__":
    main()
