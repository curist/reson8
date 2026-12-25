#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/capture_compare.py on synthetic captures of a host render: the usbtracks scenario's ten-channel usbwav
(tests/scenarios/usbtracks.xy, usb_both.wav) copied at an offset, as the FM-1's USB input would give it, then with one
sample changed, a slip, a gain, a float container; and its refusals.
  tests/host/capture_compare_test.py DIR      (DIR: the usbtracks scenario's output, build/app/scenarios/usbtracks)"""
import io
import json
import shutil
import struct
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import capture_compare as cc  # noqa: E402

SRC = None
CLEAN = {"guard": 0, "steals": 0, "heals": 0, "trips": 0, "drops": 0}
LOG = "stats: 4.0 s playing, peak synth voices 2 (of 16), peak drum voices 1, guard trips 0, load steals 0; model\n"


class CaptureCompareTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dir = Path(tempfile.mkdtemp(prefix="capcmp", dir=ROOT / "build/app/tests"))
        cls.addClassCleanup(shutil.rmtree, cls.dir, ignore_errors=True)   # (~43 MB of captures a run: none left behind)
        rate, cls.host, off, _ = cc.read_wav(SRC)
        assert rate == 44100 and off == 0 and cls.host.shape[1] == 10, SRC
        assert np.any(cls.host[:, :2]), "the host render is silent"
        cls.ref = SRC

    def cap(self, name, frames, lead=1234, tail=500):
        p = self.dir / name
        cc.write_wav16(p, np.vstack([np.zeros((lead, frames.shape[1]), np.int32), frames,
                                     np.zeros((tail, frames.shape[1]), np.int32)]))
        return p

    def main(self, *args, probe=CLEAN, log=LOG, checked=True):
        pj, lg = self.dir / "probe.json", self.dir / "host.log"
        pj.write_text(json.dumps(probe))
        lg.write_text(log)
        argv = [str(a) for a in (*args, "--host", self.ref, "--host-log", lg, "--probe", pj, "--json",
                                 self.dir / "r.json")]
        if checked:
            argv.append("--operator-checked")
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            rc = cc.main(argv)
        r = json.loads((self.dir / "r.json").read_text()) if rc != 2 else None
        (self.dir / "r.json").unlink(missing_ok=True)
        return rc, r, out.getvalue() + err.getvalue()

    def test_an_offset_copy_is_exact(self):
        rc, r, text = self.main(self.cap("exact.wav", self.host))
        self.assertEqual(rc, 0, text)
        self.assertTrue(r["exact"])
        self.assertEqual(r["offset"], 1234)
        self.assertEqual(r["channels"], 10)
        self.assertEqual((r["master"]["differ"], r["tracks"]["differ"], r["slips"]), (0, 0, []))
        self.assertIn("SAMPLE-EXACT", text)

    def test_one_changed_sample_is_found(self):
        h0 = cc.first_sound(self.host)
        at = h0 + (len(self.host) - h0) // 2
        bad = self.host.copy()
        bad[at, 1] += 1 if bad[at, 1] < 32767 else -1
        rc, r, text = self.main(self.cap("one.wav", bad))
        self.assertEqual(rc, 1, text)
        self.assertEqual((r["master"]["differ"], r["master"]["first"], r["master"]["largest"]), (1, at, 1))
        self.assertEqual(r["master"]["histogram"]["1"], 1)
        self.assertEqual(r["per_channel"][1]["differ"], 1)
        self.assertEqual(r["tracks"]["differ"], 0)
        self.assertIn("NOT EXACT", text)

    def test_a_track_channel_alone(self):
        bad = self.host.copy()
        h0 = cc.first_sound(self.host)
        bad[h0 + 100, 4] += 300 if bad[h0 + 100, 4] < 0 else -300
        rc, r, _ = self.main(self.cap("trk.wav", bad))
        self.assertEqual((rc, r["master"]["differ"], r["tracks"]["differ"]), (1, 0, 1))
        self.assertEqual((r["per_channel"][4]["largest"], r["tracks"]["histogram"]["257-65536"]), (300, 1))

    def test_repeated_frames_are_a_slip(self):
        h0 = cc.first_sound(self.host)
        at = h0 + 3000
        slipped = np.vstack([self.host[:at], np.repeat(self.host[at - 1:at], 32, axis=0), self.host[at:]])
        rc, r, text = self.main(self.cap("slip.wav", slipped))
        self.assertEqual(rc, 1, text)
        self.assertEqual(r["slips"], [[at, 32]])
        self.assertEqual(r["short_by"], 0)
        self.assertIn("32 frames repeated", text)

    def test_a_dropped_half_is_a_slip(self):
        h0 = cc.first_sound(self.host)
        at = h0 + 5000
        rc, r, text = self.main(self.cap("drop.wav", np.vstack([self.host[:at], self.host[at + 256:]]), tail=2000))
        self.assertEqual(r["slips"], [[at, -256]], text)

    def test_a_float_container_is_exact_and_a_gain_is_off_grid(self):
        lead = np.zeros((700, 10))
        for name, gain in (("f32.wav", 1.0), ("gain.wav", 0.9)):
            x = np.vstack([lead, self.host * gain]).astype("<f4") / 32768.0
            p = self.dir / name
            with open(p, "wb") as f:
                f.write(b"RIFF" + struct.pack("<I", 36 + x.nbytes) + b"WAVEfmt ")
                f.write(struct.pack("<IHHIIHH", 16, 3, 10, 44100, 44100 * 40, 40, 32))
                f.write(b"data" + struct.pack("<I", x.nbytes) + x.tobytes())
            rc, r, text = self.main(p)
            if gain == 1.0:
                self.assertEqual((rc, r["off_grid"], r["offset"]), (0, 0, 700), text)
            else:
                self.assertEqual(rc, 1)
                self.assertGreater(r["off_grid"], 0)
                self.assertIn("OFF GRID", text)

    def test_a_24_bit_container_is_exact(self):
        x = np.vstack([np.zeros((300, 10), np.int64), self.host.astype(np.int64)]) * 256
        b = (x.reshape(-1) & 0xFFFFFF).astype("<u4").view(np.uint8).reshape(-1, 4)[:, :3].tobytes()
        p = self.dir / "s24.wav"
        with open(p, "wb") as f:
            f.write(b"RIFF" + struct.pack("<I", 36 + len(b)) + b"WAVEfmt ")
            f.write(struct.pack("<IHHIIHH", 16, 1, 10, 44100, 44100 * 30, 30, 24))
            f.write(b"data" + struct.pack("<I", len(b)) + b)
        rc, r, text = self.main(p)
        self.assertEqual((rc, r["off_grid"], r["offset"]), (0, 0, 300), text)

    def test_the_master_alone(self):
        rc, r, _ = self.main(self.cap("two.wav", self.host[:, :2]))
        self.assertEqual((rc, r["channels"], "tracks" in r), (0, 2, False))

    def test_a_short_capture_is_not_exact(self):
        rc, r, text = self.main(self.cap("short.wav", self.host[:-1000], tail=0))
        self.assertEqual((rc, r["short_by"]), (1, 1000), text)

    def test_refusals(self):
        p = self.cap("ref.wav", self.host)
        for kw, says in (({"probe": dict(CLEAN, guard=2)}, "guard tripped 2"),
                         ({"probe": dict(CLEAN, steals=1)}, "stole 1"),
                         ({"probe": dict(CLEAN, steals=None)}, "no load steals"),
                         ({"log": LOG.replace("load steals 0", "load steals 3")}, "host's load check stole 3"),
                         ({"log": LOG.replace("guard trips 0", "guard trips 1")}, "host's guard tripped 1"),
                         ({"log": "nothing\n"}, "no stats line"),
                         ({"checked": False}, "--operator-checked")):
            rc, _, text = self.main(p, **kw)
            self.assertEqual(rc, 2, kw)
            self.assertIn(says, text, kw)

    def test_the_host_script(self):
        s = cc.host_script("wait 300\nbpm 120\nstats reset\nwav loom_demo_x.wav   # rec\ntap PLAY\nbars 4\nwavstop\nstats\n",
                           "ref.wav")
        lines = s.splitlines()
        self.assertTrue(lines[0].startswith("master 4096"))
        self.assertIn("usbwav ref.wav", lines)
        self.assertEqual(lines[lines.index("usbwav ref.wav") - 1], "stats reset")
        self.assertEqual(lines[lines.index("usbwavstop") + 1], "stats")
        self.assertNotIn("wav loom_demo_x.wav", s)
        for bad, says in (("wav a.wav\nmidi 90 40 64\nwavstop\n", "MIDI"), ("master 2000\nwav a\nwavstop\n", "MASTER"),
                          ("bars 4\n", "0 wav"), ("wav a\nwavstop\nwav b\nwavstop\n", "2 wav")):
            with self.assertRaises(cc.Refused) as e:
                cc.host_script(bad, "r.wav")
            self.assertIn(says, str(e.exception))
        self.assertEqual(cc.host_counts(LOG + LOG.replace("trips 0", "trips 5")), (5, 0))


if __name__ == "__main__":
    SRC = str(Path(sys.argv.pop(1)) / "usb_both.wav")
    unittest.main()
