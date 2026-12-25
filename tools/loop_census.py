#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Register pressure from the build's disassembly: the innermost loops and their stack traffic.

A loop body's `sp` operands are spills and reloads: a store and a load for each value the 16-register file could not
keep live, paid every iteration. Their share of a loop's instructions is the cheap, static screen for "this kernel
needs more live values than the machine has" -- the census that found the register-pressure round of 2026-12-10 (kit
x_render a case a model, do_lush out of line, KNOT's strike split, the frames scan, x fm's rise and decay). On the
FM-1 the cost of a hot kernel is its live values, not memory locality: there is no data cache over SRAM, and field
order changes only the encodings' width (2-byte forms reach displacements 0..60).

    tools/loop_census.py [build/app/reson8.dis | reson8.elf] [--top N] [--func SUBSTR] [--min N] [--max N]
    tools/loop_census.py [DIS | ELF] --dump 0xADDR [--dump 0xADDR ...]      (a loop's instructions)

An .elf is disassembled with $PI32V2_LLVM's pi32v2-objdump. A loop is a backward branch's target to the branch, the
target snapped down to a real instruction (the encoded offset is a byte distance); one entry a loop start (its widest
body), and loops that contain another dropped (innermost only). Each row: stack operands, instructions, bytes.

Limits: a span can be off by an instruction or two (a branch into the middle of a body; confirm with --dump), and the
counts are static -- a body's instructions, not what a sample executes (a skipped block still counts). Loops over --max
are not listed but are counted on the summary line, so a big kernel is never silently out of view (two baselines were
misstated that way: the limiter's 367/57 loop and x fm's 160/39). Code layout moves a loop's figures by a few between
builds; compare builds, not a build against a remembered number."""
import argparse
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LINE = re.compile(r"^\s*([0-9a-f]+):\s+((?:[0-9a-f]{2} )+)\s*(.*)$")
FUNC = re.compile(r"^(?:[0-9a-f]+ <(.+)>|([A-Za-z_.$][\w.$]*)):$")  # objdump's "addr <name>:", the build's "name:"
BACK = re.compile(r"\bgoto\s+-(\d+)\b")
MEM = re.compile(r"\[(r\d+|sp)(?:\s*([+-])\s*(\d+))?[^\]]*\]")


def disassembly(path):
    """-> the disassembly's text: an .elf through pi32v2-objdump, anything else read as it is"""
    if not str(path).endswith(".elf"):
        return Path(path).read_text()
    llvm = os.environ.get("PI32V2_LLVM", str(ROOT / "build" / "pi32v2-llvm-23.1.5-5"))
    return subprocess.run([os.path.join(llvm, "bin", "pi32v2-objdump"), "-d", str(path)],
                          capture_output=True, text=True, check=True).stdout


def parse(text):
    """-> {func: [(addr, nbytes, text)]}, in file order"""
    funcs, cur = {}, None
    for ln in text.splitlines():
        m = FUNC.match(ln)
        if m:
            cur = m.group(1) or m.group(2)
            funcs[cur] = []
            continue
        m = LINE.match(ln)
        if m and cur is not None:
            funcs[cur].append((int(m.group(1), 16), len(m.group(2).split()), m.group(3).strip()))
    return funcs


def loops(funcs):
    """-> [(func, start, insns, bytes, stack_ops, body)], one entry a loop start, innermost loops only"""
    found = []
    for fn, ins in funcs.items():
        addrs = [a for a, _, _ in ins]
        for i, (addr, _, txt) in enumerate(ins):
            m = BACK.search(txt)
            if not m:
                continue
            target = addr - int(m.group(1))
            cand = [k for k in range(i) if addrs[k] <= target]
            if not cand:
                continue
            j = cand[-1]
            body = ins[j:i + 1]
            if len(body) < 2:
                continue
            st = sum(1 for _, _, t in body for mm in MEM.finditer(t) if mm.group(1) == "sp")
            found.append((fn, addrs[j], addrs[i], len(body), sum(w for _, w, _ in body), st, body))
    best = {}
    for e in found:                                   # one entry a loop start: its widest body
        k = (e[0], e[1])
        if k not in best or e[2] > best[k][2]:
            best[k] = e
    found = list(best.values())
    keep = []
    for k, (fn, s, e, n, b, st, body) in enumerate(found):
        inside = any(o != k and hs >= s and he <= e and (hs, he) != (s, e)
                     for o, (_, hs, he, *_r) in enumerate(found))
        if not inside:
            keep.append((fn, s, n, b, st, body))
    return keep


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("input", nargs="?", default=str(ROOT / "build" / "app" / "reson8.dis"))
    ap.add_argument("--min", type=int, default=8)
    ap.add_argument("--max", type=int, default=240)
    ap.add_argument("--top", type=int, default=25)
    ap.add_argument("--func")
    ap.add_argument("--dump", type=lambda s: int(s, 0), action="append", default=[])
    a = ap.parse_args(argv)
    found = loops(parse(disassembly(a.input)))
    if a.dump:
        bad = 0
        for d in a.dump:
            hit = [l for l in found if l[1] == d]
            if not hit:
                print(f"{d:#x}: no innermost loop starts there")
                bad = 1
                continue
            fn, s, n, b, st, body = hit[0]
            print(f"--- {fn} loop at {s:#x}: {n} insns, {b} B, stack {st} ({100 * st / n:.0f}%)")
            for addr, w, t in body:
                print(f"  {addr:08x} {w}B  {t}")
        return bad
    named = [l for l in found if not a.func or a.func in l[0]]
    rows = [l for l in named if a.min <= l[2] <= a.max]
    over = sum(1 for l in named if l[2] > a.max)
    rows.sort(key=lambda l: (-l[4], -l[2]))
    print(f"{len(rows)} innermost loops of {a.min}..{a.max} instructions, heaviest stack traffic first"
          + (f" ({over} over {a.max} not listed: --max)" if over else ""))
    print(f"{'stack':>5} {'insns':>5} {'bytes':>6}  {'share':>5}  function / address")
    for fn, s, n, b, st, _ in rows[:a.top]:
        print(f"{st:5d} {n:5d} {b:6d}  {100 * st / n:4.0f}%  {fn} @ {s:#x}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
