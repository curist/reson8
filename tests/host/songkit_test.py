"""songkit (tools/demos/songkit.py): a song written as Python comes out as the .xy score the host plays.

The rules a song leans on: notes land on the steps and pitches written, clips layer and follow, each track's clips
become its patterns by first use (an empty P1 for a track that rests), every pattern is given its length (the
rubber & squelch score left one at the host's one-bar default, 2026-11-25), mutes and the song list follow the
paragraphs, and what cannot fit (a fifth bar, a ninth pattern) is refused. The committed scores are not this file's:
tools/lint_demos_xy.py regenerates every demo and fails one that disagrees with the .xy beside it.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "demos"))
import songkit as sk  # noqa: E402


def lines(clip: sk.Clip, t: int = 2, p: int = 1) -> list[str]:
    return clip.lines(t, p)


class Notes(unittest.TestCase):
    def test_names(self):
        self.assertEqual(sk.midi("C4"), 60)
        self.assertEqual(sk.midi("A3"), 57)
        self.assertEqual(sk.midi("Bb2"), sk.midi("A#2"))
        self.assertEqual(sk.name(61), "C#4")
        self.assertEqual(sk.name("Eb5"), "D#5")

    def test_a_bad_name_is_refused(self):
        with self.assertRaises(ValueError):
            sk.midi("H4")

    def test_voicings(self):
        self.assertEqual(sk.voicings("A4 C5 E5 | G4 B4 D5"), [("A4", "C5", "E5"), ("G4", "B4", "D5")])


class Clips(unittest.TestCase):
    def test_line_puts_the_figure_on_each_root(self):
        c = sk.line([("A3", [(0, 0, .75, 110, 0), (5, 7, .5, 90, 4)]), ("F3", [(0, 12, 1, 100, 0)])])
        self.assertEqual(c.bars, 2)
        self.assertEqual(lines(c), ["notes 2 1 1 0.75 110 A3", "notes 2 1 6 0.5 90 E4", "trick 2 1 6 porta 4",
                                    "notes 2 1 17 1 100 F4"])

    def test_notes_written_out(self):
        c = sk.notes([(1, 8, 2, 95, "A4"), (3, 0, 4, 80, ("C5", "E5"))], bars=4)
        self.assertEqual(c.bars, 4)
        self.assertEqual(lines(c), ["notes 2 1 25 2 95 A4", "notes 2 1 49 4 80 C5 E5"])

    def test_then_shifts_the_second_by_the_first_bars(self):
        c = sk.rest(2).then(sk.notes([(0, 0, 1, 100, "A3")]))
        self.assertEqual(c.bars, 3)
        self.assertEqual(lines(c), ["notes 2 1 33 1 100 A3"])

    def test_then_pads_the_drums(self):
        c = sk.drums(1, s3="x" + "." * 15).then(sk.drums(1, s1="x" + "." * 15))
        self.assertEqual(c.hits[3], "x" + "." * 31)
        self.assertEqual(c.hits[1], "." * 16 + "x" + "." * 15)

    def test_layered_clips_keep_both(self):
        a = sk.drums(1, s1="x.......x.......") + sk.drums(1, s1="....o.......o...", s3="..o...o...o...o.")
        self.assertEqual(a.hits[1], "x...o...x...o...")
        self.assertEqual(a.hits[3], "..o...o...o...o.")
        b = sk.held([("A3", "C4")]) + sk.notes([(0, 8, 1, 90, "E5")], bars=2)
        self.assertEqual(b.bars, 2)
        self.assertEqual(len(lines(b)), 2)

    def test_drums_repeat_to_fill(self):
        c = sk.drums(4, s1="x...")
        self.assertEqual(c.hits[1], "x..." * 16)
        with self.assertRaises(ValueError):
            sk.drums(4, s1="x" * 48 + "x.")         # 50 steps don't fill 64

    def test_stabs_picking_held(self):
        ch = sk.voicings("A4 C5 E5 | A4 C5 F5")
        self.assertEqual(lines(sk.stabs(ch)), ["notes 2 1 7 0.5 80 A4 C5 E5", "notes 2 1 15 0.5 70 A4 C5 E5",
                                                "notes 2 1 23 0.5 80 A4 C5 F5", "notes 2 1 31 0.5 70 A4 C5 F5"])
        pick = lines(sk.picking(ch[:1]))
        self.assertEqual([l.split()[-1] for l in pick], ["A4", "C5", "E5", "C5"] * 2)
        self.assertEqual([l.split()[5] for l in pick], ["85", "70"] * 4)
        self.assertEqual(lines(sk.held(ch, every=2, len_=31.5, vel=64)),
                         ["notes 2 1 1 31.5 64 A4 C5 E5", "notes 2 1 33 31.5 64 A4 C5 F5"])

    def test_more_than_sixteen_bars_is_refused(self):
        self.assertEqual(sk.rest(15).then(sk.rest(1)).bars, 16)
        with self.assertRaises(ValueError):
            sk.rest(16).then(sk.rest(1))

    def test_a_clip_of_sixteen_bars_writes_its_steps_past_64(self):
        """patterns hold 256 steps: a note on bar 16, a note of 70 steps (a beat each past 64), a jump to step 253"""
        c = sk.notes([(0, 0, 1, 100, "C3"), (15, 4, 70, 90, "A4")], bars=16).trick(0, "jump", 70)
        self.assertEqual(c.bars, 16)
        self.assertEqual(lines(c), ["notes 2 1 1 1 100 C3", "notes 2 1 245 70 90 A4", "trick 2 1 1 jump 70"])
        with self.assertRaises(ValueError):
            c.trick(0, "jump", 71)
        with self.assertRaises(ValueError):
            c.trick(0, "pulse", 11)
        with self.assertRaises(ValueError):
            sk.weave_pat(5)                                    # (the WEAVE track keeps its four bars)


class Marks(unittest.TestCase):
    def test_a_steps_marks_follow_its_notes(self):
        c = (sk.notes([(1, 4, 1, 100, "C4")], bars=2).lock(sk.at(1, 4), "cut", 40).chance(sk.at(1, 4), "1:2")
             .nudge(sk.at(1, 4), -3).trick(sk.at(1, 4), "skip", 2, mode=1))
        self.assertEqual(lines(c), ["notes 2 1 21 1 100 C4", "lock 2 1 21 cut 40", "chance 2 1 21 1:2",
                                    "nudge 2 1 21 -3", "trick 2 1 21 skip 2:1"])

    def test_a_kits_sound_has_its_own(self):
        c = sk.drums(1, s2="....x...").chance(4, 50, sound=2).trick(4, "flam", 3, sound=2)
        self.assertEqual(lines(c, t=1)[1:], ["chance 1 1 5 50 2", "trick 1 1 5 flam 3 2"])

    def test_marks_move_with_then_and_stay_with_add(self):
        m = sk.rest(1).lock(0, "cut", 10)
        self.assertEqual([x.step for x in sk.rest(2).then(m).marks], [32])
        self.assertEqual(len((m + sk.rest(1).nudge(3, 2)).marks), 2)

    def test_a_layered_step_writes_both_in_order(self):
        """layering a clip's marks onto another's appends them: the host's writes are sequential (the last write to a
        place wins) and one can have side effects (a kit sound's own copies the step's settings first), so two writes
        are kept, never merged: a second lock on a step's knob writes both lines, in the caller's order, which is the
        order the host reads them in"""
        a = sk.rest(1).lock(4, "cut", 10).chance(4, 50)
        b = sk.rest(1).lock(4, "cut", 90).chance(4, 60, sound=2).trick(4, "flam", 3)
        self.assertEqual(lines(a + b), ["lock 2 1 5 cut 10", "chance 2 1 5 50", "lock 2 1 5 cut 90",
                                        "chance 2 1 5 60 2", "trick 2 1 5 flam 3"])
        self.assertEqual(lines(b + sk.rest(1)), lines(b))     # (an empty clip adds nothing)

    def test_what_cannot_be_is_refused(self):
        for bad in (lambda: sk.rest(1).lock(16, "cut", 1),      # past the clip
                    lambda: sk.rest(1).nudge(0, 13),
                    lambda: sk.rest(1).chance(0, 100),      # (the host's first A:B, not always)
                    lambda: sk.rest(1).chance(0, 101),
                    lambda: sk.rest(1).chance(0, "half"),
                    lambda: sk.rest(1).trick(0, "flam", 11)):
            with self.assertRaises(ValueError):
                bad()

    def test_pattern_options(self):
        s = sk.Song("t", "t", 120, "t", band="keys")
        t = s.track(2, "rubber")
        s.part("a", 4, {t: sk.notes([(0, 0, 1, 100, "A2")]).pattern(1, 90, 30)})
        self.assertIn("pat 2 1 16 1 90 30", s.score().splitlines())
        with self.assertRaises(ValueError):
            sk.rest(1).pattern(groove=30)                     # (the scale and note length before it)
        with self.assertRaises(ValueError):
            sk.rest(1).pattern(1) + sk.rest(1).pattern(2)

    def test_options_tell_clips_apart(self):
        s = sk.Song("t", "t", 120, "t", band="keys")
        t = s.track(2, "rubber")
        c = sk.notes([(0, 0, 1, 100, "A2")])
        s.part("a", 4, {t: c})
        s.part("b", 4, {t: c.pattern(2)})
        self.assertIn("scenedef 2 1 2", s.score().splitlines())


def small_song() -> tuple[sk.Song, list[str]]:
    s = sk.Song("t", "a test", 120, project="t", band="keys")
    kit = s.track(1)
    bass = s.track(2, "rubber", level=100)
    keys = s.track(5, "grand")
    one = sk.notes([(0, 0, 1, 100, "A2")])                      # one bar
    a = s.part("a", 4, {kit: sk.drums(4, s1="x..."), bass: one}, about="kick and bass")
    b = s.part("b", 8, {kit: sk.drums(4, s1="x..."), keys: sk.stabs(sk.voicings("A4 C5 E5"))}, mute=[bass])
    s.order(a, b, (a, 2))
    return s, s.score().splitlines()


class Songs(unittest.TestCase):
    def test_tracks_set_up(self):
        _, w = small_song()
        self.assertIn("preset 2 rubber", w)
        self.assertIn("knob 2 level 100", w)
        self.assertIn("preset 5 grand", w)
        self.assertFalse(any(l.startswith("preset 1") for l in w))

    def test_every_pattern_gets_its_length(self):
        """(the pattern left at the host's one-bar default, 2026-11-25)"""
        _, w = small_song()
        self.assertIn("pat 2 1 16", w)                   # the bass's one-bar clip
        self.assertIn("pat 1 1 64", w)
        used = {tuple(l.split()[1:3]) for l in w if l.startswith(("notes ", "hits ", "trick "))}
        lens = {tuple(l.split()[1:3]) for l in w if l.startswith("pat ")}
        self.assertLessEqual(used, lens)

    def test_a_resting_track_gets_an_empty_first_pattern(self):
        _, w = small_song()
        self.assertIn("pat 5 1 64", w)
        self.assertFalse(any(l.startswith(("notes 5 1 ", "hits 5 1 ")) for l in w))
        self.assertIn("pat 5 2 16", w)                   # the stabs, after it
        self.assertIn("scenedef 1 1 1 1 1 1", w)         # a: the kit's P1, the bass's P1, grand resting on its P1
        self.assertIn("scenedef 2 1 1 1 1 2", w)         # b: the same kit clip, grand's stabs

    def test_marks_added_in_another_order_are_another_pattern(self):
        """a clip's lines are its identity: the host applies them in order and one write can change what a later one
        does (a kit sound's own copies the step's settings first), so two clips the same but for the order of their
        marks are two patterns -- the cost of a hand that adds them differently, never the wrong music"""
        a = sk.rest(1).lock(0, "cut", 40).nudge(8, 2).chance(8, 50)
        b = sk.rest(1).chance(8, 50).lock(0, "cut", 40).nudge(8, 2)
        s = sk.Song("t", "t", 120, "songkit", band="keys")
        bass = s.track(2, "rubber")
        s.part("a", 1, {bass: a})
        s.part("b", 1, {bass: b})
        w = s.score().splitlines()
        self.assertEqual([l for l in w if l.startswith("pat 2 ")], ["pat 2 1 16", "pat 2 2 16"])

    def test_different_marks_are_different_patterns(self):
        a = sk.rest(1).lock(0, "cut", 40)
        b = sk.rest(1).lock(0, "cut", 41)
        s = sk.Song("t", "t", 120, "songkit", band="keys")
        bass = s.track(2, "rubber")
        s.part("a", 1, {bass: a})
        s.part("b", 1, {bass: b})
        self.assertEqual(len([l for l in s.score().splitlines() if l.startswith("pat 2 ")]), 2)

    def test_a_place_written_twice_keeps_its_order(self):
        """two locks on one step's knob are two writes and the second one plays, so clips that write them in another
        order are two patterns: sorting a clip's lines would hand both the first one's music"""
        a = sk.rest(1).lock(0, "cut", 10).lock(0, "cut", 90)
        b = sk.rest(1).lock(0, "cut", 90).lock(0, "cut", 10)
        s = sk.Song("t", "t", 120, "songkit", band="keys")
        bass = s.track(2, "rubber")
        s.part("a", 1, {bass: a})
        s.part("b", 1, {bass: b})
        w = s.score().splitlines()
        self.assertEqual(len([l for l in w if l.startswith("pat 2 ")]), 2)
        self.assertIn("scenedef 2 1 2", w)                    # (the second scene plays the second pattern)

    def test_two_spellings_of_one_note_are_one_pattern(self):
        """a pattern is the text the score writes, and Db3 and C#3 write the same line: a song that names one note two
        ways spends no extra pattern of the track's eight"""
        s = sk.Song("t", "t", 120, "songkit", band="keys")
        bass = s.track(2, "rubber")
        s.part("a", 1, {bass: sk.notes([(0, 0, 1, 100, "Db3")])})
        s.part("b", 1, {bass: sk.notes([(0, 0, 1, 100, "C#3")])})
        w = s.score().splitlines()
        self.assertEqual([l for l in w if l.startswith("pat 2 ")], ["pat 2 1 16"])
        self.assertIn("notes 2 1 1 1 100 C#3", w)

    def test_the_same_clip_shares_a_pattern(self):
        s = sk.Song("t", "t", 120, "t", band="keys")
        t = s.track(2, "rubber")
        c = sk.notes([(0, 0, 1, 100, "A2")])
        s.part("a", 4, {t: c})
        s.part("b", 4, {t: sk.notes([(0, 0, 1, 100, "A2")])})     # equal, not the same object
        s.part("c", 4, {t: sk.notes([(0, 0, 1, 100, "C3")])})
        w = s.score().splitlines()
        self.assertEqual([l for l in w if l.startswith("scenedef")], ["scenedef 1 1 1", "scenedef 2 1 1",
                                                                      "scenedef 3 1 2"])

    def test_mutes(self):
        _, w = small_song()
        self.assertIn("scenemute 1 .....", w)
        self.assertIn("scenemute 2 .x...", w)

    def test_song_list_and_its_checks(self):
        _, w = small_song()
        self.assertIn("song 1:4 2:8 1:2", w)
        play = w[w.index("tap PLAY"):]
        self.assertEqual([l for l in play if l.startswith(("expect scene", "bars"))],
                         ["bars 0.5", "expect scene 1", "bars 4", "expect scene 2", "bars 8", "expect scene 1",
                          "bars 2"])
        self.assertIn("# songkit project: t", w)
        self.assertIn("bandnew keys", w)                  # (never projnew: its band is a draw)
        self.assertNotIn("projnew", w)
        self.assertFalse(any(l.startswith(("projsave", "backup")) for l in w))   # (the slot is song_to_unit.py's)

    def test_the_project_and_the_tracks_own(self):
        s = sk.Song("t", "t", 120, "t", band="keys", groove="swing", master={"hi": 46, "comp": 36})
        s.track(2, "rubber", params={"oct": 2}, level=90)
        s.part("a", 1, {})
        w = s.score().splitlines()
        self.assertEqual(w[w.index("bpm 120") + 1:w.index("bpm 120") + 6],
                         ["groove swing", "mst hi 46", "mst comp 36", "preset 2 rubber", "knob 2 level 90"])
        self.assertIn("param 2 oct 2", w)

    def test_the_conductor_and_the_fx(self):
        s = sk.Song("t", "t", 120, "t", band="keys")
        kit = s.track(1)
        cond = s.track(sk.COND, e2=3)
        s.track(sk.FX1, engine="delay", e1=80)
        s.part("a", 4, {kit: sk.drums(1, s1="x..."), cond: sk.held(sk.voicings("A3 C4 E4"), len_=16)}, mute=[])
        w = s.score().splitlines()
        self.assertIn("knob 9 e2 3", w)
        self.assertEqual(w[w.index("knob 11 engine delay") + 1], "knob 11 e1 80")
        self.assertIn("notes 9 1 1 16 70 A3 C4 E4", w)
        self.assertIn("scenedef 1 1 1 1 1 1 1 1 1 1", w)     # T1..T8 and COND: no FX in a scene
        self.assertIn("scenemute 1 .........", w)
        with self.assertRaises(ValueError):
            s.part("b", 4, {s.tracks[2]: sk.rest(1)})

    def test_a_ninth_pattern_is_refused(self):
        s = sk.Song("t", "t", 120, "t", band="keys")
        t = s.track(2, "rubber")
        for i in range(9):
            s.part(str(i), 1, {t: sk.notes([(0, 0, 1, 100, 40 + i)])})
        with self.assertRaises(ValueError):
            s.score()

    def test_a_track_twice_is_refused(self):
        s = sk.Song("t", "t", 120, "t", band="keys")
        s.track(2)
        with self.assertRaises(ValueError):
            s.track(2)


HOST = ROOT / "build/app/host/reson8_host"


def host_numbers(*names: str) -> dict[str, int]:
    """the host's own numbers for parameters (its `paramno`)"""
    with tempfile.TemporaryDirectory() as d:
        (Path(d) / "n.xy").write_text("wait 100\nparamno " + " ".join(names) + "\n")
        r = subprocess.run([str(HOST), str(Path(d) / "n.xy"), d], capture_output=True, text=True, timeout=120)
    assert r.returncode == 0, (r.stdout + r.stderr)[-300:]
    return {f[1]: int(f[2]) for f in (l.split() for l in r.stdout.splitlines()) if f and f[0] == "pn"}


def run_host(score: str, expects: dict[str, list[str]] | None = None) -> str:
    """the score played on the host, each key of `expects` a line of the score followed by lines to run after it"""
    for at, extra in (expects or {}).items():
        assert at in score, at
        score = score.replace(at + "\n", at + "\n" + "\n".join(extra) + "\n", 1)
    with tempfile.TemporaryDirectory() as d:
        (Path(d) / "t.xy").write_text(score)
        r = subprocess.run([str(HOST), str(Path(d) / "t.xy"), d], capture_output=True, text=True, timeout=300)
    assert r.returncode == 0 and "FAIL" not in r.stdout, (r.stdout + r.stderr)[-1200:]
    return r.stdout


@unittest.skipUnless(HOST.exists(), "no host simulator (make host)")
class ParamNumbers(unittest.TestCase):
    def test_the_host_gives_a_names_number(self):
        """paramno NAME...: the host's own number for a parameter (synth.h's TP_*, a kit key's dK.NAME and dK.k5..k8,
        the names appended past the low cut and its alias hpf), so a lane's row is found by the host's numbering and
        songkit keeps no order of its own: each number is the one a value written by name reads back by"""
        names = ["cut", "lowcut", "hpf", "fine", "rup", "fxmode", "m2loop", "d3.decay", "d1.k5", "d11.fdecay", "s1x4"]
        with tempfile.TemporaryDirectory() as d:
            (Path(d) / "m.xy").write_text("wait 100\nmodtargets 2\nparamno " + " ".join(names) + "\n")
            r = subprocess.run([str(HOST), str(Path(d) / "m.xy"), d], capture_output=True, text=True, timeout=120)
        self.assertEqual(r.returncode, 0, (r.stdout + r.stderr)[-400:])
        ntp = len([l for l in r.stdout.splitlines() if l.startswith("mt ")])
        self.assertGreater(ntp, 300)
        pn = {f[1]: int(f[2]) for f in (l.split() for l in r.stdout.splitlines()) if f and f[0] == "pn"}
        self.assertEqual(sorted(pn), sorted(names), "paramno: one pn line a name, its number")
        self.assertEqual(pn["s1x4"], ntp - 1)                  # (the last of the parameters: Insert 1's six end it)
        self.assertEqual(pn["d11.fdecay"], ntp - 7)            # (the last before Insert 1's six)
        self.assertEqual(pn["m2loop"], ntp - 29)               # (TP_DFE0 - 1, the last before the drums' filter envelopes)
        self.assertEqual(pn["hpf"], pn["lowcut"])               # (the low cut's two names, one number)
        self.assertLess(pn["fine"], pn["rup"])
        self.assertTrue(all(0 <= v < ntp for v in pn.values()), pn)
        run_host("wait 100\n" + "".join(f"param 2 {n} {40 + i}\nexpect par2.{pn[n]} {40 + i}\n"
                                        for i, n in enumerate(names) if n not in ("hpf", "d3.decay", "d1.k5", "d11.fdecay"))
                 + "".join(f"param 1 {n} {60 + i}\nexpect par1.{pn[n]} {60 + i}\n"
                           for i, n in enumerate(names) if n in ("d3.decay", "d1.k5", "d11.fdecay")))
        run_host("wait 100\nparam 2 lowcut 55\nexpect par2.%d 55\n" % pn["hpf"])
        run_host("wait 100\nparam 2 hpf 56\nexpect par2.%d 56\n" % pn["lowcut"])

    def test_an_unknown_name_is_refused(self):
        with tempfile.TemporaryDirectory() as d:
            (Path(d) / "m.xy").write_text("wait 100\nparamno cut nosuchknob\n")
            r = subprocess.run([str(HOST), str(Path(d) / "m.xy"), d], capture_output=True, text=True, timeout=120)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("nosuchknob", r.stdout + r.stderr)


@unittest.skipUnless(HOST.exists(), "no host simulator (make host)")
class TheHost(unittest.TestCase):
    """which host answers: its tables are the ones a score is checked against, so an old binary is refused"""

    def test_a_host_older_than_the_app_is_refused(self):
        """the names, numbers and targets come from the build on the unit: a simulator older than the app's source
        answers from another build's tables (loom_dump's own rule, its SOURCES), so names() refuses it"""
        with tempfile.TemporaryDirectory() as d:
            old = Path(d) / "reson8_host"
            shutil.copy2(HOST, old)
            old.chmod(0o755)
            t = (ROOT / "app/project.c").stat().st_mtime - 100
            os.utime(old, (t, t))
            sk.names.cache_clear()
            was, sk.HOST = sk.HOST, old
            try:
                with self.assertRaisesRegex(RuntimeError, "build.sh --host"):
                    sk.names()
            finally:
                sk.HOST = was
                sk.names.cache_clear()
        self.assertFalse(sk.stale(sk.HOST), "the host built now is older than the app's source")

    def test_a_probe_the_host_answers_short_is_refused(self):
        """the MOD probe reads the host's answers: a run that names no number for a lane's parameter (a crash, a
        changed word) fails saying which, not as a project whose lanes are somewhere else"""
        with tempfile.TemporaryDirectory() as d:
            stub = Path(d) / "reson8_host"
            stub.write_text("#!/usr/bin/env python3\n"
                            "import os, sys\n"
                            "score = open(sys.argv[1]).read()\n"
                            "if 'names' in score.split():\n"
                            f"    os.execv({str(HOST)!r}, [{str(HOST)!r}] + sys.argv[1:])\n"
                            "for p in range(18):\n"
                            "    print(f'mt {p} 1 0 0 0 0 127 0 {p} T2 row{p}')\n"
                            "print('pn cut 17')\n"
                            "print('ok lanes == 1')\n"
                            "print('ok lanes == 1')\n")
            stub.chmod(0o755)
            s = sk.Song("t", "t", 120, "songkit", band="keys")
            bass = s.track(2, "rubber")
            s.part("a", 1, {bass: sk.notes([(0, 0, 1, 100, "A2")])},
                   mod=sk.mod_pat(4, 4, sk.lane(bass, "cut", steps={0: 40}), sk.lane(bass, "res", steps={0: 40})))
            s.order(s.parts[0])
            sk.names.cache_clear()
            was, sk.HOST = sk.HOST, stub
            try:
                with self.assertRaisesRegex(RuntimeError, "paramno.*res|res.*paramno"):
                    s.score()
            finally:
                sk.HOST = was
                sk.names.cache_clear()


@unittest.skipUnless(HOST.exists(), "no host simulator (./build.sh --host)")
class OnTheHost(unittest.TestCase):
    def test_the_host_takes_every_line(self):
        """a song with each kind of line songkit writes, played to its end with every scene check passing"""
        s = sk.Song("t", "t", 120, "songkit", band="keys", groove="swing", master={"hi": 46})
        kit = s.track(1)
        bass = s.track(2, "rubber", params={"oct": 1}, level=90)
        keys = s.track(5, "grand")
        beat = (sk.drums(1, s1="x...", s2="....x.......x...").chance(4, "1:2", sound=2).trick(12, "flam", 3, sound=2)
                .nudge(12, 2))
        line = sk.line([("A2", [(0, 0, .75, 110, 0), (4, 7, 1.25, 100, 4)])]).lock(4, "cut", 40).pattern(1, 90, 20)
        a = s.part("a", 2, {kit: beat, bass: line}, mute=[keys])
        b = s.part("b", 2, {kit: beat, keys: sk.stabs(sk.voicings("A4 C5 E5")).trick(6, "skip", 1, mode=0)})
        s.order(a, b)
        with tempfile.TemporaryDirectory() as d:
            (Path(d) / "t.xy").write_text(s.score())
            r = subprocess.run([str(HOST), str(Path(d) / "t.xy"), d], capture_output=True, text=True, timeout=300)
        self.assertEqual(r.returncode, 0, (r.stdout + r.stderr)[-800:])
        self.assertNotIn("FAIL", r.stdout)
        self.assertEqual(r.stdout.count("ok scene =="), 2)


class PatternWide(unittest.TestCase):
    """Euclid, a drum's own length and the play direction belong to a whole pattern: written after its steps, kept
    apart from other clips', never shifted by then()"""

    def test_the_lines(self):
        beat = sk.drums(1, s1="x...", s9="x.x.").euclid(3, 3, 8, 1, 90).drum_len(9, 3)
        self.assertEqual(lines(beat, 1)[-2:], ["euc 1 1 3 3 8 1 90", "dlen 1 1 9 3"])
        arp = sk.notes([(0, 0, 1, 100, "A2")]).direction("pingpong").euclid(1, 5, note="E3")
        self.assertEqual(lines(arp)[-2:], ["euc 2 1 1 5 0 0 0 52", "pdir 2 1 pingpong"])
        self.assertNotIn("pdir", " ".join(lines(arp.direction("forward"))))

    def test_they_tell_clips_apart_and_join_where_they_agree(self):
        a = sk.drums(1, s1="x...")
        self.assertNotEqual(sk.Song._key(a), sk.Song._key(a.drum_len(1, 3)))
        both = a.euclid(3, 3, 8) + sk.drums(1, s2="....x...").euclid(3, 3, 8).drum_len(2, 5)
        self.assertEqual((dict(both.eucs), dict(both.dlens)), ({3: (3, 8, 0, 0, None)}, {2: 5}))
        with self.assertRaises(ValueError):
            a.euclid(3, 3, 8) + a.euclid(3, 5, 8)
        with self.assertRaises(ValueError):
            a.direction("reverse") + a.direction("random")
        with self.assertRaises(ValueError):
            a.drum_len(1, 3).then(a)

    def test_what_cannot_be_is_refused(self):
        a = sk.drums(1, s1="x...")
        for bad in (lambda: a.euclid(12, 3), lambda: a.euclid(1, 9, 8), lambda: a.euclid(1, 3, 65),
                    lambda: a.euclid(2, 3, note="C3"), lambda: a.euclid(1, 3, note="C3"),
                    lambda: a.euclid(1, 3).euclid(1, 4), lambda: a.drum_len(1, 255),
                    lambda: sk.notes([(0, 0, 1, 100, "A2")]).drum_len(1, 3), lambda: a.direction("sideways")):
            with self.assertRaises(ValueError):
                bad()

    def test_a_scene_with_no_pattern_and_a_group(self):
        s = sk.Song("t", "t", 120, "t", band="keys")
        kit = s.track(1)
        bass = s.track(2, "rubber", params={"oct": 1}, group="drums")
        keys = s.track(5, "grand")
        a = s.part("a", 1, {kit: sk.drums(1, s1="x..."), bass: sk.notes([(0, 0, 1, 100, "A2")])}, stop=[keys])
        b = s.part("b", 1, {keys: sk.stabs(sk.voicings("A4 C5 E5"))}, stop=[bass], mute=[kit])
        s.order(a, b)
        w = s.score().splitlines()
        self.assertIn("group 2 drums", w)
        self.assertIn("scenedef 1 1 1 1 1 -", w)
        self.assertIn("scenedef 2 1 - 1 1 1", w)
        self.assertIn("pat 5 1 16", w)                   # (never resting: no empty P1 before the stabs)
        with self.assertRaises(ValueError):
            s.part("c", 1, {keys: sk.rest()}, stop=[keys])
        with self.assertRaises(ValueError):
            s.track(3, "grand", group="bass")
        t = sk.Song("t", "t", 120, "t", band="keys")
        t.track(1, group="melodic")
        t.order(t.part("a", 1, {}))
        with self.assertRaises(ValueError):
            t.score()


@unittest.skipUnless(HOST.exists(), "no host simulator (make host)")
class PatternWideOnTheHost(unittest.TestCase):
    def test_saved_and_dumped(self):
        """the project the score makes, saved and dumped: each new line is in the store as written"""
        s = sk.Song("t", "t", 120, "t", band="keys")
        kit = s.track(1)
        bass = s.track(2, "rubber", params={"oct": 1}, group="melodic")
        keys = s.track(5, "grand")
        beat = sk.drums(1, s1="x...", s9="x.x.").euclid(3, 3, 8, 1, 90).drum_len(9, 3)
        arp = sk.notes([(0, 0, 1, 100, "A2"), (0, 4, 1, 100, "C3")]).direction("pingpong").euclid(1, 5, 16, note="E3")
        a = s.part("a", 2, {kit: beat, bass: arp}, stop=[keys])
        b = s.part("b", 2, {kit: beat, keys: sk.stabs(sk.voicings("A4 C5 E5"))}, stop=[bass])
        s.order(a, b)
        with tempfile.TemporaryDirectory() as d:
            out = run_host(s.score(), {"expect tempo 120": ["projsave 1", "wait 100", f"dump {d}/t.dump 1"]})
            dump = (Path(d) / "t.dump").read_text().splitlines()
        self.assertEqual(out.count("ok scene =="), 2)
        for want in ("T1 P1 dlen d9 3", "T1 P1 euc d3 3/8+1 v90", "T2 P1 dir pingpong", "T2 P1 euc 5/16 E3",
                     "T2 group melodic"):
            self.assertIn(want, dump)
        self.assertTrue(any(l.startswith("scene 1 patterns T1 1 T2 1 T3 1 T4 1 T5 - ") for l in dump), dump)
        self.assertTrue(any(l.startswith("scene 2 patterns T1 1 T2 - ") for l in dump), dump)


def typed_song() -> tuple[sk.Song, dict[str, sk.Track], dict[str, sk.Clip]]:
    """every typed field once"""
    s = sk.Song("t", "t", 120, "songkit", band="keys", groove="swing", loop=True,
                master=sk.Master(eq=(60, None, 70), clip=40, fx=sk.Slot("tape", 50, 60, 70, 30), perc=64,
                                 comp=30, pump=sk.Pump(40, 1, 50, True), level=100),
                setup=sk.Setup("on", "2", "replace", "end"))
    kit = s.track(1, mix="wet", mixk=[2, 4])
    bass = s.track(2, "rubber", lowcut=30, insert1=sk.Slot("drive", 40, 50, mix=60),
                   insert2=sk.Slot("tremolo", 30, 40, 50, 80, extras=(10,)), mix="mute")
    keys = s.track(5, "grand")
    cond = s.track(sk.COND)
    fx1 = s.track(sk.FX1, fx=sk.Slot("delay", 70, 40, 30, 90, extras=(50,)))
    fx2 = s.track(sk.FX2, fx=sk.Slot("plate", 60, 50, 40, 80))
    a = sk.notes([(0, 0, 1, 100, "A2"), (0, 8, 1, 100, "C3")], bars=1).record_quant(50)
    b = sk.notes([(0, 4, 1, 100, "E3")], bars=1)
    c = sk.woven(a, b, "rhythm")
    chords = sk.held([("A4", "C5")])
    s.song_clips = (a, b, c)                          # type: ignore[attr-defined]
    wv = sk.weave_pat(2, (0, "1,2", 4), (8, ["c", 5], 2))
    p1 = s.part("a", 2, {kit: sk.drums(1, s1="x..."), bass: a, keys: chords}, kmute={1: [2, 3]},
                cond=sk.Conductor("A", "minor", 2), weave=wv)
    p2 = s.part("b", 2, {kit: sk.drums(1, s1="x..."), bass: c, keys: chords}, kmute={},
                cond=sk.Conductor(scale="dorian", degree=-1))
    keys.weave = (bass, a, "bars")
    s.order(p1, p2)
    s.solo = [bass]
    return s, {"kit": kit, "bass": bass, "keys": keys, "cond": cond, "fx1": fx1, "fx2": fx2}, {"a": a, "b": b, "c": c}


class Typed(unittest.TestCase):
    def assertBlock(self, w, block):
        """the lines of `block` one after another somewhere in w"""
        i = w.index(block[0])
        self.assertEqual(w[i:i + len(block)], block)

    def test_slots_write_the_places_knobs(self):
        s, _, _ = typed_song()
        w = s.score().splitlines()
        self.assertBlock(w, ["preset 2 rubber", "knob 2 lowcut 30", "knob 2 ctype drive", "knob 2 camt 40",
                             "knob 2 ctone 50", "knob 2 cmix 60", "knob 2 i2ef tremolo", "knob 2 i2k1 30",
                             "knob 2 i2k2 40", "knob 2 i2k3 50", "knob 2 i2mix 80", "knob 2 i2x1 10", "mix 2 mute"])
        self.assertBlock(w, ["knob 11 engine delay", "knob 11 e1 70", "knob 11 e3 40", "knob 11 e4 30",
                             "knob 11 level 90", "knob 11 e2 50"])
        self.assertBlock(w, ["knob 12 engine plate", "knob 12 e1 60", "knob 12 e2 50", "knob 12 e3 40",
                             "knob 12 level 80"])
        self.assertBlock(w, ["mix 1 wet", "mixk 1 2 4"])

    def test_the_sends_slots_come_before_the_masters_lines(self):
        """any mst line resets the effects pool and places FX 1 and FX 2 at their default sizes, so a longer delay
        time written after it would find no contiguous run of blocks"""
        s, _, _ = typed_song()
        w = s.score().splitlines()
        self.assertLess(w.index("knob 11 e1 70"), w.index("mst lo 60"))
        self.assertLess(w.index("knob 12 e1 60"), w.index("mst lo 60"))
        self.assertEqual(w.count("knob 11 e1 70"), 1)

    def test_the_master_in_parts(self):
        s, _, _ = typed_song()
        w = s.score().splitlines()
        i = w.index("mst lo 60") - 2
        self.assertEqual(w[i + 2:i + 17], ["mst lo 60", "mst hi 70", "mst clip 40", "mst color tape", "mst camount 50",
                                          "mst ctone 60", "mst ck3 70", "mst cmix 30", "mst perc 64", "mst comp 30",
                                          "mst pump 40", "mst pumpby t1", "mst release 50", "mst accent on",
                                          "mst level 100"])
        self.assertEqual(w[i + 17:i + 21], ["metronome on", "countin 2", "recmode replace", "sceneat end"])

    def test_the_raw_master_dict_still_works(self):
        s = sk.Song("t", "t", 120, "t", band="keys", master={"hi": 46, "pumpby": "kick", "color": "tape"})
        s.track(2, "rubber")
        s.part("a", 1, {})
        self.assertIn("mst pumpby kick", s.score().splitlines())

    def test_a_pattern_and_the_weave(self):
        s, _, _ = typed_song()
        w = s.score().splitlines()
        self.assertIn("quant 2 1 50", w)
        self.assertIn("weave 2 3 1 2 rhythm", w)          # (a, b, then the woven one; no pat line for it)
        self.assertNotIn("pat 2 3 16", w)
        self.assertBlock(w, ["wvpat 1 64", "wvpat 2 32", "wvstep 2 1 1,2 4", "wvstep 2 9 c,5 2"])   # (P1 empty: scene b plays none)
        self.assertIn("weaveset 5 2 1 bars", w)
        self.assertIn("sceneweave 1 2", w)
        self.assertFalse(any(l.startswith("sceneweave 2") for l in w))
        self.assertIn("songloop 1", w)

    def test_scene_state_and_the_ending_on_scene_1(self):
        s, _, _ = typed_song()
        w = s.score().splitlines()
        sd = [i for i, l in enumerate(w) if l.startswith("scenedef")]
        self.assertEqual(len(sd), 3)                      # (scene 1 once more at the end)
        self.assertEqual(w[sd[0]], w[sd[2]])
        self.assertEqual(w[sd[0] - 5:sd[0]], ["knob 9 e2 9", "condscale minor", "conddeg 2", "wait 20", "kmute 1 2 3"])
        self.assertEqual(w[sd[1] - 4:sd[1]], ["condscale dorian", "conddeg -1", "wait 20", "kmute 1 none"])
        self.assertEqual(w[sd[2] - 4:sd[2]], ["condscale minor", "conddeg 2", "wait 20", "kmute 1 2 3"])
        self.assertIn("conddeg 2", w[sd[1] + 1:sd[2]])    # (scene 1's own state set again before it)
        self.assertLess(sd[2], w.index("song 1:2 2:2"))

    def test_a_song_without_them_writes_no_scene_state(self):
        _, w = small_song()
        self.assertEqual(len([l for l in w if l.startswith("scenedef")]), 2)
        self.assertFalse(any(l.startswith(("kmute", "condscale", "conddeg", "mix ", "mixk", "wv", "solo")) for l in w))

    def test_solo_is_a_gesture_after_the_songs_lines(self):
        s, _, _ = typed_song()
        w = s.score().splitlines()
        self.assertGreater(w.index("solo 2"), [i for i, l in enumerate(w) if l.startswith("# ----")][0])
        self.assertLess(w.index("solo 2"), w.index("tap HOME"))

    def test_misspelt_names_fail_at_the_build_with_the_nearest(self):
        def song(**kw) -> sk.Song:
            s = sk.Song("t", "t", 120, "t", band=kw.pop("band", "keys"), groove=kw.pop("groove", None),
                        master=kw.pop("master", {}))
            t = s.track(2, kw.pop("preset", "rubber"), **kw.pop("knobs", {}))
            s.part("a", 1, {t: kw.pop("clip", sk.rest(1))})
            return s
        for bad, fragment in ((dict(knobs={"cutof": 40}), "no knob 'cutof'; nearest: cut"),
                              (dict(knobs={"ctype": "drve"}), "no insert 'drve'; nearest: drive"),
                              (dict(knobs={"ftype": "ladd"}), "no value 'ladd'"),
                              (dict(groove="swin"), "no groove 'swin'; nearest: swing"),
                              (dict(band="kays"), "no band 'kays'; nearest: keys"),
                              (dict(preset="rubbr"), "no preset 'rubbr'"),
                              (dict(master={"colour": 4}), "no mst 'colour'"),
                              (dict(master={"color": "tap"}), "no master 'tap'"),
                              (dict(clip=sk.rest(1).trick(0, "flm", 3)), "T2 pattern 1 step 1 trick: no trick 'flm'"),
                              (dict(clip=sk.rest(1).lock(2, "cutt", 3)), "T2 pattern 1 step 3 lock: no knob 'cutt'"),
                              (dict(clip=sk.rest(1).pattern("7")), "no padscale '7'")):
            with self.assertRaises(ValueError, msg=fragment) as cm:
                song(**bad).score()
            self.assertIn(fragment, str(cm.exception))
            self.assertIn("songkit:", str(cm.exception))

    def test_each_place_checks_its_own_list(self):
        s = sk.Song("t", "t", 120, "t", band="keys")
        s.track(2, "rubber", insert1=sk.Slot("tremolo", 4, 80, 30, mix=100, extras=(0,)))   # (the catalog is Insert 1's
        s.part("a", 1, {})                                                                    #  too since landing 3 of 90)
        self.assertIn("knob 2 s1k3 30", s.score())
        s = sk.Song("t", "t", 120, "t", band="keys")
        s.track(2, "rubber", insert1=sk.Slot("wah"))
        s.part("a", 1, {})
        with self.assertRaisesRegex(ValueError, "T2 insert1 effect: no insert 'wah'"):
            s.score()
        s = sk.Song("t", "t", 120, "t", band="keys")
        s.track(2, "rubber", insert2=sk.Slot("tremolo"), insert1=sk.Slot("drive", 1, 2, mix=3))
        s.track(sk.FX1, fx=sk.Slot("tremolo"))
        s.part("a", 1, {})
        with self.assertRaisesRegex(ValueError, "T11 fx effect: no fx 'tremolo'"):
            s.score()

    def test_a_place_without_the_field_is_refused(self):
        s = sk.Song("t", "t", 120, "t", band="keys")
        s.track(sk.FX1, fx=sk.Slot("chorus", mode=2))           # (a send keeps no mode byte: the reverb's is an extra)
        s.part("a", 1, {})
        with self.assertRaisesRegex(ValueError, "no mode"):
            s.score()
        for bad in (lambda: sk.Song("t", "t", 1, "t", "keys").track(sk.FX1, insert1=sk.Slot("drive")),
                    lambda: sk.Song("t", "t", 1, "t", "keys").track(2, fx=sk.Slot("delay")),
                    lambda: sk.Song("t", "t", 1, "t", "keys").track(2, mix="loud"),
                    lambda: sk.Song("t", "t", 1, "t", "keys").track(2, mixk=[12]),
                    lambda: sk.Song("t", "t", 1, "t", "keys").part("a", 1, {}, kmute={5: [1]}),
                    lambda: sk.rest(1).record_quant(101),
                    lambda: sk.woven(sk.rest(1), sk.rest(1), "mix"), lambda: sk.weave_pat(1, (0, "9", 4))):
            with self.assertRaises(ValueError):
                bad()

    def test_the_trick_names_are_the_hosts(self):
        listing = sk.names().kind["trick"]
        self.assertFalse(hasattr(sk, "TRICKS"))
        self.assertIn("flam", listing)
        self.assertIn("skiplock", listing)

    def test_the_weave_rules_are_the_hosts(self):
        src = (ROOT / "app/host.c").read_text()
        m = re.search(r'RN2\[NWV\] = \{([^}]*)\}', src)
        self.assertIsNotNone(m)
        self.assertEqual(tuple(re.findall(r'"(\w+)"', m[1])), sk.WEAVE_RULES)


class Fixes(unittest.TestCase):
    def synth(self, **kw):
        s = sk.Song("t", "t", 120, "t", band="keys")
        s.track(1)
        s.track(2, "rubber", **kw)
        s.part("a", 1, {})
        return s

    def test_a_synth_tracks_insert2_refuses_the_voice_effects(self):
        self.assertEqual(sk.names().kind["voicefx"], ["ring", "tape"])
        for kw in (dict(insert2=sk.Slot("tape")), dict(i2ef="ring")):
            with self.assertRaisesRegex(ValueError, r"T2 insert2: '(tape|ring)' is not offered on a synth track's Insert 2"):
                self.synth(**kw).score()
        self.synth(insert2=sk.Slot("tremolo")).score()            # (the rest of the catalog is)
        self.synth(insert1=sk.Slot("tape")).score()               # (Insert 1 has tape: its own list)
        k = sk.Song("t", "t", 120, "t", band="keys")              # a kit's Insert 2 has the whole catalog
        k.track(1, insert2=sk.Slot("tape", 40))
        k.part("a", 1, {})
        self.assertIn("knob 1 i2ef tape", k.score().splitlines())

    def test_a_line_the_host_could_not_read_is_refused(self):
        """the host copies a script's line into a 512-byte buffer (host.c words): a longer one is cut, and what it held
        is silently not there -- so score() refuses one rather than writing it"""
        s = sk.Song("t", "t", 120, "t", band="keys")
        t = s.track(2, "rubber", params={"oct": 2})
        a = s.part("a", 1, {t: sk.notes([(0, 0, 1, 100, "A2")])})
        s.order(*[a] * 200)                                                      # (a song line of 200 entries)
        with self.assertRaisesRegex(ValueError, "past the 511 the host reads"):
            s.score()

    def test_a_preset_is_written_as_one_word(self):
        """the host's preset line takes the name's first word and the first preset holding it: "koi rain" loaded koi
        drops (2026-12-09), so a name is written with _ for its spaces, which the host reads back as spaces"""
        s = sk.Song("t", "t", 120, "t", band="keys")
        s.track(3, "koi rain")
        s.part("a", 1, {})
        self.assertIn("preset 3 koi_rain", s.score().splitlines())

    def test_a_step_holds_one_event_of_four_notes(self):
        """the host's notes line replaces what a step holds and keeps SN notes, a second chance replaces the first:
        arcade's, dusk_dub's and funk_strut's second event on a step had silenced the first (2026-12-09)"""
        sk.notes([(0, 0, 1, 100, ("C4", "E4", "G4", "B4"))])                    # (four: a step's all)
        for bad in (lambda: sk.notes([(0, 0, 1, 100, ("C4", "E4", "G4", "B4", "D5"))]),
                    lambda: sk.notes([(0, 0, 1, 100, "C4"), (0, 0, 1, 100, "G4")]),
                    lambda: sk.notes([(0, 0, 1, 100, "C4")]) + sk.notes([(0, 0, 1, 100, "G4")]),
                    lambda: sk.rest(1).chance(4, "1:2").chance(4, "2:2")):
            with self.assertRaises(ValueError):
                bad()
        sk.drums(1, s2="....x...").chance(4, 50, sound=2).chance(4, 60, sound=3)   # (a kit's sounds: each its own)

    def test_a_note_sounding_under_a0_is_refused(self):
        """a bass preset sounds two octaves under the key: a bass written where it sounds, with no oct 2, went under
        20 Hz (long_exposure's rubber, 2026-12-09)"""
        for params, ok in (({}, False), ({"oct": 2}, True)):
            s = sk.Song("t", "t", 120, "t", band="keys")
            t = s.track(2, "rubber", params=params)
            s.part("a", 1, {t: sk.notes([(0, 0, 4, 100, "F1")])})
            if ok:
                s.score()
            else:
                with self.assertRaisesRegex(ValueError, "F1 sounds F-1, under A0"):
                    s.score()

    def test_a_numeric_parameter_needs_no_padding(self):
        """a parameter may be its number, and 016 is 16's: the score writes the short form, so a line full of them fits
        what the host reads (and two clips that lock one knob by two spellings are one pattern)"""
        a = sk.rest(1).lock(0, "0000000016", 40)
        b = sk.rest(1).lock(0, "16", 40)
        self.assertEqual(lines(a), lines(b))
        self.assertEqual(lines(a), ["lock 2 1 1 16 40"])
        s = sk.Song("t", "t", 120, "t", band="keys")
        bass = s.track(2, "rubber")
        s.part("a", 1, {bass: a})
        s.part("b", 1, {bass: b})
        self.assertEqual([l for l in s.score().splitlines() if l.startswith("pat 2 ")], ["pat 2 1 16"])

    def test_descriptive_text_cannot_become_a_command(self):
        """the score's title, abouts and track line are comments every physical line of: a word longer than the width is
        cut, an author's own newline is followed, and a line that would begin with the project's marker is refused --
        the host reads a line in 20 KB and would read the rest of a longer one as another command, and song_to_unit.py
        takes the first project marker it sees"""
        long_word = sk.comments("a" * 900)
        self.assertEqual(len(long_word), 3)
        self.assertTrue(all(l.startswith("# ") and len(l) <= 402 for l in long_word))
        self.assertEqual(sk.comments("first\nknob 2 cut 1"), ["# first", "# knob 2 cut 1"])
        for bad in ("a" * 398 + " songkit project: other",                    # (the last chunk)
                    "a" * 398 + " songkit project: other " + "z" * 500):        # (a middle one)
            with self.assertRaisesRegex(ValueError, "may not begin with"):
                sk.comments(bad)
        self.assertEqual(sk.first_tap(["# a", "# ---- prose", "wait 100", "tap HOME", "tap PLAY"]), 3)
        s = sk.Song("t", "t", 120, "t", band="keys", about=("x" * 1200, "second"))
        s.track(1, about="y" * 900)
        s.part("a", 1, {}, about="z" * 900)
        s.order(s.parts[0])
        w = s.score().splitlines()
        self.assertEqual(sum(l.startswith(sk.PROJECT) for l in w), 1)          # (one marker: the project's)
        self.assertTrue(all(len(l) <= 402 for l in w if l.startswith("#")))

    def test_a_padded_key_keeps_its_place_in_the_order(self):
        """two spellings of one parameter's number are two writes, in the order the caller gave them (a map that merged
        them would keep the first's place with the last's value, and the host would read the wrong one)"""
        s = sk.Song("t", "t", 120, "t", band="keys")
        s.track(1)
        s.track(2, "rubber", params={"00": 1, "engine": 2, "0": 3})
        s.part("a", 1, {})
        w = s.score().splitlines()
        self.assertEqual([l for l in w if l.startswith("param 2 ")], ["param 2 0 1", "param 2 engine 2", "param 2 0 3"])
        out = run_host(s.score(), {"tap HOME": ["expect par2.engine 3"]})
        self.assertIn("ok par2.engine == 3", out)

    def test_a_numeric_parameter_takes_its_value_by_name(self):
        """the host's parameter numbers are its knobs' own: a map naming the engine "000" takes "kit" as its value (the
        host reads 1), and an FX track's numeric engine is the FX catalog's, which songkit leaves to the host"""
        s = sk.Song("t", "t", 120, "t", band="keys")
        s.track(1)
        s.track(2, "rubber", **{"000": "kit"})
        s.part("a", 1, {})
        self.assertIn("knob 2 0 kit", s.score().splitlines())
        f = sk.Song("t", "t", 120, "t", band="keys")
        f.track(2, "rubber")
        f.track(sk.FX1, engine=11)                     # (a delay's id: efx.c, not a synth engine's)
        f.part("a", 1, {})
        self.assertIn("knob 11 engine 11", f.score().splitlines())

    def test_a_parameter_number_the_host_has_not_is_refused(self):
        """a number stands for a parameter only if the host has one there: a lock, a knob or a lane on 9999 says so
        rather than looping or reaching the host as a parameter it would read as another"""
        with self.assertRaisesRegex(ValueError, "the host has no parameter 9999"):
            sk.check_param("9999", "a lock")
        s = sk.Song("t", "t", 120, "t", band="keys")
        s.track(1)
        s.track(2, "rubber", **{"9999": 40})
        s.part("a", 1, {})
        with self.assertRaisesRegex(ValueError, "the host has no parameter 9999"):
            s.score()

    def test_a_kit_keys_number_is_its_parameter(self):
        """the host numbers a kit key's knobs among the parameters (d1.cut is 65) though its listing calls them kitknob
        names: a lock, a knob, a raw param or a lane may write that number, and the host reads the step's lock"""
        n = sk.param_no("d1.cut")
        s = sk.Song("t", "t", 120, "songkit", band="keys")
        kit = s.track(1)
        s.part("a", 1, {kit: sk.drums(1, s1="x...").lock(0, str(n), 40)})
        s.order(s.parts[0])
        self.assertIn(f"lock 1 1 1 {n} 40", s.score().splitlines())
        out = run_host(s.score(), {"tap HOME": [f"expect lock 1 1 1 {n} 40"]})
        self.assertIn(f"ok lock 1 1 1 {n}: 40", out)
        i2ef = sk.param_no("i2ef")                           # (a padded key is the number the score writes)
        t = sk.Song("t", "t", 120, "t", band="keys")
        t.track(1)
        t.track(2, "rubber", **{"0" * 550 + str(i2ef): "tape"})
        t.part("a", 1, {})
        with self.assertRaisesRegex(ValueError, "not offered on a synth track's Insert 2"):
            t.score()

    def test_a_listing_without_a_kind_says_to_rebuild_the_host(self):
        with self.assertRaisesRegex(RuntimeError, "lists no .*rebuild the host"):
            sk.Names("knob cut\nvalue ftype ladder\n")

    def test_a_numeric_engine_is_the_one_the_host_names(self):
        """the engine knob and a raw param take the panel's number as well as the name, and the host's `names` says
        which engine a number is: a track told it is the kit by a number offers Insert 2's whole catalog, and one told
        it is a synth refuses the voice effects, whatever the spelling"""
        num = {nm: n for n, nm in sk.names().engine.items()}
        self.assertEqual(num["kit"], 1)
        s = sk.Song("t", "t", 120, "t", band="keys")
        s.track(1, engine=num["kit"], insert2=sk.Slot("tape", 40))     # (a kit by its number)
        s.track(2, "rubber", params={"engine": num["kit"]}, insert2=sk.Slot("tape", 40))   # (the raw write too)
        s.part("a", 1, {})
        self.assertIn("knob 1 i2ef tape", s.score().splitlines())
        self.assertIn("knob 2 i2ef tape", s.score().splitlines())
        t = sk.Song("t", "t", 120, "t", band="keys")
        t.track(1)
        t.track(2, "rubber", engine=num["h1"], insert2=sk.Slot("tape"))   # (a synth by its number)
        t.part("a", 1, {})
        with self.assertRaisesRegex(ValueError, "not offered on a synth track's Insert 2"):
            t.score()

    def test_the_engine_write_is_found_whatever_it_is_called(self):
        """the engine is one parameter, the host's own (paramno): a map may name it ENGINE, by that number, padded or
        not, and the track's engine is that number's -- read back on the host, whatever the spelling. A padded key is
        canonical, since the host's param line splits at 63 characters and would read the padding as the value; a
        number it names no engine for is refused, with or without an Insert 2 asking, and so is a raw byte's uN"""
        eng = sk.param_no("engine")
        for kw in ({"params": {"ENGINE": 1}}, {"params": {str(eng): 1}}, {"params": {"0" * 80: 1}}, {"engine": 1}):
            s = sk.Song("t", "t", 120, "t", band="keys")
            s.track(1)
            s.track(2, "rubber", insert2=sk.Slot("tape", 40), **kw)       # (Insert 2's voice effects: a kit's them)
            s.part("a", 1, {})
            w = s.score().splitlines()
            self.assertIn("knob 2 i2ef tape", w, kw)
            self.assertFalse(any(len(x) > 12 for l in w if l.startswith(("knob 2 ", "param 2 ")) for x in l.split()),
                             f"a padded key reached the score: {kw}")
            out = run_host(s.score(), {"tap HOME": [f"expect par2.engine {eng + 1}"]})
            self.assertIn(f"ok par2.engine == {eng + 1}", out, kw)
        for kw, msg in ((dict(engine=200), "names no engine 200"), (dict(engine="u1"), "no engine 'u1'"),
                        (dict(params={"ENGINE": 200}), "names no engine 200")):
            s = sk.Song("t", "t", 120, "t", band="keys")
            s.track(1)
            s.track(2, "rubber", **kw)
            s.part("a", 1, {})
            with self.assertRaisesRegex(ValueError, msg):
                s.score()
        c = sk.Song("t", "t", 120, "t", band="keys")                      # (the conductor has no engine)
        c.track(2, "rubber")
        c.track(sk.COND, engine="kit")
        c.part("a", 1, {})
        with self.assertRaisesRegex(ValueError, "T9 has no engine"):
            c.score()

    def test_the_hardcoded_words_are_the_hosts(self):
        src = (ROOT / "app/host.c").read_text()
        def words(cmd):
            m = re.search(rf"^ \*   {cmd} ([\w|]+)\b", src, re.M)
            self.assertIsNotNone(m, cmd)
            return tuple(m[1].split("|"))
        self.assertEqual(words("metronome"), sk.METRONOME)
        self.assertEqual(words("countin"), sk.COUNTIN)
        self.assertEqual(words("recmode"), sk.RECMODE)
        self.assertIn("sceneat bar|2|4|end", src)
        self.assertEqual(sk.SCENEAT, ("bar", "2", "4", "end"))
        self.assertEqual(re.search(r" \*   mix T ([\w|]+)", src)[1].split("|"), list(sk.MIX))
        self.assertEqual(int(re.search(r"#define NKITM (\d+)", (ROOT / "app/seq/pattern.h").read_text())[1]), sk.NKIT)

    def test_a_slot_effect_with_underscores(self):
        s = sk.Song("t", "t", 120, "t", band="keys")
        s.track(2, "rubber")
        s.track(sk.FX2, fx=sk.Slot("one_echo", 40))
        s.part("a", 1, {})
        self.assertIn("knob 12 engine one_echo", s.score().splitlines())
        s = sk.Song("t", "t", 120, "t", band="keys")
        s.track(2, "rubber")
        s.track(sk.FX2, fx=sk.Slot("PSX_one_echo", 40))
        s.part("a", 1, {})
        s.score()

    def test_no_band_sets_the_conductor_or_kit_mutes(self):
        """songkit's scene state assumes a new project's: key 0, scale major, degree 0, no kit mutes. A band is a kit,
        seven presets and a mix of T1..T8 (tools/bands.py), so it cannot move them; the host says the same"""
        sys.path.insert(0, str(ROOT / "tools"))
        import gen_bands
        for b in gen_bands.build(gen_bands.RECIPE):
            self.assertEqual(set(b), {"name", "kit", "pre", "drawn", "level", "pan", "send1", "send2"}, b.keys())
        if HOST.exists():
            bands = sk.names().kind["band"]
            ex = [f"bandnew {x}\nexpect par9.e2 0\nexpect par9.e3 0\nexpect conddeg 0\nexpect kmute1 0\n"
                  "expect kmute2 0\nexpect kmute3 0\nexpect kmute4 0\n" for x in bands]
            run_host("wait 300\n" + "".join(ex))


@unittest.skipUnless(HOST.exists(), "no host simulator (make host)")
class TypedOnTheHost(unittest.TestCase):
    def test_scene_cued_weave_survives_reload(self):
        s, tr, _ = typed_song()
        tr["keys"].weave_cued = True
        tr["keys"].group = "drums"
        run_host(s.score(), {"songloop 1": [
            "expect wv5.plays 1", "expect group5 1",
            "projsave 1", "projnew", "wait 100", "projload 1", "wait 100",
            "expect wv5.plays 1", "expect group5 1", "expect weave 2 9 272 2"]})

    def test_a_song_with_every_field_plays_and_reads_back(self):
        s, tr, clips = typed_song()
        w = s.score().splitlines()
        p = {"a": 1, "b": 2, "c": 3}                                      # the bass's patterns
        out = run_host(s.score(), {
            "songloop 1": [
                "wait 50",
                "expect mix1 2", "expect mix2 1", "expect mixk1 10",              # the mixer (kit 1's keys 2 and 4)
                "expect par2.lowcut 30", "expect par2.camt 40", "expect par2.cmix 60",
                "expect par2.i2k1 30", "expect par2.i2mix 80", "expect par2.i2x1 10",
                "expect par11.e1 70", "expect par11.e3 40", "expect par11.level 90", "expect par11.e2 50",
                "expect par12.e1 60", "expect par12.level 80",
                "expect mst.lo 60", "expect mst.hi 70", "expect mst.clip 40", "expect mst.camount 50",
                "expect mst.ck3 70", "expect mst.cmix 30", "expect mst.pump 40", "expect mst.pumpby 1",
                "expect mst.release 50", "expect mst.accent 1", "expect mst.level 100",
                "expect metronome 2", "expect countin 2", "expect recmode 2", "expect sceneat 1",
                f"expect patquant 2 {p['a']} 50",
                "expect scenecond 1 1 2", "expect scenecond 2 2 -1",
                "expect par9.e2 9", "expect par9.e3 1",                          # the knob holds scene 1's
                "expect wv5.from 2",
                "expect weave 2 1 3 4", "expect weave 2 9 272 2",
                # saved, a new project, loaded: scene 1 keeps its conductor (the score ends on scene 1)
                "projsave 1", "projnew", "wait 100", "projload 1", "wait 100",
                "expect scenecond 1 1 2", "expect scenecond 2 2 -1", "expect mix2 1", "expect mixk1 10"],
            "solo 2": ["wait 100", "expect solo 2"]})
        self.assertEqual(out.count("ok scene =="), 2)

    def test_the_knob_ends_on_scene_1s_key_and_scale(self):
        """the conductor's key and scale are the COND track's knobs (e2, e3) and a knob write lands in the scene that is
        current, so a score that sets the later scenes' conductor after scene 1's ends by setting scene 1's again: after
        its own lines the live knob holds scene 1's -- which is what a save writes and a load applies. Each scene here
        has its own key, so both knobs are read (and this fails without that last block)"""
        s = sk.Song("t", "t", 120, "songkit", band="keys")
        kit = s.track(1)
        s.track(sk.COND)
        a = s.part("a", 1, {kit: sk.drums(1, s1="x...")}, cond=sk.Conductor("D", "minor", 2))
        b = s.part("b", 1, {kit: sk.drums(1, s1="x...")}, cond=sk.Conductor("B", "dorian", -1))
        s.order(a, b)
        pn = host_numbers("e2", "e3")
        minor = [sk.norm(x) for x in sk.names().kind["condscale"]].index("minor")
        out = run_host(s.score(), {"songloop 0": [f"expect par9.{pn['e2']} {sk.midi_key('D')}",
                                                 f"expect par9.{pn['e3']} {minor}"]})
        self.assertIn(f"ok par9.{pn['e2']}", out)
        self.assertIn(f"ok par9.{pn['e3']}", out)

    def test_a_send_keeps_its_memory_with_the_pool_full(self):
        """the order the sends' slots are written in is what gives them their blocks: a score writes them before every
        other place and before the master's lines (an mst line resets the pool and places the sends at their default
        sizes). With the pool crowded -- seven tracks' Insert 1 and Insert 2, the master's effect -- a delay at its
        longest time still gets its memory and holds its value; the same score with its two send lines moved after the
        master's is refused (expect slot fx1 1 == 0, asked of the host by hand 2026-12-06)"""
        s = sk.Song("t", "t", 120, "songkit", band="keys", master=sk.Master(eq=(60, None, None),
                                                                            fx=sk.Slot("tape", 50)))
        for n in range(2, 9):
            s.track(n, "rubber", insert1=sk.Slot("drive", k1=40), insert2=sk.Slot("chorus"))
        s.track(sk.FX1, fx=sk.Slot("delay", 127))
        s.track(sk.FX2, fx=sk.Slot("plate"))
        bass = next(t for t in s.tracks if t.n == 2)
        s.order(s.part("a", 1, {bass: sk.notes([(0, 0, 1, 100, "A2")], bars=1)}))
        out = run_host(s.score(), {"tap HOME": ["expect slot fx1 1 1", "expect slot fx2 1 1",
                                                "expect par11.e1 127"]})
        self.assertIn("ok slot fx1 1: 1", out)
        self.assertIn("ok slot fx2 1: 1", out)


class ModOffline(unittest.TestCase):
    """the MOD track's pieces, checked as they are made (no host)"""
    def setUp(self):
        self.s = sk.Song("t", "t", 120, "songkit", band="keys")
        self.bass = self.s.track(2, "rubber")

    def test_a_pattern_writes_its_lanes_steps_and_bars(self):
        m = sk.mod_pat(32, 4, sk.lane(self.bass, "cut", "ramp", steps={0: 20}, bars={2: 90, 7.75: 40}),
                       sk.lane("master", "mfilt", "slow_start", steps={31: 64}))
        self.assertEqual(m.lines(3), ["modpat 3 32 4", "modlane 3 2 cut linear", "modval 3 2 cut 1 20 9 90 32 40",
                                      "modlane 3 mst mfilt ease_in", "modval 3 mst mfilt 32 64"])

    def test_a_pattern_of_256_steps(self):
        m = sk.mod_pat(256, 1, sk.lane(self.bass, "res", "step", steps={0: 1, 100: 5, 255: 9}))
        self.assertEqual(m.lines(1), ["modpat 1 256 1", "modlane 1 2 res step", "modval 1 2 res 1 1 101 5 256 9"])
        with self.assertRaises(ValueError):
            sk.lane(self.bass, "res", "step", steps={256: 9}) and sk.mod_pat(256, 1, sk.lane(self.bass, "res", "step",
                                                                                          steps={256: 9}))

    def test_seventeen_values_take_two_lines(self):
        m = sk.mod_pat(64, 1, sk.lane(self.bass, "res", "step", steps={i: i for i in range(17)}))
        self.assertEqual([l.split()[:4] for l in m.lines(1)[2:]], [["modval", "1", "2", "res"]] * 2)
        self.assertEqual(m.lines(1)[3], "modval 1 2 res 17 16")

    def test_what_cannot_be_is_refused(self):
        L = sk.lane
        cond = self.s.track(sk.COND)
        for bad in (lambda: L(cond, "e1", steps={0: 1}),                  # COND is no target
                    lambda: L(sk.THROW, "e1", steps={0: 1}),
                    lambda: L("the master", "lo", steps={0: 1}),
                    lambda: L(self.bass, "cut", "wobble", steps={0: 1}),   # no such shape
                    lambda: L(self.bass, "cut"),                           # no values
                    lambda: L(self.bass, "cut", steps={0: 255}),           # LOCK_NONE is no value
                    lambda: sk.mod_pat(257, 16),
                    lambda: sk.mod_pat(16, 7),
                    lambda: sk.mod_pat(8, 16, L(self.bass, "cut", steps={8: 1})),        # past the length
                    lambda: sk.mod_pat(8, 4, L(self.bass, "cut", bars={1.1: 1})),        # between steps
                    lambda: sk.mod_pat(8, 4, L(self.bass, "cut", steps={4: 1}, bars={1: 2})),   # one step twice
                    lambda: sk.mod_pat(8, 16, L(self.bass, "cut", steps={0: 1}), L(self.bass, "cut", steps={1: 1})),
                    lambda: sk.mod_pat(8, 16, *[L(self.bass, p, steps={0: 1}) for p in
                                                ("cut", "res", "a", "d", "s", "r", "fa", "fd", "fs")])):   # nine
            with self.assertRaises(ValueError):
                bad()


def mod_song() -> tuple[sk.Song, list[sk.ModPat]]:
    """a song with two MOD patterns: a kit key, a synth's knob and its low cut, an FX track's, the master's; the
    second paragraph shares the first's pattern (it carries on) with MOD muted, the third plays the other, the fourth
    none"""
    s = sk.Song("t", "t", 120, "songkit", band="keys")
    kit = s.track(1)
    bass = s.track(2, "rubber")
    fx2 = s.track(sk.FX2)
    m1 = sk.mod_pat(8, 16, sk.lane(bass, "cut", "smooth", bars={0: 20, 7: 110}),
                    sk.lane("mst", "mfilt", "ramp", steps={0: 64, 7: 90}),
                    sk.lane(kit, "d1.k1", "step", steps={0: 40, 4: 80}),
                    sk.lane(fx2, "level", "slow_end", steps={0: 30, 7: 100}),
                    sk.lane(bass, "lowcut", "step", steps={2: 30}))
    m2 = sk.mod_pat(64, 1, sk.lane(bass, "res", "step", steps={i: 2 * i for i in range(0, 64, 3)}))
    beat, line = sk.drums(1, s1="x..."), sk.notes([(0, 0, 1, 100, "A2")]).lock(0, "cut", 50)
    a = s.part("a", 2, {kit: beat, bass: line}, mod=m1)
    b = s.part("b", 2, {kit: beat, bass: line}, mod=m1, modmute=True)
    c = s.part("c", 2, {kit: beat, bass: line}, mod=m2)
    d = s.part("d", 2, {kit: beat})
    s.order(a, b, c, d)
    return s, [m1, m2]


@unittest.skipUnless(HOST.exists(), "no host simulator (make host)")
class ModOnTheHost(unittest.TestCase):
    def test_the_scenes_pick_their_patterns_and_mute(self):
        w = mod_song()[0].score().splitlines()
        self.assertEqual([l for l in w if l.startswith(("scenemod", "scenemute"))],
                         ["scenemute 1 ...........", "scenemod 1 1", "scenemute 2 ..........x", "scenemod 2 1",
                          "scenemute 3 ...........", "scenemod 3 2", "scenemute 4 ..........."])
        cut = next(i for i, l in enumerate(w) if l.split()[:1] == ["tap"])
        self.assertTrue(all(i < cut for i, l in enumerate(w) if l.startswith("mod")), "MOD after the first tap")

    def test_no_mod_writes_no_mod_and_no_eleventh_character(self):
        s, _ = mod_song()
        for p in s.parts:
            p.mod, p.modmute = None, False
        w = s.score()
        self.assertNotIn("mod", w.replace("# ", ""))
        self.assertIn("scenemute 1 ..\n", w)

    def test_many_kit_key_lanes_fit_the_hosts_lines(self):
        """a score may name every kit key's knobs across its lanes (64 is the most a project's 96 holds with eight
        patterns of eight), and the probe asks the host for those numbers: the host reads a line through a 512-byte
        buffer (host.c words), so they go in more than one line"""
        s = sk.Song("t", "t", 120, "songkit", band="keys")
        kit = s.track(1)
        names = [f"d{k}.{n}" for k in range(1, 12) for n in ("volume", "random", "attack", "decay", "hold",
                                                             "lag")][:64]
        self.assertGreater(len("paramno " + " ".join(names)), 511)     # (one line the host could not read)
        clip = sk.drums(1, s1="x...")
        for i in range(8):
            s.part(f"p{i}", 1, {kit: clip},
                   mod=sk.mod_pat(4, 4, *[sk.lane(kit, n, steps={0: 40 + i})
                                          for n in names[i * 8:(i + 1) * 8]]))
        s.order(*s.parts)
        w = s.score().splitlines()
        self.assertEqual(len([l for l in w if l.startswith("modlane")]), 64)
        self.assertEqual(s.lanes(), (0, 64))

    def test_a_padded_number_is_written_short_and_its_last_value_reads_back(self):
        """a lane's parameter may be its number, and the number may be padded (016 is 16's): the score writes the short
        form, so a value past the sixteenth on a second line still reaches the host -- a host line it had to cut would
        drop what is past the 511th byte without a word"""
        s = sk.Song("t", "t", 120, "songkit", band="keys")
        kit, bass = s.track(1), s.track(2, "rubber")
        s.part("a", 1, {kit: sk.drums(1, s1="x..."), bass: sk.notes([(0, 0, 1, 100, "A2")])},
               mod=sk.mod_pat(32, 4, sk.lane(bass, "0000000000000016", steps={i: 40 + i for i in range(20)})))
        s.order(s.parts[0])
        w = s.score().splitlines()
        self.assertIn("modlane 1 2 16 smooth", w)
        out = run_host(s.score(), {"tap HOME": ["expect modval 1 2 16 1 40", "expect modval 1 2 16 20 59"]})
        self.assertIn("ok modval 1 2 16 20: 59", out)

    def test_a_numeric_lane_round_trips_the_store(self):
        """a lane's parameter may be the host's own number (65 is d1.cut, a kit key's knob): the store keeps the number
        and the dump names it, so the round trip compares the parameters, not their spelling"""
        n = sk.param_no("d1.cut")
        s = sk.Song("t", "t", 120, "songkit", band="keys")
        kit = s.track(1)
        s.part("a", 1, {kit: sk.drums(1, s1="x...")}, mod=sk.mod_pat(4, 4, sk.lane(kit, str(n), steps={0: 45})))
        s.order(s.parts[0])
        self.assertIn(f"modlane 1 1 {n} smooth", s.score().splitlines())
        self.assertEqual(s.mod_roundtrip(), [])

    def test_it_round_trips_through_the_store_and_counts_the_lanes(self):
        s, _ = mod_song()
        self.assertEqual(s.mod_roundtrip(), [])
        self.assertEqual(s.lanes(), (1, 7))            # (the bass's lock on cut, then 6 MOD lanes)

    def test_a_song_without_mod_reports_no_lanes(self):
        """the host counts the lanes only in the MOD probe: a score with no MOD writes none, so lanes() says it knows
        nothing (None), rather than answering that the project uses -1 of the 96"""
        s = sk.Song("t", "t", 120, "songkit", band="keys")
        bass = s.track(2, "rubber")
        s.part("a", 1, {bass: sk.notes([(0, 0, 1, 100, "A2")]).lock(0, "cut", 40)})
        s.order(s.parts[0])
        self.assertIsNone(s.lanes())

    def test_it_plays_to_its_end(self):
        s, _ = mod_song()
        out = run_host(s.score(), {"songloop 0": ["expect modval 1 2 cut 8 110", "expect modval 2 2 res 64 126",
                                                  "expect modlanes 1 5"]})
        self.assertEqual(out.count("ok scene =="), 4)

    def test_the_host_refuses_what_mod_target_ok_refuses(self):
        for tgt, param, v in ((2, "engine", 1), (2, "ftype", 1), ("mst", "color", 1), ("mst", "pumpby", 1),
                              (1, "send1", 10), (2, "d1.k1", 10), (2, "cut", 200)):
            s = sk.Song("t", "t", 120, "songkit", band="keys")
            kit, bass = s.track(1), s.track(2, "rubber")
            t = {1: kit, 2: bass}.get(tgt, tgt)       # type: ignore[call-overload]
            s.order(s.part("a", 1, {kit: sk.drums(1, s1="x...")}, mod=sk.mod_pat(4, 4, sk.lane(t, param, steps={0: v}))))
            with self.assertRaises(ValueError, msg=f"{tgt} {param} {v}"):
                s.score()

    def test_the_lanes_over_96_with_the_locks_are_refused(self):
        s = sk.Song("t", "t", 120, "songkit", band="keys")
        kit, bass = s.track(1), s.track(2, "rubber")
        prm = ("cut", "res", "a", "d", "s", "r", "fa", "fd", "fs", "fr", "level")
        parts = []
        for i in range(8):                            # 8 patterns x 12 locks (porta's and these): the 96
            c = sk.notes([(0, 0, 1, 100, "A2")]).lock(0, "porta", i)
            for p in prm:
                c = c.lock(0, p, 40)
            parts.append(s.part(f"p{i}", 1, {bass: c}))
        parts[0].mod = sk.mod_pat(4, 4, sk.lane(bass, "send1", steps={0: 10}))
        s.order(*parts)
        with self.assertRaisesRegex(ValueError, "the locks take 96 of 96"):
            s.score()

    def test_a_ninth_mod_pattern_is_refused(self):
        s = sk.Song("t", "t", 120, "songkit", band="keys")
        kit = s.track(1)
        bass = s.track(2, "rubber")
        for i in range(9):
            s.part(f"p{i}", 1, {kit: sk.drums(1, s1="x...")}, mod=sk.mod_pat(4, 4, sk.lane(bass, "cut", steps={0: i})))
        with self.assertRaisesRegex(ValueError, "MOD track needs 9"):
            s.score()


class ProjectNames(unittest.TestCase):
    def test_a_name_song_to_unit_would_refuse_is_refused_when_the_song_is_built(self):
        for bad in ("two words", "", "sixteen_chars_xxx"):
            with self.assertRaisesRegex(ValueError, "one word of 1..15"):
                sk.Song("t", "t", 120, project=bad, band="keys")
        sk.Song("t", "t", 120, project="fifteen_chars_x", band="keys")


class MixHeard(unittest.TestCase):
    """--check's ear (no host, no numpy): what analyze.py is told of the song, and the warnings read from its answer"""

    def test_the_spec_holds_each_paragraphs_long_notes_as_they_play(self):
        s = sk.Song("t", "t", 120, "songkit", band="keys")      # 120 BPM: a sixteenth is 0.125 s, a bar 2 s
        kit, bass, pad, keys = s.track(1), s.track(2, "rubber"), s.track(5, "grand"), s.track(6, "grand")
        line = sk.notes([(0, 0, 8, 100, "A2"), (0, 8, 1, 100, "C3"), (0, 12, 4, 90, "E3")], bars=1).chance(12, "1:2")
        slow = sk.notes([(0, 0, 8, 80, ("A4", "C5"))], bars=1).pattern(2)        # a step of two sixteenths
        a = s.part("a", 2, {kit: sk.drums(1, s1="x..."), bass: line, pad: slow}, mute=[keys])
        b = s.part("b", 1, {pad: sk.held([("A4", "C5")], len_=16)})
        s.order(a, b)
        spec = s.mix_spec()
        self.assertEqual(spec["marks"], [0.0, 4.0, 6.0])
        self.assertEqual(spec["plays"], [["T1", "T2", "T5"], ["T5"]])
        # the line's held note on each pass of its bar (the short note and the conditioned one are no held notes); the
        # slow pad's twice as long, its bar taking the paragraph's two; a bar-long chord held to the paragraph's end
        self.assertEqual(spec["held"], [{"T2": [[0.0, 1.0], [2.0, 3.0]], "T5": [[0.0, 2.0]]}, {"T5": [[4.0, 6.0]]}])

    def test_the_warnings_and_their_limits(self):
        para = {"gaps": [[1.46, 0.28]],
                "tracks": {"T7": {"under": sk.MIX_UNDER_DB - 0.1, "held": sk.MIX_HELD},
                           "T5": {"under": 23.2, "held": 0.35}, "T2": {"under": 2.6}}}
        levels, warns = sk.heard_notes(para)
        self.assertEqual(levels, "T2 3 T5 23 T7 18")
        self.assertEqual(warns, [f"{sk.MIX_UNDER_DB} dB or more under the mix while it sounds: T5 23 dB",
                                 "sounds through under 45 % of its held notes (dies away under them): T5 35 %",
                                 "the mix is silent 250 ms or more at 1.46 s (0.28 s)"])
        self.assertEqual(sk.heard_notes({"gaps": [], "tracks": {"T1": {"under": 0.0, "held": 1.0}}}), ("T1 0", []))


@unittest.skipUnless(HOST.exists(), "no host simulator (make host)")
class LongPatterns(unittest.TestCase):
    """a 16-bar clip and a 256-step MOD pattern: through the host and the store (landing: variable patterns, S8)"""

    def song(self):
        s = sk.Song("t", "t", 120, "songkit", band="keys")
        bass = s.track(2, "rubber")
        clip = (sk.notes([(0, 0, 1, 100, "A2"), (8, 8, 1, 100, "C3"), (15, 4, 70, 90, "A4")], bars=16)
                .trick(0, "jump", 57).lock(8 * 16 + 8, "cut", 77))
        m = sk.mod_pat(256, 1, sk.lane(bass, "res", "step", steps={0: 3, 130: 77, 255: 90}))
        a = s.part("a", 16, {bass: clip}, mod=m)
        s.order(a)
        return s

    def test_it_plays_and_the_host_reads_it_back(self):
        out = run_host(self.song().score(), {"songloop 0": ["expect plen2 256", "expect note 2 1 1 45",
                                                            "expect note 2 1 137 48", "expect note 2 1 245 69",
                                                            "expect modval 1 2 res 131 77", "expect modval 1 2 res 256 90",
                                                            "expect modval 1 2 res 129 255", "expect modlanes 1 1"]})
        self.assertIn("ok plen2 == 256", out)

    def test_the_mod_pattern_round_trips_the_store(self):
        self.assertEqual(self.song().mod_roundtrip(), [])


if __name__ == "__main__":
    unittest.main()
