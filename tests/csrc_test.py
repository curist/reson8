#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/csrc.py: the shared C reader, and the conditional compilation it blanks for a build's view.

With the device's defines (PLAT_HOST 0, SYNTH_QUICK_CHECK 0, SYNTH_COUNT 0, XY_VPROF 0, XY_BENCH 0, AUDIT_ON 0) the arms
the device does not compile are blanked, line numbers kept: #ifndef/#else, #if/#elif/#else, nesting, `#if defined(A) && !B`,
`#ifdef SYNTH_COUNT` at 0. A condition the listed names cannot decide (synth.h:633's `!defined(PLAT_HOST) &&
defined(__has_include)`, `__clang__`, `WT_NLEVEL > 1`) keeps every arm with a note; frames.h:61's `XY_BENCH && (defined
(__GNUC__) ...)` decides 0 by short-circuit. The host audit's: audit.h's guard decides 0 by short-circuit (PLAT_HOST
0), and `#if AUDIT_ON` is blanked by AUDIT_ON 0 (csrc tracks no #define). Then the moved functions: a noinline
function is found by its name.

  uv run --no-project python tests/csrc_test.py
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import csrc  # noqa: E402

DEV = csrc.DEVICE_DEFINES


def kept(text, defines=DEV):
    """(the words left in the code, the notes)"""
    notes = []
    out = csrc.blank(text, defines, notes)
    assert out.count("\n") == text.count("\n"), "line numbers moved"
    return set(out.split()) - {"#if", "#else", "#endif", "#elif", "#ifdef", "#ifndef"}, notes


def case(label, text, keep, drop, notes=0, defines=DEV):
    got, ns = kept(text, defines)
    assert keep <= got, f"{label}: missing {keep - got}"
    assert not (drop & got), f"{label}: still there {drop & got}"
    assert len(ns) == notes, f"{label}: {len(ns)} notes, wanted {notes}: {ns}"
    print(f"  ok   {label}")


def main():
    case("#ifndef X / #else: X unset takes the first", "#ifndef XY_VPROF\nA\n#else\nB\n#endif\n", {"A"}, {"B"})
    case("#ifdef at 0 blanks its arm (SYNTH_COUNT 0)", "#ifdef SYNTH_COUNT\nA\n#endif\nB\n", {"B"}, {"A"})
    case("#if X / #elif / #else with X 0 and Y 1", "#if PLAT_HOST\nA\n#elif defined(Y)\nB\n#else\nC\n#endif\n",
         {"C"}, {"A", "B"}, defines={**DEV, "Y": 0})
    case("#elif taken, the #else after it dropped", "#if PLAT_HOST\nA\n#elif Y\nB\n#else\nC\n#endif\n",
         {"B"}, {"A", "C"}, defines={**DEV, "Y": 1})
    case("nested: a dead outer holds the inner's every arm dead",
         "#ifdef PLAT_HOST\n#if 1\nA\n#else\nB\n#endif\n#else\nC\n#endif\n", {"C"}, {"A", "B"})
    case("nested: a live outer, a dead inner", "#ifndef PLAT_HOST\n#ifdef SYNTH_COUNT\nA\n#endif\nB\n#endif\n",
         {"B"}, {"A"})
    case("#if defined(A) && !B", "#if defined(A) && !B\nX\n#else\nZ\n#endif\n", {"X"}, {"Z"},
         defines={"A": 1, "B": 0})
    case("#if defined(A) && !B, B set", "#if defined(A) && !B\nX\n#else\nZ\n#endif\n", {"Z"}, {"X"},
         defines={"A": 1, "B": 1})
    case("synth.h:633's shape: undecided, both arms kept with a note",
         "#if !defined(PLAT_HOST) && defined(__has_include)\nA\n#else\nB\n#endif\n", {"A", "B"}, set(), notes=1)
    case("frames.h:61's shape decides 0 by short-circuit",
         "#if XY_BENCH && (defined(__GNUC__) || defined(__clang__))\nA\n#else\nB\n#endif\n", {"B"}, {"A"})
    case("audit.h's guard decides 0 by short-circuit (PLAT_HOST 0)",
         "#if defined(PLAT_HOST) && !defined(PLAT_WEB) && defined(__APPLE__) && !defined(SYNTH_QUICK_CHECK) && "
         "!defined(SYNTH_COUNT)\n#define AUDIT_ON 1\n#else\n#define AUDIT_ON 0\n#endif\n", {"0"}, {"1"})
    case("#if AUDIT_ON blanked in the device's view (AUDIT_ON 0)", "#if AUDIT_ON\nA\n#else\nB\n#endif\n", {"B"}, {"A"})
    case("an unlisted condition (WT_NLEVEL > 1) keeps both arms, one note", "#if WT_NLEVEL > 1\nA\n#else\nB\n#endif\n",
         {"A", "B"}, set(), notes=1)
    case("an include guard keeps its body", "#ifndef FOO_H\n#define FOO_H\nA\n#endif\n", {"A"}, set(), notes=1)
    case("an undecided #if then an #elif: the later arms stay too", "#if __clang__\nA\n#elif 1\nB\n#else\nC\n#endif\n",
         {"A", "B", "C"}, set(), notes=1)
    case("no defines: nothing blanked", "#ifdef PLAT_HOST\nA\n#else\nB\n#endif\n", {"A", "B"}, set(), defines=None)
    code = csrc.blank("/* c */ int a = \"{\"; // x\n")
    assert "{" not in code and "c" not in code.replace("int", ""), code
    print("  ok   comments and strings blanked")
    src = csrc.blank("__attribute__((noinline)) static void helper(int a, float *b)\n{\n  go(a, b[0]);\n}\n"
                     "static int plain(void) { return 1; }\n")
    fns = csrc.functions(src)
    assert set(fns) == {"helper", "plain"}, fns
    assert fns["helper"][0] == ["a", "b"] and fns["plain"][0] == [""], fns
    assert [(c, a) for c, a, _ in csrc.calls(src[fns["helper"][1]:fns["helper"][2]])] == [("go", ["a", " b[0]"])]
    print("  ok   functions and calls: a noinline function is found by its name")
    print("csrc: ok")


if __name__ == "__main__":
    main()
