#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The flash's quad I/O reads under stress on an FM-1 (an FM1B_FLASH_QUAD_TEST=1 build: base/bsp/chip/fm1_flash_quad_stress.h).

  uv run --with mido --with python-rtmidi python tools/flash_quad_stress.py read
  ... flash_quad_stress.py reads --for 60 [--seed N] [--flips N]
  ... flash_quad_stress.py control                (both checks shown to fail when they should)
  ... flash_quad_stress.py faults                 (each fault in EBh, 31 s after its start: 6Bh after it, EBh once lifted)
  ... flash_quad_stress.py out | quad | fault KIND      (KIND: jump, hang, window, restart)

reads: random sectors copied in 6Bh, then read in the mode in use at random places, lengths, widths and directions, from
the part each time, and compared; the song may play meanwhile. --flips N: 8 N changes of mode between two rounds. Any
wrong value ends it with exit code 1."""
import argparse
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import perf_read as pr  # noqa: E402

STATE = ["off", "on", "a line differed", "the ID differed", "another mode", "another part", "barred after a fault"]
FAULT = {"jump": 1, "hang": 2, "window": 3, "restart": 4}


def mode(con):
    return {0x80381: "6Bh", 0x60581: "EBh"}.get(con & 0xF0F81, f"{con:08X}")


def status(port, op=2):
    v = pr.ask(port, 14, args=[op])
    if len(v) != 5:
        sys.exit("flash_quad_stress: not a test build")
    print(f"{mode(v[0])}, flash ID {v[1]:06X}, at the start: {STATE[v[2]]}, barred {v[3]}, reset cause {v[4]:02X}")
    return v


def step(*args, secs=8.0):
    """one command in a process of its own, ended after secs: python-rtmidi can lock up for good when the FM-1's port
    goes away under it (2026-12-26: a run stuck for 11 minutes in its input callback)"""
    try:
        r = subprocess.run([sys.executable, __file__, *args], capture_output=True, text=True, timeout=secs)
    except subprocess.TimeoutExpired:
        return ""
    return r.stdout if r.returncode == 0 else ""


def back(secs=45.0):
    """the FM-1 answering again after a reset: what its start left, as read says it"""
    t0 = time.time()
    while time.time() - t0 < secs:
        time.sleep(1.0)
        t = step("read")
        if t:
            return t.strip()
    sys.exit("flash_quad_stress: the FM-1 did not come back")


def faults(kinds):
    bad = 0
    for k in kinds:
        step("fault", "restart")
        time.sleep(2.0)
        was, t = back(), time.time()
        time.sleep(max(0.0, 32.0 - (time.time() - t)))      # (a reset in a start's first 30 s is a failed start: another rule)
        step("fault", k)
        time.sleep(2.0)
        now = back()
        ok = was.startswith("EBh") and "start: on" in was and now.startswith("6Bh") and "barred 1" in now
        print(f"{k}: before {was}\n{' ' * len(k)}  after  {now}\n{' ' * len(k)}  {'ok' if ok else 'WRONG'}", flush=True)
        bad += not ok
    step("fault", "restart")
    time.sleep(2.0)
    was = back()
    print(f"lifted: {was}", flush=True)
    sys.exit(1 if bad or not was.startswith("EBh") else 0)


def main():
    import mido
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("what", choices=["read", "out", "quad", "reads", "fault", "control", "faults"])
    ap.add_argument("kind", nargs="?", choices=list(FAULT))
    ap.add_argument("--for", dest="secs", type=float, default=60.0)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--flips", type=int, default=0)
    a = ap.parse_args()
    port = pr.Port()
    if a.what in ("read", "out", "quad"):
        status(port, {"read": 2, "out": 0, "quad": 1}[a.what])
        return
    if a.what == "control":
        v = pr.ask(port, 14, timeout=3.0, args=[3, 1, 1])
        w = pr.ask(port, 14, timeout=3.0, args=[6])
        print(f"a flipped bit: {v[1]} wrong; a clock short in EBh: {'told' if w[0] == 1 else 'NOT told'}")
        sys.exit(0 if v[1] and w[0] == 1 else 1)
    if a.what == "faults":
        faults([a.kind] if a.kind else ["jump", "hang", "window"])
    if a.what == "fault":
        port.out.send(mido.Message("sysex", data=pr.HDR + [pr.CMD, 14, 5, FAULT[a.kind], 0x5A]))
        time.sleep(0.3)
        return
    status(port)
    t0, total, n, flips, seed = time.time(), 0, 0, 0, a.seed & 127 or 1
    while time.time() - t0 < a.secs:
        v = pr.ask(port, 14, timeout=3.0, args=[3, seed])
        seed = 0
        total, n = total + v[0], n + 1
        if v[1]:
            sys.exit(f"WRONG: {v[1]} values after {total / 1e6:.1f} MB; the first at {v[2]:06X}: want {v[3]:08X}, got {v[4]:08X}")
        if a.flips:
            v = pr.ask(port, 14, timeout=3.0, args=[4, a.flips])
            flips += 8 * a.flips
            if v[2] or v[1] not in (0x856014, 0xB36014):
                sys.exit(f"WRONG: {v[2]} changes refused, ID {v[1]:06X} after {flips} changes")
    print(f"{total / 1e6:.1f} MB compared in {n} rounds, {flips} changes of mode, none wrong, {time.time() - t0:.0f} s")
    status(port)


if __name__ == "__main__":
    main()
