# SPDX-License-Identifier: MPL-2.0
"""analyze.py levels() (tools/demos/analyze.py; songkit's --check hears the mix through it): on stems made here, a
part 20 dB under the mix reads 20 dB under it while it sounds, a quiet fader does not change when a part sounds, a
sound that dies away under its held notes reads as sounding through little of them, and a gap in the mix is found
where it is and not in the song's last tails. Needs numpy and scipy (run through uv)."""
import json
import sys
import tempfile
import unittest
from pathlib import Path

import numpy as np
import scipy.io.wavfile as wf

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "demos"))
import analyze  # noqa: E402

SR = 44100


def tone(sec, db, f=220.0):
    """a sine at db dBFS (as a mixdown has it: the host writes 6 dB under), both channels"""
    t = np.arange(int(sec * SR)) / SR
    x = 10 ** ((db - analyze.HEADROOM_DB) / 20) * np.sin(2 * np.pi * f * t)
    return np.stack([x, x], axis=1)


def write(path, x):
    wf.write(path, SR, np.round(np.clip(x, -1, 1) * 32767).astype(np.int16))


class Levels(unittest.TestCase):
    def heard(self):
        n = 4 * SR
        steady = tone(4, -12)                         # T1: steady, but silent 1.0..1.4 s (as every other stem)
        under = tone(4, -32, 330)                     # T2: 20 dB under T1
        hit = np.zeros((n, 2))                        # T3: struck at 2 s and 3 s, gone 60 dB down within 0.3 s
        for at in (2, 3):
            k = np.arange(SR)
            hit[at * SR:(at + 1) * SR] = tone(1, -12, 440) * (10 ** (-60 / 20 * k / (0.3 * SR)))[:, None]
        for x in (steady, under):
            x[SR:SR * 14 // 10] = 0
        with tempfile.TemporaryDirectory() as d:
            paths = {}
            for name, x in (("T1", steady), ("T2", under), ("T3", hit), ("mix", steady + under + hit)):
                paths[name] = f"{d}/{name}.wav"
                write(paths[name], x)
            spec = {"mix": paths.pop("mix"), "stems": paths, "marks": [0.0, 2.0, 4.0],
                    "plays": [["T1", "T2"], ["T1", "T2", "T3"]],
                    "held": [{}, {"T1": [[2.0, 4.0]], "T3": [[2.0, 4.0]]}]}
            return analyze.levels(json.loads(json.dumps(spec)))

    def test_a_part_under_the_mix(self):
        a, b = self.heard()
        self.assertAlmostEqual(a["tracks"]["T1"]["under"], 0.0, delta=0.2)
        self.assertAlmostEqual(a["tracks"]["T2"]["under"], 20.0, delta=0.3)
        self.assertAlmostEqual(b["tracks"]["T2"]["under"], 20.0, delta=0.5)
        self.assertNotIn("T3", a["tracks"])           # (it does not play there)

    def test_a_sound_that_dies_away_under_its_held_notes(self):
        _, b = self.heard()
        self.assertEqual(b["tracks"]["T1"]["held"], 1.0)
        self.assertLess(b["tracks"]["T3"]["held"], 0.25)   # (30 dB of 60 within 0.3 s: some 0.15 s of each second)
        self.assertNotIn("held", b["tracks"]["T2"])

    def test_the_gaps(self):
        a, b = self.heard()
        self.assertEqual(a["gaps"], [[1.0, 0.4]])
        self.assertEqual(b["gaps"], [])               # (T3's tails between and after its hits: the song's end)


if __name__ == "__main__":
    unittest.main()
