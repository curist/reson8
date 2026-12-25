"""euclid_trial (tools/demos/euclid_trial.py): harbor-euc and harbor-hits through song_to_unit's own project() and
build(), the stores on the host (dump 1, dump 2) and the host's playing counts (drumhits, noteons)."""
import re
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tools/demos"))
import demo_scores  # noqa: E402
import euclid_trial as et  # noqa: E402
import song_to_unit as su  # noqa: E402

HARBOR = demo_scores.score("harbor")              # (made now into build/demos/scores)
WORK = ROOT / "build/tests/euclid_trial"


def scores(out: Path) -> tuple[Path, Path]:
    r = subprocess.run([sys.executable, str(ROOT / "tools/demos/euclid_trial.py"), "--out", str(out)],
                       capture_output=True, text=True)
    if r.returncode:
        raise AssertionError(f"euclid_trial failed: {r.stdout[-400:]}{r.stderr[-400:]}")
    return out / "harbor-euc.xy", out / "harbor-hits.xy"


def check_euc_project(song: su.Song) -> None:
    euc = [l for l in song.lines if l.split()[:1] == ["euc"]]
    if not euc:
        raise AssertionError("no euc lines in the project")
    t1 = {int(l.split()[2]) for l in euc if l.split()[1] == "1"}
    t6 = {int(l.split()[2]) for l in euc if l.split()[1] == "6"}
    if t1 != set(range(1, 7)) or t6 != {2, 3, 4}:
        raise AssertionError(f"euc patterns T1 {sorted(t1)}, T6 {sorted(t6)}")
    for l in euc:
        w = l.split()
        if len(w) < 8 or w[5] != "0" or w[7] != "0":     # (LEN 0: pattern; VEL 0: none)
            raise AssertionError(f"not LENGTH pattern / VELOCITY none: {l!r}")


def added_project_lines(song: su.Song, base: su.Song) -> list[str]:
    base_lines = set(base.lines)
    return [l for l in song.lines if l not in base_lines]


def host(script: str, name: str, work: Path) -> str:
    work.mkdir(parents=True, exist_ok=True)
    p = work / f"{name}.xy"
    p.write_text(script)
    r = subprocess.run([str(su.HOST), str(p), str(work)], capture_output=True, text=True)
    if r.returncode or "FAIL" in r.stdout:
        raise AssertionError(f"{name}: the host failed\n{(r.stdout + r.stderr)[-800:]}")
    return r.stdout


class Scores(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.euc, cls.hits = scores(WORK / "scores")

    def test_the_projects_carry_their_euclid_and_written_hits(self):
        for w in ("euc", "hits", "notes"):
            self.assertNotIn(w, su.LEAVE)
        harbor = su.project(HARBOR, 3)
        euc = su.project(self.euc, 1)
        hits = su.project(self.hits, 2)
        self.assertEqual((euc.name, hits.name), ("harbor-euc", "harbor-hits"))
        check_euc_project(euc)
        added = added_project_lines(hits, harbor)
        self.assertTrue(any(l.startswith("hits 1 ") for l in added))
        self.assertTrue(any(l.startswith("notes 6 ") for l in added))
        self.assertTrue(all(l.split()[0] in ("hits", "notes") for l in added))
        self.assertTrue(all(l.split()[0] != "euc" for l in hits.lines))

    def test_lines_after_the_playing_part_fail_the_check(self):
        text = self.euc.read_text().splitlines()
        euc = [l for l in text if l.startswith("euc ")]
        rest = [l for l in text if not l.startswith("euc ")]
        at = next(i for i, l in enumerate(rest) if l.startswith("# ----"))
        moved = WORK / "moved/harbor-euc.xy"
        moved.parent.mkdir(parents=True, exist_ok=True)
        moved.write_text("\n".join(rest[:at + 1] + euc + rest[at + 1:]) + "\n")
        with self.assertRaises(AssertionError):
            check_euc_project(su.project(moved, 1))       # (song_to_unit takes nothing past # ----)

    def test_a_song_after_the_playing_part_is_refused(self):
        lines = HARBOR.read_text().splitlines()
        at = next(i for i, l in enumerate(lines) if l.startswith("song "))
        song = lines.pop(at)
        at = next(i for i, l in enumerate(lines) if l.startswith("# ----"))
        lines.insert(at + 1, song)
        with self.assertRaises(et.Refused):
            et.make_scores("\n".join(lines) + "\n")


@unittest.skipUnless(su.HOST.exists(), "no host simulator (./build.sh --host)")
class OnTheHost(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.euc, cls.hits = scores(WORK / "host/scores")
        cls.d = WORK / "host"
        cls.d.mkdir(parents=True, exist_ok=True)
        host("wait 300\nprojnew\nwait 500\nbackup out:first.bin\n", "first", cls.d)
        cls.first = cls.d / "first.bin"

    @staticmethod
    def raw_store(backup: Path, work: Path, name: str) -> Path:
        raw = work / f"{name}.raw"
        host(f"wait 300\nrestore {backup}\nwait 500\nstoresave {raw}\n", f"to_{name}", work)
        return raw

    @staticmethod
    def dump(raw: Path, slot: int, work: Path, name: str) -> str:
        out = work / f"{name}.txt"
        host(f"wait 300\nstoreload {raw}\ndump {out} {slot}\n", f"dump_{name}", work)
        return out.read_text()

    @staticmethod
    def t1_hits(dump: str) -> int:
        n = 0
        for line in dump.splitlines():
            w = line.split()
            if len(w) > 4 and w[0] == "T1" and w[3] == "hits":
                n += sum(1 for t in w[4:] if re.fullmatch(r"d\d+", t))
        return n

    @staticmethod
    def vels(dump: str) -> dict[str, int]:
        out = {}
        for line in dump.splitlines():
            m = re.match(r"^(T\d+ P\d+ S\d+) .*\bvel (\d+)\b", line)
            if m:
                out[m.group(1)] = int(m.group(2))
        return out

    def test_both_score_stores_and_their_dumps(self):
        songs = [su.project(self.euc, 1), su.project(self.hits, 2)]
        new = su.build(self.first, songs, self.d / "build")
        self.assertTrue(su.check(self.first, new, [1, 2]))
        raw = self.raw_store(new, self.d / "build", "new")
        out = self.d / "new.txt"
        host(f"wait 300\nstoreload {raw}\ndump {out} 1\ndump {self.d / 'new2.txt'} 2\n", "dump_new", self.d)
        slot1, slot2 = out.read_text(), (self.d / "new2.txt").read_text()

        euc = [(int(t), int(p)) for t, p in re.findall(r"^T(\d+) P(\d+) euc\b", slot1, re.M)]
        self.assertEqual({p for t, p in euc if t == 1}, set(range(1, 7)))
        self.assertEqual({p for t, p in euc if t == 6}, {2, 3, 4})
        self.assertTrue(all(t in (1, 6) for t, _ in euc))
        self.assertIsNone(re.search(r"^T\d+ P\d+ euc\b", slot2, re.M))

        ref = su.build(self.first, [su.project(HARBOR, 1)], self.d / "refbuild")
        harbor_dump = self.dump(self.raw_store(ref, self.d / "refbuild", "ref"), 1, self.d, "harbor")
        self.assertGreater(self.t1_hits(slot2), self.t1_hits(harbor_dump))
        hv, sv = self.vels(harbor_dump), self.vels(slot2)
        self.assertFalse(set(hv) - set(sv))               # (harbor's steps all there)
        self.assertEqual([k for k in hv if hv[k] != sv.get(k)], [])

    def test_sixteen_bars_play_the_same_from_euclid_and_written_hits(self):
        def play(score: Path, slot: int, tag: str) -> tuple[int, int]:
            s = su.project(score, slot)
            script = "\n".join([
                "wait 300", *s.lines,
                "tap HOME", "turn SELECT 1", "expect page Song", "stats reset", "tap PLAY", "bars 0.5",
                "expect scene 1", "bars 4", "expect scene 2", "bars 4", "expect scene 3", "bars 4",
                "expect scene 4", "bars 4", "wait 3000", "stats",
                "expect drumhits <1000000", "expect noteons <1000000"]) + "\n"
            out = host(script, f"play_{tag}", WORK / "host/play")
            dh = re.search(r"ok drumhits == (\d+)", out)
            no = re.search(r"ok noteons == (\d+)", out)
            self.assertIsNotNone(dh, out[-400])
            self.assertIsNotNone(no, out[-400])
            return int(dh[1]), int(no[1])

        harbor = play(HARBOR, 1, "harbor")
        euc = play(self.euc, 1, "euc")
        hits = play(self.hits, 2, "hits")
        self.assertEqual(euc, hits)
        self.assertGreater(euc[0], harbor[0])
        self.assertGreater(euc[1], harbor[1])


if __name__ == "__main__":
    unittest.main()
