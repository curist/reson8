"""song_to_unit (tools/song_to_unit.py): songs go into the slots chosen for them and nothing else on the unit changes.

Offline only: which parts a slot owns (app/app.h), what of a score is its project, the refusal of a store that changes
anything outside the chosen slots, the arguments, a store built on the host over another, and the restore step's
command (step 1's backup its proof; no unit is touched)."""
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "base" / "tools"))
import fm1_backup as B  # noqa: E402
import song_to_unit as su  # noqa: E402

WORK = ROOT / "build" / "tests" / "song_to_unit"


def store(objs, path):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(B.build(objs, magic=b"R8BK", version=2))
    return path


def score(path, name="t", band="keys"):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(f"# a test\n# songkit project: {name}\nwait 300\nbandnew {band}\nbpm 100\npreset 2 rubber\n"
                    "pat 2 1 16\nnotes 2 1 1 1 100 A2\nscenedef 1 1 1\nscenemute 1 ..\nsong 1:4\nsongloop 0\n"
                    "expect tempo 100\n# ---- played\ntap HOME\ntap PLAY\nbars 4\n")
    return path


class Slots(unittest.TestCase):
    def test_a_slot_owns_seven_parts(self):
        self.assertEqual(su.slot_objects(1), frozenset(range(2, 9)))
        self.assertEqual(su.slot_objects(3), frozenset(range(16, 23)))
        self.assertEqual(su.slot_objects(8), frozenset(range(51, 58)))


class Project(unittest.TestCase):
    def test_a_songkit_score(self):
        score = su.score_of(Path("rubber_squelch"))                 # (a demo's name: made into build/demos/scores)
        self.assertEqual(score, ROOT / "build/demos/scores/rubber_squelch.xy")
        self.assertEqual(su.score_of(score), score)                        # (a score's path: as it is)
        s = su.project(score, 3)
        self.assertEqual((s.slot, s.name), (3, "rubber+sq"))
        self.assertEqual(s.lines[0], "bandnew strings")
        self.assertTrue(any(l.startswith("song ") for l in s.lines))
        self.assertFalse([l for l in s.lines if l.split()[0] in ("expect", "tap", "projsave", "wav", "backup")])

    def test_what_is_not_a_project_is_refused(self):
        with self.assertRaises(su.Refused):
            su.project(score(WORK / "a.xy", name="two words"), 2)
        p = WORK / "b.xy"
        p.write_text("bandnew keys\nbpm 100\n")
        with self.assertRaises(su.Refused):
            su.project(p, 2)                       # (no song)


class Check(unittest.TestCase):
    def test_only_the_chosen_slots(self):
        old = store([(0, b""), (1, b"presets"), (16, b"a"), (23, b"b")], WORK / "old.bin")
        new = store([(0, b""), (1, b"presets"), (16, b"A"), (23, b"b"), (24, b"c")], WORK / "new.bin")
        self.assertEqual(su.check(old, new, [3, 4]), frozenset({16, 24}))
        with self.assertRaises(su.Refused):
            su.check(old, new, [3])                # (slot 4's part 24 is not slot 3's)
        presets = store([(0, b""), (1, b"other"), (16, b"A"), (23, b"b")], WORK / "presets.bin")
        with self.assertRaises(su.Refused):
            su.check(old, presets, [3])            # (the user presets)


class Arguments(unittest.TestCase):
    def test_slots(self):
        self.assertEqual(su.parse_args(["--over", "x", "2=a.xy", "7=b.xy"]).pairs, [(2, Path("a.xy")), (7, Path("b.xy"))])
        for bad in (["--over", "x", "9=a.xy"], ["--over", "x", "2=a.xy", "2=b.xy"], ["2=a.xy"]):
            with self.assertRaises(SystemExit):
                su.parse_args(bad)


@unittest.skipUnless(su.HOST.exists(), "no host simulator (./build.sh --host)")
class OnTheHost(unittest.TestCase):
    def test_two_songs_into_their_slots_over_a_store(self):
        d = WORK / "host"
        d.mkdir(parents=True, exist_ok=True)
        (d / "first.xy").write_text("wait 300\nbandnew keys\nprojsave 1 first\nwait 200\nbackup out:first.bin\n")
        r = subprocess.run([str(su.HOST), str(d / "first.xy"), str(d)], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout[-400:])
        songs = [su.project(score(WORK / "two.xy", "two"), 2), su.project(score(WORK / "seven.xy", "seven", "chip"), 7)]
        new = su.build(d / "first.bin", songs, d / "build")
        diff = su.check(d / "first.bin", new, [2, 7])
        self.assertTrue(diff & su.slot_objects(2) and diff & su.slot_objects(7))
        r = subprocess.run([sys.executable, str(ROOT / "tools/song_to_unit.py"), "--over", str(d / "first.bin"),
                            f"2={WORK / 'two.xy'}"], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("only the chosen slots differ", r.stdout)
        self.assertIn("nothing sent", r.stdout)

    def test_a_sixteen_bar_clip_goes_into_its_slot(self):
        """a pattern of 256 steps (steps on four pages of the pool) and a 256-step MOD pattern, a song a unit takes
        into a slot like any other (landing: variable patterns, S8)"""
        d = WORK / "long"
        d.mkdir(parents=True, exist_ok=True)
        (d / "first.xy").write_text("wait 300\nbandnew keys\nprojsave 1 first\nwait 200\nbackup out:first.bin\n")
        r = subprocess.run([str(su.HOST), str(d / "first.xy"), str(d)], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout[-400:])
        p = d / "long.xy"
        p.write_text("# a test\n# songkit project: long\nwait 300\nbandnew keys\nbpm 100\npreset 2 rubber\n"
                     "pat 2 1 256\nnotes 2 1 1 1 100 A2\nnotes 2 1 245 70 90 A4\ntrick 2 1 1 jump 57\n"
                     "modpat 1 256 1\nmodlane 1 2 res step\nmodval 1 2 res 1 3 131 77 256 90\n"
                     "scenedef 1 1 1\nscenemod 1 1\nscenemute 1 ..\nsong 1:16\nsongloop 0\nexpect tempo 100\n"
                     "# ---- played\ntap HOME\ntap PLAY\nbars 4\n")
        song = su.project(p, 3)
        new = su.build(d / "first.bin", [song], d / "build")
        self.assertTrue(su.check(d / "first.bin", new, [3]) & su.slot_objects(3))
        r = subprocess.run([sys.executable, str(ROOT / "tools/song_to_unit.py"), "--over", str(d / "first.bin"),
                            f"3={p}"], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("only the chosen slots differ", r.stdout)


@unittest.skipUnless(su.HOST.exists(), "no host simulator (./build.sh --host)")
class MenvSpike(unittest.TestCase):
    """tools/demos/menv_spike.py: the mod envelopes' spike (spec 8): eight projects, slots 1-8, built over an empty
    backup and checked offline, each envelope target one its track's engine takes (a refused one reads "-" and would
    measure nothing)"""

    def test_the_eight_projects_build_over_an_empty_store(self):
        sys.path.insert(0, str(ROOT / "tools/demos"))
        import menv_spike as M
        d = WORK / "menv"
        d.mkdir(parents=True, exist_ok=True)
        (d / "empty.xy").write_text("wait 300\nbandnew keys\nwait 200\nbackup out:empty.bin\n")
        r = subprocess.run([str(su.HOST), str(d / "empty.xy"), str(d)], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout[-400:])
        scores = M.write(d / "scores")
        self.assertEqual(sorted(scores), list(range(1, 9)))
        self.assertEqual([su.project(scores[s], s).name for s in range(1, 9)],
                         ["hb-off", "hb-stress", "hb-cut", "hb-knob", "hb-pitch", "wh-stress", "rs-stress", "hb-music"])
        r = subprocess.run([sys.executable, str(ROOT / "tools/song_to_unit.py"), "--over", str(d / "empty.bin"),
                            *[f"{s}={scores[s]}" for s in range(1, 9)]], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("only the chosen slots differ", r.stdout)
        self.assertIn("nothing sent", r.stdout)
        seen = M.verify(scores, d / "verify")
        self.assertTrue(all(row.m1 != "-" and row.m2 != "-" for row in seen), seen)   # (verify itself raises too)
        by = {(row.slot, row.track): row for row in seen}
        self.assertEqual(by[(1, 2)].m1, "off")                   # slot 1: envelopes off
        self.assertEqual((by[(2, 2)].m1, by[(2, 2)].m2 != "off"), ("cutoff", True))
        self.assertEqual((by[(3, 2)].m1, by[(3, 2)].m2), ("cutoff", "off"))
        self.assertEqual((by[(4, 2)].m1, by[(4, 2)].m2 != "off"), ("off", True))
        self.assertEqual((by[(5, 2)].m1, by[(5, 2)].m2), ("pitch", "low cut"))
        self.assertEqual((by[(8, 2)].m1, by[(8, 2)].m2), ("cutoff", "off"))
        self.assertEqual({row.engine for row in seen}, {"h1", "pulse", "pm", "hybrid"})



class RestoreStep(unittest.TestCase):
    def test_the_restore_sends_step_1s_backup_as_its_proof(self):
        """step 4 runs fm1_backup.py restore --proof <step 1's backup>, so the FM-1 asks only if its store changed
        since; step 5 still reads the unit back (the unit and the host are stand-ins here)"""
        d = WORK / "restore_step"
        folder = d / "backups" / "1"
        before = store([(2, b"old")], folder / "projects.bin")
        new = store([(2, b"new")], d / "store.bin")
        calls, saved = [], (su.device, su.build, su.check, su.subprocess.run)

        def device(action, port):
            calls.append(("device", action))
            if len([c for c in calls if c[0] == "device"]) == 2:       # step 5's read-back: the store sent
                (d / "backups" / "2").mkdir(parents=True, exist_ok=True)
                (d / "backups" / "2" / "projects.bin").write_bytes(new.read_bytes())
                return d / "backups" / "2"
            return folder

        def run(cmd, **k):
            calls.append(("run", cmd))
            return subprocess.CompletedProcess(cmd, 0, "done: restored\n", "")

        su.device, su.build, su.check, su.subprocess.run = device, lambda *a: new, lambda *a: frozenset({2}), run
        try:
            rc = su.main(["--port", "X", f"1={score(d / 's.xy')}"])
        finally:
            su.device, su.build, su.check, su.subprocess.run = saved
        self.assertEqual(rc, 0)
        cmd = next(c[1] for c in calls if c[0] == "run")
        self.assertEqual(cmd[2:4], ["restore", str(new)])
        self.assertIn("--proof", cmd)
        self.assertEqual(cmd[cmd.index("--proof") + 1], str(before))
        self.assertNotIn("--ask", cmd)
        self.assertEqual([c[1] for c in calls if c[0] == "device"], ["backup", "backup"])   # step 5 kept


if __name__ == "__main__":
    unittest.main()
