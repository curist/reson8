#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Who may read the hand's buttons, and why: the panel's port is read by one owner and by the few places that take it
deliberately, each named here with its reason. Everything else must go through that owner.

Why: the buttons are read from four places (the app's `input()`, its re-baselines, the restore question in the
platform, and the mirror's own read), and a press is acted on at its *release* (`ui.c button_up`), so a reader that
takes a press without telling the app makes the app act on the same press afterwards. That produced a defect on
2026-11-30 (owner): HOME at the restore's question turned Arrange into Song on its release. The fix is one rule -- a
screen that starts again (`app_ui_init`) takes what is held as already used (`ui_init`) -- plus this list, so a new
reader is a decision someone made rather than something nobody saw.

    tools/lint_input_owners.py

To add a reader: put it in OWNERS with what it does and why it is not the app's. A reader that takes a press must say
how the app's own state survives it (ui_init's re-baseline, or the owner's edge state)."""
import re
import sys
from pathlib import Path

R = Path(__file__).resolve().parents[1]
# (path, what it is) -- a call to plat_buttons() in one of these files is allowed
OWNERS = [
    ("app/ui/input.c", "the owner: input() reads the port once a frame and turns it into presses, releases and holds"),
    ("app/ui/frame.c", "the owner's re-baseline: ui_init and ui_input_swallow (a screen starting again takes what is "
                       "held as already used)"),
    ("base/device/unity.c", "the restore's question (rs_ask): the hand's buttons only, its own edge state, and the "
                            "screen starts again after it (app_ui_init -> ui_init takes what is held as used)"),
    ("base/device/mirror.c", "the mirror: what the viewer's own buttons ask for, merged into the port by plat_fm1.c"),
    ("base/device/plat_fm1.c", "the port itself: the panel's bits mapped to the app's, with the remote's and the "
                               "mirror's presses merged in"),
    ("base/host/plat_host.c", "the simulator's port: a script's press, the emulator's own"),
]
# files where the name may appear without being a read of the port (the declaration, a comment, a doc)
SKIP = re.compile(r"^\s*(?:\*|//|/\*)")
SCAN = ["app", "app/ui", "app/pages", "base/device", "base/host"]


def main():
    allowed = {p for p, _ in OWNERS}
    bad = 0
    for d in SCAN:
        for f in sorted((R / d).glob("*.c")) + sorted((R / d).glob("*.h")):
            rel = str(f.relative_to(R))
            text = f.read_text(errors="replace")
            for n, line in enumerate(text.splitlines(), 1):
                if "plat_buttons()" not in line or SKIP.match(line):
                    continue
                if rel in allowed:
                    continue
                print(f"lint_input_owners: {rel}:{n}: reads plat_buttons() and is not a listed reader\n"
                      f"    {line.strip()}\n"
                      f"    the buttons have one owner (app/ui/input.c input) and a press is acted on at its release: a reader "
                      f"that takes a press without the screen starting again makes the app act on it too. Add {rel} to "
                      f"tools/lint_input_owners.py OWNERS with what it does and how it gives the input back, or read the "
                      f"owner's state instead.")
                bad = 1
    if not bad:
        print(f"Input owners: {len(OWNERS)} readers of the buttons, each with its reason.")
    return bad


if __name__ == "__main__":
    sys.exit(main())
