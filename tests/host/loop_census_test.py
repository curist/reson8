# SPDX-License-Identifier: MPL-2.0
"""tools/loop_census.py, the register-pressure census, on a made-up disassembly in both forms (the build's "name:"
headers, objdump's "addr <name>:"): an innermost loop's instructions, bytes and sp operands; a loop containing another
is dropped; two branches back to one start give one entry, its widest; a loop over --max is counted, not silently
dropped; --dump prints a body and fails on an address no loop starts at."""
import contextlib
import importlib.util
import io
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("loop_census", ROOT / "tools" / "loop_census.py")
lc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(lc)

# outer: 0x100..0x116 holds inner 0x104..0x10e (sp+8 and sp+12 in it), and an early exit back to 0x104 at 0x10a
DIS = """\
kern:
 100: 00 01              r0 = 0
 104: 00 02 00 00        r1 = [sp + 8]
 108: 00 03              r2 = [r0 + 4]
 10a: 00 04              if (r2 == 0) goto -6 <kern+0x4 : 00000104 >
 10c: 00 05              [sp + 12] = r1
 10e: 00 06              goto -10 <kern+0x4 : 00000104 >
 110: 00 07              r0 += 1
 112: 00 08 00 00        r3 = [r9 + 64]
 116: 00 09              if (r0 < 9) goto -22 <kern+0x0 : 00000100 >
 118: 00 0a              rts
flat:
 200: 00 01              r0 = [sp + 4]
 202: 00 02              r1 = [r0 + 8]
 204: 00 03              goto -4 <flat : 00000200 >
"""


def run(argv):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        rc = lc.main(argv)
    return rc, out.getvalue()


class CensusTest(unittest.TestCase):
    def setUp(self):
        import tempfile
        self.tmp = tempfile.TemporaryDirectory()
        self.dis = Path(self.tmp.name) / "a.dis"
        self.dis.write_text(DIS)

    def tearDown(self):
        self.tmp.cleanup()

    def test_innermost_loops_and_their_spills(self):
        got = {(fn, s): (n, b, st) for fn, s, n, b, st, _ in lc.loops(lc.parse(DIS))}
        # kern's inner loop: 0x104..0x10e, 5 instructions, 12 bytes, 2 sp operands (the outer one dropped)
        self.assertEqual(got, {("kern", 0x104): (5, 12, 2), ("flat", 0x200): (3, 6, 1)})

    def test_objdump_headers(self):
        text = DIS.replace("kern:", "00000100 <kern>:").replace("flat:", "00000200 <flat>:")
        self.assertEqual(lc.loops(lc.parse(text)), lc.loops(lc.parse(DIS)))

    def test_over_max_is_counted(self):
        rc, out = run([str(self.dis), "--min", "2", "--max", "4"])
        self.assertEqual(rc, 0)
        self.assertIn("1 innermost loops of 2..4", out)
        self.assertIn("(1 over 4 not listed: --max)", out)
        self.assertIn("flat @ 0x200", out)

    def test_func_filter(self):
        _, out = run([str(self.dis), "--min", "2", "--func", "kern"])
        self.assertIn("kern @ 0x104", out)
        self.assertNotIn("flat", out.split("\n", 2)[2])

    def test_dump(self):
        rc, out = run([str(self.dis), "--dump", "0x104"])
        self.assertEqual(rc, 0)
        self.assertIn("kern loop at 0x104: 5 insns, 12 B, stack 2 (40%)", out)
        rc, out = run([str(self.dis), "--dump", "0x108"])
        self.assertEqual(rc, 1)
        self.assertIn("no innermost loop starts there", out)


if __name__ == "__main__":
    unittest.main()
