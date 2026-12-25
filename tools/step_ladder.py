# SPDX-License-Identifier: MPL-2.0
"""STEP, by ear: Felucca-Engines' STEP LEAD against our `step lead`, one page, three gestures and an A = B control.

The round of the landing's design (§9, §11 item 8: docs/superpowers/specs/2026-11-21-lofi-engine-landing-design.md).
The `faithful` ladder gave their STEP LEAD to their engine on the row it was asked on (record 34 §6b), and the landing
builds STEP as their model - their staircase owns the amplitude, their 240 Hz frame clock and divider drive it, their
triangle staircase and STEP duties are theirs, and our ADSR only gates it (design §6, app/dsp/lofi.h). This page is
that row's gate: does our STEP sound like theirs in the gestures a STEP patch is played in. A row heard as different
is fixed in the engine or the preset and the page re-rendered, before the landing is called done.

Their side is their fixed-point engine (tools/fe_render.c with their sources included by path, built here from FE -
../Felucca-Engines by default - because this round has no wrapper of its own), their STEP LEAD patch (`--preset 4`)
with their vibrato and arpeggio switched off: the motion here is the step knob and the player's arpeggio. Their TONE
(E7) rides at the patch's own 127, the byte our E4 carries, so both engines' one-pole is in on both sides.

Our side is our `step lead` preset (tools/presets/lofi.py: `chip = step`, the step knob at 8) through
tools/render_par.sh, the real voice path with the preset's own bytes. Both dry and centred at 44.1 kHz, at one
loudness a pair, A and B in a random order (key.json - not to be opened before the marks are in), one A = B control.

Three limits, said on the page as well. Our side's envelopes are our ADSR's shape at their patch's times - on both
sides the ADSR only gates STEP's amplitude. Their FX sends (chorus, delay, reverb) are not rendered, so their side is
drier and tamer than in Felucca. And the page says nothing about cost - that is measured separately.

The pair, the WAVs and the page are tools/round_page.py's, as every listening round's are.

Renders go to build/lofi/step/{listen/NN-A.wav, listen/NN-B.wav, index.html, key.json}.
    uv run --no-project --with numpy python tools/step_ladder.py [--check]
    --check  verifies every row and exits non-zero on a fault (no page is written)
"""
import os, re, shlex, subprocess, sys, tempfile
from pathlib import Path
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import round_page as rp  # noqa: E402  (the pair, the WAVs, the key and the page every listening round shares)

R = Path(__file__).resolve().parents[1]
OUT = R / "build/lofi"
FE = R / "build/felucca/fe_render"          # tools/fe_render.c, built with their sources by path
TABLES = R / "build/felucca/fe_tables.h"    # made by their own generator, as tools/chip_ladder.sh does
RENDER = R / "tools/render_par.sh"          # this tree's voice path, dry (it builds build/host/render_par each call)

# their STEP LEAD as their engine holds it: the engine, the patch's index, the name fe_render prints for it and its
# TONE byte (E7) - the three the check holds the render to, so a patch re-indexed or re-voiced in their tree is seen
THEIR = {"engine": "LOFI", "preset": 4, "label": "STEP LEAD", "tone": 127}
# their VIB (E5) and ARP (E6) off: motion is the step knob and the player's, and the arpeggio it would add is not STEP's
THEIR_OFF = ["--param", "5=0", "--param", "6=0"]
OURS = "step lead"

# the gestures STEP lives in, the owner's three (design §9): one note held through the staircase, a line where the
# notes' own lengths and the gate meet it, and a low note where the triangle's 32 steps are widest
ROWS = [
    {"gesture": "one sustained note", "events": "0:60:100:2000"},
    {"gesture": "a line", "events": "0:67:100:900 1000:65:100:900 2000:64:100:1200"},
    {"gesture": "a low note", "events": "0:36:100:1500"},
]

TITLE = "Is our STEP their STEP?"
EYEBROW = "RESON-8 · Felucca-Engines' LOFI STEP LEAD against our step lead"
LEDE = ("<b>Four rows</b> — Felucca-Engines' STEP LEAD against our <b>step lead</b>, on the gestures a STEP "
        "patch is played in: one sustained note, a line, a low note — and one A = B control you won't be told about. "
        "A and B are in a random order. Theirs is their engine playing their patch; ours is the factory preset exactly "
        "as the FM-1 plays it. Switch between A and B while it plays; the position carries over. Mark every row, press "
        "<b>Show my marks</b> and paste the line into the chat. Reveal only after that."
        "<br><br>This page asks <b>is our STEP their STEP?</b> — the engine's STEP is their model (their staircase "
        "owns the amplitude, their frame clock and divider drive it, our ADSR only gates it), so what is left to hear "
        "is whether our implementation is the sound that won. Three limits, so nothing is over-read. Our side's "
        "<b>envelopes</b> are our ADSR's shape at their patch's times. Their <b>FX sends</b> (chorus, delay, reverb) "
        "are not rendered, so their side is drier and tamer than in Felucca. And <b>the page says nothing about "
        "cost</b>: that is measured separately.")


def their_renderer():
    """their renderer, rebuilt each run as tools/chip_ladder.sh builds it: their own generator's tables, then
    tools/fe_render.c with their sources by path (FE names their checkout; a stale binary would compare a patch that
    has moved). This round has no wrapper of its own, so the build is here."""
    fe = Path(os.environ.get("FE") or "../Felucca-Engines")
    fe = (fe if fe.is_absolute() else R / fe).resolve()
    for need in (fe / "src/felucca_engine.h", fe / "tools/gen_engine_tables.py"):
        if not need.exists():
            sys.exit(f"step_ladder: their source is outside this tree and {need} is missing (FE, default "
                     "../Felucca-Engines)")
    TABLES.parent.mkdir(parents=True, exist_ok=True)
    cc = shlex.split(os.environ.get("CC") or "cc")
    for cmd in ([sys.executable, str(fe / "tools/gen_engine_tables.py"), "--fs", "44100", str(TABLES)],
                cc + ["-O2", "-std=c99", "-Wall", "-Wextra", "-Wno-unused-function", "-Wno-unused-parameter",
                      f"-I{TABLES.parent}", f"-I{fe / 'src'}", "-o", str(FE), str(R / "tools/fe_render.c")]):
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit(f"step_ladder: their renderer: {r.stderr.strip()}")


def theirs(events):
    """Felucca-Engines' own STEP LEAD on the row's events, VIB and ARP off; returns the audio, the patch's name and
    its eight params, as fe_render printed them"""
    with tempfile.NamedTemporaryFile(suffix=".wav", dir=OUT, delete=False) as f:
        path = Path(f.name)
    try:
        r = subprocess.run([str(FE), "--engine", THEIR["engine"], "--preset", str(THEIR["preset"]), *THEIR_OFF,
                            "--out", str(path), events], capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit(f"step_ladder: {THEIR['engine']} {THEIR['preset']}: {r.stderr.strip()}")
        m = re.match(r'^\S+ "([^"]+)" \d+ params ((?:-?\d+ ){7}-?\d+)', r.stdout)   # (the line it played, as printed)
        if not m:
            sys.exit(f"step_ladder: {THEIR['engine']} {THEIR['preset']}: fe_render said {r.stdout.strip()!r}")
        return rp.rd_float_wav(path), m.group(1), [int(v) for v in m.group(2).split()]
    finally:
        path.unlink(missing_ok=True)


def ours(events):
    """our side: the `step lead` preset through tools/render_par.sh, the real voice path with the preset's own bytes"""
    with tempfile.NamedTemporaryFile(suffix=".f32", dir=OUT) as f:
        r = subprocess.run([str(RENDER), f.name, "--preset", OURS, events], capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit(f"step_ladder: render_par {OURS}: {r.stderr.strip()}")
        return np.fromfile(f.name, dtype="<f4").astype(float)


def build():
    """the page's rows: their engine and our preset on each gesture, one loudness a pair, both sides kept beside the
    pair - check() re-renders each side from its label and holds the page's WAVs to it"""
    built = []
    for row in ROWS:
        x, label, _ = theirs(row["events"])
        y = ours(row["events"])
        la, lb = f"LOFI {label}", f"our {OURS}"
        a, b, gain = rp.pair(x, y)
        built.append({"row": {"section": la, "question": f"{row['gesture']} — {la} against {lb}",
                              "A": la, "B": lb, "a": a, "b": b, "gain": gain},
                      "sides": {la: x, lb: y}, "events": row["events"]})
    return built


def check(built):
    """every row: both sides sounding, one loudness, peaks at -1 dBFS, each side the render its label names, and what
    their engine played - STEP LEAD, VIB and ARP off, TONE at the patch's own byte"""
    for r in built:
        row = r["row"]
        tags = f"step: {row['question']}"
        x, label, par = theirs(r["events"])
        y = ours(r["events"])
        if label != THEIR["label"]:
            sys.exit(f"step_ladder: their preset {THEIR['preset']} is \"{label}\", not \"{THEIR['label']}\"")
        if par[5:8] != [0, 0, THEIR["tone"]]:
            sys.exit(f"step_ladder: {tags}: fe_render played VIB {par[5]} ARP {par[6]} TONE {par[7]}")
        rp.check_row(row, r["sides"][row["A"]], r["sides"][row["B"]], tags)
        for side in ("A", "B"):                  # (either side may be A: that is the round)
            if row[side] not in r["sides"]:
                sys.exit(f"step_ladder: {tags}: {side} is labelled {row[side]!r}, which is neither side")
            was = x if row[side] == f"LOFI {label}" else y
            if np.corrcoef(row[side.lower()][:len(was)], was)[0, 1] < 0.999:
                sys.exit(f"step_ladder: {tags}: {side} is labelled {row[side]!r} but is not that render")
        print(f"  {row['section']}: {row['question']}\n"
              f"    their {label}: VIB {par[5]} ARP {par[6]} TONE {par[7]}; our {OURS}, as it ships\n"
              f"    {len(r['sides'][row['A']]) / 44100:.2f} s vs {len(r['sides'][row['B']]) / 44100:.2f} s, matched at "
              f"{row['gain']:.2f}x, peaks "
              f"{20 * np.log10(max(np.abs(row['a']).max(), np.abs(row['b']).max())):.1f} dBFS")
    rp.control_row(built[0]["row"])            # (page() builds the same row: the gate exercises what it prints)
    print(f"step: {len(built) + 1} rows check out (the last a control)")


def main(argv):
    import argparse
    ap = argparse.ArgumentParser(description="Their STEP LEAD against our step lead, blind pairs")
    ap.add_argument("--check", action="store_true", help="verify the rows, write no page")
    args = ap.parse_args(argv)
    OUT.mkdir(parents=True, exist_ok=True)
    their_renderer()
    built = build()
    if args.check:
        check(built)
        return
    rp.page({"out": OUT / "step", "store": "ppl-draft:lofi-step:v2", "title": TITLE, "eyebrow": EYEBROW,
             "lede": LEDE, "rows": [r["row"] for r in built], "rng": "lofi-step"})


if __name__ == "__main__":
    main(sys.argv[1:])
