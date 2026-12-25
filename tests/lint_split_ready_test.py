#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/lint_split_ready.py: the drums' scratch (the first core's pair) ends before the first core's first pair use,
and nothing uses it as scratch again until the shared track is posted.

Fixtures are small C snippets in a file named engine.c: the order render_sub has (render_drums, the drums group's
synth_render_trk(SY, 0, ...), the takes, synth_join_begin, synth_join_post, then the kit's post) passes, with no clear
call anywhere (the retired rule 1: synth_take_voice clears a pair at a track's first voice, tests/host/bus_test.c's
dirty_pair_first_take holds that). A render_drums call after the first pair use -- between it and synth_join_post, or
moved after synth_join_post -- fails; so does a synth_kit_scratch reach (the call, or a function of the file that
reaches it: drum_post, a noinline helper) from the first pair use -- the drums group's synth_render_trk(SY, 0, ...) or
the first take -- to synth_join_post, and no synth_join_post after the first pair use; the voices gone, the drums gone
and render_sub gone fail as shapes the rule no longer reads; a string naming the scratch is no call. Then the tree's own
app/engine.c passes, a copy of it with any synth_split_ready line taken out passes, and copies fail with render_drums
moved after synth_join_post and with synth_kit_scratch put before its synth_join_post.

  uv run --no-project python tests/lint_split_ready_test.py
"""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools/lint_split_ready.py"

# render_sub's order: the drums, the drums group (a track's render: the first core's pair is cleared by its own
# synth_bus_begin), the takes from the queue, the join after the wait, the shared track's post, the kit's post
ORDER = """\
static void drum_post(int t, uint32_t n)
{
    synth_kit_slots(SY, t, tl, tr, synth_kit_scratch(SY), (int)n);
}
static void render_drums(uint32_t n)
{
    float *tk = synth_kit_scratch(SY);
}

static void render_sub(uint32_t n)
{
    int k;
    int32_t p;
    render_drums(n);
    for (k = 0; k < dg_n; k++)
        synth_render_trk(SY, ENG_CORE(0, "render_sub's drums group"), dg_trk[k], &kd, n);
    while ((k = ws_take0k(&p)) > 0)
        synth_take_voice(SY, ENG_CORE(0, "render_sub's take"), ws_ord[p], &SK_MEL, n, ws_r0[p] == 1);
    synth_join_begin(SY, &SK_MEL, n);
    synth_join_post(SY, &SK_MEL, n);
    drum_post(ws_dt, n);
}
"""
DRUMS = "    render_drums(n);\n"
GROUP = ("    for (k = 0; k < dg_n; k++)\n"
         "        synth_render_trk(SY, ENG_CORE(0, \"render_sub's drums group\"), dg_trk[k], &kd, n);\n")
# (the device's range render until step 7's Task 14: the host's now, and no first pair use for this rule)
GROUP_ON = ("    for (k = 0; k < dg_n; k++)\n"
            "        synth_render_on(SY, ENG_CORE(0, \"render_sub's drums group\"), dg_ord[k], dg_ord[k] + 1, &kd, n);\n")
TAKES = ("    while ((k = ws_take0k(&p)) > 0)\n"
         "        synth_take_voice(SY, ENG_CORE(0, \"render_sub's take\"), ws_ord[p], &SK_MEL, n, ws_r0[p] == 1);\n")
BEGIN = "    synth_join_begin(SY, &SK_MEL, n);\n"
POST = "    synth_join_post(SY, &SK_MEL, n);\n"
KIT = "    drum_post(ws_dt, n);\n"

WITH_CLEAR = ORDER.replace(DRUMS, DRUMS + "    synth_split_ready(SY, n);\n")   # (the old call: no longer read)
DRUMS_AFTER_POST = ORDER.replace(DRUMS, "").replace(POST, POST + DRUMS)
DRUMS_IN_SPAN = ORDER.replace(DRUMS, "").replace(BEGIN, DRUMS + BEGIN)
DRUMS_AFTER_GROUP = ORDER.replace(DRUMS, "").replace(GROUP, GROUP + DRUMS)
SCRATCH_GROUP_TAKE = ORDER.replace(TAKES, "    float *x = synth_kit_scratch(SY);\n" + TAKES)
SCRATCH_IN = ORDER.replace(BEGIN, "    float *x = synth_kit_scratch(SY);\n" + BEGIN)
POST_EARLY = ORDER.replace(POST + KIT, KIT + POST)
NO_POST = ORDER.replace(POST, "")
NO_VOICES = ORDER.replace(GROUP, "").replace(TAKES, "")
NO_DRUMS = ORDER.replace(DRUMS, "")
NO_RENDER_SUB = ORDER.replace("static void render_sub(", "static void render_sub_block(")
NO_GROUP = ORDER.replace(GROUP, "")
TAKE_ONLY = NO_GROUP.replace(TAKES, "    synth_take_voice(SY, 0, 3, &SK_MEL, n, 1);\n")
TAKE0 = NO_GROUP.replace(TAKES, "    while ((k = ws_take0()) >= 0)\n        synth_render_trk(SY, 0, k, &SK_MEL, n);\n")
OLD_RANGE = NO_GROUP.replace(TAKES, GROUP_ON)     # (a synth_render_on(SY, 0, ...) is nobody's pair use now)
SCRATCH_STRING = ORDER.replace(BEGIN, "    puts(\"{ synth_kit_scratch(SY) }\");\n" + BEGIN)
# a noinline helper (csrc's reader names it) that uses the scratch, called between the first pair use and the post
NOINLINE_IN = ("__attribute__((noinline)) static void kit_peek(uint32_t n)\n{\n    float *x = synth_kit_scratch(SY);\n}\n"
               + ORDER.replace(BEGIN, "    kit_peek(n);\n" + BEGIN))
DRUMS_IN_COMMENT = NO_DRUMS.replace(GROUP, "    /* render_drums(n); the drums, removed */\n" + GROUP)


def lint(files):
    """The lint over a fixture directory: (exit code, its output)"""
    with tempfile.TemporaryDirectory(prefix="lint_split_ready_") as d:
        paths = []
        for name, text in files.items():
            (Path(d) / name).write_text(text)
            paths.append(str(Path(d) / name))
        r = subprocess.run([sys.executable, str(TOOL)] + paths, capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def lint_tree():
    r = subprocess.run([sys.executable, str(TOOL)], cwd=ROOT, capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def lint_text(text):
    """The lint over a copy of the tree with app/engine.c's text `text` ((code, output)): --root makes the copy the tree"""
    with tempfile.TemporaryDirectory(prefix="lint_split_ready_tree_") as d:
        (Path(d) / "app").mkdir()
        (Path(d) / "app/engine.c").write_text(text)
        r = subprocess.run([sys.executable, str(TOOL), "--root", d], capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def engine_text():
    return (ROOT / "app/engine.c").read_text()


def case(label, files, want, needle=None, count=None, total=None):
    """Run a fixture (or the tree, files = None) and hold the lint to `want`: exit 1 with `needle` at `count` lines
    (and `total` finding lines in all, when given), or exit 0 with one summary line and no finding"""
    code, out = lint_tree() if files is None else lint(files)
    lines = [ln for ln in out.splitlines() if ln.strip()]
    if want == "fail":
        assert code == 1, f"{label}: expected exit 1, got {code}: {out}"
        hits = [ln for ln in lines if needle in ln]
        assert hits, f"{label}: no line names {needle!r}: {out}"
        if count is not None:
            assert len(hits) == count, f"{label}: {len(hits)} lines name {needle!r}, wanted {count}: {out}"
        if total is not None:
            assert len(lines) == total, f"{label}: {len(lines)} findings, wanted {total}: {out}"
        for ln in hits:
            assert re.match(r".+\.[ch]:\d+: ", ln), f"{label}: not a file:line: what failed: {ln}"
    else:
        assert code == 0, f"{label}: expected exit 0, got {code}: {out}"
        assert len(lines) == 1, f"{label}: a clean run says one line: {out}"
    print(f"  ok   {label}")


def main():
    case("order: the drums, the drums group, the takes, the join, the post, the kit's post passes (no clear call)",
         {"engine.c": ORDER}, "pass")
    case("order: an old clear call after the drums is not read (rule 1 retired)", {"engine.c": WITH_CLEAR}, "pass")
    case("drums: render_drums moved after synth_join_post fails, the new rule alone",
         {"engine.c": DRUMS_AFTER_POST}, "fail", "render_drums is called after the first core's first pair use",
         count=1, total=1)
    case("drums: render_drums between the takes and synth_join_post fails, once",
         {"engine.c": DRUMS_IN_SPAN}, "fail", "render_drums is called after the first core's first pair use",
         count=1, total=1)
    case("drums: render_drums after the drums group's synth_render_trk(SY, 0, ...) fails (the group is a pair use)",
         {"engine.c": DRUMS_AFTER_GROUP}, "fail", "render_drums is called after the first core's first pair use",
         count=1, total=1)
    case("scratch: synth_kit_scratch between the drums group's synth_render_trk(SY, 0, ...) and the first take fails",
         {"engine.c": SCRATCH_GROUP_TAKE}, "fail", "synth_kit_scratch is called between", count=1, total=1)
    case("scratch: synth_kit_scratch before synth_join_post fails",
         {"engine.c": SCRATCH_IN}, "fail", "synth_kit_scratch is called between", count=1, total=1)
    case("scratch: the kit's post (drum_post reaches synth_kit_scratch) before synth_join_post fails",
         {"engine.c": POST_EARLY}, "fail", "through drum_post", count=1, total=1)
    case("scratch: a noinline function using it, called before the post, fails",
         {"engine.c": NOINLINE_IN}, "fail", "through kit_peek", count=1, total=1)
    case("scratch: a string is not a call (its braces not a body's either)", {"engine.c": SCRATCH_STRING}, "pass")
    case("shape: no synth_join_post after the first pair use fails", {"engine.c": NO_POST},
         "fail", "no synth_join_post follows", count=1)
    case("shape: a first synth_take_voice(SY, 0, ...) is the first pair use too (no drums group)",
         {"engine.c": TAKE_ONLY}, "pass")
    case("shape: the pre-queue ws_take0() is the first pair use too", {"engine.c": TAKE0}, "pass")
    case("shape: a synth_render_on(SY, 0, ...) is no first pair use (the drums group's call is synth_render_trk's)",
         {"engine.c": OLD_RANGE}, "fail", "voices were not read", count=1)
    case("shape: the first core's voices gone fails", {"engine.c": NO_VOICES}, "fail", "voices were not read", count=1)
    case("shape: the drums gone fails", {"engine.c": NO_DRUMS}, "fail", "no longer calls render_drums", count=1)
    case("shape: the drums only in a comment do not count", {"engine.c": DRUMS_IN_COMMENT},
         "fail", "no longer calls render_drums", count=1)
    case("shape: render_sub gone fails", {"engine.c": NO_RENDER_SUB}, "fail", "render_sub was not read", count=1)
    case("tree: app/engine.c passes", None, "pass")
    text = engine_text()
    code, out = lint_text(re.sub(r"(?m)^.*\bsynth_split_ready[ \t]*\(.*\n", "", text))
    assert code == 0, f"tree-copy: app/engine.c without a synth_split_ready line did not pass: {out}"
    print("  ok   tree-copy: app/engine.c without any synth_split_ready line passes")
    m = re.search(r"(?m)^([ \t]*)render_drums\(n\);[^\n]*\n", text)
    assert m, "tree-copy: no render_drums(n); line in app/engine.c"
    moved = text[:m.start()] + text[m.end():]
    moved = re.sub(r"(?m)^([ \t]*)synth_join_post\(SY, &SK_MEL, n\);[^\n]*\n",
                   lambda j: j.group(0) + j.group(1) + "render_drums(n);\n", moved, count=1)
    moved = re.sub(r"(?m)^.*\bsynth_split_ready[ \t]*\(.*\n", "", moved)
    code, out = lint_text(moved)
    finds = [ln for ln in out.splitlines() if ln.strip()]
    assert code == 1 and len(finds) == 1 and "render_drums is called after the first core's first pair use" in out, (
        f"tree-copy: render_drums after the real synth_join_post did not fail on the new rule alone: {out}")
    print("  ok   tree-copy: app/engine.c with render_drums moved after its synth_join_post fails, the new rule alone")
    assert "    synth_join_post(SY, &SK_MEL, n);" in text, "tree-copy: no synth_join_post line in app/engine.c"
    code, out = lint_text(text.replace("    synth_join_post(SY, &SK_MEL, n);",
                                       "    (void)synth_kit_scratch(SY);\n    synth_join_post(SY, &SK_MEL, n);", 1))
    assert code == 1 and "synth_kit_scratch is called between" in out, (
        f"tree-copy: the scratch before the real synth_join_post did not fail: {out}")
    print("  ok   tree-copy: app/engine.c with synth_kit_scratch before its synth_join_post fails")
    print("lint_split_ready: ok")


if __name__ == "__main__":
    main()
