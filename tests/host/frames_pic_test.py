#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The wavetable engine's picture, in the pixels tests/scenarios/frames.xy dumped (fbdump: 240 x 240 RGB565).

The picture is drawn from one moment's four values (pages/draw_engine.c pic_wave, synth.h synth_mod fr_*): the voice's while MOD VIEW
reads the track, the panel's four bytes otherwise. A picture that took the panel's bytes unconditionally would pass every
weaker case — identical when silent, a different one when a knob turns, the knob's with MOD VIEW off — so the pairs here
are the ones that tell the two apart: the live scan against the knob's with the knob held still (and its control, the
same note's numbers landing on the knob's when the envelope is off), MOD VIEW off while that same note sounds, and back
on for the same held note.

Only the picture's box is compared. The engine's name (10, 2) and the track's name (the right, y 3) are in the main
band's top rows, the knobs' band starts at y 158 and the tag at 144; the picture's own ink is x 20..222, y 51..134 in the
dumps, so the box below holds all of it and none of the rest.

The last three pairs are the hash's own edges (pages/draw_engine.c draw_engine): the key is the value the drawing consumes, to the
bit — a fraction of a frame of live scan between two dumps must be drawn, and a rounded key leaves the pair identical
(0 bytes) — and the table is the one wt_table_of names, so bytes 8 and 9 are one picture. The pixels cannot see a key
that is too *fine* (a needless redraw draws the same picture); the canonical table's key is pinned directly instead
(tests/host/synth_test.c frames_value_table). A box that held the header would see the "unsaved" mark
come and go; a box that held the knobs would see the values the cases turn.

The numbers behind these pixels are the host's cases (tests/host/synth_test.c: frames_mod_* the tuple, frames_value_*
the drawing's read against the table's own bytes): a pixel cannot show a scale error, and the tuple cannot show what the
screen draws.
  tests/host/frames_pic_test.py DIR
"""
import sys
from pathlib import Path

W = H = 240                                    # the screen, RGB565, high byte first
BOX = (14, 44, 238, 142)                       # x0, y0, x1, y1 (exclusive): the picture and nothing else
MIN_DIFF = 200                                 # (the measured pairs differ by 2,100 to 2,800 bytes: the bright
                                               # curve is 160 pixels across, two bytes each, and it moves)

DUMPS = ("pic_knob.fb", "pic_quiet.fb", "pic_live.fb", "pic_off.fb", "pic_live2.fb", "pic_scan100.fb",
         "pic_bend0.fb", "pic_still_a.fb", "pic_still_b.fb", "pic_ripple.fb", "pic_slide_a.fb", "pic_slide_b.fb",
         "pic_table8.fb", "pic_table9.fb", "pic_step40.fb", "pic_step41.fb", "pic_creep_a.fb", "pic_creep_b.fb",
         "pic_collide_a.fb", "pic_collide_b.fb",
         "pic_lock_46.fb", "pic_lock_100.fb", "pic_lock_now.fb",
         "pic_tlock_3.fb", "pic_tlock_8.fb", "pic_tlock_now.fb",
         "pic_guard_slide_a.fb", "pic_guard_slide_b.fb", "pic_guard_still_a.fb", "pic_guard_still_b.fb",
         "pic_guard_edit.fb")


def load(d, name):
    b = Path(d, name).read_bytes()
    assert len(b) == W * H * 2, f"{name}: {len(b)} bytes, not a {W}x{H} RGB565 frame"
    return b


def crop(b):
    x0, y0, x1, y1 = BOX
    return b"".join(b[(y * W + x0) * 2:(y * W + x1) * 2] for y in range(y0, y1))


def differing(a, b):
    return sum(1 for x, y in zip(a, b) if x != y)


def main(d, reset_dir=None):
    px = {n: crop(load(d, n)) for n in DUMPS}
    knob = px["pic_knob.fb"]
    fails = []

    def check(what, ok, detail):
        print(f"  {'ok  ' if ok else 'FAIL'} {what}: {detail}")
        if not ok:
            fails.append(what)

    # (a box with nothing drawn in it would make every inequality below fail for the wrong reason)
    inks = len(set(knob[i:i + 2] for i in range(0, len(knob), 2)))
    check("frames_pic_ink", inks > 4, f"the knob's picture is drawn in the box ({inks} pixel values)")

    n = differing(knob, px["pic_quiet.fb"])
    check("frames_pic_quiet", n == 0, f"a note with the scan envelope off is the knob's picture ({n} bytes differ)")

    n = differing(knob, px["pic_live.fb"])
    check("frames_pic_live", n >= MIN_DIFF,
          f"the scan envelope moving the live scan, no knob touched, is not the knob's picture ({n} bytes differ)")

    n = differing(knob, px["pic_off.fb"])
    check("frames_pic_off", n == 0, f"MOD VIEW off, the same note sounding, is the knob's picture ({n} bytes differ)")

    n = differing(knob, px["pic_live2.fb"])
    check("frames_pic_live2", n >= MIN_DIFF,
          f"MOD VIEW on again, the same held note, is the voice's again ({n} bytes differ)")

    n = differing(knob, px["pic_scan100.fb"])
    check("frames_pic_scan", n >= MIN_DIFF, f"scan 100 is not scan 40 ({n} bytes differ)")

    n = differing(knob, px["pic_bend0.fb"])
    check("frames_pic_bend", n >= MIN_DIFF, f"bend 0 is not bend 20 ({n} bytes differ)")

    n = differing(px["pic_still_a.fb"], px["pic_still_b.fb"])
    check("frames_pic_still", n == 0, f"silent and settled, a second apart, is the same picture ({n} bytes differ)")

    n = differing(knob, px["pic_ripple.fb"])
    check("frames_pic_ripple", n >= MIN_DIFF, f"ripple 60 is not ripple 0 ({n} bytes differ)")

    n = differing(px["pic_slide_a.fb"], px["pic_slide_b.fb"])
    check("frames_pic_slide", n >= MIN_DIFF,
          f"the ripple slides while the track sounds (the same knobs, two dumps: {n} bytes differ)")

    # under the load guard MOD VIEW stops, and the frames picture's phase stops with it: the same held note and ripple
    # that slide above are still here, while a knob edit still draws (the knob path is not suppressed)
    n = differing(px["pic_guard_slide_a.fb"], px["pic_guard_slide_b.fb"])
    check("frames_pic_guard_slide", n >= MIN_DIFF,
          f"the control: the ripple slides with the load under the guard ({n} bytes differ)")
    n = differing(px["pic_guard_still_a.fb"], px["pic_guard_still_b.fb"])
    check("frames_pic_guard_still", n == 0,
          f"under the load guard the picture is still ({n} bytes differ)")
    n = differing(px["pic_guard_still_a.fb"], px["pic_guard_edit.fb"])
    check("frames_pic_guard_edit", n >= MIN_DIFF,
          f"a knob edit still draws under the guard ({n} bytes differ)")

    # the band is drawn again only when its key moves, so the key has to be the value the drawing takes: a change of a
    # fraction of a frame in the live scan is a different picture (a key that rounds two of them together leaves the
    # second one undrawn and the pair identical), and two table bytes that name one table are one picture
    n = differing(px["pic_creep_a.fb"], px["pic_creep_b.fb"])
    check("frames_pic_creep", n >= 100,          # (a stale one is exactly 0: the band was not drawn)
          f"the live scan creeping a fraction of a frame between two dumps is drawn ({n} bytes differ)")

    n = differing(px["pic_step40.fb"], px["pic_step41.fb"])
    check("frames_pic_step", n >= MIN_DIFF, f"one knob byte of the scan (40, 41) is two pictures ({n} bytes differ)")

    n = differing(px["pic_table8.fb"], px["pic_table9.fb"])
    check("frames_pic_table", n == 0,
          f"the table's byte 9 past the nine it has is table 8's picture ({n} bytes differ)")

    # the band's "already drawn" is the values themselves, not a 32-bit key of them: two legal settings whose key came
    # out equal ((4,61,27,0) and (5,73,117,0)) must draw two pictures
    n = differing(px["pic_collide_a.fb"], px["pic_collide_b.fb"])
    check("frames_pic_collide", n >= MIN_DIFF,
          f"two settings whose 32-bit key collided are two pictures ({n} bytes differ)")

    # a lock landing between two slices of one banded draw: the band is one moment's, so after it settles it is the
    # lock's own picture — not the old first slice over the new rest, which the next frame would then skip and leave
    n = differing(px["pic_lock_46.fb"], px["pic_lock_100.fb"])
    check("frames_pic_lock_ref", n >= MIN_DIFF, f"the two controls are two pictures ({n} bytes differ)")
    n = differing(px["pic_lock_now.fb"], px["pic_lock_46.fb"])
    check("frames_pic_lock", n == 0,
          f"a lock landing inside one draw leaves the lock's picture whole ({n} bytes differ from it)")

    n = differing(px["pic_tlock_3.fb"], px["pic_tlock_8.fb"])
    check("frames_pic_tlock_ref", n >= MIN_DIFF, f"the table controls are two pictures ({n} bytes differ)")
    n = differing(px["pic_tlock_now.fb"], px["pic_tlock_3.fb"])
    check("frames_pic_tlock", n == 0,
          f"a table lock landing inside one draw leaves the lock's picture whole ({n} bytes differ from it)")

    if reset_dir:                                # (frames_reset.xy: the picture across a reset)
        r = Path(reset_dir)
        old, first, ref = (crop(load(r, n)) for n in ("reset_old.fb", "reset_first.fb", "reset_ref.fb"))
        n = differing(old, ref)
        check("frames_reset_ref", n >= MIN_DIFF, f"the two reset pictures differ ({n} bytes)")
        n = differing(first, ref)
        check("frames_reset_first", n == 0,
              f"the first Engine frame after a reset is the settled picture ({n} bytes differ from it)")
        live, a, b = (crop(load(r, n)) for n in ("reset_ripple_live.fb", "reset_ripple_a.fb", "reset_ripple_b.fb"))
        n = differing(live, a)
        check("frames_reset_ripple_moved", n >= MIN_DIFF, f"the ripple moved while the clock was up ({n} bytes)")
        n = differing(a, b)
        check("frames_reset_ripple", n == 0,
              f"the ripple rests once the clock has eased out ({n} bytes differ)")

    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None))
