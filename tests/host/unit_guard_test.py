#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/unit_guard.py against a fake FM-1 that answers the settings frame (app/settings_sx.c) and Bluetooth audio's
status as the firmware does (tests/scenarios/settings_sx.xy is the firmware's side): a unit already set is not
written to; one with AUTOSAVE on and AUDIO TO elsewhere is set, the route waited for and the project saved once;
Bluetooth that does not stream, a save that fails and a firmware without the frame fail loudly.

  python3 tests/host/unit_guard_test.py"""
import io
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import unit_guard as G  # noqa: E402


class FakeUnit:
    """the frame's state as app/settings_sx.c keeps it, on a clock the test moves (sleep, and each read's wait)"""

    def __init__(self, autosave=1, audio_to=2, unsaved=0, device="Speaker", connect_s=2.0, save_fails=False,
                 answers=True, bta=True):
        self.t = 0.0
        self.autosave, self.audio_to, self.unsaved = autosave, audio_to, unsaved
        self.device, self.connect_s, self.save_fails = device, connect_s, save_fails
        self.answers, self.bta = answers, bta
        self.pending = None                        # (value, when it was turned)
        self.moved_at = None if audio_to != 1 else -100.0   # (when the block became Bluetooth's)
        self.sent, self.q, self.saves = [], [], 0

    def sleep(self, dt):
        self.t += dt

    def now(self):
        return self.t

    def tick(self):
        if self.pending and self.t - self.pending[1] >= 0.75:     # (bt.c audio_poll: the knob rested)
            v = self.pending[0]
            self.pending = None
            if v != self.audio_to:
                self.audio_to, self.unsaved = v, 1                # (audio_to_set: mark_setting)
                self.moved_at = self.t if v == 1 else None

    def route(self):
        return int(self.pending is not None or (self.audio_to == 1 and self.t - self.moved_at < 0.3))

    def bt_state(self):
        if self.audio_to != 1 or self.t - self.moved_at < 0.3:
            return "off"
        if not self.device:
            return "none"
        return "streaming" if self.t - self.moved_at >= 0.3 + self.connect_s else "paging"

    def dev_text(self):
        if self.audio_to != 1:
            return "-"
        return self.device if self.bt_state() == "streaming" else "connecting" if self.device else "choose"

    def sysex(self, data):
        self.tick()
        self.sent.append(list(data))
        if data[:3] == G.HEAD and self.answers:
            op, rc = data[3], 0
            if op == G.AUTOSAVE and len(data) == 5 and data[4] <= 1:
                self.autosave, self.unsaved = data[4], 1
                if self.save_fails:
                    rc = 1
                else:
                    self.saves += 1
                    self.unsaved = 0
            elif op == G.AUDIO_TO and len(data) == 5 and data[4] <= 2:
                self.pending = (data[4], self.t)
            elif op != G.GET:
                rc = 2
            self.q.append(G.HEAD + [op, rc, self.autosave, self.unsaved, self.audio_to, self.route()]
                          + list(self.dev_text().encode()) + [0])
        elif data[:3] == G.LA and data[3:] == [4] and self.bta:
            self.q.append(G.LA + [0x10] + list(f"{self.bt_state()} 0 1 0".encode()))

    def frames(self, head, secs, until=None):
        got = [bytes(f[3:]) for f in self.q if f[:3] == head]
        self.q = [f for f in self.q if f[:3] != head]
        self.t += 0.01 if got else secs
        return got

    @property
    def inp(self):                                 # (the port's pending input, as mido's: read and dropped)
        unit = self

        class Pending:
            def iter_pending(self):
                q, unit.q = unit.q, []
                return iter(q)
        return Pending()

    def sets(self):
        return [m for m in self.sent if m[:3] == G.HEAD and m[3] != G.GET]


def run(unit, **kw):
    out = io.StringIO()
    rec = G.prepare(dev=unit, out=out, sleep=unit.sleep, now=unit.now, **kw)
    return rec, out.getvalue()


class GuardTest(unittest.TestCase):
    def test_a_unit_already_set_is_not_written(self):
        u = FakeUnit(autosave=0, audio_to=1)
        rec, out = run(u)
        self.assertEqual(u.sets(), [], "a set sent to a unit already as wanted")
        self.assertEqual((u.saves, rec["changed"], rec["bt"], rec["device"]), (0, [], "streaming", "Speaker"))
        self.assertIn("nothing to change", out)

    def test_autosave_on_and_usb_set_to_bt_and_saved_once(self):
        u = FakeUnit(autosave=1, audio_to=2)
        rec, out = run(u)
        self.assertEqual(u.sets(), [G.HEAD + [G.AUDIO_TO, 1], G.HEAD + [G.AUTOSAVE, 0]],
                         "AUDIO TO first, then AUTOSAVE off (whose save keeps the route's mark)")
        self.assertEqual((u.saves, u.unsaved, u.autosave, u.audio_to), (1, 0, 0, 1))
        self.assertEqual((rec["audio"], rec["autosave"], rec["bt"], rec["unsaved"]), ("BT", "off", "streaming", False))
        self.assertEqual(len(rec["changed"]), 2, rec)

    def test_a_route_change_alone_saves_the_mark(self):
        u = FakeUnit(autosave=0, audio_to=0)
        rec, _ = run(u, audio="USB")
        self.assertEqual(u.sets(), [G.HEAD + [G.AUDIO_TO, 2], G.HEAD + [G.AUTOSAVE, 0]])
        self.assertEqual((u.saves, u.unsaved, rec["bt"]), (1, 0, None))
        self.assertFalse(any(m[:3] == G.LA for m in u.sent), "Bluetooth asked for a USB run")

    def test_bt_with_no_device_fails_with_what_it_found(self):
        u = FakeUnit(autosave=0, audio_to=1, device="")
        with self.assertRaises(G.GuardFailed) as e:
            run(u, stream_wait=5.0)
        self.assertIn("none", str(e.exception))
        self.assertIn("'choose'", str(e.exception))

    def test_bt_that_never_connects_fails(self):
        u = FakeUnit(autosave=0, audio_to=1, connect_s=999.0)
        with self.assertRaises(G.GuardFailed) as e:
            run(u, stream_wait=5.0)
        self.assertIn("paging", str(e.exception))
        u = FakeUnit(autosave=1, audio_to=2, connect_s=999.0)
        with self.assertRaises(G.GuardFailed) as e:
            run(u, stream_wait=5.0)
        self.assertEqual(e.exception.changed, ["AUDIO TO USB -> BT", "AUTOSAVE on -> off (the open project saved)"],
                         "a failure names what the guard had changed (load_probe says it)")

    def test_a_failed_save_fails(self):
        u = FakeUnit(autosave=1, audio_to=1, save_fails=True)
        with self.assertRaises(G.GuardFailed) as e:
            run(u)
        self.assertIn("save failed", str(e.exception))

    def test_a_firmware_without_the_frame_fails(self):
        with self.assertRaises(G.GuardFailed) as e:
            run(FakeUnit(answers=False))
        self.assertIn("no answer to the settings frame", str(e.exception))

    def test_unsaved_edits_held_before_are_left_and_said(self):
        u = FakeUnit(autosave=0, audio_to=1, unsaved=1)
        rec, out = run(u)
        self.assertEqual((u.sets(), u.saves, rec["unsaved"]), ([], 0, True))
        self.assertIn("left as they are", out)

    def test_unsaved_edits_and_a_change_wanted_refused_with_nothing_written(self):
        # (--no-load: the owner's open project, hand edits included) AUTOSAVE off would save them: refused instead
        for kw in ({"autosave": 0, "audio_to": 2}, {"autosave": 1, "audio_to": 1}):
            u = FakeUnit(unsaved=1, **kw)
            with self.assertRaises(G.GuardFailed) as e:
                run(u)
            self.assertEqual((u.sets(), u.saves, u.unsaved), ([], 0, 1), kw)
            self.assertIn("not saved yet", str(e.exception))

    def test_a_late_answer_is_not_taken_for_the_current_one(self):
        class OneAtATime(FakeUnit):                # (a frame a read: the stale answer would come first)
            def frames(self, head, secs, until=None):
                got = [bytes(f[3:]) for f in self.q if f[:3] == head][:1]
                if got:
                    self.q.remove(next(f for f in self.q if f[:3] == head))
                self.t += 0.01 if got else secs
                return got
        u = OneAtATime(autosave=0, audio_to=1)
        u.q.append(G.HEAD + [G.GET, 0, 1, 0, 2, 0, 0x2D, 0])   # (a stale get: autosave on, USB)
        rec, _ = run(u)
        self.assertEqual((u.sets(), rec["changed"]), ([], []))

    def test_parse(self):
        s = G.parse(bytes([1, 0, 0, 1, 1, 0]) + b"Speaker\0")
        self.assertEqual((s["autosave"], s["unsaved"], s["audio_to"], s["route"], s["device"]), (0, 1, 1, 0, "Speaker"))


if __name__ == "__main__":
    unittest.main(verbosity=1)
