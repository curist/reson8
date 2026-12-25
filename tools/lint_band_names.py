#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Every factory sound's name fits Band whole: beside its engine's name in the list, and in its track's row.

Why: Band cuts a name to the width its engine's name leaves (app/pages/draw_page.c cut_to), with no mark and no failure. When the
rows were measured, `octave keys` and `vowel pluck` on frames fitted with 0 px to spare, so one more name as long, a longer
engine name, another font or a narrower column would show a cut name and pass every test. The recipes' limit of 11
letters (tools/presets/lib.py) cannot see it: widths differ by letter and by engine.

A user preset is not checked: its name is the player's, its U number comes first, and the cut is what is meant for it.

The names: tools/gen_presets.py, tools/gen_kits.py, synth.c's EG_NAME, h1.c's H1_INST_N. The widths: the generated
FONT_XS of the last build (build/app/gen/felucca_font.h). The columns: pages/draw_page.c's BAND_NAME_W, BAND_LIST_W and
BAND_LIST_PAD. With no build yet it says so and checks nothing; make test runs it after one.

    tools/lint_band_names.py [--root DIR]      (make lint)
"""
import argparse
import re
import sys
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
sys.path[:0] = [str(TOOLS), str(TOOLS / "presets")]
import csrc  # noqa: E402
FONT = "build/app/gen/felucca_font.h"


def found(pattern, text, what):
    m = re.search(pattern, text, re.S)
    if not m:
        raise SystemExit(f"lint_band_names: {what} not found: the rule reads it, so change both")
    return m.group(1)


def strings(text, name, path):
    return re.findall(r'"([^"]*)"', found(rf"\b{name}\[\w+\] = \{{(.*?)\}};", text, f"{path}'s {name}"))


def columns(root):
    src = csrc.unit(root / "app/pages/pages.c")
    return [int(found(rf"#define {n} (\d+)", src, f"app/pages/'s {n}")) for n in ("BAND_NAME_W", "BAND_LIST_W", "BAND_LIST_PAD")]


def width(root):
    text = (root / FONT).read_text()
    adv = [int(v) for v in found(r"FONT_XS_ADV\[\d+\] = \{(.*?)\};", text, f"{FONT}'s FONT_XS_ADV").split(",") if v.strip()]
    first = int(found(r"FONT_XS = \{ \d+, \d+, (\d+),", text, f"{FONT}'s FONT_XS"))
    return lambda s: sum(adv[ord(c) - first] for c in s)


def rows(root):
    """each factory sound: its name, and what the list shows at its right ("": a kit)"""
    import gen_kits
    import gen_presets
    from lib import ENGINES
    engines = strings((root / "app/dsp/synth.c").read_text(), "EG_NAME", "synth.c")
    insts = strings((root / "app/dsp/h1/h1.c").read_text(), "H1_INST_N", "h1.c")
    for p in gen_presets.load():
        yield p["name"], insts[p["x"][0]] if p["engine"] == "h1" else engines[ENGINES.index(p["engine"])]
    for name, _ in gen_kits.KITS:
        yield name, ""


def check(sounds, w, name_w, list_w, pad):
    bad, least = [], None
    for name, eng in sounds:
        for room, where in ((list_w - pad - w(eng), f"beside {eng!r} in the list" if eng else "in the list"),
                            (name_w, "in its track's row")):
            spare = room - w(name)
            if least is None or spare < least[0]:
                least = spare, name, eng
            if spare < 0:
                bad.append(f"{name!r} is {-spare} px too wide {where} ({w(name)} px, room for {room}): Band cuts it")
    return bad, least


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", type=Path, default=TOOLS.parent)
    root = ap.parse_args().root
    cols = columns(root)
    if not (root / FONT).exists():
        print(f"Band's names: not checked, no {FONT} (make host)")
        return 0
    sounds = list(rows(root))
    bad, least = check(sounds, width(root), *cols)
    for b in bad:
        print(f"lint_band_names: {b}")
    if bad:
        print("  a shorter name, or room in app/pages/'s BAND_* columns")
        return 1
    print(f"Band's names: {len(sounds)} factory sounds fit whole, {least[0]} px to spare at least ({least[1]}, {least[2]})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
