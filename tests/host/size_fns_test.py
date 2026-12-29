# SPDX-License-Identifier: MPL-2.0
"""tools/size_fns.py's NOINLINE on made-up IR: a listed function stays apart; one that is gone, or that an interrupt or
RAM code reaches, stops the build; a file with nothing in the build is passed over. And what an o2 unit's COLD functions
may be inlined into: each other, never the code that is not cold."""
import importlib.util
import re
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("size_fns", ROOT / "tools/size_fns.py")
sf = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sf)


def ir(funcs):
    """{name: (what it calls, section or '')} -> IR; a name starting 'ext:' is not static"""
    out = []
    for n, (calls, sect) in funcs.items():
        link, n = ("dso_local", n[4:]) if n.startswith("ext:") else ("internal", n)
        out.append(f"define {link} void @{n}() #0{f' section {chr(34)}{sect}{chr(34)}' if sect else ''} {{\n" +
                   "".join(f"  call void @{c}()\n" for c in calls) + "  ret void\n}\n")
    return "\n".join(out) + "\nattributes #0 = { nounwind }\n"


class NoInline(unittest.TestCase):
    def build(self, funcs, noinline, unit=None, cold=None):
        """-> {function: its attributes} as the pass leaves them. a.c defines one, two and three"""
        with tempfile.TemporaryDirectory() as td:
            td = Path(td)
            (td / "a.c").write_text("void one(void) {}\nvoid two(void) {}\nvoid three(void) {}\n")
            (td / "in.ll").write_text(ir(funcs))
            with mock.patch.multiple(sf, SRC=td, SIZE_FILES=["a.c"], NOINLINE=noinline, COLD=cold or {}, RAM_SETS={},
                                     RAM_FAR={}, MORE_UNITS={}), mock.patch("builtins.print"):
                sf.main(td / "in.ll", td / "out.ll", unit)
            text = (td / "out.ll").read_text()
        groups = dict(re.findall(r"^attributes #(\d+) = \{ (.*) \}$", text, re.M))
        return {m[1]: groups[m[2]].split() for m in re.finditer(r"^define [^\n]*@(\w+)\([^\n]* #(\d+) ", text, re.M)}

    def test_a_listed_function_stays_apart(self):
        at = self.build({"one": (["two"], ""), "two": ([], ""), "ext:three": (["one"], "")}, {"a.c": ["two"]})
        self.assertIn("noinline", at["two"])
        self.assertNotIn("noinline", at["one"])

    def test_a_name_that_is_gone_stops_the_build(self):
        with self.assertRaisesRegex(SystemExit, "a.c defines no .*twoo"):
            self.build({"one": (["two"], ""), "two": ([], "")}, {"a.c": ["twoo"]})

    def test_an_interrupts_function_is_refused(self):
        with self.assertRaisesRegex(SystemExit, "reaches .*two"):
            self.build({"ext:x_irq": (["one"], ""), "one": (["two"], ""), "two": ([], "")}, {"a.c": ["two"]})

    def test_what_ram_code_calls_is_refused(self):
        with self.assertRaisesRegex(SystemExit, "reaches .*two"):
            self.build({"one": (["two"], ".ram_text"), "two": ([], "")}, {"a.c": ["two"]})

    def test_a_file_not_in_the_build_is_passed_over(self):
        self.assertNotIn("noinline", self.build({"other": ([], "")}, {"a.c": ["two"]})["other"])

    def test_cold_goes_into_cold_only(self):
        funcs = {"ext:run": (["one"], ""), "one": (["two"], ""), "two": (["three"], ""), "three": ([], "")}
        cold = {"u.c": ["one", "two", "three"]}
        at = self.build(funcs, {}, "u.c", cold)
        self.assertIn("noinline", at["one"])            # (run, not cold, calls it)
        self.assertNotIn("noinline", at["two"])
        self.assertNotIn("minsize", at["run"])
        at = self.build(funcs, {"u.c": ["three"]}, "u.c", cold)
        self.assertIn("noinline", at["three"])
        with self.assertRaisesRegex(SystemExit, "for size"):
            self.build(funcs, {"u.c": ["run"]}, "u.c", cold)


if __name__ == "__main__":
    unittest.main()
