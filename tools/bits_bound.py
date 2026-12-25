#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""How far a step moved the bits, against the bound (data-centric render spec 1.7).

Two dumps of the same cases -- two dsp_hash dumps (DSP_HASH_DUMP: a .f32 and its .idx of "count<TAB>name" lines), or two
tools/mix_dumps.sh directories, their <name>.f32 files paired by name -- compared case by case: each case's largest
difference x 16384, in 16-bit LSBs of the output (2^-14 of the mix: the codec's 24-bit word shifted by 8). Each case is
classed by tests/host/bits_classes.txt (its sections' globs; a case matching several takes the strongest: quantiser,
then recursive, then plain):
  quantiser  a step flipped by any bit change (the sampler character, CT_CRUSH's presets, the delay -- its int16
             line: owner, 2026-12-10): reported, not judged
  recursive  a sub-LSB difference recirculating with no int16 line of its own (juno's chorus): held to 2 LSB
  plain      everything else: held to 1 LSB
A case in one dump and not the other is listed: new, or gone -- gone fails unless the classes file's `retired:` section
names it (a score retired between the two trees, so absent from the new dump: reported, not judged). A case whose
length changed fails, and a non-finite difference (a NaN or an infinity in either dump where the other differs) fails in every class.
Prints each class's table (cases, how many moved, the largest, the cases nearest their bound) and exits 1 past a bound.

    uv run --no-project --with numpy python tools/bits_bound.py BASE NEW [--classes FILE] [--top N]
"""
import fnmatch
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
CLASSES = ROOT / "tests/host/bits_classes.txt"
ORDER = ("quantiser", "recursive", "plain")          # the strongest first
BOUND = {"quantiser": None, "recursive": 2.0, "plain": 1.0}
LSB = 16384.0


def read_classes(path):
    """{class: [globs]} from the file: a line `name:` opens a section, each other line a glob ('#' starts a comment);
    `retired:` lists the cases that may be gone from the new dump"""
    out, cur = {k: [] for k in ORDER + ("retired",)}, None
    for n, ln in enumerate(Path(path).read_text().splitlines(), 1):
        s = ln.split("#", 1)[0].strip()
        if not s:
            continue
        if s.endswith(":") and s[:-1] in out:
            cur = s[:-1]
        elif cur is None:
            raise SystemExit(f"bits_bound: {path}:{n}: a glob before any section (quantiser: / recursive: / retired:)")
        else:
            out[cur].append(s)
    return out


def class_of(name, classes):
    for k in ORDER:
        if any(fnmatch.fnmatchcase(name, g) for g in classes.get(k, ())):
            return k
    return "plain"


def cases_of(f32):
    """[(name, samples)] of a dump: its .idx lines in order over its floats"""
    data = np.fromfile(f32, dtype="<f4")
    out, at = [], 0
    for ln in Path(str(f32) + ".idx").read_text().splitlines():
        if not ln.strip():
            continue
        n, name = ln.split("\t", 1)
        n = int(n)
        out.append((name, data[at:at + n]))
        at += n
    if at != data.size:
        raise SystemExit(f"bits_bound: {f32}: its .idx counts {at} floats, the file holds {data.size}")
    return out


def pairs(base, new):
    """(name, base samples or None, new samples or None) for every case of either"""
    b, n = Path(base), Path(new)
    if b.is_dir() != n.is_dir():
        raise SystemExit("bits_bound: two dump files or two directories")
    if b.is_dir():
        bs = {p.name[:-4]: p for p in b.glob("*.f32")}
        ns = {p.name[:-4]: p for p in n.glob("*.f32")}
        for k in sorted(set(bs) | set(ns)):
            bc = dict(cases_of(bs[k])) if k in bs else {}
            nc = dict(cases_of(ns[k])) if k in ns else {}
            for name in sorted(set(bc) | set(nc)):
                yield name, bc.get(name), nc.get(name)
        return
    bc, nc = cases_of(b), cases_of(n)
    nd = dict(nc)
    seen = set()
    for name, x in bc:
        seen.add(name)
        yield name, x, nd.get(name)
    for name, x in nc:
        if name not in seen:
            yield name, None, x


def main(argv):
    args, cls, top = [], CLASSES, 8
    it = iter(argv)
    for a in it:
        if a == "--classes":
            cls = Path(next(it))
        elif a == "--top":
            top = int(next(it))
        else:
            args.append(a)
    if len(args) != 2:
        print(__doc__.strip().splitlines()[-1])
        return 2
    classes = read_classes(cls)
    rows = {k: [] for k in ORDER}
    fails, new, gone, retired = [], [], [], []
    for name, x, y in pairs(*args):
        if x is None:
            new.append(name)
            continue
        if y is None and any(fnmatch.fnmatchcase(name, g) for g in classes["retired"]):
            retired.append(name)
            continue
        if y is None:
            gone.append(name)
            fails.append(f"{name}: gone")
            continue
        if x.size != y.size:
            fails.append(f"{name}: {x.size} samples before, {y.size} now")
            continue
        d = float(np.max(np.abs(x.astype(np.float64) - y.astype(np.float64)))) * LSB if x.size else 0.0
        k = class_of(name, classes)
        if not np.isfinite(d):
            d = float("inf")
            fails.append(f"{name} ({k}): a non-finite difference (a NaN or an infinity in one dump)")
        rows[k].append((d, name))
        if BOUND[k] is not None and not d <= BOUND[k] and np.isfinite(d):
            fails.append(f"{name} ({k}): {d:.3f} LSB, past {BOUND[k]:g}")
    print(f"bits_bound: {args[0]} -> {args[1]} (16-bit LSBs, 2^-14 of the mix)")
    print(f"  {'class':<10} {'bound':>6} {'cases':>6} {'moved':>6} {'> 0.015':>8} {'largest':>9}")
    for k in ORDER:
        r = rows[k]
        moved = sum(1 for d, _ in r if d > 0)
        big = sum(1 for d, _ in r if d > 0.015)
        mx = max((d for d, _ in r), default=0.0)
        b = "-" if BOUND[k] is None else f"{BOUND[k]:g}"
        print(f"  {k:<10} {b:>6} {len(r):>6} {moved:>6} {big:>8} {mx:>9.4f}")
    for k in ORDER:
        r = sorted(rows[k], reverse=True)[:top]
        if r and r[0][0] > 0:
            print(f"  {k}'s largest: " + "; ".join(f"{n} {d:.3f}" for d, n in r if d > 0))
    if new:
        print(f"  new (not judged): {', '.join(new[:12])}{' ...' if len(new) > 12 else ''}")
    if retired:
        print(f"  retired (gone, not judged): {', '.join(retired)}")
    for f in fails:
        print(f"  FAIL {f}")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
