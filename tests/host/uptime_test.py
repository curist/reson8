#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The screen's deadlines after long uptime (ui.msg_until, undo_tip, touch_until): a header message, the undo hint and a
touched knob last their usual time, also across the clock's 32-bit wrap and when the deadline comes to 0, and none comes
back weeks later, on the screen or to the reader. The clock is moved with the simulator's "uptime MS".
Run after ./build.sh --host:  python3 tests/host/uptime_test.py"""
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HOST = ROOT / "build/app/host/reson8_host"
DAY = 24 * 3600 * 1000
WRAP = 1 << 32
STARTS = {"at_10_days": 10 * DAY, "before_the_wrap": WRAP - 500}
MSG_MS, TIP_MS, TOUCH_MS = 1300, 3500, 900
# acts whose deadline (the act at t + 1, plus its time) comes to exactly 0, which also means none
ZERO = {"message_ends_at_0": WRAP - MSG_MS - 1, "tip_ends_at_0": WRAP - TIP_MS - 1}
TOUCH_ZERO = {"knob_ends_at_0": WRAP - TOUCH_MS - 1}
# the jumps after it has ended: 25 and 30 days (a signed compare turns over), 1 s short of a whole wrap (an unsigned
# one does), 50 days
LATER = {"25d": 25 * DAY, "30d": 30 * DAY, "wrap": WRAP - 1000, "50d": 50 * DAY}
HDR = (0, 24)                                   # the header's rows
FOOT = (222, 240)                               # the footer's
KNOBS = (158, 222)                              # the tag's and the knobs'


def run(work: Path, name: str, script: str) -> Path:
    d = work / name
    d.mkdir()
    (d / "s.xy").write_text(script)
    r = subprocess.run([str(HOST), str(d / "s.xy"), str(d)], cwd=ROOT, capture_output=True, text=True)
    bad = [ln for ln in r.stdout.splitlines() if "FAIL" in ln]
    assert r.returncode == 0, f"{name}: " + ("; ".join(bad) or (r.stdout[-500:] + r.stderr[-500:]))
    return d


def rows(d: Path, shot: str, band: tuple) -> bytes:
    return (d / shot).read_bytes()[band[0] * 480:band[1] * 480]


def jumps(t: int) -> str:
    return "".join(f"uptime {(t + v) % WRAP}\nwait 200\nfbdump {k}.fb\n" for k, v in LATER.items())


def came_back(d: Path, bands: dict) -> list:
    return [f"{d.name}: the {what} is back {k} later"
            for k in LATER for what, b in bands.items() if rows(d, f"{k}.fb", b) != rows(d, "gone.fb", b)]


def held_and_ended(d: Path, what: str, band: tuple, name: str, ms: int) -> list:
    """shown at {name}_early.fb, the same 20 ms before its time is up, gone 30 ms after (a frame is 16 ms)"""
    early, before, after = (rows(d, f, band) for f in ("early.fb", f"{name}_before.fb", f"{name}_after.fb"))
    bad = []
    if early == rows(d, "gone.fb", band):
        bad.append(f"{d.name}: no {what} 0.1 s after")
    if before != early:
        bad.append(f"{d.name}: the {what} ends before its {ms} ms")
    if after == early:
        bad.append(f"{d.name}: the {what} is still there {ms + 30} ms after")
    return bad


def shots(*ends) -> str:
    """the script from the act (at its millisecond s, the clock now at s + 1): early.fb at s + 100, then each end's two"""
    out, at = "wait 99\nfbdump early.fb\n", 100
    for name, ms in ends:
        out += f"wait {ms - 20 - at}\nfbdump {name}_before.fb\nwait 50\nfbdump {name}_after.fb\n"
        at = ms + 30
    return out


def message_and_tip(work: Path, at: str, t: int) -> list:
    """CLEAR NOTES, at t + 1: a header message (1.3 s) and the footer's undo hint (3.5 s)"""
    d = run(work, f"clear_{at}",
            "wait 300\nhits 1 1 1 x...x...x...x...\ntap SEQ\ntap SEL\nrow CLEAR\n"
            f"uptime {(t - 42) % WRAP}\npress SEL\nwait 40\nrelease SEL\n"    # (the list acts on the release)
            "expect msg CLEARED_NOTES\nexpect hint GLO+OCT-_undo\n"
            + shots(("msg", MSG_MS), ("tip", TIP_MS)) +
            "wait 5000\nfbdump gone.fb\n" + jumps(t))
    return (came_back(d, {"header message": HDR, "undo hint": FOOT})
            + held_and_ended(d, "header message", HDR, "msg", MSG_MS)
            + held_and_ended(d, "undo hint", FOOT, "tip", TIP_MS))


def touched_knob(work: Path, at: str, t: int) -> list:
    """a knob turned at t + 1 is shown as touched for 900 ms"""
    d = run(work, f"touch_{at}",
            f"wait 300\ntap ENV\nwait 300\nuptime {t}\nturn K1 1 2\n" + shots(("touch", TOUCH_MS)) +
            "wait 3000\nfbdump gone.fb\n" + jumps(t))
    return came_back(d, {"touched knob": KNOBS}) + held_and_ended(d, "touched knob", KNOBS, "touch", TOUCH_MS)


def spoken_knob(work: Path, at: str, t: int) -> list:
    """the reader says a change of the touched knob's value; weeks later, a value that changes by itself is not one"""
    # (the reader goes quiet over a jump until its next HELLO, sent every 2 s: it then says the page again)
    later = "".join(f"uptime {(t + v) % WRAP}\nwait 2500\nsaid Amp Env\nparam 1 d1.attack {60 + i}\nwait 400\n"
                    "unsaid ttack\n" for i, v in enumerate(LATER.values()))
    try:
        run(work, f"speak_{at}",
            f"listen\nwait 300\ntap ENV\nwait 600\nuptime {t}\nturn K1 1\nwait 400\nsaid ttack\nwait 3000\n" + later)
    except AssertionError as e:
        return [str(e)]
    return []


def main() -> int:
    bad = []
    with tempfile.TemporaryDirectory(prefix="uptime_", dir=ROOT / "build/app") as td:
        for case, starts in ((message_and_tip, STARTS | ZERO), (touched_knob, STARTS | TOUCH_ZERO),
                             (spoken_knob, STARTS)):
            for at, t in starts.items():
                try:
                    bad += case(Path(td), at, t)
                except AssertionError as e:
                    bad.append(str(e))
    for b in bad:
        print("  FAIL", b)
    if not bad:
        print("  ok    uptime: the message, the undo hint and the touched knob end on time and stay ended")
    return 1 if bad else 0


if __name__ == "__main__":
    raise SystemExit(main())
