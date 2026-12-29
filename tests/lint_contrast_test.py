# SPDX-License-Identifier: MPL-2.0
"""tools/lint_contrast.py: the colors and the drawing it was written for are found (blueprint's tint of 7, the first paper's
inks, the dim ink on a step's cell), a color lost fails loudly, and the tree passes"""
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import lint_contrast as L  # noqa: E402

SRC = L.csrc.unit(ROOT / L.TREE)


class Contrast(unittest.TestCase):
    def bad(self, name, **change):
        t = dict(L.themes(SRC)[name])
        t.update(change)
        return L.check(name, t)[0]

    def test_the_ratio(self):
        self.assertAlmostEqual(L.ratio((0, 0, 0), (31, 63, 31)), 21.0)

    def test_every_theme_is_read(self):
        self.assertEqual(list(L.themes(SRC)), ["tape deck", "blueprint", "b/w", "monokai", "gruvbox", "everforest", "solarized dark",
                                                "one dark", "dracula", "catppuccin", "rose pine", "solarized light", "nord",
                                                "tokyo night", "kanagawa", "ayu", "night owl", "synthwave", "gruvbox light",
                                                "catppuccin latte"])

    def test_blueprint_as_it_was(self):
        bad = self.bad("blueprint", tint=7)
        self.assertEqual(len(bad), 3, bad)
        self.assertTrue(all("step with notes" in b for b in bad), bad)

    def test_a_light_ink_on_a_light_ground(self):
        ink = [L.rgb565(166, 120, 0)] + L.themes(SRC)["solarized light"]["ink"][1:]
        self.assertTrue(any("T1's ink and bg" in b for b in self.bad("solarized light", ink=ink)))

    def test_two_fills_alike(self):
        self.assertTrue(any("are one color" in b for b in self.bad("b/w", mid=6)))

    def test_what_cannot_be_read_is_loud(self):
        for old, new in (("RGB(24, 18, 14), ", ""), ("RGB(24, 18, 14)", "RGB(24, 18, 14) ^ 65535"),
                         ("RGB(24, 18, 14)", "RGB(24, 18, 256)"), ('{NM(dracula), ', '{.name = NM(dracula), '), ("}, 5, 10},", "}, 17, 10},"),
                         ("RGB(255, 110, 90)", "RGB(255, 0110, 90)"), ("}, 5, 10},", "}, 5, 010},")):
            self.assertIn(old, SRC)
            with self.assertRaises(SystemExit, msg=new):
                L.themes(SRC.replace(old, new, 1))

    def test_spacing_and_comments_are_read_through(self):
        self.assertEqual(L.themes(SRC.replace('{NM(blueprint), ', '{ /* blue */ NM(blueprint),\n ')), L.themes(SRC))

    def test_the_drawing_it_stands_for(self):
        self.assertEqual(L.pinned(SRC), [])
        for old, new in (("k_mid_ink = ink_on(k_mid);", "k_mid_ink = K_DIM;"),
                         ("ui_r(cx, y - 1, w + 2, HRC(8, 3, CK_BG));", ";"),
                         ("MARK_NM[i], FSPEC(FT_XS, AL_R, CK_DIM)", "MARK_NM[i], FSPEC(FT_XS, AL_R, CK_FAINT)"),
                         ("bg == K_NOW ? K_BG : m ? K_TEXT : K_DIM", "bg == K_NOW ? K_BG : K_DIM"),
                         ("bg == K_TINT ? K_TEXT : quiet", "quiet"),
                         ("if (held || (rec && bg != K_PANEL))", "if (held)"),
                         ('"TH",\n               bg == K_NOW ? K_BG : K_TEXT', '"TH",\n               bg == K_NOW ? K_BG : K_DIM'),
                         ("S_LIT_10, lit ? K_BG : K_DIM", "S_LIT_10, K_DIM"),
                         ("a == 16u ? K_BG : ink_on(fill)", "K_BG")):
            self.assertIn(old, SRC)
            self.assertEqual(len(L.pinned(SRC.replace(old, new))), 1, new)

    def test_a_cell_that_is_not_this_one(self):
        old = SRC.replace("cell_ink(bg, beat ? K_TEXT : K_DIM)", "cell_ink(K_PANEL, K_DIM)")
        self.assertEqual(len(L.quiet(old)), 2)       # (both sizes of the number)

    def test_the_dim_ink_on_a_cell(self):
        old = SRC.replace("cell_ink(bg, beat ? K_TEXT : K_DIM)", "bg == K_NOW ? K_BG : beat ? K_TEXT : K_DIM")
        self.assertNotEqual(old, SRC)
        self.assertEqual(len(L.quiet(old)), 2)       # (both sizes of the number)

    def test_the_bright_ink_on_a_cell(self):
        for old, n in (("cell_ink(bg, K_TEXT)", 1), ("cell_ink(bg, beat ? K_TEXT : K_DIM)", 2), ("cell_ink(bg, K_DIM)", 2)):
            a = SRC.index("static void steps_cell_fg(")
            self.assertIn(old, SRC[a:])
            self.assertEqual(len(L.quiet(SRC[:a] + SRC[a:].replace(old, "K_TEXT"))), n, old)

    def test_a_number_in_the_ground(self):
        self.assertEqual(len(L.pinned(SRC.replace("cell_ink(bg, beat ? K_TEXT : K_DIM)", "K_BG"))), 2)

    def test_the_bars_under_the_text(self):
        self.assertEqual(L.order(SRC), [])
        held = "draw_step_bars(tp, drum, lane, plen, ui.in.bar * 16, 1, bg);"
        self.assertEqual(SRC.count(held), 2)
        cut = SRC.replace(held, ";", 1)
        self.assertEqual(len(L.order(cut)), 1)
        fg = "steps_cell_fg(trk, drum, pt, tp, ph, c[k], bg[c[k]], on, im);"
        self.assertEqual(len(L.order(cut.replace(fg, fg + held))), 1)

    def test_text_in_the_faint_ink(self):
        old = SRC.replace("MARK_NM[i], FSPEC(FT_XS, AL_R, CK_DIM)", "MARK_NM[i],\n FSPEC(FT_XS, AL_R, CK_FAINT)")
        self.assertNotEqual(old, SRC)
        self.assertEqual((len(L.faint(SRC)), len(L.faint(old))), (0, 1))

    def test_the_faint_ink_by_another_name(self):
        for old, new, n in (("tk = muted ? K_DIM : trk_ink(tr)", "tk = muted ? K_FAINT : trk_ink(tr)", 1),
                            ("cell_ink(bg, beat ? K_TEXT : K_DIM)", "cell_ink(bg, beat ? K_TEXT : K_FAINT)", 2)):
            self.assertIn(old, SRC)
            bad = SRC.replace(old, new)
            self.assertEqual(len(L.faint(bad)), n, new)
        self.assertEqual(len(L.quiet(bad)), 2)

    def test_the_tree(self):
        r = subprocess.run([sys.executable, "tools/lint_contrast.py"], cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("20 themes", r.stdout)


if __name__ == "__main__":
    unittest.main()
