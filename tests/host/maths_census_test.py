# SPDX-License-Identifier: MPL-2.0
"""tools/maths_census.py on made-up records (no build): a song's mean counts the blocks with no call; the heavy blocks
are the top 1 % by maths calls; a site is symbolized at its return address less one; two statics of one name stay two
rows; a site's rate is proposed from its steadiest marker; a maths call made inside another maths function is not
ranked (its cost is in its caller's bench row); points are calls x (row - copy) / 1,393.2."""
import importlib.util
from pathlib import Path
import struct
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("maths_census", ROOT / "tools" / "maths_census.py")
mc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mc)

EXP2, POW, OPK_FX, OPK_H1, VR, HIT = 0x1000, 0x2000, 0x3000, 0x4000, 0x5000, 0x6000
KINDS = {EXP2: ("fm_exp2f", "m"), POW: ("fm_powf", "m"), OPK_FX: ("onepole_k", "m"), OPK_H1: ("onepole_k", "m"),
         VR: ("voice_render", "V"), HIT: ("drumline_hit", "H")}


def sym_stub(asked=None):
    """addresses to (function, file:line): a site at 0x9xxx is in synth_x at synth.c:<low bits>, 0x8xxx inside fm_powf,
    a function's own address in its file"""
    files = {EXP2: "fastmath.h", POW: "fastmath.h", OPK_FX: "fx.c", OPK_H1: "h1_dsp.h", VR: "synth.c", HIT: "drumline.c"}

    def sym(addrs):
        if asked is not None:
            asked.extend(addrs)
        r = {}
        for a in addrs:
            if a in files:
                r[a] = (KINDS[a][0], files[a] + ":1")
            elif a >> 12 == 0x8:
                r[a] = ("fm_powf", "fastmath.h:120")
            else:
                r[a] = ("synth_x", "synth.c:%d" % (a & 0xFFF))
        return r
    return sym


def recs(rows):
    return [(b, fn, site, ord(ctx), n) for b, fn, site, ctx, n in rows]


class Census(unittest.TestCase):
    def test_parse_records(self):
        data = b"MCS1" + struct.pack("<I", 2) + struct.pack("<IQQBI", 1, EXP2, 0x9010, ord("V"), 7)
        self.assertEqual(mc.parse_records(data), (2, [(1, EXP2, 0x9010, ord("V"), 7)]))

    def test_mean_counts_empty_blocks(self):
        s, _ = mc.aggregate(4, recs([(0, EXP2, 0x9011, "-", 8)]), KINDS, sym_stub())
        row = next(r for r in s if r["fn"] == "fm_exp2f")
        self.assertEqual((row["mean"], row["max"]), (2.0, 8))

    def test_heavy_blocks(self):
        rows = [(b, EXP2, 0x9011, "-", 1) for b in range(200)]
        rows += [(7, POW, 0x9022, "-", 50), (23, POW, 0x9022, "-", 40)]      # the two heaviest blocks
        rows += [(7, EXP2, 0x9033, "-", 6), (23, EXP2, 0x9033, "-", 2), (99, EXP2, 0x9033, "-", 9)]
        s, _ = mc.aggregate(200, recs(rows), KINDS, sym_stub())
        row = next(r for r in s if r["site"] == "synth.c:%d" % 0x32)
        self.assertEqual(row["heavy"], 4.0)          # (6 + 2) / 2: block 99 is not among the top 1 %

    def test_site_line_uses_return_address_minus_one(self):
        asked = []
        mc.aggregate(1, recs([(0, EXP2, 0x9011, "-", 1)]), KINDS, sym_stub(asked))
        self.assertIn(0x9010, asked)
        self.assertNotIn(0x9011, asked)

    def test_statics_kept_apart(self):
        s, _ = mc.aggregate(1, recs([(0, OPK_FX, 0x9011, "-", 1), (0, OPK_H1, 0x9011, "-", 1)]), KINDS, sym_stub())
        self.assertEqual(sorted(r["fn_file"] for r in s if r["fn"] == "onepole_k"), ["fx.c", "h1_dsp.h"])

    def test_unrolled_sites_merge_by_line(self):
        s, _ = mc.aggregate(1, recs([(0, EXP2, 0x9011, "-", 1), (0, EXP2, 0x9011 + 0x10000, "-", 2)]), KINDS,
                         lambda addrs: {a: ("synth_x", "synth.c:16") for a in addrs} | {EXP2: ("fm_exp2f", "fastmath.h:1")})
        self.assertEqual([r["calls"] for r in s if r["fn"] == "fm_exp2f"], [3])

    def test_nested_maths_calls_not_ranked(self):
        s, _ = mc.aggregate(1, recs([(0, POW, 0x9011, "-", 3), (0, EXP2, 0x8011, "-", 3)]), KINDS, sym_stub())
        nested = next(r for r in s if r["fn"] == "fm_exp2f")
        self.assertTrue(nested["nested"])
        self.assertFalse(next(r for r in s if r["fn"] == "fm_powf")["nested"])

    def test_rate_proposal(self):
        v = {b: 1 + b % 3 for b in range(30)}                  # voice renders a block, varying
        h = {b: b % 4 for b in range(30)}                      # hits a block
        markers = {"V": v, "H": h, "B": {b: 1 for b in range(30)}}
        self.assertEqual(mc.propose_rate({b: 256 * n for b, n in v.items()}, markers), "sample")
        self.assertEqual(mc.propose_rate({b: 4 * n for b, n in v.items()}, markers), "chunk")
        self.assertEqual(mc.propose_rate({b: 3 * n for b, n in h.items() if n}, markers), "event")

    def test_parse_rejects_partial_record(self):
        data = b"MCS1" + struct.pack("<I", 2) + struct.pack("<IQQBI", 1, EXP2, 0x9010, ord("V"), 7)
        with self.assertRaises(SystemExit):
            mc.parse_records(data[:-3])

    def test_parse_rejects_no_blocks(self):
        with self.assertRaises(SystemExit):                   # the run's atexit never wrote the count
            mc.parse_records(b"MCS1" + struct.pack("<I", 0))

    def test_rate_one_call_a_sample_by_block_max(self):
        k = {b: 1 for b in range(30)}                          # the kit renders once a block, silent half the time
        series = {b: 256 for b in range(0, 30, 2)}             # 256 calls in a block: one a sample
        self.assertEqual(mc.propose_rate(series, {"K": k, "B": {b: 1 for b in range(30)}}), "sample")

    def test_rate_kit_marker_is_a_candidate(self):
        k = {b: 1 + b % 3 for b in range(30)}
        self.assertEqual(mc.propose_rate({b: 4 * n for b, n in k.items()}, {"K": k, "B": {b: 1 for b in range(30)}}),
                         "chunk")

    def test_rates_that_disagree_show_both(self):
        self.assertEqual(mc.merge_rate("sample", "sample"), "sample")
        self.assertEqual(mc.merge_rate("block", "sample"), "block / sample")
        self.assertEqual(mc.merge_rate(None, "chunk"), "chunk")

    def test_subsystem_by_file(self):
        self.assertEqual(mc.subsystem("frames.h:277"), "frames.h")
        self.assertEqual(mc.subsystem("koi.c:227"), "h1")
        self.assertEqual(mc.subsystem("drumline.c:1120"), "drumline.c")

    def test_points(self):
        bench = {"rows": [{"name": "copy", "ticks": 1.08}, {"name": "m exp2", "ticks": 4.40}]}
        mean, heavy = mc.points({"fn": "fm_exp2f", "mean": 420.0, "heavy": 840.0}, bench)
        tick = 24e6 / 44100 * 256 / 100                       # 1 % of a block: 1,393.2 ticks
        self.assertAlmostEqual(mean, 420 * 3.32 / tick, places=6)
        self.assertAlmostEqual(heavy, 840 * 3.32 / tick, places=6)
        self.assertAlmostEqual(mean, 1.0, places=2)


if __name__ == "__main__":
    unittest.main()
