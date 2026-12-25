# SPDX-License-Identifier: MPL-2.0
"""tools/lint_band_names.py: a name one pixel too wide is found, in the list and in the track's row; then the tree's own,
which must be measured here (the build has made the font)"""
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import lint_band_names as L  # noqa: E402


def w(s):
    return 6 * len(s)


class BandNames(unittest.TestCase):
    def test_fits_to_the_pixel(self):
        self.assertEqual(L.check([("abcde", "xyz")], w, 30, 61, 13), ([], (0, "abcde", "xyz")))

    def test_too_wide_beside_its_engine(self):
        bad, _ = L.check([("abcde", "xyz")], w, 30, 60, 13)
        self.assertEqual(len(bad), 1)
        self.assertIn("1 px too wide beside 'xyz' in the list", bad[0])

    def test_too_wide_in_its_row(self):
        bad, _ = L.check([("abcde", "")], w, 29, 60, 13)
        self.assertEqual(len(bad), 1)
        self.assertIn("in its track's row", bad[0])

    def test_the_font_is_read(self):
        self.assertEqual(L.width(ROOT)("frames"), 34)

    def test_every_sound_is_there(self):
        sounds = list(L.rows(ROOT))
        for s in (("octave keys", "frames"), ("grand", "hybrid"), ("organ stack", "urchin"), ("Linen", "")):
            self.assertIn(s, sounds)

    def test_the_tree(self):
        r = subprocess.run([sys.executable, "tools/lint_band_names.py"], cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("fit whole", r.stdout)


if __name__ == "__main__":
    unittest.main()
