#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/lint_hybrid_region.py: a host program that builds the synth takes the base and the region's sets, or says why not.

Fixtures are small C files in a scratch tree (the lint reads it with --root): a synth program (synth.h, SYNTH_C, bench.c,
engine.c or frames.h) with res_base(); passes, with /* region-base: none -- why */ passes, with neither fails, and a
region-sets waiver alone does not excuse the base; res_base(); in a comment, a waiver with no reason, and the file with no
main() do not count; a file that includes hybrid.c (no synth.h) is in the region-sets rule's scope, which the old scope
missed (hw_bench.c, hybrid_prof.c, frames_match.c, engine_slot_test.c). The app, whose app_init sets the base, is exempt.
A binding with no hyb_resolve_all(); after it in its block fails (in a comment, before the binding, or in an outer block
does not count; inside an inner block after it does: app_init's): the render parses no set since spec 4.6.
Then the tree's own sources pass, and a copy of tests/host/dsp_hash.c with its res_base(); deleted fails: a driver that
lost the base measured silent frames, and left make test green until the lint held them to it; so does one with its
hyb_resolve_all(); deleted.

  uv run --no-project python tests/lint_hybrid_region_test.py
"""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools/lint_hybrid_region.py"

BODY = "int main(void)\n{\n%s    return 0;\n}\n"
BIND = "    hyb_bank_hook_set(instr_find);\n    hyb_resolve_all();\n"
BIND_ONLY = "    hyb_bank_hook_set(instr_find);\n"
BASE = "    res_base();\n"
PIANO = "    hyb_builtin_hook = instr_builtin;\n"
SETS_WAIVER = "/* hybrid-region: none -- the builtin piano only (sound_default) */\n"
BASE_WAIVER = "/* region-base: none -- renders no synth voice, it reads the tables themselves */\n"


def prog(include, calls="", head=""):
    return f'{head}#include {include}\n' + BODY % calls


SYNTH_OK = prog('"synth.h"', BIND + BASE)
SYNTH_NO_BASE = prog('"synth.h"', BIND)
SYNTH_BASE_WAIVED = prog('"synth.h"', BIND, BASE_WAIVER)


def lint(files, root_files=None):
    """The lint over a scratch tree holding `files` ({relative path: text}): (exit code, its output)"""
    with tempfile.TemporaryDirectory(prefix="lint_hybrid_region_") as d:
        for name, text in files.items():
            p = Path(d) / name
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text(text)
        r = subprocess.run([sys.executable, str(TOOL), "--root", d], capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def case(label, files, want, needle=None, count=None):
    """Hold the lint to `want` on a fixture tree (files = None: the repository itself): exit 1 with `needle` on `count`
    file:line: lines, or exit 0 with its one summary line"""
    if files is None:
        r = subprocess.run([sys.executable, str(TOOL)], cwd=ROOT, capture_output=True, text=True)
        code, out = r.returncode, r.stdout + r.stderr
    else:
        code, out = lint(files)
    lines = [ln for ln in out.splitlines() if ln.strip()]
    if want == "fail":
        assert code == 1, f"{label}: expected exit 1, got {code}: {out}"
        hits = [ln for ln in lines if needle in ln]
        assert hits, f"{label}: no line names {needle!r}: {out}"
        if count is not None:
            assert len(hits) == count, f"{label}: {len(hits)} lines name {needle!r}, wanted {count}: {out}"
        for ln in hits:
            assert re.match(r".+\.c:\d+: ", ln), f"{label}: not a file:line: what failed: {ln}"
    else:
        assert code == 0, f"{label}: expected exit 0, got {code}: {out}"
        assert len(lines) == 1, f"{label}: a clean run says one line: {out}"
    print(f"  ok   {label}")


def main():
    case("base: synth.h with res_base(); passes", {"a.c": SYNTH_OK}, "pass")
    case("base: no res_base() and no waiver fails", {"a.c": SYNTH_NO_BASE}, "fail", "res_base()", count=1)
    case("base: its own waiver, with a reason, passes", {"a.c": SYNTH_BASE_WAIVED}, "pass")
    case("base: the waiver with no reason fails", {"a.c": prog('"synth.h"', BIND, "/* region-base: none -- */\n")},
         "fail", "res_base()", count=1)
    case("base: the region sets' waiver does not excuse it",
         {"a.c": prog('"synth.h"', "", SETS_WAIVER)}, "fail", "res_base()", count=1)
    case("base: res_base(); only in a comment does not count",
         {"a.c": prog('"synth.h"', BIND + "    /* res_base(); */\n    // res_base();\n")}, "fail", "res_base()", count=1)
    case("base: SYNTH_C, bench.c, engine.c and frames.h includers are synth programs too",
         {"a.c": prog("SYNTH_C", BIND), "b.c": prog('"dsp/bench.c"', BIND), "c.c": prog('"../../app/engine.c"', BIND),
          "d.c": prog('"frames.h"', BIND)}, "fail", "res_base()", count=4)
    case("base: the app (it includes app.c) sets it in app_init", {"a.c": prog('"app.c"', BIND)}, "pass")
    case("scope: a file with no main() is not read", {"a.c": '#include "synth.h"\nstatic int x;\n'}, "pass")
    case("sets: a hybrid.c includer with neither the binding nor a waiver fails (the old scope missed it)",
         {"a.c": prog('"../../app/dsp/hybrid.c"')}, "fail", "hyb_bank_hook", count=1)
    case("sets: a hybrid.c includer with the binding and the piano passes (it has no synth_wt: no res_base())",
         {"a.c": prog('"../../app/dsp/hybrid.c"', BIND + PIANO)}, "pass")
    case("sets: its waiver passes it too", {"a.c": prog('"../../app/dsp/hybrid.c"', PIANO, SETS_WAIVER)}, "pass")
    case("piano: a hybrid.c or hybrid.h includer without hyb_builtin_hook = instr_builtin; fails",
         {"a.c": prog('"../../app/dsp/hybrid.c"', BIND), "b.c": prog('"hybrid.h"', BIND)}, "fail",
         "hyb_builtin_hook", count=2)
    case("piano: its own waiver, with a reason, passes",
         {"a.c": prog('"hybrid.h"', BIND, BASE_WAIVER)}, "pass")
    case("piano: the waiver with no reason, and the region sets' waiver, do not excuse it",
         {"a.c": prog('"hybrid.h"', BIND, "/* region-base: none -- */\n"), "b.c": prog('"hybrid.h"', "", SETS_WAIVER)},
         "fail", "hyb_builtin_hook", count=2)
    case("piano: the assignment only in a comment does not count",
         {"a.c": prog('"hybrid.h"', BIND + "    /* hyb_builtin_hook = instr_builtin; */\n")}, "fail", "hyb_builtin_hook", count=1)
    case("piano: a synth program is held to res_base(), not to the hook (res_base() sets it)",
         {"a.c": SYNTH_OK}, "pass")
    case("sets: a frames.h or bench.c includer with only the base fails the sets rule",
         {"a.c": prog('"frames.h"', BASE), "b.c": prog('"dsp/bench.c"', BASE)}, "fail", "hyb_bank_hook", count=2)
    case("parse: the binding without hyb_resolve_all(); fails (the render parses nothing: the exciter)",
         {"a.c": prog('"synth.h"', BIND_ONLY + BASE)}, "fail", "hyb_resolve_all", count=1)
    case("parse: hyb_resolve_all(); only in a comment does not count",
         {"a.c": prog('"synth.h"', BIND_ONLY + "    /* hyb_resolve_all(); */\n" + BASE)}, "fail", "hyb_resolve_all",
         count=1)
    case("parse: hyb_resolve_all(); before the binding does not count (it parses with no finder)",
         {"a.c": prog('"synth.h"', "    hyb_resolve_all();\n" + BIND_ONLY + BASE)}, "fail", "hyb_resolve_all", count=1)
    case("parse: a binding in a block of its own needs its own call (synth_test's preset loop)",
         {"a.c": prog('"synth.h"', BIND + "    {\n" + BIND_ONLY + "    }\n" + BASE)}, "fail", "hyb_resolve_all",
         count=1)
    case("parse: a binding with its call in an inner block passes (app_init's else)",
         {"a.c": prog('"synth.h"', BIND_ONLY + "    if (ok) {\n        hyb_resolve_all();\n    }\n" + BASE)}, "pass")
    case("tree: the repository's own programs pass", None, "pass")
    src = (ROOT / "tests/host/dsp_hash.c").read_text()
    assert BASE.strip() in src, "tests/host/dsp_hash.c does not call res_base(); (the fixture's edit is gone)"
    case("tree-copy: dsp_hash.c with its res_base(); deleted fails",
         {"tests/host/dsp_hash.c": src.replace(BASE.strip(), "", 1)}, "fail", "res_base()", count=1)
    assert "hyb_resolve_all();" in src, "tests/host/dsp_hash.c calls no hyb_resolve_all(); (the fixture's edit is gone)"
    case("tree-copy: dsp_hash.c with its hyb_resolve_all(); deleted fails",
         {"tests/host/dsp_hash.c": src.replace("hyb_resolve_all();", "", 1)}, "fail", "hyb_resolve_all", count=1)
    print("lint_hybrid_region: ok")


if __name__ == "__main__":
    main()
