# SPDX-License-Identifier: MPL-2.0
"""LOFI's and WHEEL's five patches, blind beside our most iconic patch in the same archetype.

The round of docs/superpowers/specs/2026-11-21-felucca-lofi-wheel-listen-design.md: each row plays one gesture
(the one that archetype is recognised in) through Felucca-Engines' own engine (build/felucca/fe_render) and
through ours (build/host/render_par), both dry and centred at 44.1 kHz, at one loudness, A/B in a random order
(key.json — not to be opened before the marks are in). One A = B control a page counts how often a difference is
marked where there is none.

Closed, 2026-11-21: this is the record of a round already heard, not a page generator to run. Its lofi rows paired
their patches with the pulse's `chip` preset, which the lofi landing retired (90434b41) together with the pairing
itself — lofi now ships their five sounds as its own presets (tools/presets/lofi.py), so their nearest is no longer
one of ours but their own patch, and what the landing owes the ear is measured bit for bit by `tools/lofi_ref.py
--check` instead. Re-pointing the two rows would not re-make the round either: a page written now carries new audio
under the key.json the marks were made on. The marks are docs/reson8/34-engine-port-assessment.md §6b; the pages it
wrote are build/felucca/{lofi,wheel}/, and the rows and captions below are what they said.

Nothing is ported: their sources are included by path, outside this tree.

The pair, the WAVs and the page are tools/round_page.py's, as every listening round's are; this file holds LOFI's
and WHEEL's rows and their two renders.

As it was run, before the landing: renders went to build/felucca/<page>/{listen/NN-A.wav, listen/NN-B.wav,
index.html, key.json}.
    uv run --with numpy python tools/fe_ladder.py [--page lofi|wheel] [--check]
    --check  verifies the rows and exits non-zero on a fault (no page is written)

The page's limits, as the design says: their patch FX sends are host effects we do not render (so their side is
drier and tamer than in Felucca); their in-engine vibrato, arpeggio, rotor and stepped envelope stay on while ours
are in the events or not at all; their patch is 8 knobs and an envelope, ours the full voice — both dry, centred.
"""
import re, subprocess, sys, tempfile
from pathlib import Path
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import round_page as rp  # noqa: E402  (the pair, the WAVs, the key and the page every listening round shares)

R = Path(__file__).resolve().parents[1]
OUT = R / "build/felucca"
FE = OUT / "fe_render"                      # tools/fe_render.c, built with their sources by path
MINE = R / "build/host/render_par"          # this tree's voice path, dry
# a run says why there is no page instead of failing inside render_par on a preset that no longer exists
CLOSED = ("fe_ladder: the LOFI/WHEEL round is closed and this file is its record: its lofi rows played the pulse's "
          "`chip`, retired in the lofi landing (90434b41), so the pages cannot be rendered again as they were heard "
          "(docs/reson8/34-engine-port-assessment.md §6b)")

LEDE = ("<b>Six pairs a page</b> — Felucca-Engines' five patches of one engine, each against our most iconic "
        "patch in the same kind of sound, in the gesture that sound lives in. A and B are in a random order (one row is "
        "a control you won't be told about). Switch between A and B while it plays; the position carries over. "
        "Mark every row, then press <b>Show my marks</b> and paste the line into the chat. Reveal only after that."
        "<br><br>Two limits, so nothing is over-read: their patches' <b>FX sends</b> (chorus, delay, reverb, ROCK "
        "DRIVE's DIST) are host effects this round does not render, so their side is drier and tamer than in "
        "Felucca; and their <b>in-engine</b> vibrato, arpeggio, rotor and stepped envelope are built into the "
        "engine while ours are set in the events or not at all — audio of \"their built-in\" against \"our "
        "equivalent\". Both sides are dry and centred.")

# a page: (title, eyebrow, engine, rows) — (preset, question, events, our preset). The rows are as the round was
# played, `chip` included: that preset is the pulse's, retired in the lofi landing (the docstring's "closed"), and the
# pairings are the record, so they are not re-pointed at a surviving nearest.
PAGES = {
    "lofi": ("LOFI by ear", "RESON-8 · Felucca-Engines · LOFI's five, against our chip family", "LOFI", [
        (0, "a chip lead line", "0:60:100:600 700:63:100:600 1400:67:100:600 2100:72:100:900", "pulse lead"),
        (1, "a short bass riff", "0:36:100:400 450:36:100:400 900:43:100:400 1400:36:100:800", "pulse bass"),
        (2, "a fast 8th-note arpeggio",
         "0:60:100:105 125:64:100:105 250:67:100:105 375:72:100:105 500:60:100:105 625:64:100:105 "
         "750:67:100:105 875:72:100:105 1000:60:100:105 1125:64:100:105 1250:67:100:105 1375:72:100:105",
         "chip"),
        (3, "a soft lead, long notes", "0:67:100:900 1000:65:100:900 2000:64:100:1200", "pulse lead"),
        (4, "one sustained note, stepped decay", "0:60:100:2000", "chip"),
    ]),
    "wheel": ("WHEEL by ear", "RESON-8 · Felucca-Engines · WHEEL's five, against our organ and flute", "WHEEL", [
        (0, "a held four-note chord", "0:48:100:2000 0:55:100:2000 0:60:100:2000 0:64:100:2000", "organ"),
        (1, "staccato comp chords",
         "0:48:100:170 0:55:100:170 0:60:100:170 260:53:100:170 0:57:100:170 0:60:100:170 "
         "520:55:100:170 0:59:100:170 0:62:100:170 780:48:100:170 0:55:100:170 0:60:100:170", "organ"),
        (2, "a chord walk, C to F to G and back",
         "0:48:100:850 0:52:100:850 0:55:100:850 0:60:100:850 950:53:100:850 0:57:100:850 0:60:100:850 "
         "0:65:100:850 1900:55:100:850 0:59:100:850 0:62:100:850 0:67:100:850 2850:48:100:1200 "
         "0:52:100:1200 0:55:100:1200 0:60:100:1200", "organ"),
        (3, "a lyrical line", "0:72:100:700 800:74:100:700 1600:76:100:1000", "flute"),
        (4, "the same chord, at its loudest", "0:48:100:2000 0:55:100:2000 0:60:100:2000 0:64:100:2000",
         "organ"),
    ]),
}


def theirs(engine, idx, events):
    """Felucca-Engines' own engine, through our host"""
    with tempfile.NamedTemporaryFile(suffix=".wav", dir=OUT, delete=False) as f:
        path = Path(f.name)
    try:
        r = subprocess.run([str(FE), "--engine", engine, "--preset", str(idx), "--out", str(path), events],
                           capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit(f"fe_ladder: {engine} {idx}: {r.stderr.strip()}")
        m = re.match(r'^(\S+) "([^"]+)"', r.stdout)         # ("LOFI \"PULSE LD\" 0 53216 1.207 s peak ...")
        if not m:
            sys.exit(f"fe_ladder: {engine} {idx}: fe_render said {r.stdout.strip()!r}")
        return rp.rd_float_wav(path), m.group(2)
    finally:
        path.unlink(missing_ok=True)


def ours(preset, events):
    """this tree's voice path, the same events"""
    with tempfile.NamedTemporaryFile(suffix=".f32", dir=OUT) as f:
        r = subprocess.run([str(MINE), f.name, "--preset", preset, events], capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit(f"fe_ladder: render_par {preset}: {r.stderr.strip()}")
        x = np.fromfile(f.name, dtype="<f4")
    return x.reshape(-1, 2).mean(axis=1).astype(float)


def page(name, args):
    title, eyebrow, engine, rows = PAGES[name]
    built = []
    for idx, gesture, events, mine in rows:
        x, label = theirs(engine, idx, events)
        y = ours(mine, events)
        a, b, gain = rp.pair(x, y)
        built.append({"code": None, "section": f"{engine} {label}", "question": f"{gesture} — {engine} {label} "
                                                      f"against our {mine}",
                      "A": f"{engine} {label}", "B": f"our {mine}", "a": a, "b": b, "gain": gain})
        if args.check:
            rp.check_row(built[-1], x, y, f"{engine} {label} vs our {mine}")
    if args.check:
        print(f"{name}: {len(built) + 1} rows check out")     # (+ 1: the control row round_page.page adds)
        return
    rp.page({"out": OUT / name, "store": f"ppl-draft:felucca-{name}:v2", "title": title, "eyebrow": eyebrow,
             "lede": LEDE, "rows": built, "rng": f"felucca-{name}"})


def main(argv):
    """no page: the round is heard (the docstring's "closed"), and the rows below are what it said"""
    sys.exit(CLOSED)


if __name__ == "__main__":
    main(sys.argv[1:])
