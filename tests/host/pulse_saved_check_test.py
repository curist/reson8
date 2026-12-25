# SPDX-License-Identifier: MPL-2.0
"""tools/pulse_saved_check.py's reading of a dump (the pulse pad's spec §8): a pulse track's or user preset's stray
E2..E4 / X1..X4 byte, a lock on one, or an LFO on E2..E4 is a finding; the same on another engine is not.
  uv run --no-project python tests/host/pulse_saved_check_test.py"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import pulse_saved_check as C  # noqa: E402

CLEAN = """slot 1
T5 engine pulse
T5 e1 (width) 00
T5 e2 (-) 0
T5 x1 (-) 0
T5 ltype (type) wave
T5 ldest (dest) synth
T5 lx (param) width
T6 engine felt
T6 e2 (tone) 64
T6 x1 (stretch) 64
T6 P1 S1 lock e2 (tone) 70
user U1 "pad" engine pulse
user U1 e3 (-) 0
user U2 "keys" engine felt
user U2 e3 (decay) 40
"""


class Check(unittest.TestCase):
    def test_clean(self):
        self.assertEqual(C.findings(CLEAN.splitlines()), [])

    def test_stray_byte(self):
        f = C.findings((CLEAN + "slot 2\nT5 engine pulse\nT5 x3 (-) 12\n").splitlines())
        self.assertEqual(len(f), 1)
        self.assertIn("slot 2 T5 x3", f[0])

    def test_lock(self):
        f = C.findings((CLEAN.replace("T6 engine felt", "T6 engine pulse")
                        .replace("T6 e2 (tone) 64", "T6 e2 (-) 0").replace("T6 x1 (stretch) 64", "T6 x1 (-) 0"))
                       .splitlines())
        self.assertEqual(len(f), 1)
        self.assertIn("lock e2", f[0])

    def test_lfo_on_e2(self):
        f = C.findings(CLEAN.replace("T5 lx (param) width", "T5 lx (param) -").splitlines())
        self.assertEqual(len(f), 1)
        self.assertIn("lfo", f[0])

    def test_lfo_free_on_e3(self):
        f = C.findings(CLEAN.replace("T5 ldest (dest) synth", "T5 ldest (dest) synth free")
                       .replace("T5 lx (param) width", "T5 lx (param) -").splitlines())
        self.assertEqual(len(f), 1)

    def test_lfo_wobble_is_not_the_engine(self):
        f = C.findings(CLEAN.replace("T5 ltype (type) wave", "T5 ltype (type) wobble")
                       .replace("T5 lx (param) width", "T5 lx (envelope) in 6 %").splitlines())
        self.assertEqual(f, [])

    def test_user_preset(self):
        f = C.findings(CLEAN.replace('user U1 e3 (-) 0', 'user U1 e3 (-) 3').splitlines())
        self.assertEqual(len(f), 1)
        self.assertIn("user U1 e3", f[0])


if __name__ == "__main__":
    unittest.main()
