#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Every theme's colors keep what is written on them readable.

Why: the step numbers were drawn in the dim ink on cells with notes (2.3:1 in blueprint) and on the playhead's empty cell
(1.3:1), the lock's red dot and a kit's ticks on both, and Throws' lit lamps on the key that throws (1.5:1), in shipped
themes: a palette was judged by its ground alone. A new theme, or one color changed, would bring it back and pass
every test.

Two halves, as either alone passes while the screen is wrong:
  - the palettes. The ratio is WCAG's, on RGB565 as the screen gets it, mixed as ink_mix does (whole numbers, cut). 4.5:1
    for text: on the ground, the panels, a step with notes, the empty step under the playhead (black or white, ink_on's
    choice as computed there); the ground on every ink; every ink and the dim ink on the ground; the dim ink on a plain
    step; the ground on red (a question) and on the dim ink (a bar's number), the text on the line's (a bar not there).
    A kit's pad at every step of its fade, and Band's name farthest out, are text too.
    3:1 for marks: a kit's other sounds on a plain step (now_m), the project's ink on a step that weaves (its length), red on a
    plain step; red on the ground is text too (a locked knob's value). And the fills steps_cell_bg gives a cell are five
    colors: cell_ink tells them by value
  - the drawing. PINNED is the code those numbers stand for, compared without comments and spacing: changed on purpose, it is
    changed here with what the numbers must then be. In steps_cell_fg every ink is chosen by cell_ink(bg, ..), and the
    length bars are drawn before it. And K_FAINT, 3:1 on the ground in paper, is only for shapes: it stands straight in a call
    that draws one. An exception to either says `lint_contrast: <why>` on its line

    tools/lint_contrast.py [--root DIR]      (make lint)
"""
import argparse
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import csrc  # noqa: E402
from gen_cards import spelt  # noqa: E402

TREE = "app/pages/pages.c"                      # (read whole, its parts in their places: csrc.unit)

NAMES = ("bg", "panel", "panel2", "line", "faint", "dim", "text", "now_m", "rec", "aux")
NINK = 8
TEXT, MARK = 4.5, 3.0


def fail(what):
    raise SystemExit(f"lint_contrast: {what}: the rule reads it, so change both")


def rgb565(r, g, b):
    return r >> 3, g >> 2, b >> 3


def bare(src):
    """the code without its comments and spacing (a string's own kept)"""
    return re.sub(r'"[^"\n]*"|\s+', lambda m: m[0] if m[0][0] == '"' else "", re.sub(r"/\*.*?\*/", " ", src, flags=re.S))


DEC = r"(?:0|[1-9][0-9]*)"                          # (0110 is octal to C)
RGB = rf"RGB\(({DEC}),({DEC}),({DEC})\)"
CH = rf"RGB\({DEC},{DEC},{DEC}\)"
THEME = re.compile(rf'\{{NM\((\w+)\),((?:{CH},){{{len(NAMES)}}})\{{((?:{CH},){{{NINK - 1}}}{CH})\}},({DEC}),({DEC})\}},?')


def themes(src):
    m = re.search(r"static const theme_t THEMES\[\] = \{(.*?)\n\};", src, re.S)
    if not m:
        fail("app/pages/'s THEMES not found")
    body, at, out = bare(m.group(1)), 0, {}
    while at < len(body):                            # (all of it is read, or it fails: a theme skipped would pass)
        t = THEME.match(body, at)
        if not t:
            fail(f"app/pages/'s THEMES is not all themes as it reads them, from {body[at:at + 40]!r} on")
        name, tint, mid = spelt(t.group(1)), int(t.group(4)), int(t.group(5))
        c = [tuple(map(int, v)) for v in re.findall(RGB, t.group(2) + t.group(3))]
        if max(max(v) for v in c) > 255 or max(tint, mid) > 16 or name in out:
            fail(f"theme {name!r}: a channel over 255, a share over 16 or the name twice")
        c = [rgb565(*v) for v in c]
        out[name] = dict(zip(NAMES, c), ink=c[len(NAMES):], tint=tint, mid=mid)
        at = t.end()
    if not out:
        fail("THEMES is empty")
    return out


def mix(ink, bg, a):                                 # pages/state.c ink_mix
    return tuple((i * a + b * (16 - a)) // 16 for i, b in zip(ink, bg))


def light(c, curve):
    r, g, b = (curve(v / top) for v, top in zip(c, (31, 63, 31)))
    return 0.2126 * r + 0.7152 * g + 0.0722 * b + 0.05


def srgb(x):
    return x / 12.92 if x <= 0.04045 else ((x + 0.055) / 1.055) ** 2.4


def ratio(a, b):
    a, b = light(a, srgb), light(b, srgb)
    return max(a, b) / min(a, b)


def ink_on(c):                                       # pages/state.c ink_on, its cubic for the curve
    lum = light(c, lambda x: x * (x * (x * 0.3053 + 0.6822) + 0.0125))
    return (0, 0, 0) if lum * lum > 0.0525 else (31, 63, 31)


def check(name, t):
    """-> (what is wrong, the least text ratio)"""
    bad, least = [], [99.0]

    def want(floor, fg, bg, what):
        r = ratio(fg, bg)
        if floor == TEXT:
            least[0] = min(least[0], r)
        if r < floor:
            bad.append(f"{name}: {what} {r:.2f}:1, under {floor}:1")

    for g in ("bg", "panel", "panel2"):
        want(TEXT, t["text"], t[g], f"text on {g}")
    for g in ("bg", "panel"):
        want(TEXT, t["dim"], t[g], f"dim on {g}")
    want(TEXT, t["rec"], t["bg"], "rec and bg")
    want(TEXT, t["bg"], t["dim"], "bg on dim")
    want(TEXT, t["text"], t["line"], "text on line")
    want(TEXT, mix(t["text"], t["bg"], 11), t["bg"], "Band's outermost name on bg")
    want(MARK, t["rec"], t["panel"], "rec on panel")
    want(MARK, t["now_m"], t["panel"], "now_m on panel")
    want(MARK, t["aux"], t["panel2"], "aux on panel2")
    for i, ink in enumerate(t["ink"] + [t["aux"]]):
        who = f"T{i + 1}" if i < NINK else "aux"
        tint, mid = mix(ink, t["bg"], t["tint"]), mix(ink, t["bg"], t["mid"])
        want(TEXT, ink, t["bg"], f"{who}'s ink and bg")
        want(TEXT, t["text"], tint, f"text on {who}'s step with notes")
        for g in ("panel", "panel2"):                # (a kit's pad as its flash fades)
            fills = [mix(ink, t[g], a) for a in range(1, 16)]
            low = min(fills, key=lambda f: ratio(ink_on(f), f))
            want(TEXT, ink_on(low), low, f"black or white on {who}'s pad fading to {g}")
        want(TEXT, ink_on(mid), mid, f"black or white on {who}'s empty step under the playhead")
        if len({t["bg"], t["panel"], ink, tint, mid}) != 5:
            bad.append(f"{name}: two of bg, panel, {who}'s ink, its tint and its mid are one color: cell_ink tells them by value")
    return bad, least[0]


PINNED = {                                           # what the numbers above stand for -> the code that does it
    "ink_mix's share": """(uint16_t)(((r * a + pr * (16u - a)) / 16u) << 11 | ((g * a + pg * (16u - a)) / 16u) << 5 |
        (b * a + pb * (16u - a)) / 16u);""",
    "lin_ch's curve": "return x * (x * (x * 0.3053f + 0.6822f) + 0.0125f);",
    "ink_on's choice": """float l = 0.2126f * lin_ch(c >> 11, 31.0f) + 0.7152f * lin_ch(c >> 5 & 63u, 63.0f) +
        0.0722f * lin_ch(c & 31u, 31.0f) + 0.05f; return l * l > 0.0525f ? RGB(0, 0, 0) : RGB(255, 255, 255);""",
    "the three inks ink_follow makes": """k_tint = ink_mix(k_now, theme->tint); k_mid = ink_mix(k_now, theme->mid);
        k_mid_ink = ink_on(k_mid);""",
    "cell_ink's choice": """static uint16_t cell_ink(uint16_t bg, uint16_t quiet) {
        return bg == K_NOW ? K_BG : bg == K_NOW_T ? k_mid_ink : bg == K_TINT ? K_TEXT : quiet; }""",
    "steps_cell_bg's fills": """bg = !in ? K_BG : on && !implicit ? K_TINT : K_PANEL; if (playing() && s == ph && in)
        bg = on ? K_NOW : K_NOW_T;""",
    "a recording's frame": """if (held || (rec && bg != K_PANEL))
        cv_frame(x + 1, y + 1, ST_CW - 4, ST_CH - 2, 3, held ? cell_ink(bg, K_SEL) : K_BG, bg);""",
    "a step's foreground": "uint16_t fg = cell_ink(bg, K_TEXT);",
    "a step's number": "cv_text(x + 4, y + ST_NUM, &FONT_XS, t, cell_ink(bg, beat ? K_TEXT : K_DIM));",
    "a step's number from 100 on": "step_num3(x + 4, y + ST_NUM + 4, t, cell_ink(bg, beat ? K_TEXT : K_DIM));",
    "a step's second ink": "uint16_t dim = cell_ink(bg, K_DIM);",
    "a step's chance": "const uint16_t c = cell_ink(bg, K_DIM);",
    "a kit's ticks": "const uint16_t tc = shown ? fg : cell_ink(bg, K_NOW_M);",
    "a cell's second line, clear of the bars": """cell_clear2(x, y, text_w(st_font(t), t) + 2, bg);
        text_c(x + ST_MID, y + ST_L2, st_font(t), t, c);""",
    "WEAVE's first track": """first < NTRK ? TRACK_NAME[first] : first == AUX_BRAIN ? "CO" : "TH", bg == K_NOW ? K_BG : K_TEXT);""",
    "WEAVE Play's name": "TRACK_NAME[t], lit ? K_BG : f ? K_TEXT : K_DIM);",
    "WEAVE Play's source": "F_CAP, wt, lit ? K_BG : K_TEXT);",
    "WEAVE Play's rule": "nm_at(WEAVE_NAME, wv_rule(t)), lit ? K_BG : K_TEXT);",
    "WEAVE Play's dash": "F_CAP, S_LIT_10, lit ? K_BG : K_DIM);",
    "Arrange's rows": "const uint16_t tk = muted ? K_DIM : trk_ink(tr), tc = sel ? K_BG : tk;",
    "Arrange's last row": """const uint16_t tk = muted || none ? K_FAINT : theme->aux,
        tc = sel ? K_BG : muted || none ? K_DIM : tk;""",
    "a kit's pad": """const uint16_t fill = col_mix(base, K_NOW, a), fg = !a ? K_TEXT : a == 16u ? K_BG : ink_on(fill);""",
    "a pad's number": "!a && k != ui.in.dsound ? K_DIM : fg);",
    "Band's names": "d ? ink_mix(K_TEXT, d == 3 ? 11u : 18u - 3u * d) : K_BG);",
    "Band's engines": "d ? K_DIM : K_PANEL2);",
    "the lock's ring": """ui_r(x + ST_CW - 10, y + 2, 6, HRC(6, 2, CK_BG)); ui_r(x + ST_CW - 9, y + 3, 4, HRC(4, 2, CK_REC));""",
    "WEAVE's step number": "&FONT_XS, n, bg == K_NOW ? K_BG : m ? K_TEXT : K_DIM);",
    "WEAVE's +n": "text_c(x + ST_MID, y + ST_L2, &FONT_XS, t, bg == K_NOW ? K_BG : K_TEXT);",
    "the length bars' ink": "cv_rect(x0, y, x1 - x0, 2, cell_ink(bg[j], h0 ? K_SEL : K_DIM));",
    "WEAVE's length bars": "ui.in.bar % NBAR * 16 + i + j == pos ? K_BG : K_NOW);",
    "the bar numbers": "text_c(x + 6, cap_y(0, 15, &FONT_XS), &FONT_XS, t, f == K_LINE ? K_TEXT : K_BG);",
    "a locked knob's value": "if (vc == K_REC) ui_r(cx - 27, 14, 54, HRC(23, 4, CK_BG));",
    "a question's words": "ui_t(AL_X, 0, ui.ask_q, FCAP(FT_B, AL_L, CK_BG, HDR_H));",
    "the ring of Throws' lit lamps": """if (off == CK_BG) { if (d) ui_r(cx - w - 2, y - 1, w + 2, HRC(8, 3, CK_BG));
        if (m) ui_r(cx, y - 1, w + 2, HRC(8, 3, CK_BG)); }""",
    "Mix's scale": "MARK_NM[i], FSPEC(FT_XS, AL_R, CK_DIM));",
}


def pinned(src):
    code = bare(src)
    return [f"app/pages/: {what} is not the code this rule's numbers stand for: change both" for what, c in PINNED.items()
            if code.count(bare(c)) != 1]


def quiet(src):
    """steps_cell_fg's lines with an ink that cell_ink(bg, ..) does not choose: the text's too is lost on the playhead"""
    m = re.search(r"^static void steps_cell_fg\(.*?^\}", src, re.S | re.M)
    if not m:
        fail("app/pages/'s steps_cell_fg not found")
    at = src[:m.start()].count("\n") + 1
    out = []
    for i, line in enumerate(m.group(0).split("\n")):
        code = re.sub(r"cell_ink\(bg, (?:beat \? K_TEXT : )?K_(?:DIM|TEXT)\)", "", re.sub(r"/\*.*?(\*/|$)", "", line))
        code = code.replace("tc = shown ? fg : cell_ink(bg, K_NOW_M);", "")
        if re.search(r"\bC?K_(TEXT|SEL|DIM|FAINT|NOW_M)\b", code) and not re.search(r"lint_contrast: *\w", line):
            out.append(f"{TREE}:{at + i}: an ink on a step's cell not through cell_ink(bg, ..): {line.strip()}")
    return out


DRAWS = {"ui_r", "cv_rect", "cv_round", "pen_to", "cols_line", "hash_u"}


def order(src):
    """both of Steps' draws (whole, the playhead's cells alone): the lengths' two passes, then the cells' text over them"""
    m = re.search(r"^static void draw_steps_as\(void\)\n\{.*?^\}", src, re.S | re.M)
    if not m:
        fail("app/pages/'s draw_steps_as not found")
    got = re.findall(r"draw_step_bars\([^;]*,([01]),bg\);|(steps_cell_fg)\(", bare(m[0]))
    if [a or b for a, b in got] != ["0", "1", "steps_cell_fg"] * 2:
        return ["app/pages/: draw_steps_as: the length bars (0, then the held, 1) go under steps_cell_fg's text, in both draws"]
    return []


def faint(src):
    """the faint ink anywhere but straight in a call that draws a shape: written as text, or kept in a variable that may be"""
    code = re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m[0]), src, flags=re.S)
    lines, out = src.split("\n"), []
    for m in re.finditer(r"\bC?K_FAINT\b", code):
        n = code[:m.start()].count("\n")
        depth, at, calls = 0, m.start(), set()
        while at and (depth or code[at - 1] not in ";{}"):   # (back to the statement's start: the calls it is inside)
            at -= 1
            if code[at] == ")":
                depth += 1
            elif code[at] == "(" and depth:
                depth -= 1
            elif code[at] == "(":
                calls.add(re.search(r"\w*$", code[:at])[0])
        if (calls & DRAWS and not any(re.match(r"cv_text|text_|ui_t|step_num3|cell_line2", c) for c in calls)
                or re.search(r"lint_contrast: *\w", lines[n])
                or lines[n].startswith("#define K_FAINT ") or lines[n].startswith("    CK_BG, CK_PANEL, ")):
            continue
        out.append(f"{TREE}:{n + 1}: the faint ink is for shapes, K_DIM is the quiet one for text: {lines[n].strip()}")
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    root = ap.parse_args().root.resolve()
    src = csrc.unit(root / TREE)
    bad, least = pinned(src) + quiet(src) + order(src) + faint(src), []
    all_themes = themes(src)
    for name, t in all_themes.items():
        b, low = check(name, t)
        bad += b
        least.append((low, name))
    for b in bad:
        print(f"lint_contrast: {csrc.placed(root, TREE, b)}")
    if not bad:
        print("contrast: %d themes, the least text %.2f:1 (%s)." % (len(all_themes), *min(least)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
