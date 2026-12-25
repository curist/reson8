#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A host program that builds the synth gets what the firmware reads from the region, or says why it need not: two rules.

THE REGION'S SETS. The hybrid finds every set but the builtin piano (guitar, bass, flute, trumpet, violin, ...) in the
instruments' region, through its finder (app/dsp/hybrid.h: hyb_bank_hook_set), which app.c sets to instr_find. A host
program that leaves it unset gets the 8 ms exciter for each of those sets, silently: synth_test's level floor, the
preset gate's dry levels and spectra, preset_peaks and eng_bench all measured that burst for five presets until
2026-11-25, found when the violin's slower attack faded the burst under the floor. So each tracked C file with a main()
that includes the synth (synth.h, hybrid.h or SYNTH_C), or what builds it (hybrid.c, bench.c, engine.c, frames.h:
hw_bench.c, hybrid_prof.c, frames_match.c and engine_slot_test.c reached the synth that way and escaped the rule until
2026-12-02), must either
  - set it:      hyb_bank_hook_set(instr_find);
  - or say why:  /* hybrid-region: none -- <the reason> */
and a binding is followed, in its own block, by hyb_resolve_all(); -- the sets are parsed on the main loop only and the
render only looks them up (hyb_lookup: spec 4.6, 2026-12-10), so a program that only binds the finder plays the exciter
for every set but the piano, the same silent failure as no binding. Checked in every tracked C file that binds it
(app.c's app_init included), main() or not.

THE BASE. What used to be compiled into the image (the frames wavetables and the builtin piano) is now read from the
region, and a host program that builds the synth without it renders frames as silence and the piano as the exciter,
quietly: a bench or a hash that measured nothing. Each such program (a synth program: it includes synth.h, SYNTH_C,
bench.c, engine.c or frames.h) must either
  - take it:     res_base();   (tests/host/res_base.h, at the start of main), or be the app, whose app_init sets it
  - or say why:  /* region-base: none -- <the reason> */
A program on the hybrid alone (it includes hybrid.h or hybrid.c and none of those: no synth_wt to set) must either
  - set it:      hyb_builtin_hook = instr_builtin;
  - or say why:  the same /* region-base: none -- <the reason> */
A separate waiver from the region sets' one, so that "region sets: none" never covers the base by accident.

  uv run --no-project python tools/lint_hybrid_region.py      (make lint; exit 1, file:line: what failed, for each)
"""
import argparse
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
INC = r'#\s*include\s+("(?:[^"]*/)?%s"|%s)'
SYNTH = re.compile(INC % (r"(?:synth\.h|bench\.c|engine\.c|frames\.h)", "SYNTH_C"))      # builds the synth (the base)
IN_SCOPE = re.compile(INC % (r"(?:synth\.h|hybrid\.h|hybrid\.c|bench\.c|engine\.c|frames\.h)", "SYNTH_C"))  # the sets
APP = re.compile(r'#\s*include\s+"(?:[^"]*/)?app\.c"')                                  # the app's unity build
MAIN = re.compile(r'^\s*int\s+main\s*\(', re.M)
BOUND = re.compile(r'hyb_bank_hook_set\s*\(\s*instr_find\s*\)\s*;')
WAIVED = re.compile(r'/\*\s*hybrid-region:\s*none\s*--\s*\S.*?\*/')
BASE = re.compile(r'\bres_base\s*\(\s*\)\s*;')
PIANO = re.compile(r'hyb_builtin_hook\s*=\s*instr_builtin\s*;')
HYBRID = re.compile(INC % (r"(?:hybrid\.h|hybrid\.c)", "(?!)"))                           # a hybrid program (the piano)
BASE_WAIVED = re.compile(r'/\*\s*region-base:\s*none\s*--\s*\S.*?\*/')
COMMENT = re.compile(r'/\*.*?\*/|//[^\n]*', re.S)
RESOLVE_ALL = re.compile(r'\bhyb_resolve_all\s*\(\s*\)')


def block_rest(code: str, at: int) -> str:
    """the code from `at` to the end of the block it is in (its closing brace, or the file's end)"""
    depth = 0
    for i in range(at, len(code)):
        if code[i] == "{":
            depth += 1
        elif code[i] == "}":
            depth -= 1
            if depth < 0:
                return code[at:i]
    return code[at:]


def sources(root: Path) -> list[str]:
    if (root / ".git").exists():
        return subprocess.check_output(["git", "ls-files", "*.c"], cwd=root, text=True).split()
    return sorted(str(p.relative_to(root)) for p in root.rglob("*.c"))


def findings(root: Path = ROOT) -> list[str]:
    bad = []
    for f in sources(root):
        s = (root / f).read_text(errors="replace")
        code = COMMENT.sub(lambda c: re.sub(r"[^\n]", " ", c.group(0)), s)   # (blanked in place: offsets are lines)
        for b in BOUND.finditer(code):
            if not RESOLVE_ALL.search(block_rest(code, b.end())):
                bad.append(f"{f}:{code.count(chr(10), 0, b.start()) + 1}: binds the region's finder (instr_find) but "
                           f"calls no hyb_resolve_all(); after it in that block: the render parses no set, so every "
                           f"set but the piano plays the exciter")
        m = MAIN.search(s)
        if not m or not IN_SCOPE.search(s):
            continue
        line = s.count("\n", 0, m.start()) + 1
        code = COMMENT.sub("", s)                # a call in a comment is not a call
        if not BOUND.search(code) and not WAIVED.search(s):
            bad.append(f"{f}:{line}: builds the synth but neither calls hyb_bank_hook_set(instr_find); nor says "
                       f"/* hybrid-region: none -- why */")
        if SYNTH.search(s) and not APP.search(s) and not BASE.search(code) and not BASE_WAIVED.search(s):
            bad.append(f"{f}:{line}: builds the synth but neither calls res_base(); nor says "
                       f"/* region-base: none -- why */ (the frames tables are the region's: without the base frames "
                       f"renders silence)")
        elif (HYBRID.search(s) and not SYNTH.search(s) and not APP.search(s) and not PIANO.search(code)
              and not BASE_WAIVED.search(s)):
            bad.append(f"{f}:{line}: builds the hybrid but neither sets hyb_builtin_hook = instr_builtin; nor says "
                       f"/* region-base: none -- why */ (the builtin piano is the region's: without it a piano note is "
                       f"the exciter)")
    return bad


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", type=Path, default=ROOT, help="the tree to read (the test's fixtures)")
    bad = findings(ap.parse_args().root)
    if bad:
        print("lint_hybrid_region:", file=sys.stderr)
        for b in bad:
            print(b, file=sys.stderr)
        return 1
    print("Hybrid region: every host program that builds the synth binds its sets and the base, or says why not.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
