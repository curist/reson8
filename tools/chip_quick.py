# SPDX-License-Identifier: MPL-2.0
"""A quick look before the chip-section spike exists: Felucca's LOFI against our chip-family presets.

One page, `build/chip-quick/index.html`, for the owner's ear — not the spike's round (that one plays the rung
once the kernel and rungs exist). Our side is what ships today: the pulse's `chip`, `pulse bass`, `pulse lead` and
PM's `digital`; their side is Felucca-Engines' own LOFI, through `tools/fe_render` (their sources by path).

Same rules as every round: same events both sides, one loudness a pair (sounding-frame RMS, peaks at or below
-1 dBFS), A/B in a seeded random order, one A = B control, marks Different? then Keep none/A/B/both.

Closed, 2026-11-21: the spike it looked ahead of closed and became the lofi engine, whose five presets ARE their five
LOFI patches — so the question this page asked (does today's chip family already cover these sounds?) was answered
by building them, and its `chip` side, the pulse's sixth preset, retired with the landing (90434b41). It is a record
of that evening (docs/reson8/34-engine-port-assessment.md §6b, and the spike's record 41) and not a page generator
to run: a run says so rather than failing inside render_par on a preset that no longer exists.

    uv run --no-project --with numpy python tools/chip_quick.py [--check]      (as it was run)
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fe_ladder as fl                                     # noqa: E402  (its Felucca render and ours: the two
                                                           # sides the rows below were made from)
import round_page as rp                                    # noqa: E402

OUT = rp.R / "build/chip-quick"
STORE = "ppl-draft:chip-quick:v2"
# a run says why there is no page instead of failing inside render_par on a preset that no longer exists
CLOSED = ("chip_quick: this page is a closed record (its `chip` side retired with the lofi engine, 90434b41): "
          "docs/reson8/34-engine-port-assessment.md §6b")

# (their preset index, the gesture, the events, our preset) as the look was made: `chip` is the pulse's preset, retired
# with the lofi engine (the docstring's "closed"), kept because it is what was heard
ROWS = [
    (0, "a chip lead line", "0:60:100:600 700:63:100:600 1400:67:100:600 2100:72:100:900", "chip"),
    (1, "a short bass riff", "0:36:100:400 450:36:100:400 900:43:100:400 1400:36:100:800", "chip"),
    (2, "a fast 8th-note arpeggio",
     "0:60:100:105 125:64:100:105 250:67:100:105 375:72:100:105 500:60:100:105 625:64:100:105 "
     "750:67:100:105 875:72:100:105 1000:60:100:105 1125:64:100:105 1250:67:100:105 1375:72:100:105", "chip"),
    (3, "a soft lead, long notes", "0:67:100:900 1000:65:100:900 2000:64:100:1200", "chip"),
    (4, "one sustained note, stepped decay", "0:60:100:2000", "chip"),
    (1, "the same bass riff, against our bass", "0:36:100:400 450:36:100:400 900:43:100:400 1400:36:100:800",
     "pulse bass"),
    (0, "the same lead, against PM's digital", "0:60:100:600 700:63:100:600 1400:67:100:600 2100:72:100:900",
     "digital"),
]

LEDE = ("<b>Eight pairs</b> — Felucca's LOFI against the chip sounds we already ship: the pulse's <b>chip</b> on "
        "all five of their patches, then LOFI's bass riff against our <b>pulse bass</b> and its lead against PM's "
        "<b>digital</b>. Same events both sides, one loudness a pair, A and B in a random order (one row is a "
        "control you won't be told about). Mark every row, press <b>Show my marks</b>, paste the line back."
        "<br><br>This is a look, not the spike: their side is their fixed-point engine and ours is our voice path, "
        "and their patches' FX sends are not rendered. It asks only whether today's chip family already covers "
        "these sounds.")


def main(argv):
    """no page: the look closed with the spike (the docstring's "closed")"""
    sys.exit(CLOSED)


if __name__ == "__main__":
    main(sys.argv[1:])
