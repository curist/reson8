#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The second core's stack, from the build's disassembly, ELF and optimised IR (build/app/reson8.dis, reson8.elf,
*.opt.ll): the deepest chain of frames from CPU1's loop (felucca-bsp fm1_cpu1.h fm1_cpu1_main, which runs each job the
mailbox hands it: engine.c's core2_job, mst_job, fx_job_timed, bta_job) must fit CPU1's job stack, fm1_cpu1.S's 2816
bytes less the lowest 256 (CPU1's stack limit traps there: fm1_cpu1.h), with MARGIN to spare. Over it, CPU1 faults
(crash vec 0x104) the first time a voice that deep lands on it: cz at three voices (2026-11-03).

    tools/c1_stack.py [build/app/reson8.dis]   prints the deepest chain; exit 1 when it does not fit, or when a call
                                               on CPU1 is not followed

The frames and calls are fm1-base's static stack check's (base/tools/stack_depth.py, which fm1.toml stack_check runs
on CPU0's two stacks), with fm1.toml's stack_bounds: a direct call by its address, and a call through a register to
what the IR's flow of the functions' addresses says it can reach (base/tools/stack_ir.py: by global, struct field,
parameter, local; a far call's pointer -- size_fns.py far_calls' @far.* / @farx.* -- is a global's). So a new far call,
or a job, counts as soon as it is built, with no list here to keep. A call that flow cannot follow is taken to reach
every function whose address is taken (an overcount, never an undercount) and fails the check all the same, as does an
unbounded recursion, a call to no function or sp moved by a register, unless WAIVE names the function with why."""
import os
import sys
import tomllib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "base" / "tools"))
import stack_depth  # noqa: E402

LIMIT = 2816 - 256
MARGIN = 256                      # (what the static count can miss: inline asm's own pushes, a hand-written frame)
ROOT = "fm1_cpu1_main"            # (CPU1 enters it from fm1_cpu1_entry with usp at the jobs' stack's top: fm1_cpu1.S)
# a function on CPU1 whose indirect calls, recursion or stack the check cannot bound: {name: why it is safe}. A waived
# all-taken call still counts every taken function, so a waiver silences the error, never shrinks the figure
WAIVE: dict[str, str] = {}
BAD = ("indirect, all taken", "recursion", "unresolved", "var")


def check(dis, words, irs, bounds, layout=None, root=ROOT, waive=None):
    """-> (bytes, chain, problems) of root's deepest chain: problems, what on root's tree the check cannot follow"""
    waive = WAIVE if waive is None else waive
    stack_depth.STRADDLE.clear()
    try:
        r = stack_depth.analyse(dis, words, irs, bounds, layout)
    except stack_depth.TableError as e:
        return 0, [], [f"tables' ends: {e}"]
    if root not in r["frames"]:
        return 0, [], [f"no {root} in the disassembly"]
    used, path = r["depth"](root)
    chain = [f"{f} {r['frames'][f]}" for f in path]
    tree, todo = {root}, [root]
    while todo:                                   # (every function CPU1 can reach: its notes, made as it is walked)
        for c in r["callees"](todo.pop()):
            if c not in tree:
                tree.add(c)
                todo.append(c)
    problems = []
    for k in BAD:
        for item in sorted(r["live"][k]):
            f = item.split(" -> ")[0]
            if f in tree and f.split("#")[0] not in waive:
                problems.append(f"{k}: {item}")
    for f in sorted(set(r["ir_calls"].get("any_in", []))):    # (stack_ir's: a call its flow did not follow)
        if any(t.split("#")[0] == f for t in tree) and f not in waive:
            problems.append(f"indirect, not followed (every taken function counted): {f}")
    problems += [f"a table's end inside an instruction: {s}" for s in stack_depth.STRADDLE
                 if s.split()[0] in tree and s.split()[0].split("#")[0] not in waive]
    return used, chain, problems


def main():
    dis = Path(sys.argv[1] if len(sys.argv) > 1 else "build/app/reson8.dis")
    out = dis.parent
    if not dis.exists():
        sys.exit(f"c1_stack: no {dis}")
    irs = [p.read_text(errors="replace") for p in sorted(out.rglob("*.opt.ll"))]   # (as tools/build.py stack_check)
    if not irs:
        sys.exit(f"c1_stack: no optimised IR in {out} (*.opt.ll: fm1.toml stack_check)")
    conf = tomllib.loads((Path(__file__).resolve().parents[1] / "app/fm1.toml").read_text())   # (the build is in build/app)
    bounds = {k: int(v) for k, v in (b.split("=") for b in conf.get("stack_bounds", []))}
    elf = os.path.splitext(dis.name)[0] + ".elf"
    words = stack_depth.elf_words(out / elf)
    try:
        layout = stack_depth.elf_layout(out / elf)
    except stack_depth.TableError as e:
        print(f"  FAIL  CPU1's stack: tables' ends: {e}")
        sys.exit(1)
    used, chain, problems = check(dis.read_text(errors="replace"), words, irs, bounds, layout)
    ok = used + MARGIN <= LIMIT and not problems
    print(f"  {'ok   ' if ok else 'FAIL '} CPU1's stack: {used} B deepest of {LIMIT} (margin {MARGIN} wanted): "
          + " > ".join(chain))
    for p in problems:
        print(f"        not bounded on CPU1: {p} (tools/c1_stack.py WAIVE, with why, if it is safe)")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
