"""score_diff (tools/demos/score_diff.py): two scores are the same music when every song slot gives every track the same
notes, hits and marks, the same pattern options or the same mute, under the same setup; pattern and scene numbers,
line order and note spelling are not the music. What differs is named by its slot and track."""
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "demos"))
import score_diff as sd  # noqa: E402

A = """\
projnew
bpm 120
preset 2 rubber
knob 2 level 90
pat 2 1 64
notes 2 1 1 1 100 Eb3
lock 2 1 1 cut 40
pat 2 2 16 1 90 20
notes 2 2 5 1 90 G3
scenedef 1 1 1
scenemute 1 ..
scenedef 2 1 2
scenemute 2 ..
song 1:4 2:4
projsave 3 x
"""
# the same music: the patterns swapped, the scenes numbered the other way, a note spelt D#, the knob set twice, and
# other lines after the song's
B = """\
projnew
bpm 120
preset 2 rubber
knob 2 level 70
pat 2 2 64
lock 2 2 1 cut 40
notes 2 2 1 1 100 D#3
pat 2 1 16 1 90 20
notes 2 1 5 1 90 G3
knob 2 level 90
scenedef 2 1 2
scenemute 2 ..
scenedef 1 1 1
scenemute 1 ..
song 2:4 1:4
wav x.wav
"""


class ScoreDiff(unittest.TestCase):
    def test_the_same_music(self):
        self.assertEqual(sd.diff(A, B), [])

    def test_a_note_changed_is_named_by_slot_and_track(self):
        out = sd.diff(A, B.replace("notes 2 1 5 1 90 G3", "notes 2 1 5 1 90 A3"))
        self.assertEqual(out, ["song slot 2 (bar 5), T2: only in the old: notes 5 1 90 55",
                               "song slot 2 (bar 5), T2: only in the new: notes 5 1 90 57"])

    def test_a_mute_and_pattern_options_differ(self):
        self.assertEqual(sd.diff(A, A.replace("scenemute 2 ..", "scenemute 2 .x")),
                         ["song slot 2 (bar 5), T2: a pattern of 1 lines -> muted"])
        self.assertEqual(sd.diff(A, A.replace("pat 2 2 16 1 90 20", "pat 2 2 16 1 90 0")),
                         ["song slot 2 (bar 5), T2: pattern options 16 1 90 20 -> 16 1 90 0"])

    def test_the_setup_by_final_values(self):
        self.assertEqual(sd.diff(A, A.replace("knob 2 level 90", "knob 2 level 90\nknob 2 level 91")),
                         ["T2 knob level: 90 -> 91"])
        self.assertEqual(sd.diff(A, A.replace("bpm 120", "bpm 121")), ["bpm: 120 -> 121"])

    def test_a_preset_moved_on_purpose(self):
        moved = A.replace("preset 2 rubber", "preset 2 finger_bass knit")
        self.assertEqual(sd.diff(moved, A), ["T2 preset: finger_bass knit -> rubber"])
        self.assertEqual(sd.diff(moved, A, {"finger_bass knit": "rubber"}), [])

    def test_a_kit_swapped_on_purpose(self):
        a = "projnew\nknob 8 d5.model 21\nknob 8 d5.pan 40\nknob 8 level 46\nsong 1:4\n"
        b = "projnew\nknob 8 d5.model 3\nknob 8 level 46\nsong 1:4\n"
        self.assertEqual(len(sd.diff(a, b)), 2)
        self.assertEqual(sd.diff(a, b, kit_swap=frozenset({8})), [])

    def test_the_song_order(self):
        self.assertEqual(sd.diff(A, A.replace("song 1:4 2:4", "song 1:4 2:8")),
                         ["the song's slots: [4, 4] -> [4, 8] bars"])

    def test_the_command_line(self):
        d = ROOT / "build" / "tests"
        d.mkdir(parents=True, exist_ok=True)
        (d / "sd_a.xy").write_text(A)
        (d / "sd_b.xy").write_text(B)
        r = subprocess.run([sys.executable, str(ROOT / "tools/demos/score_diff.py"), str(d / "sd_a.xy"),
                            str(d / "sd_b.xy")], capture_output=True, text=True)
        self.assertEqual((r.returncode, r.stdout), (0, "the same music\n"))
        (d / "sd_b.xy").write_text(B.replace("bpm 120", "bpm 90"))
        r = subprocess.run([sys.executable, str(ROOT / "tools/demos/score_diff.py"), str(d / "sd_a.xy"),
                            str(d / "sd_b.xy")], capture_output=True, text=True)
        self.assertEqual((r.returncode, r.stdout), (1, "bpm: 120 -> 90\n"))


if __name__ == "__main__":
    unittest.main()
