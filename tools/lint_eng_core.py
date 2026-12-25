#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""An engine stage's core is checked where it is handed (app/engine.c ENG_CORE; step 7 Task 10, its review's Important 1).

Why: the voice path's and the sink's entries take the core they run on -- synth_take_voice(s, core, ...),
synth_render_on(s, core, ...), synth_bus_out(s, core, ...) and (step 7 Task 14) synth_render_trk(s, core, ...) -- and
the core picks the pair, the flag, the tap and the integer sinks they write. Step 7 moves posts and renders between the
cores, so a stage written with the other core's number, or moved without its number, writes the other core's storage
while it runs: the host passes, the registry and the post-once check agree with the wrong number. Task 10's first guard
was a statement beside the call, `ENG_ON_CORE(1); synth_take_voice(SY, 1, ...)`: the core stated twice, the check on
the guard's literal, never on the argument -- a call without the guard, or an argument changed with the guard left
beside it, passed every check (the review, 2026-12-11).
The check, over app/engine.c's code (comments and strings blanked):
  - every call of synth_take_voice, synth_render_on, synth_bus_out or synth_render_trk takes its core argument (the
    second) as ENG_CORE(<core>, "<stage>") -- the check reads the very core the call is handed, and names the stage;
  - every call of synth_join_begin or synth_join_post (core 0 by contract: no core argument) follows, as the statement
    right before it, ENG_ON_CORE(0, "<stage>");
  - a call that cannot is waived on its line with `lint_eng_core: waived -- <its reason>`; a waiver with no reason
    fails; a file with none of these calls fails (the shape this rule reads is gone).
Each finding is one line: file:line: what failed. Exit 1 with them; quiet but for a summary when clean.

    tools/lint_eng_core.py [--root DIR] [FILE ...]   (make lint; the default is app/engine.c under the repo, or under
                                                      --root for a test's copy)
"""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import csrc  # noqa: E402
from csrc import line_of  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
FILE = "app/engine.c"
CORED = ("synth_take_voice", "synth_render_on", "synth_bus_out", "synth_render_trk")
JOINS = ("synth_join_begin", "synth_join_post")
CALL = re.compile(r"\b(" + "|".join(CORED + JOINS) + r")[ \t]*\(")
ENG_CORE = re.compile(r'^\s*ENG_CORE\s*\(\s*[^,\s][^,]*,\s*"[^"\n]+"\s*\)\s*$', re.S)
ON_CORE0 = re.compile(r'ENG_ON_CORE\s*\(\s*0\s*,\s*"[^"\n]+"\s*\)\s*;\s*$', re.S)
WAIVER = re.compile(r"lint_eng_core:\s*waived\b(?:\s*--\s*(?P<why>\S.*?))?\s*(?:\*/|$)")


def args_at(code, start):
    """the argument spans (offsets into code) of the call whose '(' ends the match at start"""
    j, d, spans, a = start, 1, [], start
    while j < len(code) and d:
        c = code[j]
        if c in "([{":
            d += 1
        elif c in ")]}":
            d -= 1
            if d == 0:
                spans.append((a, j))
                break
        elif c == "," and d == 1:
            spans.append((a, j))
            a = j + 1
        j += 1
    return spans


def check(rel, text, findings, stats):
    code = csrc.blank(text)
    lines = text.splitlines()
    for m in CALL.finditer(code):
        name = m.group(1)
        line = line_of(code, m.start())
        prev = code[:m.start()].rstrip()
        if prev.endswith(("void", "int", "*")) or re.search(r"\b(?:void|int)\s*$", prev):
            continue                                     # (a declaration or definition, not a call)
        stats["calls"] += 1
        w = WAIVER.search(lines[line - 1]) if line - 1 < len(lines) else None
        if w:
            if not w.group("why"):
                findings.append(f"{rel}:{line}: {name}'s waiver gives no reason (`lint_eng_core: waived -- <why>`)")
            stats["waived"] += 1
            continue
        if name in CORED:
            spans = args_at(code, m.end())
            core = text[spans[1][0]:spans[1][1]] if len(spans) > 1 else ""
            if not ENG_CORE.match(core):
                findings.append(f"{rel}:{line}: {name}'s core argument is `{core.strip()}`, not ENG_CORE(<core>, "
                                f"\"<stage>\"): the host would not check the core this stage is handed against the core "
                                f"it runs on (step 7 Task 10's review: a guard beside the call checked its own literal)")
        else:
            stmt_end = code.rfind(";", 0, m.start())
            before = text[:stmt_end + 1] if stmt_end >= 0 else ""
            gap = code[stmt_end + 1:m.start()] if stmt_end >= 0 else code[:m.start()]
            if gap.strip() or not ON_CORE0.search(before[-200:]):
                findings.append(f"{rel}:{line}: {name} is not right after ENG_ON_CORE(0, \"<stage>\");: the join is "
                                f"core 0's by contract, and the host checks it there")


def main(argv):
    global ROOT
    args = list(argv)
    if args[:1] == ["--root"]:
        if len(args) < 2:
            print("lint_eng_core: --root wants a directory")
            return 1
        ROOT = Path(args[1]).resolve()
        args = args[2:]
    paths = [Path(p) for p in args] if args else [ROOT / FILE]
    findings, stats = [], {"calls": 0, "waived": 0}
    for p in paths:
        try:
            text = p.read_text(errors="replace")
        except OSError as e:
            print(f"lint_eng_core: {e}")
            return 1
        rel = p.resolve().relative_to(ROOT) if p.resolve().is_relative_to(ROOT) else p
        before = stats["calls"]
        check(rel, text, findings, stats)
        if stats["calls"] == before:
            findings.append(f"{rel}:1: no call of {', '.join(CORED + JOINS)} read: the stages this rule holds are gone, "
                            f"or no longer in the shape it reads")
    if findings:
        for f in findings:
            print(f)
        return 1
    print(f"Engine cores: {len(paths)} file(s), {stats['calls']} stage call(s), each core handed through ENG_CORE "
          f"(a join after ENG_ON_CORE(0, ...)), {stats['waived']} waived.")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
