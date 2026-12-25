"""A build with another compiler is another build (tools/gen_build.py, LOOM_BUILD).

The second core's bar in .noinit is the *old* build's, so a new build must start with both cores again. Another
compiler, or another IR pass, makes different code: the number has to change with it, and stay the same when the
sources and the toolchain are the same.
"""
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GEN_BUILD = ROOT / "tools" / "gen_build.py"


def generate(out, env_extra):
    env = {**os.environ, **env_extra}
    subprocess.run([sys.executable, str(GEN_BUILD), str(out)], cwd=ROOT, env=env, check=True,
                   capture_output=True)
    return out.read_text()


def stub_toolchain(root):
    """a directory that looks like PI32V2_LLVM (bin/clang printing a version)"""
    bin_dir = root / "bin"
    bin_dir.mkdir(parents=True)
    clang = bin_dir / "clang"
    clang.write_text("#!/bin/sh\necho 'clang version 23.1.5 (a stub toolchain)'\n")
    clang.chmod(0o755)
    return root


class GenBuildTest(unittest.TestCase):
    def test_the_cache_ram_ways_are_part_of_the_number(self):
        with tempfile.TemporaryDirectory() as td:
            out = Path(td) / "out.h"
            plain, two, six = (generate(out, {"PI32V2_LLVM": "", "FM1B_CACHE_RAM": w}) for w in ("", "2", "6"))
            self.assertEqual(len({plain, two, six}), 3)

    def test_own_bluetooth_source_is_part_of_the_number(self):
        with tempfile.TemporaryDirectory() as td:
            fixture = Path(td)
            (fixture / "tools").mkdir()
            generator = fixture / "tools/gen_build.py"
            shutil.copyfile(GEN_BUILD, generator)
            radio = fixture / "base/bt/ble/radio.c"
            radio.parent.mkdir(parents=True)
            env = {**os.environ, "PI32V2_LLVM": ""}
            def number():
                out = fixture / "out.h"
                subprocess.run([sys.executable, str(generator), str(out)], env=env,
                               check=True, capture_output=True)
                return out.read_text()
            radio.write_text("/* original */\n")
            before = number()
            radio.write_text("/* radio fix */\n")
            self.assertNotEqual(before, number())
            radio.write_text("/* original */\n")
            self.assertEqual(before, number())

    def test_a_preset_recipe_is_part_of_the_number(self):
        """the factory sounds are compiled in (build/gen/presets.h), so a recipe is this build's source: adding one
        makes another number (found 2026-11-21, when four presets were added and LOOM_BUILD did not move)"""
        with tempfile.TemporaryDirectory() as td:
            fixture = Path(td)
            (fixture / "tools/presets").mkdir(parents=True)
            generator = fixture / "tools/gen_build.py"
            shutil.copyfile(GEN_BUILD, generator)
            shutil.copyfile(ROOT / "tools/gen_presets.py", fixture / "tools/gen_presets.py")
            recipe = fixture / "tools/presets/extra.py"
            env = {**os.environ, "PI32V2_LLVM": ""}
            def number():
                out = fixture / "out.h"
                subprocess.run([sys.executable, str(generator), str(out)], env=env,
                               check=True, capture_output=True)
                return out.read_text()
            recipe.write_text("# no presets yet\n")
            before = number()
            recipe.write_text("P('extra', 'lead', 'felt', knobs={})\n")
            self.assertNotEqual(before, number())
            recipe.write_text("# no presets yet\n")
            self.assertEqual(before, number())

    def test_the_fullest_pad_build_is_another_build(self):
        """XY_PADMAX=1 adds a measurement preset (tools/presets/_measure.py): its own number, never mistaken for a
        build to play on (the pulse pad's plan, Task 1)"""
        with tempfile.TemporaryDirectory() as td:
            out = Path(td) / "out.h"
            plain = generate(out, {"XY_PADMAX": "0", "PI32V2_LLVM": ""})
            padmax = generate(out, {"XY_PADMAX": "1", "PI32V2_LLVM": ""})
            self.assertNotEqual(plain.splitlines()[2], padmax.splitlines()[2])
            self.assertIn("#define XY_PADMAX 1", padmax)
            self.assertIn("#define XY_PADMAX 0", plain)

    def test_the_maths_bench_is_its_own_build(self):
        """XY_BENCH=4, the hardware profiler with the maths rows alone (the cheap-maths census: the whole bench no longer
        fits the app slot): its own number, and XY_BENCH 4 in the header, not 0"""
        with tempfile.TemporaryDirectory() as td:
            out = Path(td) / "out.h"
            full = generate(out, {"XY_BENCH": "1", "PI32V2_LLVM": ""})
            maths = generate(out, {"XY_BENCH": "4", "PI32V2_LLVM": ""})
            self.assertIn("#define XY_BENCH 4", maths)
            self.assertNotEqual(full.splitlines()[2], maths.splitlines()[2])

    def test_the_fullest_pad_only_in_its_build(self):
        import json
        def names(flag):
            env = {**os.environ, "XY_PADMAX": flag}
            r = subprocess.run([sys.executable, str(ROOT / "tools/gen_presets.py"), "--json"], cwd=ROOT, env=env,
                               check=True, capture_output=True, text=True)
            return [p["name"] for p in json.loads(r.stdout)]
        self.assertNotIn("pad max", names("0"))
        with_flag = names("1")
        self.assertEqual(with_flag[-3:], ["pad max", "pad7 mono", "pad super"])   # (last: every factory preset keeps its index)

    def test_another_compiler_is_another_build(self):
        with tempfile.TemporaryDirectory() as td:
            td = Path(td)
            llvm = stub_toolchain(td / "pi32v2-llvm")
            jieli = generate(td / "jieli.h", {"PI32V2_LLVM": ""})
            with_llvm = generate(td / "llvm.h", {"PI32V2_LLVM": str(llvm)})
            again = generate(td / "again.h", {"PI32V2_LLVM": str(llvm)})
        self.assertNotEqual(jieli, with_llvm, "the JieLi and LLVM builds must not share a number")
        self.assertEqual(with_llvm, again, "the same sources and toolchain must give the same number")

    def test_a_relative_toolchain_path_is_resolved_from_the_repository(self):
        # the build runs the generators from app/, so "build/pi32v2-llvm-..." (what build.sh exports) must resolve
        # against the repository, not against app/
        stub = ROOT / "build" / "llvm-2315" / "rel-stub"
        if stub.exists():
            shutil.rmtree(stub)
        try:
            stub_toolchain(stub)
            env = {**os.environ, "PI32V2_LLVM": "build/llvm-2315/rel-stub"}
            out = ROOT / "build" / "llvm-2315" / "rel-stub.h"
            subprocess.run([sys.executable, str(GEN_BUILD), str(out)], cwd=ROOT / "app", env=env, check=True,
                           capture_output=True)
            text = out.read_text()
        finally:
            shutil.rmtree(stub, ignore_errors=True)
        self.assertIn("LOOM_BUILD", text)

    def test_the_ir_pass_is_part_of_the_number(self):
        # the pass's own source is hashed with the toolchain: editing it changes the code, so it changes the number.
        # Edited in a fixture tree, not this one: the suite's other tests run beside this one (tests/run_parallel.py), and a
        # source edited here, even put back, is a host simulator they find older than its source (tools/loom_dump.py)
        with tempfile.TemporaryDirectory() as td:
            td = Path(td)
            llvm = stub_toolchain(td / "pi32v2-llvm")
            fixture = td / "tree"
            (fixture / "base/tools").mkdir(parents=True)
            (fixture / "tools").mkdir()
            generator = fixture / "tools/gen_build.py"
            shutil.copyfile(GEN_BUILD, generator)
            shutil.copyfile(ROOT / "base/tools/build.py", fixture / "base/tools/build.py")
            size_fns = fixture / "tools/size_fns.py"
            shutil.copyfile(ROOT / "tools/size_fns.py", size_fns)
            saved = size_fns.read_bytes()
            env = {**os.environ, "PI32V2_LLVM": str(llvm)}
            def number():
                out = fixture / "out.h"
                subprocess.run([sys.executable, str(generator), str(out)], env=env, check=True, capture_output=True)
                return out.read_text()
            before = number()
            size_fns.write_bytes(saved + b"\n# (a test edit)\n")
            after = number()
            size_fns.write_bytes(saved)
            restored = number()
        self.assertNotEqual(before, after, "an IR pass that changed must change the number")
        self.assertEqual(before, restored, "the pass put back: the number comes back")


if __name__ == "__main__":
    unittest.main()
