#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/lint_eng_core.py: every engine stage hands its core through ENG_CORE (app/engine.c; step 7 Task 10's review).

Fixtures are small C snippets in a file named engine.c: takes, a drums group's render_on, a post and a render_trk with
their core as ENG_CORE(c, "stage"), and joins right after ENG_ON_CORE(0, "stage"); pass. A literal core, a guard
statement beside a literal (Task 10's first form), ENG_CORE without a stage, a join with no guard or a guard a
statement earlier, a waiver with no reason, and a file with no stage call each fail, one line at the line that is
wrong; a waiver with a reason passes, and a call only in a comment or a string is no call. Then the tree's app/engine.c
passes, and copies of it fail with one take's ENG_CORE replaced by its literal and with a join's guard removed.

  uv run --no-project python tests/lint_eng_core_test.py
"""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools/lint_eng_core.py"

GOOD = """\
static void core2_job(uint32_t arg)
{
    synth_take_voice(SY, ENG_CORE(1, "core2_job's take"), vi, &SK_C2, n, post);
}
static void render_sub(uint32_t n)
{
    synth_render_on(SY, ENG_CORE(0, "drums group"), dg_ord[k], dg_ord[k] + 1, &kd, n);
    synth_take_voice(SY, ENG_CORE(0, "render_sub's take"), ws_ord[p], &SK_MEL, n,
                     ws_r0[p] == 1);
    ENG_ON_CORE(0, "synth_join_begin");
    synth_join_begin(SY, &SK_MEL, n);
    ENG_ON_CORE(0, "synth_join_post");
    synth_join_post(SY, &SK_MEL, n);
    synth_bus_out(SY, ENG_CORE(c, "a post"), t, &SK_MEL, n);
    synth_render_trk(SY, ENG_CORE(c, "a track"), t, &SK_MEL, n);
}
"""
TAKE1 = '    synth_take_voice(SY, ENG_CORE(1, "core2_job\'s take"), vi, &SK_C2, n, post);\n'
LITERAL = GOOD.replace(TAKE1, "    synth_take_voice(SY, 1, vi, &SK_C2, n, post);\n")
BESIDE = GOOD.replace(TAKE1, '    ENG_ON_CORE(1, "x");\n    synth_take_voice(SY, 1, vi, &SK_C2, n, post);\n')
NO_STAGE = GOOD.replace(TAKE1, "    synth_take_voice(SY, ENG_CORE(1), vi, &SK_C2, n, post);\n")
JOIN_BARE = GOOD.replace('    ENG_ON_CORE(0, "synth_join_post");\n', "")
JOIN_EARLY = GOOD.replace('    ENG_ON_CORE(0, "synth_join_post");\n    synth_join_post(SY, &SK_MEL, n);\n',
                          '    ENG_ON_CORE(0, "synth_join_post");\n    x = 1;\n    synth_join_post(SY, &SK_MEL, n);\n')
JOIN_CORE1 = GOOD.replace('ENG_ON_CORE(0, "synth_join_post")', 'ENG_ON_CORE(1, "synth_join_post")')
WAIVED = GOOD.replace(TAKE1, "    synth_take_voice(SY, 1, vi, &SK_C2, n, post);   /* lint_eng_core: waived -- a test's own */\n")
WAIVED_BARE = GOOD.replace(TAKE1, "    synth_take_voice(SY, 1, vi, &SK_C2, n, post);   /* lint_eng_core: waived */\n")
COMMENTED = GOOD + '/* synth_take_voice(SY, 1, vi, &SK_C2, n, 0) */\nstatic const char *w = "synth_bus_out(SY, 0, t, k, n)";\n'
NONE = "static void f(void)\n{\n    g();\n}\n"


def lint(text):
    with tempfile.TemporaryDirectory(prefix="lint_eng_core_") as d:
        p = Path(d) / "engine.c"
        p.write_text(text)
        r = subprocess.run([sys.executable, str(TOOL), str(p)], capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def lint_tree():
    r = subprocess.run([sys.executable, str(TOOL)], cwd=ROOT, capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def lint_copy(old, new):
    with tempfile.TemporaryDirectory(prefix="lint_eng_core_tree_") as d:
        text = (ROOT / "app/engine.c").read_text()
        assert old in text, f"the fixture's edit is not in app/engine.c: {old!r}"
        (Path(d) / "app").mkdir()
        (Path(d) / "app/engine.c").write_text(text.replace(old, new, 1))
        r = subprocess.run([sys.executable, str(TOOL), "--root", d], capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def case(label, text, want, needle=None, count=None):
    code, out = lint_tree() if text is None else lint(text)
    lines = [ln for ln in out.splitlines() if ln.strip()]
    if want == "fail":
        assert code == 1, f"{label}: expected exit 1, got {code}: {out}"
        hits = [ln for ln in lines if needle in ln]
        assert hits, f"{label}: no line names {needle!r}: {out}"
        if count is not None:
            assert len(hits) == count, f"{label}: {len(hits)} lines name {needle!r}, wanted {count}: {out}"
        for ln in hits:
            assert re.match(r".+\.[ch]:\d+: ", ln), f"{label}: not a file:line: what failed: {ln}"
    else:
        assert code == 0, f"{label}: expected exit 0, got {code}: {out}"
        assert len(lines) == 1, f"{label}: a clean run says one line: {out}"
    print(f"  ok   {label}")


def main():
    case("every core through ENG_CORE, each join after ENG_ON_CORE(0, ...), passes", GOOD, "pass")
    case("a literal core fails", LITERAL, "fail", "synth_take_voice's core argument is `1`", count=1)
    case("a guard beside a literal (Task 10's first form) fails", BESIDE, "fail", "core argument is `1`", count=1)
    case("ENG_CORE without its stage fails", NO_STAGE, "fail", "not ENG_CORE(", count=1)
    case("a join with no guard fails", JOIN_BARE, "fail", "synth_join_post is not right after", count=1)
    case("a join's guard a statement earlier fails", JOIN_EARLY, "fail", "synth_join_post is not right after", count=1)
    case("a join's guard naming core 1 fails", JOIN_CORE1, "fail", "synth_join_post is not right after", count=1)
    case("a waiver with a reason passes", WAIVED, "pass")
    case("a waiver with no reason fails", WAIVED_BARE, "fail", "gives no reason", count=1)
    case("a call in a comment or a string is no call", COMMENTED, "pass")
    case("no stage call read fails", NONE, "fail", "no call of", count=1)
    case("tree: app/engine.c passes", None, "pass")
    code, out = lint_copy('synth_take_voice(SY, ENG_CORE(1, "core2_job\'s take"),', "synth_take_voice(SY, 1,")
    assert code == 1 and "core argument is `1`" in out, f"tree-copy: a take's literal core did not fail: {out}"
    print("  ok   tree-copy: app/engine.c with core2_job's take handed a literal 1 fails")
    code, out = lint_copy('    ENG_ON_CORE(0, "synth_join_post");\n', "")
    assert code == 1 and "synth_join_post is not right after" in out, f"tree-copy: a bare join did not fail: {out}"
    print("  ok   tree-copy: app/engine.c with synth_join_post's guard removed fails")
    print("lint_eng_core: ok")


if __name__ == "__main__":
    main()
