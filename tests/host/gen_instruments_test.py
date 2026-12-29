# SPDX-License-Identifier: MPL-2.0
"""The instruments' generator (tools/gen_instruments.py) with --split: run A holds the HBS1 header, the directory and
the sets that fit; run B holds the wavetables' bytes and any set A no longer holds (spec §3), with every run B sector's
0xF06/0xF07 pair safe from reading as an update request under a complete or partial NOR program (spec §4)."""
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest import mock
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import gen_instruments  # noqa: E402
import instruments  # noqa: E402
import gen_wavetables  # noqa: E402

HEAD, ENT, BLK = 16, 24, 128
SPLIT_DIR = ROOT / "build" / "flash-map-n8" / "split"


def pad4(n):
    return (n + 3) & ~3


def sector_count(payload):
    return (32 + len(payload) + 4095) // 4096


class SplitFixture(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        SPLIT_DIR.mkdir(parents=True, exist_ok=True)
        cls.a_path = SPLIT_DIR / "run_a.bin"
        cls.b_path = SPLIT_DIR / "run_b.bin"
        for p in (cls.a_path, cls.b_path):
            p.unlink(missing_ok=True)
        res = subprocess.run(
            [sys.executable, str(ROOT / "tools" / "gen_instruments.py"), str(cls.a_path), "--split", str(cls.b_path)],
            cwd=ROOT, capture_output=True, text=True)
        if res.returncode != 0:
            raise AssertionError(f"gen_instruments.py --split failed ({res.returncode}):\n{res.stdout}\n{res.stderr}")
        cls.gen_out = res.stdout
        cls.a = cls.a_path.read_bytes()
        cls.b = cls.b_path.read_bytes()
        cls.logical = cls.a + cls.b
        if len(cls.a) < HEAD or cls.a[:4] != b"HBS1":
            raise AssertionError("run A has no HBS1 header")
        cls.magic, cls.ver, cls.count, cls.dirlen, _ = struct.unpack_from("<4sHHII", cls.a, 0)
        cls.entries = [struct.unpack_from("<HBBIIIII", cls.a, HEAD + i * ENT) for i in range(cls.count)]
        if cls.count != len(instruments.SETS) + 1:       # (a split with no sets would pass every test below)
            raise AssertionError(f"run A's directory has {cls.count} entries, the region has "
                                 f"{len(instruments.SETS)} sets and the tables")

    def region_of(self, off, n):
        if off <= len(self.a) and n <= len(self.a) - off:
            return "A"
        cut = len(self.a)
        if off >= cut and off - cut <= len(self.b) and n <= len(self.b) - (off - cut):
            return "B"
        return None

    def test_measured_split_printed(self):
        print(f"split: A {len(self.a)} B payload / {len(self.a) + 32} B wrapped / "
              f"{sector_count(self.a)} of {gen_instruments.RES_SECTORS_A} sectors; "
              f"B {len(self.b)} B payload / {len(self.b) + 32} B wrapped / "
              f"{sector_count(self.b)} of {gen_instruments.RES_SECTORS_B} sectors")
        self.assertIn("split: run A", self.gen_out)
        self.assertIn("split: run B", self.gen_out)

    def test_run_a_ends_on_set_boundary(self):
        self.assertEqual(self.dirlen, HEAD + ENT * self.count)
        self.assertLessEqual(self.dirlen, len(self.a))
        a_blocks = []
        for (ident, family, _flags, rec_off, rec_len, adp_off, n, ck_off) in self.entries:
            if family == gen_instruments.FAM_WT:     # the tables' entry: its bytes are always in B
                continue
            nck = (n + BLK - 1) // BLK
            rec_region = self.region_of(rec_off, rec_len)
            self.assertIsNotNone(rec_region, f"record {ident} crosses the cut")
            self.assertEqual(self.region_of(ck_off, 4 * nck), rec_region, f"checkpoints {ident} cross the cut")
            self.assertEqual(self.region_of(adp_off, (n + 1) // 2), rec_region, f"IMA stream {ident} crosses the cut")
            self.assertEqual(ck_off, rec_off + pad4(rec_len), f"set {ident}'s checkpoints follow its record")
            self.assertEqual(adp_off, ck_off + 4 * nck, f"set {ident}'s IMA stream follows its checkpoints")
            block_end = adp_off + pad4((n + 1) // 2)
            self.assertEqual(block_end - rec_off, pad4(rec_len) + 4 * nck + pad4((n + 1) // 2))
            if rec_region == "A":
                a_blocks.append((rec_off, block_end))
        a_blocks.sort()
        pos = self.dirlen
        for start, end in a_blocks:
            self.assertEqual(start, pos, "run A's set blocks are contiguous after the directory")
            pos = end
        self.assertEqual(pos, len(self.a), "run A ends on a set boundary, not inside a set")

    def test_every_set_span_is_whole_in_one_file(self):
        for (ident, family, _flags, rec_off, rec_len, adp_off, n, ck_off) in self.entries:
            if family == gen_instruments.FAM_WT:
                continue
            nck = (n + BLK - 1) // BLK
            rec = self.logical[rec_off:rec_off + rec_len] if self.region_of(rec_off, rec_len) else b""
            self.assertTrue(rec.startswith(b"HYB1"), f"set {ident}'s record is not HYB1")
            self.assertEqual(struct.unpack_from("<I", rec, 24)[0], rec_len,
                             f"set {ident}'s record length disagrees with its entry")
            self.assertIsNotNone(self.region_of(ck_off, 4 * nck))
            self.assertIsNotNone(self.region_of(adp_off, (n + 1) // 2))

    def test_wavetables_bytes_are_in_b_entry_in_a(self):
        wt = [e for e in self.entries if e[1] == gen_instruments.FAM_WT]
        self.assertEqual(len(wt), 1)
        ident, family, _flags, wt_off, wt_len, adp_off, n, ck_off = wt[0]
        self.assertEqual((ident, adp_off, n, ck_off), (0, 0, 0, 0))
        self.assertEqual(wt_len, gen_instruments.WT_BYTES)
        self.assertEqual(self.region_of(wt_off, wt_len), "B", "the tables' bytes are always in B")
        self.assertEqual(self.logical[wt_off:wt_off + wt_len], gen_wavetables.region_bytes())
        # the entry itself is one of the directory's, wholly in A
        self.assertLessEqual(HEAD + ENT * self.count, len(self.a))

    def test_capacities_and_sector_budget(self):
        self.assertEqual(gen_instruments.MAX_PAYLOAD_A, 19 * 4096 - 32)
        self.assertEqual(gen_instruments.MAX_PAYLOAD_B, 18 * 4096 - 32)
        self.assertEqual(gen_instruments.MAX_PAYLOAD_A + gen_instruments.MAX_PAYLOAD_B, 37 * 4096 - 64)
        self.assertLessEqual(len(self.a), gen_instruments.MAX_PAYLOAD_A)
        self.assertLessEqual(len(self.b), gen_instruments.MAX_PAYLOAD_B)
        self.assertLessEqual(sector_count(self.a), gen_instruments.RES_SECTORS_A)
        self.assertLessEqual(sector_count(self.b), gen_instruments.RES_SECTORS_B)

    def test_b_tail_bit_rule_and_forbidden_values(self):
        f6_forbidden = [v for v in range(256) if (v & ~0x41) == 0]
        f7_forbidden = [v for v in range(256) if (v & ~0x54) == 0]
        self.assertEqual(len(f6_forbidden), 4)
        self.assertEqual(len(f7_forbidden), 8)
        n = len(self.b)
        for k in range((32 + n + 4095) // 4096):
            p = k * 4096 + 0xF06 - 32
            f6 = self.b[p] if p < n else 0xFF
            f7 = self.b[p + 1] if p + 1 < n else 0xFF
            self.assertFalse(f6 in f6_forbidden and f7 in f7_forbidden,
                             f"run B sector {k} has {f6:#04x}/{f7:#04x} at 0xF06/0xF07")
            self.assertTrue(gen_instruments.tail_pair_ok(f6, f7))

    def test_second_file_written_only_with_split(self):
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "instr_res.bin"
            res = subprocess.run(
                [sys.executable, str(ROOT / "tools" / "gen_instruments.py"), str(out)],
                cwd=ROOT, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, res.stderr)
            self.assertEqual(sorted(p.name for p in Path(d).glob("*.bin")), ["instr_res.bin"])

    def test_padding_inserts_four_bytes_at_b_start(self):
        body = bytearray([0x5A]) * (2 * 4096)
        p0 = 0xF06 - 32
        body[p0] = 0x00
        body[p0 + 1] = 0x04               # forbidden subsets of "A"/"T"
        self.assertIsNotNone(gen_instruments.first_bad_b_sector(bytes(body)))
        payload, passes = gen_instruments.pad_run_b(bytes(body))
        self.assertEqual(passes, 1)
        self.assertEqual(payload, b"\0\0\0\0" + bytes(body))
        self.assertIsNone(gen_instruments.first_bad_b_sector(payload))

    def test_padding_clears_a_long_zero_span(self):
        # The synthetic body models the 146-preset bank's long zero span across sector 12's tail (110 passes).
        body = bytearray([0x5A]) * (13 * 4096)
        tail = 12 * 4096 + 0xF06 - 32
        body[tail - 436:tail + 4] = bytes(440)
        payload, passes = gen_instruments.pad_run_b(bytes(body))
        self.assertEqual(passes, 110)
        self.assertEqual(payload, bytes(440) + body)
        self.assertIsNone(gen_instruments.first_bad_b_sector(payload))

    def test_run_b_overflow_is_refused(self):
        full = b"\x5a" * gen_instruments.MAX_PAYLOAD_B
        self.assertEqual(gen_instruments.pad_run_b(full), (full, 0))     # (to the last byte: it fits)
        with self.assertRaises(SystemExit) as cm:
            gen_instruments.pad_run_b(full + b"\x5a" * 4)
        self.assertIn(f"4 B more than its {gen_instruments.MAX_PAYLOAD_B} B", str(cm.exception))
        # the padding counts: a body that fits alone, whose tail rule asks for four bytes it has no room for
        body = bytearray(full)
        body[0xF06 - 32] = body[0xF07 - 32] = 0x00
        with self.assertRaises(SystemExit) as cm:
            gen_instruments.pad_run_b(bytes(body))
        self.assertIn("(4 B of it padding), 4 B more than", str(cm.exception))

    def test_padding_gives_up_at_the_limit(self):
        body = bytes(2 * 4096)              # all 0x00: every sector's tail pair trips
        with self.assertRaises(SystemExit) as cm:
            gen_instruments.pad_run_b(body)
        msg = str(cm.exception)
        self.assertIn("sector", msg)
        self.assertIn(f"after {gen_instruments.MAX_PADDING_PASSES} padding passes", msg)


class SyntheticSpill(unittest.TestCase):
    """split_main on made-up sets: one set stays in A, the next two spill to B (and after the first spill every later set
    goes to B), and run B's tail rule trips in its SECOND sector, so the padding shifts every B offset the directory
    holds. The real region pads nowhere and spills nothing today; this is the path the next set added to it takes."""

    BASE = HEAD + ENT * 4                                # the directory of three sets and the tables

    @staticmethod
    def _make(tag, rec_len, nck, n):
        return (bytes([tag]) * rec_len, bytes([tag + 1]) * (4 * nck), bytes([tag + 2]) * ((n + 1) // 2), n)

    def test_spill_and_padding_keep_every_span_where_the_directory_says(self):
        made = {"s0": self._make(0x10, 130, 2, 200), "s1": self._make(0x20, 134, 3, 301),
                "s2": self._make(0x30, 120, 1, 100)}
        sets = [{"identity": i + 1, "family": 1, "name": n} for i, n in enumerate(made)]
        packed = [gen_instruments.pack_set(*made[n][:3]) for n in made]
        # the tail pair of run B's second sector (payload offset 4096 + 0xF06 - 32) lands in the tables' bytes
        spilled = len(packed[1]) + len(packed[2])
        wt = bytearray([0x5A]) * 9000
        trip = 4096 + 0xF06 - 32 - spilled
        wt[trip] = wt[trip + 1] = 0x00                   # 0x00/0x00 is a subset of "A"/"T"
        wt = bytes(wt)
        with tempfile.TemporaryDirectory() as d, \
                mock.patch.object(gen_instruments, "load", lambda s: made[s["name"]]), \
                mock.patch.object(gen_instruments, "MAX_PAYLOAD_A", self.BASE + len(packed[0]) + 8):
            a_path, b_path = Path(d) / "a.bin", Path(d) / "b.bin"
            gen_instruments.split_main(a_path, b_path, sets, wt)
            a, b = a_path.read_bytes(), b_path.read_bytes()
        self.assertEqual(len(a), self.BASE + len(packed[0]), "run A holds the directory and the first set only")
        self.assertEqual(b[:4], b"\0\0\0\0", "one padding pass, four bytes at B's start")
        self.assertEqual(b[4:], b"".join(packed[1:]) + wt)
        self.assertIsNone(gen_instruments.first_bad_b_sector(b))
        self.assertIsNotNone(gen_instruments.first_bad_b_sector(b[4:]), "the unpadded payload trips (sector 1)")
        self.assertEqual(gen_instruments.first_bad_b_sector(b[4:])[0], 1)
        logical, cut = a + b, len(a)
        count = struct.unpack_from("<H", a, 6)[0]
        self.assertEqual(count, 4)
        ents = [struct.unpack_from("<HBBIIIII", a, HEAD + i * ENT) for i in range(count)]
        for (ident, _fam, _fl, rec_off, rec_len, adp_off, n, ck_off), name in zip(ents, made):
            rec, ck, adp, n_want = made[name]
            self.assertEqual((rec_len, n), (len(rec), n_want))
            self.assertEqual(logical[rec_off:rec_off + rec_len], rec, f"{name}'s record")
            self.assertEqual(logical[ck_off:ck_off + len(ck)], ck, f"{name}'s checkpoints")
            self.assertEqual(logical[adp_off:adp_off + len(adp)], adp, f"{name}'s IMA stream")
        self.assertLess(ents[0][3], cut)
        self.assertGreaterEqual(ents[1][3], cut + 4)
        self.assertGreaterEqual(ents[2][3], cut + 4)
        wt_ent = ents[3]
        self.assertEqual(logical[wt_ent[3]:wt_ent[3] + wt_ent[4]], wt, "the tables' bytes, after the padding")


class FontEntry(unittest.TestCase):
    """--font (the bold and the two big faces, one after the other; upstream LOOM 4dbbc8f1's LFL1): the last entry, family FAM_FONT and
    identity 0, its bytes after the tables' in run B, 4-aligned and equal to the file; run A and the other entries as
    without it apart from the directory's own growth"""

    def test_font_in_run_b(self):
        d = SPLIT_DIR / "font"
        d.mkdir(parents=True, exist_ok=True)
        font = bytes((i * 7 + 3) & 0xFF for i in range(9537))
        (d / "font.bin").write_bytes(font)
        res = subprocess.run([sys.executable, str(ROOT / "tools" / "gen_instruments.py"), str(d / "a.bin"), "--split",
                              str(d / "b.bin"), "--font", str(d / "font.bin")], cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(res.returncode, 0, res.stdout + res.stderr)
        a, b = (d / "a.bin").read_bytes(), (d / "b.bin").read_bytes()
        _m, _v, count, dirlen, _ = struct.unpack_from("<4sHHII", a, 0)
        self.assertEqual(count, len(instruments.SETS) + 2)
        self.assertEqual(dirlen, HEAD + ENT * count)
        ents = [struct.unpack_from("<HBBIIIII", a, HEAD + i * ENT) for i in range(count)]
        ident, fam, _f, off, n, adp, ns, ck = ents[-1]
        self.assertEqual((ident, fam, adp, ns, ck), (0, gen_instruments.FAM_FONT, 0, 0, 0))
        self.assertEqual(n, len(font))
        self.assertEqual(off % 4, 0)
        self.assertGreaterEqual(off, len(a))                  # in run B
        self.assertEqual((a + b)[off:off + n], font)
        wt = [e for e in ents if e[1] == gen_instruments.FAM_WT][0]
        self.assertEqual(off, wt[3] + wt[4])                  # right after the tables' bytes
        self.assertIsNone(gen_instruments.first_bad_b_sector(b))


class PresetsEntry(unittest.TestCase):
    """--presets (the factory presets' bytes, gen_presets.py --region): after the font's entry, family FAM_PRESETS and
    identity 0, its bytes after the font's in run B, 4-aligned and equal to the file; run B's tail rule holds"""

    def test_presets_in_run_b(self):
        d = SPLIT_DIR / "presets"
        d.mkdir(parents=True, exist_ok=True)
        font = bytes((i * 7 + 3) & 0xFF for i in range(9537))
        presets = bytes((i * 13 + 1) & 0xFF for i in range(6864))
        (d / "font.bin").write_bytes(font)
        (d / "presets.bin").write_bytes(presets)
        res = subprocess.run([sys.executable, str(ROOT / "tools" / "gen_instruments.py"), str(d / "a.bin"), "--split",
                              str(d / "b.bin"), "--font", str(d / "font.bin"), "--presets", str(d / "presets.bin")],
                             cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(res.returncode, 0, res.stdout + res.stderr)
        a, b = (d / "a.bin").read_bytes(), (d / "b.bin").read_bytes()
        count = struct.unpack_from("<4sHHII", a, 0)[2]
        self.assertEqual(count, len(instruments.SETS) + 3)
        ents = [struct.unpack_from("<HBBIIIII", a, HEAD + i * ENT) for i in range(count)]
        fe, pe = ents[-2], ents[-1]
        self.assertEqual((fe[1], pe[1]), (gen_instruments.FAM_FONT, gen_instruments.FAM_PRESETS))
        ident, _fam, _f, off, n, adp, ns, ck = pe
        self.assertEqual((ident, adp, ns, ck, n, off % 4), (0, 0, 0, 0, len(presets), 0))
        self.assertGreaterEqual(off, len(a))
        self.assertEqual(off, fe[3] + fe[4] + (-fe[4] % 4))   # right after the font's bytes
        self.assertEqual((a + b)[off:off + n], presets)
        self.assertEqual((a + b)[fe[3]:fe[3] + fe[4]], font)
        self.assertIsNone(gen_instruments.first_bad_b_sector(b))


class PickEntry(unittest.TestCase):
    """--pick (the guitars' contacts): its entry after the presets', its bytes after run A's last set while they fit, and
    in run B after the presets' when they don't; the entry after it (vox) follows the presets' bytes or the pick's"""

    WT, PRESETS = bytes([0x5A]) * 9000, bytes([0x6B]) * 1042
    PICK, VOX = bytes([0x7C]) * 3328, bytes([0x5D]) * 5390
    SET = (bytes([0x10]) * 130, bytes([0x11]) * 8, bytes([0x12]) * 100, 200)

    def split(self, spare):
        """(run A, run B, the extras' entries by family) with `spare` bytes of run A after its one set"""
        g = gen_instruments
        xs = [(g.FAM_PRESETS, "presets", self.PRESETS), (g.FAM_PICK, "pick", self.PICK), (g.FAM_VOX, "vox", self.VOX)]
        self.sets_end = HEAD + ENT * 5 + len(g.pack_set(*self.SET[:3]))
        with tempfile.TemporaryDirectory() as d, \
                mock.patch.object(g, "load", lambda s: self.SET), \
                mock.patch.object(g, "MAX_PAYLOAD_A", self.sets_end + spare):
            a_path, b_path = Path(d) / "a.bin", Path(d) / "b.bin"
            g.split_main(a_path, b_path, [{"identity": 1, "family": 1, "name": "s0"}], self.WT, xs)
            a, b = a_path.read_bytes(), b_path.read_bytes()
        ents = [struct.unpack_from("<HBBIIIII", a, HEAD + i * ENT) for i in range(5)]
        self.assertEqual([e[1] for e in ents], [1, g.FAM_WT, g.FAM_PRESETS, g.FAM_PICK, g.FAM_VOX])
        for e, want in zip(ents[1:], (self.WT, self.PRESETS, self.PICK, self.VOX)):
            self.assertEqual((a + b)[e[3]:e[3] + e[4]], want)
            self.assertEqual(e[3] % 4, 0)
        self.assertIsNone(g.first_bad_b_sector(b))
        return a, b, {e[1]: e for e in ents}

    def test_in_run_a_when_it_just_fits(self):
        a, _b, e = self.split(len(self.PICK))
        self.assertEqual(e[gen_instruments.FAM_PICK][3], self.sets_end)
        self.assertEqual(len(a), self.sets_end + len(self.PICK))
        self.assertEqual(e[gen_instruments.FAM_VOX][3], e[gen_instruments.FAM_PRESETS][3] + pad4(len(self.PRESETS)))

    def test_in_run_b_when_it_does_not(self):
        a, _b, e = self.split(len(self.PICK) - 4)
        self.assertEqual(len(a), self.sets_end)
        self.assertEqual(e[gen_instruments.FAM_PICK][3], e[gen_instruments.FAM_PRESETS][3] + pad4(len(self.PRESETS)))
        self.assertEqual(e[gen_instruments.FAM_VOX][3], e[gen_instruments.FAM_PICK][3] + len(self.PICK))


if __name__ == "__main__":
    unittest.main()
