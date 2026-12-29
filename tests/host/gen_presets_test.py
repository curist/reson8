#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The factory presets' roles and order (tools/presets/lib.py P, tools/gen_presets.py). Roles: a second one is written
beside the main one, and one that is the main one again, or no role at all, is refused naming the preset. Order: every
engine's first preset is the one new projects start on, each group is together, and the sort adds, drops and changes none.
Packing (pack, unpack; tests/host/presets_test.c has the app's reader): any run of presets reads back.

  python3 tests/host/gen_presets_test.py
"""
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import gen_presets  # noqa: E402
import lib  # noqa: E402  (tools/presets, on the path by gen_presets)

KNOBS = dict(width=30, detune=64, voices=3, spread=70)


class Roles(unittest.TestCase):
    def setUp(self):
        self.had = len(lib.PRESETS)

    def tearDown(self):
        del lib.PRESETS[self.had:]

    def made(self, **kw):
        lib.P("made up", "strings", "pulse", KNOBS, **kw)
        return gen_presets.c_of(lib.PRESETS[-1])

    def refused(self, second):
        with self.assertRaises(AssertionError) as e:
            self.made(second=second)
        self.assertIn("made up", str(e.exception))
        self.assertIn(second, str(e.exception))
        self.assertEqual(len(lib.PRESETS), self.had)

    def test_none(self):
        self.assertTrue(self.made().endswith("}, RL_STRINGS},"))

    def test_second(self):
        self.assertTrue(self.made(second="lead").endswith("}, RL_STRINGS | RL_2ND(RL_LEAD)},"))

    def test_first_role_in_the_list(self):              # (bass, role 0: told from none)
        self.assertTrue(self.made(second="bass").endswith("}, RL_STRINGS | RL_2ND(RL_BASS)},"))

    def test_the_main_one_again(self):
        self.refused("strings")

    def test_unknown(self):
        self.refused("bowed")

    def test_roles_are_the_firmwares(self):
        h = (ROOT / "app/dsp/synth.h").read_text()
        names = re.search(r"enum \{ (RL_BASS.*?), NRL \};", h, re.S).group(1)
        self.assertEqual([n.strip()[3:].lower() for n in names.split(",")], lib.ROLES)


FIRST = {"felt": "grand", "pm": "e-piano", "pulse": "reed", "lofi": "pulse ld", "frames": "frames", "h1": "moon",
         "vox": "aah pad"}
HYBRID = ["grand", "ep200", "nylon", "steel", "bass", "harp", "violin", "cello", "flute", "trumpet"]


def group(p):
    return (p["engine"], p["x"][0] if p["engine"] == "h1" else None if p["engine"] == "felt" else p["role"])


class Order(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        assert not lib.PRESETS
        cls.ps = gen_presets.load()
        cls.had = list(lib.PRESETS)                     # (as the recipes were read)

    def tearDown(self):
        lib.PRESETS[:] = self.had

    def test_each_engines_first(self):
        first = {}
        for p in self.ps:
            first.setdefault(p["engine"], p["name"])
        self.assertEqual(first, FIRST)
        self.assertEqual(list(first), [e for e in lib.ENGINES if e in FIRST])

    def test_groups_are_together(self):
        runs = [g for i, g in enumerate(map(group, self.ps)) if i == 0 or g != group(self.ps[i - 1])]
        self.assertEqual(len(runs), len(set(runs)))
        self.assertEqual([g[1] for g in runs if g[0] == "h1"], list(range(10)))
        for e in ("pm", "pulse", "lofi", "frames", "vox"):   # (the first one's role, then the one order)
            at = [gen_presets.ROLE_ORDER.index(g[1]) for g in runs if g[0] == e][1:]
            self.assertEqual(at, sorted(at), e)

    def test_the_hybrids_families(self):
        self.assertEqual([p["name"] for p in self.ps if p["engine"] == "felt"], HYBRID)

    def test_same_rows_as_read(self):
        self.assertEqual(sorted(map(gen_presets.c_of, self.ps)), sorted(map(gen_presets.c_of, self.had)))

    def test_within_a_group_as_read(self):
        for g in set(map(group, self.ps)):
            self.assertEqual([p["name"] for p in self.ps if group(p) == g], [p["name"] for p in self.had if group(p) == g])

    def test_every_role_has_a_place(self):
        self.assertEqual(sorted(gen_presets.ROLE_ORDER), sorted(lib.ROLES))

    def test_a_new_one_joins_its_group(self):
        lib.P("made up", "bell", "pm", dict(zip(lib.KNOBS["pm"], (64, 2, 0, 64))))
        names = [p["name"] for p in gen_presets.ordered(lib.PRESETS) if p["engine"] == "pm" and p["role"] == "bell"]
        self.assertEqual(names[-1], "made up")
        self.assertGreater(len(names), 1)


class Pack(unittest.TestCase):
    """rows of made-up presets: the engines out of order and coming back, h1's instruments apart, gaps in the indices"""

    @staticmethod
    def row(k, engine, inst, name, last, roles=3):
        par = bytearray(gen_presets.PAR_LEN)
        par[0], par[7], par[-1] = engine, 255, last
        return k, inst, name.encode().ljust(12, b"\0") + bytes(par) + bytes([roles])

    def test_reads_back(self):
        row = self.row
        rows = [row(0, 2, 0, "a", 0), row(1, 2, 0, "eleven char", 9), row(5, 2, 0, "b", 9), row(6, 8, 0, "c", 1, 0x51),
                row(7, 8, 3, "d", 1), row(300, 2, 0, "", 4)]
        data = gen_presets.pack(rows)
        self.assertEqual(int.from_bytes(data[:2], "little"), 5)
        for k, inst, raw in rows:
            self.assertEqual(gen_presets.unpack(data, k), (inst, raw))
        for k in (2, 4, 8, 299, 301):
            self.assertIsNone(gen_presets.unpack(data, k))

    def test_a_preset_that_does_not_read_back_stops_the_build(self):
        rows = [self.row(0, 2, 0, "a", 0), self.row(1, 3, 0, "b", 9)]
        real = gen_presets.unpack
        gen_presets.unpack = lambda data, k: real(data, k ^ 1)
        try:
            with self.assertRaises(SystemExit):
                gen_presets.pack(rows)
        finally:
            gen_presets.unpack = real


if __name__ == "__main__":
    unittest.main()
