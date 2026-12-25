#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Exercise demo discovery and the scores' hashes in a small tree with a stand-in for SongKit's host check."""
import hashlib
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

LINT = Path(__file__).resolve().parents[2] / "tools/lint_demos_xy.py"
sys.path.insert(0, str(LINT.parent))
import demo_scores  # noqa: E402


def line(name: str, text: str) -> str:
    return f"{hashlib.sha256(text.encode()).hexdigest()}  {name}.xy\n"


class DemoLint(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.demos = self.root / "tools/demos"
        self.demos.mkdir(parents=True)
        (self.demos / "engines_song.xy").touch()
        (self.demos / "songkit.py").write_text("""
from pathlib import Path
import sys
def stale(host):
    return False
def shown(p):
    return str(p)
class Song:
    def __init__(self, name):
        (Path(sys.argv[2]) / (name + '.xy')).write_text(name)
""")
        host = self.root / "build/app/host/reson8_host"
        host.parent.mkdir(parents=True)
        host.touch()
        (self.demos / "new.py").write_text("from songkit import Song as S\nclass Tune(S): pass\nTune('new')\n")
        (self.demos / "helper.py").write_text('"""Song()"""\nraise RuntimeError("do not run helpers")\n')
        self.hashes = self.demos / "scores.sha256"
        self.hashes.write_text(line("new", "new"))

    def lint(self, *args, code=0):
        result = subprocess.run([sys.executable, str(LINT), "--root", str(self.root), *args],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, code, result.stdout + result.stderr)
        return result.stdout + result.stderr

    def test_new_song_and_helpers(self):
        self.lint()
        self.lint("tools/demos/*.py")
        self.lint("helper.py", "new.py")
        self.assertIn("no demo matches", self.lint("typo", code=2))
        self.hashes.write_text(line("new", "old"))
        self.assertIn("new.py: its score new.xy changed", self.lint("new", code=1))
        self.lint("--update", "new")
        self.assertEqual(self.hashes.read_text(), line("new", "new"))
        self.lint()

    def test_filter_checks_both_scores_of_pair(self):
        (self.demos / "pair.py").write_text(
            "import songkit\nDEMO_NAMES = ('a', 'b')\nfor name in DEMO_NAMES: songkit.Song(name)\n")
        self.hashes.write_text(line("a", "a") + line("b", "old") + line("new", "new"))
        self.lint("new")
        self.assertIn("its score b.xy changed", self.lint("a", code=1))
        self.lint("--update")
        self.lint()

    def test_a_committed_score_is_refused(self):
        (self.demos / "new.xy").write_text("new")
        self.assertIn("new.xy: scores are made into build/demos/scores", self.lint(code=1))

    def test_hash_lines_follow_the_songs(self):
        self.hashes.write_text(line("gone", "gone") + line("new", "new"))
        self.assertIn("gone.xy, which no script writes", self.lint(code=1))
        self.hashes.write_text("")
        self.assertIn("new.xy: no hash in scores.sha256", self.lint(code=1))

    def test_a_song_that_does_not_build(self):
        (self.demos / "broken.py").write_text("from songkit import Song\nraise SystemExit('no')\nSong('broken')\n")
        self.hashes.write_text(line("broken", "broken") + line("new", "new"))
        self.assertIn("broken.py writes no score", self.lint(code=1))

    def test_stress_song(self):
        folder = self.demos / "stress_test"
        folder.mkdir()
        (folder / "burst.py").write_text(
            "import sys\nfrom pathlib import Path\nsys.path.insert(0, str(Path(__file__).resolve().parents[1]))\n"
            "from songkit import Song\nSong('burst')\n")
        self.assertIn("burst.xy: no hash", self.lint(code=1))
        self.lint("--update", "stress_test/burst.py")
        self.assertEqual(self.hashes.read_text(), line("burst", "burst") + line("new", "new"))
        self.lint("burst")
        self.lint()
        out = self.root / "build/demos/scores"
        for selector in ("burst", "stress_test/burst.py", str(folder / "burst.py")):
            self.assertEqual(demo_scores.make([selector], out, self.demos), [out / "burst.xy"])
        self.assertIn(out / "burst.xy", demo_scores.make([], out, self.demos))
        self.assertEqual((out / "burst.xy").read_text(), "burst")
        (self.demos / "burst.py").write_text("from songkit import Song\nSong('burst')\n")
        self.assertIn("burst.xy: claimed by", self.lint(code=1))
        with self.assertRaisesRegex(RuntimeError, "burst.xy: claimed by"):
            demo_scores.make(["burst"], out, self.demos)

    def test_bands_folder(self):
        bands = self.demos / "bands"
        bands.mkdir()
        (bands / "trio.py").write_text("from songkit import Song\ndef trio(song: Song): return song\n")
        self.lint()
        (bands / "hidden.py").write_text("from songkit import Song\nSong('hidden')\n")
        self.assertIn("bands/hidden.py: builds a Song", self.lint(code=1))
        (bands / "hidden.py").unlink()
        (bands / "deep").mkdir()
        (bands / "deep" / "x.py").write_text("")
        self.assertIn("bands/deep/x.py: expected *.py", self.lint(code=1))

    def test_inventory_without_host(self):
        (self.root / "build/app/host/reson8_host").unlink()
        self.hashes.write_text("")
        out = self.lint(code=1)
        self.assertIn("no host (make host)", out)
        self.assertIn("new.xy: no hash", out)


if __name__ == "__main__":
    unittest.main()
