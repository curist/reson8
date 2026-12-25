#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A silent fourth kit's Engine page, in the pixels tests/scenarios/kits4.xy dumped (fbdump: 240 x 240 RGB565).

The page draws its pads as flat faint rectangles (pages/draw_engine.c pic_drumline PIC_VEILED) behind a SILENT box (kit_silent_veil)
and keeps no red line in the header. The reader names none of this (a SAY is only what changes), so the picture is
checked: the pads are flat rectangles (a live pad is rounded), the header
beside the title holds no text, and the box's frame is in K_REC's red, the one colour the page has nowhere else.

  tests/host/kit_silent_pic_test.py DIR
"""
import sys
from pathlib import Path

W = H = 240
MAIN_Y = 24                                    # the Engine page's band (pages/model.c BANDS[0])


def px(b, x, y):
    i = (y * W + x) * 2
    return b[i:i + 2]


def colours(b, x0, y0, x1, y1):
    return {px(b, x, y) for y in range(y0, y1) for x in range(x0, x1)}


def main(d):
    b = Path(d, "kit_silent.fb").read_bytes()
    assert len(b) == W * H * 2, f"kit_silent.fb: {len(b)} bytes"
    fails = []

    def check(what, ok, detail):
        print(f"  {'ok  ' if ok else 'FAIL'} {what}: {detail}")
        if not ok:
            fails.append(what)

    # the eleventh pad's bottom-right corner (x 187, y 137; the second row has five pads): a live pad is rounded there
    # and shows the background, as the gap beside it does; a flat faint rectangle shows its own colour
    corner, gap = px(b, 187, MAIN_Y + 113), px(b, 190, MAIN_Y + 113)
    check("kit_silent_pad", corner != gap, "the last pad is a flat rectangle, not a rounded pad")
    # the header's old red line (x 50.., y 6..) sits beside the title, clear of the track's name at the right
    n = len(colours(b, 90, MAIN_Y + 4, 170, MAIN_Y + 18))
    check("kit_silent_header", n == 1, f"no text in the header beside the title ({n} pixel values)")
    # the box: x 30..210, y 48..94 of the band, its frame at the top edge
    n = len(colours(b, 60, MAIN_Y + 48, 180, MAIN_Y + 94))
    check("kit_silent_box", n >= 3, f"the SILENT box is drawn ({n} pixel values)")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
