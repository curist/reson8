#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Check full-width lines, independent playheads and pattern occupancy in arrange_bars.xy's RGB565 captures.

The eight tracks sit 12 px apart, each bar at x 50, 90 px wide (Arrange's BAR_X and BAR_W); COND, THROW and the
MOD track share one row under them in three cells 56 px apart, 39 px wide (pages/draw_arrange.c draw_arrange). A pattern with
stored steps colours its line in the track's ink; an assigned pattern with none stays a dim rail. There is no dot
and the selected row's highlight is whole."""
from pathlib import Path
import sys


MAIN_Y = 20                                      # the page's band (pages/model.c BANDS[0])


def px(data, x, y):
    return data[2 * (y * 240 + x):2 * (y * 240 + x) + 2]


def track_y(track):
    return MAIN_Y + 2 + (track - 1) * 12 + 3


def check_hints(data, errors, name, bg, rail):
    # no dot glyph remains at the old spot beside the pattern number, tracks and bottom cells
    for track in range(1, 9):
        row = track_y(track)
        at = px(data, 41, row)
        if track == 1:                               # selected: the pill is whole, no hole in it
            ok = at != bg and at == px(data, 40, row)
        else:
            ok = at == bg
        if not ok:
            errors.append(f"{name} T{track}: old dot spot at (41,{row})")
    for x in (41, 97):
        if px(data, x, MAIN_Y + 106) != bg:
            errors.append(f"{name}: old dot spot at ({x},{MAIN_Y + 106})")
    occupied = name != "empty"
    # each track's line: empty rail when assigned with no steps, ink when occupied, absent when unassigned
    for track in range(1, 9):
        at = px(data, 70, track_y(track))
        if track == 5:
            ok = at == bg
        elif not occupied:
            ok = at == rail
        else:
            ok = at != rail                          # occupied (muted too) differs from the dim empty rail
        if not ok:
            errors.append(f"{name} T{track} line: {'unassigned' if track == 5 else 'occupied' if occupied else 'empty'}")
    # bottom cells: COND and THROW follow the same rule; MOD is unassigned until the mod capture
    for i, label in enumerate(("T9", "T10", "T11")):
        at = px(data, 5 + i * 56 + 20, MAIN_Y + 103 + 13)
        assigned = i < 2 or name in ("mod", "playing")
        if not assigned:
            ok = at == bg
        elif not occupied:
            ok = at == rail
        elif i == 2:                                 # MOD keeps its own line; only its assignment is tested
            ok = at != bg
        else:
            ok = at != rail
        if not ok:
            errors.append(f"{name} {label} line")


def check(data, errors, name, label, x0, w, y, assigned, muted, track):
    for row in (y, y - 1):
        start = 2 * (row * 240 + x0)
        bg = data[start - 2:start]
        pixels = [data[start + 2*x:start + 2*x + 2] for x in range(w)]
        lit = [x for x, colour in enumerate(pixels) if colour != bg]
        if row == y:
            ok = lit == (list(range(w)) if assigned else [])
            if name != "playing" and assigned:
                ok &= len(set(pixels[:w])) == 1  # no length-scaled tint
        elif name == "playing" and assigned and not muted:
            ok = len(lit) == 3 and lit[-1] < w
            # Both at step 7. T1 is partway through its 14 steps, T8 is on its last.
            if track == 1:
                ok &= bool(lit) and 35 <= lit[0] <= 44
            if track in (7, 8):
                ok &= lit == ([0, 1, 2] if track == 7 else [87, 88, 89])
        else:
            ok = not lit
        if not ok:
            part = "bar" if row == y else "playhead"
            errors.append(f"{name} {label} {part}: {len(lit)} pixels at {lit[:3]}..{lit[-1:]}")


def main(folder):
    errors = []
    frames = {}
    for name in ("empty", "mixed", "mod", "playing"):
        data = (folder / (name + ".fb")).read_bytes()
        if len(data) != 240 * 240 * 2:
            raise ValueError(f"{name}: invalid framebuffer size")
        frames[name] = data
    empty = frames["empty"]
    bg = px(empty, 0, 70)
    rail = px(empty, 70, track_y(1))                 # T1 is assigned and empty in the empty capture
    if rail == bg:
        errors.append("empty rail is the background: no line drawn")
    for name, data in frames.items():
        check_hints(data, errors, name, bg, rail)
        for track in range(1, 9):
            check(data, errors, name, f"T{track}", 50, 90, track_y(track), track != 5, track == 4, track)
        for i, label in enumerate(("T9", "T10", "T11")):
            x = 5 + i * 56
            y = MAIN_Y + 103 + 13
            assigned = i < 2 or name in ("mod", "playing")
            muted = i == 1                           # THROW muted in scene 2
            check(data, errors, name, label, x, 39, y, assigned, muted, 0)
    if errors:
        sys.exit("\n".join(errors))
    print("Full-width Arrange bars, independent playheads and occupancy lines verified")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
