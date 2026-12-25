#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Before the pulse grows (the pulse pad's spec §8): a saved pulse sound must hold nothing its new knobs would hear.
E2..E4 and X1..X4 were inert on the pulse (E2..E4 at hi 0, the X page NONE_P), so a stray byte there, a lock on one, or
an LFO aimed at E2..E4 (wave or drift, the engine page, a knob other than width: lscale scales it by the knob's range,
silent at hi 0) is silent today and heard once the knobs mean something. Every slot's pulse tracks and every user
preset of engine pulse, read through tools/loom_dump.py (the firmware's own decoding: build the simulator from the
commit the unit runs, ./build.sh --host).

  uv run --no-project python tools/pulse_saved_check.py BACKUP [--root CHECKOUT]

--root: a checkout of the commit the unit runs (its tools/loom_dump.py and its simulator, ./build.sh --host there): a
newer simulator names the pad's knobs and prints their 0 as the list's "1" or "00", which would read as a finding.

Exit codes: 0 clean, 1 findings (each printed), 2 the backup could not be read."""
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
NEW = {"e2", "e3", "e4", "x1", "x2", "x3", "x4"}
PAR = re.compile(r"^(T\d+|user U\d+)( P\d+ S\d+ lock)? (\w+) \(([^)]*)\) (.*)$")


def findings(lines):
    out, slot, eng, lfo = [], "", {}, {}
    for ln in lines:
        if ln.startswith("slot "):
            slot, eng, lfo = ln.split()[1], {}, {}
            continue
        m = re.match(r"^(T\d+) engine (\w+)$", ln) or re.match(r'^(user U\d+) ".*" engine (\w+)$', ln)
        if m:
            eng[m.group(1)] = m.group(2)
            continue
        m = PAR.match(ln)
        if not m or eng.get(m.group(1)) != "pulse":
            continue
        who, lock, p, val = m.group(1), m.group(2), m.group(3), m.group(5).strip()
        where = f"slot {slot} " if who.startswith("T") else ""
        if p in NEW and (lock or val != "0"):
            out.append(f"{where}{who}{lock or ''} {p} = {val}")
        if p in ("ltype", "ldest", "lx"):
            lfo.setdefault(who, {})[p] = val
            l = lfo[who]
            if len(l) == 3 and l["ltype"] in ("wave", "drift") and l["ldest"] in ("synth", "synth free") and l["lx"] != "width":
                out.append(f"{where}{who} lfo {l['ltype']} on the engine's knob {l['lx']!r} (not width)")
    return out


def main(backup, root=None):
    root = Path(root).resolve() if root else ROOT
    r = subprocess.run([sys.executable, str(root / "tools/loom_dump.py"), str(Path(backup).resolve()), "--all"], cwd=root,
                       capture_output=True, text=True)
    if r.returncode:
        sys.stderr.write(r.stdout + r.stderr)
        return 2
    f = findings(r.stdout.splitlines())
    for x in f:
        print(x)
    print(f"pulse_saved_check: {backup}: {len(f)} finding(s)")
    return 1 if f else 0


if __name__ == "__main__":
    a = sys.argv[1:]
    if len(a) not in (1, 3) or (len(a) == 3 and a[1] != "--root"):
        raise SystemExit(__doc__)
    sys.exit(main(a[0], a[2] if len(a) == 3 else None))
