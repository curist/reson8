#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A new project's bands (tools/bands.py, tools/gen_bands.py): the committed recipe resolves, and a typo in a recipe
fails the build naming what is wrong, never a unit that opens a project on the wrong sound.

  python3 tests/host/gen_bands_test.py
"""
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools"
sys.path.insert(0, str(TOOLS))
import gen_bands  # noqa: E402

GOOD = ["grand", "bass", "nylon", "flute", "pm pad", "mallet", "organ"]


def recipe(*bands):
    """a recipe file of B(...) lines, each band a (name, kit, tracks, mix) tuple"""
    f = tempfile.NamedTemporaryFile("w", suffix=".py", delete=False)
    for name, kit, tracks, mix in bands:
        f.write(f"B({name!r}, kit={kit!r}, tracks={tracks!r}, mix={mix!r})\n")
    f.close()
    return Path(f.name)


def fails(test, path, *words):
    with test.assertRaises(ValueError) as e:
        gen_bands.build(path)
    for w in words:
        test.assertIn(w, str(e.exception))


class GenBands(unittest.TestCase):
    def test_committed_recipe_resolves(self):
        bands = gen_bands.build(gen_bands.RECIPE)
        presets = gen_bands.presets()
        self.assertGreaterEqual(len(bands), 2)
        for b in bands:
            self.assertEqual(len(b["pre"]), 7)
            self.assertNotIn(b["pre"][0], b["pre"][1:], b["name"])
        # the first, which an FM-1 with nothing saved opens: no part twice over (it was seven pianos)
        roles = [presets[k]["role"] for k in bands[0]["pre"]]
        self.assertEqual(len(set(roles)), 7, roles)

    def test_unknown_preset_fails(self):
        fails(self, recipe(("a", "Loom", ["grnad"] + GOOD[1:], None), ("b", "Loom", GOOD, None)), "grnad")

    def test_unknown_kit_fails(self):
        fails(self, recipe(("a", "Lino", GOOD, None), ("b", "Loom", GOOD, None)), "Lino")

    def test_any_engine_leads(self):
        b = gen_bands.build(recipe(("a", "Loom", ["sun"] + GOOD[1:], None), ("b", "Loom", GOOD, None)))
        self.assertEqual(gen_bands.presets()[b[0]["pre"][0]]["name"], "sun")

    def test_kept_bands_come_after_the_drawn(self):
        # (project.c opens band 0 when nothing is saved, and draws from the first NPROJ_BANDS)
        f = recipe(("a", "Loom", GOOD, None), ("b", "Loom", GOOD, None))
        f.write_text(f"B('old', kit='Loom', tracks={GOOD!r}, drawn=False)\n" + f.read_text())
        bands = gen_bands.build(f)
        self.assertEqual([b["name"] for b in bands], ["a", "b", "old"])
        text = gen_bands.header(bands)
        self.assertIn("#define NPROJ_BANDS 2\n", text)
        self.assertIn("#define NPROJ_BANDS_ALL 3\n", text)
        self.assertLess(text.index('{"b", '), text.rindex("#ifdef PLAT_HOST"))
        self.assertLess(text.rindex("#ifdef PLAT_HOST"), text.index('{"old", '))

    def test_kept_bands_alone_fail(self):
        f = recipe(("a", "Loom", GOOD, None))
        f.write_text(f.read_text() + f"B('old', kit='Loom', tracks={GOOD!r}, drawn=False)\n")
        fails(self, f, "two")

    def test_wrong_track_count_fails(self):
        fails(self, recipe(("a", "Loom", GOOD[:6], None), ("b", "Loom", GOOD, None)), "a")
        fails(self, recipe(("a", "Loom", GOOD + ["bell"], None), ("b", "Loom", GOOD, None)), "a")

    def test_bad_mix_fails(self):
        for mix, word in (({"T9": dict(level=10)}, "T9"), ({"T3": dict(volume=10)}, "volume"),
                          ({"T3": dict(level=128)}, "128")):
            fails(self, recipe(("a", "Loom", GOOD, mix), ("b", "Loom", GOOD, None)), word)

    def test_kit_send_fails(self):
        # (a kit track has no track sends: its keys have their own; a T1 send would build and do nothing)
        fails(self, recipe(("a", "Loom", GOOD, {"T1": dict(send1=40)}), ("b", "Loom", GOOD, None)), "T1", "send1")

    def test_one_set_fails(self):
        fails(self, recipe(("a", "Loom", GOOD, None)), "two")

    def test_duplicate_name_fails(self):
        fails(self, recipe(("a", "Loom", GOOD, None), ("a", "Loom", GOOD, None)), "a")

    def test_mix_edges_kept(self):
        b = gen_bands.build(recipe(("a", "Loom", GOOD, {"T3": dict(level=0, pan=127)}), ("b", "Loom", GOOD, None)))
        self.assertEqual(b[0]["level"], [0xFF, 0xFF, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF])
        self.assertEqual(b[0]["pan"], [0xFF, 0xFF, 127, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF])
        self.assertEqual(b[0]["send1"], [0xFF] * 8)
        self.assertIn("{0xFF, 0xFF, 0, 0xFF", gen_bands.header(b))

    def test_kit_index_is_the_select_lists(self):
        b = gen_bands.build(recipe(("a", "Loom", GOOD, None), ("b", "Nylon", GOOD, None)))
        self.assertEqual([x["kit"] for x in b], [0, 1])          # Loom first, then gen_kits.py's order

    def test_header_shape(self):
        text = gen_bands.header(gen_bands.build(gen_bands.RECIPE))
        self.assertIn("#define NPROJ_BANDS 6\n", text)
        self.assertEqual(text.count('{"parlour", '), 1)

    def test_cli_writes_the_header(self):
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "bands.h"
            subprocess.run([sys.executable, str(TOOLS / "gen_bands.py"), str(out)], check=True)
            self.assertIn("PROJ_BANDS[NPROJ_BANDS_ALL]", out.read_text())


if __name__ == "__main__":
    unittest.main()
