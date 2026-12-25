#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""One engine's consumers, for a subtraction task (docs/superpowers/plans/2026-11-15-engine-subtraction.md).

Code-only on purpose: bare words are not evidence (`sample` appears in the retained codec, `slice` in the retained bank
tool), so this looks for the engine's enum token, its symbol family and its preset recipe, and separately for the
fixtures that select it by NUMBER (`.xy`: `param N engine X`, `expect parN.engine X`, `turn ALGO`).

  python3 tools/engine_refs.py trio
exit 1 when nothing is found (so a task can assert an engine is gone), 0 when something still refers to it."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
# the symbol family each engine owns (synth.h EG_*): a task must delete these too. The removed engines' families stay
# (a check that one is gone), but jacquard's wt_ is frames' now, and sample's smp_ the retained codec's (record 27)
SYMS = {"midi": [], "kit": [], "hybrid": ["hy_"], "pm": ["pm_"], "pulse": ["pulse_"], "lofi": ["lofi_", "lf_"],
        "frames": ["wt_"], "h1": ["h1_"], "vox": ["vox_", "vx_"],
        "knit": ["knit_"], "rayon": ["rayon_"], "jacquard": [], "bellows": ["organ_"], "cane": [], "voile": ["vo_"],
        "sample": ["smp_"], "slice": ["slc_"], "trio": ["trio_", "tr_"]}
# synth.h's numbers (the engines' order): a fixture can select an engine without ever naming it.
# A removed engine has none (LOOM's numbers went with the renumber: its old one is a current engine's now)
NUM = {"midi": 0, "kit": 1, "hybrid": 2, "pm": 3, "pulse": 4, "lofi": 5, "vox": 6, "frames": 7, "h1": 8}
DIRS = ["app", "tools", "tests", "app/fm1.toml"]
SKIP = ("build/", "build/app/", "docs/")


def files():
    for d in DIRS:
        p = ROOT / d
        if p.is_file():
            yield p
        for f in sorted(p.rglob("*")):
            rel = str(f.relative_to(ROOT))
            if f.is_file() and not rel.startswith(SKIP) and f.suffix in (".c", ".h", ".py", ".sh", ".toml", ".xy"):
                yield f


def main(argv):
    if len(argv) != 1 or argv[0] not in SYMS:
        print("engine_refs.py ENGINE  (one of: %s)" % ", ".join(SYMS), file=sys.stderr)
        return 2
    name = argv[0]
    pats = [re.compile(r"\bEG_%s\b" % name.upper()), re.compile(r"\b%s\.py\b" % name)]
    pats += [re.compile(r"\b%s\w*\s*\(" % s) for s in SYMS[name]]
    num = re.compile(r"(engine\s+%d\b|par\w*\.engine\s+%d\b)" % (NUM[name], NUM[name])) if name in NUM else None
    hits = 0
    for f in files():
        if f.suffix == ".xy":
            if num is None:
                continue
            for i, line in enumerate(f.read_text(errors="replace").splitlines(), 1):
                if num.search(line):
                    print("%s:%d: %s" % (f.relative_to(ROOT), i, line.strip()))
                    hits += 1
            continue
        for i, line in enumerate(f.read_text(errors="replace").splitlines(), 1):
            if any(p.search(line) for p in pats):
                print("%s:%d: %s" % (f.relative_to(ROOT), i, line.strip()[:150]))
                hits += 1
    print("%s: %d reference(s)" % (name, hits), file=sys.stderr)
    return 1 if hits == 0 else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
