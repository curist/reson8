#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The slot page's pictures (pages/draw_slot.c draw_slot_pg), in the pixels the rows' scenarios dumped (fbdump: 240 x 240 RGB565).

Landing 4 (docs/superpowers/specs/2026-12-02-residual-catalog-rows-design.md §7): every row's picture is upstream's
(origin/main app/pages.c draw_slot), each checked the same way, on frames_pic_test.py's model -- only the picture's box
is compared. A row's picture is drawn (ink in the box), differs from the slot off and from every other row's present,
and moves when the knob it reads turns (upstream's k0..k2: knob 2 for tremolo, univibe, autowah and the chorus, juno's
mode to 2, knob 1 for the others). So a row that drew another row's picture, or none (every branch names its rows),
fails here: the same as that row's, or the box empty, and still when its knob turns.

The box: the page draws its picture at x 128..228, y 8..104 of the main band (MAIN_Y 24 at the normal type), so the
screen's x 124..234, y 30..132 hold it whole; the name, the line that says what it does and where it is (x 12..120)
and the knobs' band (y 158 on) are outside it.

Each row: its scenario (tests/scenarios/<name>.xy, dumped into SCENARIOS/<name>/), its dump at its defaults and its
dump with the knob turned. The five older rows (the lofi, phaser, chorus, delay and reverb) share one scenario
(insert2_older.xy); the drive, a character row whose curve is this tree's own, is dumped by the first row's scenario
(insert2_tremolo.xy), beside the slot off. A row joins ROWS in the task that lands it.

The older rows took upstream's pictures in Task 9b, replacing this tree's own: each one's box at
its defaults differs from the box this tree drew before the change (tests/fixtures/slot_pic_base.bin: the five boxes
in PINNED's order, zlib, dumped by insert2_older.xy at 04e02377).
  tests/host/slot_pic_test.py SCENARIOS
"""
import sys
import zlib
from pathlib import Path

W = H = 240                                    # the screen, RGB565, high byte first
BOX = (124, 30, 234, 132)                      # x0, y0, x1, y1 (exclusive): the picture and nothing else
MIN_DIFF = 100                                 # (bytes: a picture's line is ~100 pixels across, two bytes each)

BASE = "insert2_tremolo"                       # the scenario that dumps the slot off and the older rows
OFF = "slot_off.fb"
OLDER = ("drive",)                             # slot_<row>.fb in BASE
PINNED = ("lofi", "phaser", "chorus", "delay", "reverb")   # the rows whose pictures Task 9b replaced, the fixture's order
FIXTURE = Path(__file__).resolve().parents[1] / "fixtures" / "slot_pic_base.bin"
# row: (its scenario, its dump at its defaults, with its knob turned, which knob)
ROWS = {
    "tremolo": ("insert2_tremolo", "slot_tremolo.fb", "slot_tremolo_k2.fb", "knob 2 (its depth)"),
    "autowah": ("insert2_autowah", "slot_autowah.fb", "slot_autowah_k2.fb", "knob 2 (its reso)"),
    "univibe": ("insert2_univibe", "slot_univibe.fb", "slot_univibe_k2.fb", "knob 2 (its depth)"),
    "juno": ("insert2_juno", "slot_juno.fb", "slot_juno_k1.fb", "knob 1 (its mode, to I+II)"),
    "rat": ("insert2_rat", "slot_rat.fb", "slot_rat_k1.fb", "knob 1 (its distort)"),
    "rumble": ("insert2_rumble", "slot_rumble.fb", "slot_rumble_k1.fb", "knob 1 (its decay)"),
    "lofi": ("insert2_older", "slot_lofi.fb", "slot_lofi_k1.fb", "knob 1 (its rate)"),
    "phaser": ("insert2_older", "slot_phaser.fb", "slot_phaser_k1.fb", "knob 1 (its frequency)"),
    "chorus": ("insert2_older", "slot_chorus.fb", "slot_chorus_k2.fb", "knob 2 (its depth)"),
    "delay": ("insert2_older", "slot_delay.fb", "slot_delay_k1.fb", "knob 1 (its time)"),
    "reverb": ("insert2_older", "slot_reverb.fb", "slot_reverb_k1.fb", "knob 1 (its size)"),
}
# the box's control: after the turned dump, a knob the picture does not read turned too -- the same picture (a box that
# held the knobs' band or the text would see it). (its scenario, the turned dump, the next, which knob)
STILL = (("insert2_tremolo", "slot_tremolo_k2.fb", "slot_tremolo_k1.fb", "tremolo's knob 1 (its rate)"),
         ("insert2_autowah", "slot_autowah_k2.fb", "slot_autowah_k1.fb", "autowah's knob 1 (its sense)"),
         ("insert2_univibe", "slot_univibe_k2.fb", "slot_univibe_k1.fb", "univibe's knob 1 (its rate)"),
         ("insert2_juno", "slot_juno_k1.fb", "slot_juno_k2.fb", "juno's knob 2 (its tone)"),
         ("insert2_rat", "slot_rat_k1.fb", "slot_rat_k2.fb", "rat's knob 2 (its filter)"),
         ("insert2_older", "slot_lofi_k1.fb", "slot_lofi_k2.fb", "the lofi's knob 2 (its bits)"),
         ("insert2_older", "slot_phaser_k1.fb", "slot_phaser_k3.fb", "the phaser's knob 3 (its rate)"),
         ("insert2_older", "slot_chorus_k2.fb", "slot_chorus_k1.fb", "the chorus's knob 1 (its rate)"),
         ("insert2_older", "slot_delay_k1.fb", "slot_delay_k3.fb", "the delay's knob 3 (its tone)"),
         ("insert2_older", "slot_reverb_k1.fb", "slot_reverb_k2.fb", "the reverb's knob 2 (its decay)"))


def load(d, name):
    b = Path(d, name).read_bytes()
    assert len(b) == W * H * 2, f"{name}: {len(b)} bytes, not a {W}x{H} RGB565 frame"
    return b


def crop(b):
    x0, y0, x1, y1 = BOX
    return b"".join(b[(y * W + x0) * 2:(y * W + x1) * 2] for y in range(y0, y1))


def differing(a, b):
    return sum(1 for x, y in zip(a, b) if x != y)


def main(root):
    fails = []

    def check(what, ok, detail):
        print(f"  {'ok  ' if ok else 'FAIL'} {what}: {detail}")
        if not ok:
            fails.append(what)

    base = Path(root, BASE)
    off = crop(load(base, OFF))
    present = {r: crop(load(base, f"slot_{r}.fb")) for r in OLDER}
    for r, (sc, d0, _, _) in ROWS.items():
        present[r] = crop(load(Path(root, sc), d0))
    for r, (sc, d0, d1, knob) in ROWS.items():
        pic = present[r]
        inks = len(set(pic[i:i + 2] for i in range(0, len(pic), 2)))
        check(f"slot_pic_{r}_ink", inks >= 2,      # (the background and an ink: the lofi's steps are one colour)
              f"its picture is drawn in the box ({inks} pixel values)")
        n = differing(pic, off)
        check(f"slot_pic_{r}_off", n >= MIN_DIFF, f"it is not the slot off's picture ({n} bytes differ)")
        for o, other in present.items():
            if o == r:
                continue
            n = differing(pic, other)
            check(f"slot_pic_{r}_{o}", n >= MIN_DIFF, f"it is not the {o}'s picture ({n} bytes differ)")
        n = differing(pic, crop(load(Path(root, sc), d1)))
        check(f"slot_pic_{r}_turn", n >= MIN_DIFF, f"it moves when {knob} turns ({n} bytes differ)")
    box = len(off)
    was = zlib.decompress(FIXTURE.read_bytes())
    assert len(was) == box * len(PINNED), f"{FIXTURE.name}: {len(was)} bytes, not {len(PINNED)} boxes"
    for i, r in enumerate(PINNED):
        n = differing(present[r], was[i * box:(i + 1) * box])
        check(f"slot_pic_{r}_upstream", n >= MIN_DIFF, f"it is not this tree's picture before upstream's ({n} bytes differ)")
    for sc, a, b, knob in STILL:
        n = differing(crop(load(Path(root, sc), a)), crop(load(Path(root, sc), b)))
        check(f"slot_pic_box_{b[:-3]}", n == 0, f"{knob} turned leaves the box as it was ({n} bytes differ)")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
