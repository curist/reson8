#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""This build's sources as a number (LOOM_BUILD, app/plat_loom.c): a hash of the app's and fm1-base's sources, so a
new build is told apart from the one that ran before it (the second core's bar, kept across an update in .noinit,
is the old build's: a new build starts with two cores again). The same sources give the same number (and image).
XY_BENCH=1 in the environment: a build with the hardware profiler (app/dsp/bench.c, tools/hw_bench.py), its own number;
XY_BENCH=3: only the code kernels (copies of one function: the flash cache's size).
XY_BENCH=4: only the maths rows (the cheap-maths census: the whole bench no longer fits the app slot).
XY_BENCH=5: VOX's cost spike: its kernel's rows and copy alone.
XY_BENCH=6: the quick sine's rows (parabola against copex) and copy alone.
XY_VPROF=1: the probe build, each engine's voice time split (synth.h synth_vprof, profiler parts 7 and 8), its own
number; never installed to play on.
XY_INSPROF=1: the insert probe, each insert's, post's and send's time (synth.h synth_insprof, profiler parts 10 and 11),
its own number; never installed to play on.
XY_PADMAX=1: the fullest pad (tools/presets/_measure.py, the pulse pad's spec §6.3) among the presets, last: its own
number; a measurement build, never installed to play on.
FM1B_CACHE_RAM=N: another count of cache ways as RAM than fm1.toml's (base/tools/build.py), its own number.
PI32V2_LLVM: a build with the native pi32v2 LLVM toolchain, its own number too (the compiler's identity and the IR
pass are hashed with the sources).
  tools/gen_build.py OUT.h      (run by the build: app/fm1.toml gen)"""
import hashlib
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DIRS = ["app", "base/device", "base/include", "base/lib", "base/bt", "base/bsp/chip", "base/bsp/boards", "base/bsp/loader"]
EXT = {".c", ".h", ".S", ".ld", ".toml", ".tsv"}


def main(out):
    bench = {"1": 1, "3": 3, "4": 4, "5": 5, "6": 6}.get(os.environ.get("XY_BENCH", "0"), 0)   # 3: the code kernels only (the flash
    vprof = 1 if os.environ.get("XY_VPROF", "0") == "1" else 0                  # cache); 4: the maths rows only
    h = hashlib.sha256(b"bench" if bench else b"")
    if bench == 4:
        h.update(b"maths")
    if bench == 5:
        h.update(b"vox")
    if bench == 6:
        h.update(b"sine")
    if vprof:
        h.update(b"vprof")
    insprof = 1 if os.environ.get("XY_INSPROF", "0") == "1" else 0
    if insprof:
        h.update(b"insprof")
    padmax = 1 if os.environ.get("XY_PADMAX", "0") == "1" else 0
    if padmax:
        h.update(b"padmax")
    ways = os.environ.get("FM1B_CACHE_RAM", "")
    if ways.isdigit():                         # (as base/tools/build.py cache_ram_ways reads it)
        h.update(b"cache_ram" + ways.encode())
    if os.environ.get("FM1B_FLASH_QUAD_TEST", "0") == "1":
        h.update(b"flash quad test")
    if os.environ.get("PI32V2_LLVM"):          # another compiler, or another IR pass: other code, another number
        llvm = Path(os.environ["PI32V2_LLVM"])           # (relative to the repository: a generator runs from app/)
        llvm = llvm if llvm.is_absolute() else ROOT / llvm
        h.update(subprocess.check_output([str(llvm / "bin/clang"), "--version"]).splitlines()[0])
        for f in (ROOT / "base/tools/build.py", ROOT / "tools/size_fns.py"):
            h.update(f.read_bytes())
    for d in DIRS:
        for f in sorted((ROOT / d).rglob("*")):
            rel = f.relative_to(ROOT)
            if f.is_file() and f.suffix in EXT and "build" not in rel.parts and "web" not in rel.parts:
                h.update(str(rel).encode() + b"\0" + f.read_bytes() + b"\0")
    # the wavetables are the region's now (build/gen/wavetables_data.h, packed into it by tools/gen_instruments.py), and DIRS
    # holds no tools/: their generator is named here so that editing it moves the number, as base/tools/build.py's and the presets' are.
    for g in (ROOT / "tools/gen_wavetables.py", ROOT / "tools/gen_vox.py"):   # (and VOX's tables, compiled in)
        if g.is_file():                          # (a fixture tree may carry none: it has no tables either)
            h.update(str(g.relative_to(ROOT)).encode() + b"\0" + g.read_bytes() + b"\0")
    # the factory sounds are compiled in (build/gen/presets.h), so the recipes are this build's sources too: without
    # them two firmwares shipping different presets shared a number (found 2026-11-21, when four presets were added and
    # LOOM_BUILD did not move). The recipes rather than the generated header: they are the same build's inputs whatever
    # order the generators run in.
    for f in sorted((ROOT / "tools/presets").glob("*.py")) + [ROOT / "tools/gen_presets.py"]:
        if f.is_file():                          # (a fixture tree may carry neither: then it has no factory sounds)
            h.update(str(f.relative_to(ROOT)).encode() + b"\0" + f.read_bytes() + b"\0")
    v = int.from_bytes(h.digest()[:4], "little") or 1
    text = (f"/* generated by tools/gen_build.py: this build's sources */\n#pragma once\n#define LOOM_BUILD 0x{v:08X}u\n"
            f"#define XY_BENCH {bench}\n#define XY_VPROF {vprof}\n#define XY_PADMAX {padmax}\n"
            f"#define XY_INSPROF {insprof}\n")
    p = Path(out)
    if not p.exists() or p.read_text() != text:     # (unchanged: left alone, so nothing rebuilds for it)
        p.write_text(text)


if __name__ == "__main__":
    main(sys.argv[1])
