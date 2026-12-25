#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The precise maths stays off the audio path (cheap maths spec docs/superpowers/specs/2026-12-17-cheap-maths-design.md
§7.4; "accuracy is overrated").

Why: base/include/fastmath.h's fm_* are near libm, several times the cost of app/dsp/qmath.h's qm_* forms, and every
audio-path site met its budget (spec §4.3) with a qm_ form when the sweep moved them (2026-12-17). A precise call
written into a render, a set-up or a coefficient afterwards costs the core again with nothing heard for it, and no
test fails: the sound is the same. So a call of the precise family -- fm_exp2f, fm_exp2_nf, fm_expf, fm_log2f, fm_logf,
fm_powf, fm_db2lin, fm_tanhf, fm_sinf, fm_cosf, fm_sin_pi, fm_wrap_pi, fm_tanf, fm_sin_turns, fm_sqrtf, fm_rsqrtf, and
the wrappers over them, synth.c's sy_exp2 and sy_exp and h1's exp2fx -- in an audio-path file fails.

The audio path: app/dsp/**/*.{c,h,inc} and app/engine.c (its metronome, pan law and throws), less EXEMPT (each with
its reason). A legitimate site carries a waiver on the call's line, `lint_qm: <why>`: a value shown, saved or
compared, a test's own measurement, a phasor's set-up that must be exact, or an error the spec's §5.2 amplifies (a
recurrence's rescale a sample). A waiver with no reason fails, and so does one on a line with no such call (a waiver
outliving its call excuses the next one written there). It reads the code, not comments or strings. Each finding is
file:line: what failed. Exit 1 with them.

    tools/lint_qmath.py [--root DIR]      (make lint)
"""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from csrc import blank, line_of  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
PRECISE = ("fm_exp2f fm_exp2_nf fm_expf fm_log2f fm_logf fm_powf fm_db2lin fm_tanhf fm_sinf fm_cosf fm_sin_pi "
           "fm_wrap_pi fm_tanf fm_sin_turns fm_sqrtf fm_rsqrtf sy_exp2 sy_exp exp2fx").split()
CALL = re.compile(r"\b(" + "|".join(PRECISE) + r")\s*\(")
WAIVER = re.compile(r"lint_qm:\s*(\S?)")
PATHS = ("app/dsp", "app/engine.c")
EXEMPT = {
    "app/dsp/bench.c": "the device bench: its rows time the precise family beside the cheap one (spec §6.2)",
    "app/dsp/spike": "host-only spike rungs, frozen for tests/host/engines_match (synth.h: never in the device build)",
}


def files(root):
    for p in PATHS:
        base = root / p
        found = [base] if base.is_file() else sorted(q for q in base.rglob("*") if q.suffix in (".c", ".h", ".inc"))
        for f in found:
            rel = f.relative_to(root).as_posix()
            if not any(rel == e or rel.startswith(e + "/") for e in EXEMPT):
                yield rel, f


def check(root):
    out = []
    for rel, f in files(root):
        text = f.read_text()
        code = blank(text)
        lines = text.split("\n")
        called = set()
        for m in CALL.finditer(code):
            # a definition (`float sy_exp2(float x)`, `f32 exp2fx(f32 x)`) is no call: a type word right before it
            if re.search(r"\b(float|f32|double|void)\s*$", code[max(0, m.start() - 40):m.start()]):
                continue
            ln = line_of(code, m.start())
            called.add(ln)
            w = WAIVER.search(lines[ln - 1])
            if not w:
                out.append(f"{rel}:{ln}: {m.group(1)} on the audio path: a qm_ form (app/dsp/qmath.h), or "
                           f"`lint_qm: <why>` on the line")
            elif not w.group(1):
                out.append(f"{rel}:{ln}: a lint_qm waiver with no reason")
        for i, line in enumerate(lines, 1):
            if WAIVER.search(line) and i not in called:
                out.append(f"{rel}:{i}: a lint_qm waiver on a line with no precise call (stale: delete it)")
    return out


def main(argv):
    root = Path(argv[argv.index("--root") + 1]) if "--root" in argv else ROOT
    out = check(root)
    for o in out:
        print(o)
    n = sum(1 for _ in files(root))
    print(f"lint_qmath: {n} files, {len(out)} findings")
    return 1 if out else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
