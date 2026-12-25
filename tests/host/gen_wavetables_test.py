# SPDX-License-Identifier: MPL-2.0
"""The wavetables' one source (tools/gen_wavetables.py), split in two headers: wavetables.h holds the sizes and
levels only (what every firmware unit includes), wavetables_data.h holds the WT array (the host's tests and tools),
and region_bytes() is the same table as the resource region carries it, 36,864 B in WT's order (spec §4)."""
import re
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import gen_wavetables  # noqa: E402


def wt_bytes(text):
    """WT's initialiser in a header, as bytes (int8 -> two's complement)"""
    body = text.split("WT[", 1)[1].split("=", 1)[1]
    return bytes(int(v) & 0xFF for v in re.findall(r"-?\d+", re.sub(r"/\*.*?\*/", "", body, flags=re.S)))


class GenWavetables(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.out = Path(cls.tmp.name) / "wavetables.h"
        gen_wavetables.main(str(cls.out))
        cls.sizes = cls.out.read_text()
        cls.data = (Path(cls.tmp.name) / "wavetables_data.h").read_text()

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def test_region_bytes_is_the_table(self):
        rb = gen_wavetables.region_bytes()
        self.assertEqual(len(rb), 36864)
        self.assertEqual(rb, wt_bytes(self.data))

    def test_sizes_header_holds_no_array(self):
        self.assertNotIn("WT[", self.sizes)
        for name in ("WT_NTABLE", "WT_FRAME", "WT_CAP", "WT_LEN", "WT_OFF", "WT_UNGAIN"):
            self.assertIn(name, self.sizes)

    def test_data_header_is_static_and_includes_sizes(self):
        self.assertIn('#include "wavetables.h"', self.data)
        self.assertIn("static const int8_t WT[", self.data)


if __name__ == "__main__":
    unittest.main()
