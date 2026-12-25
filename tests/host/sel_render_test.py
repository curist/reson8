#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""SEL row redraws: compare every navigation/edit frame with forced full redraws.

After build.sh --host: uv run python tests/host/sel_render_test.py
Optional --baseline HOST also compares pixels with a preserved pre-change simulator.
"""
import argparse
import os
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[2]
HOST = ROOT / "build/app/host/reson8_host"
OUT = ROOT / "build/app/tests/sel-render"


def navigation(button, large, extra=()):
    commands = ["wait 300", "projnew", f"large {large}", "turn ALGO 1", *extra, f"tap {button}", "tap SEL",
                "expect listopen 1"]
    frames = 0

    def capture():
        nonlocal frames
        commands.extend(["wait 60", f"fbdump {frames:03}.fb"])
        frames += 1

    capture()
    for direction in (1, -1):
        for _ in range(18):
            commands.append(f"turn SELECT {direction}")
            capture()
    # Leaving/reopening must replace the intervening page, even with unchanged rows.
    commands.extend([f"tap {button}", "tap SEL", "expect listopen 1"])
    capture()
    return commands


def changing(large):
    commands = ["wait 1500", "projnew", f"large {large}", "tap GLO", "tap SEL", "expect listopen 1"]
    frame = 0
    # AUDIO TO is the knob's row: ALGORITHM turns it, and the route follows 750 ms later (audio_poll), after these frames.
    # The rows are SETTINGS' and its submenus' (row goes into the submenu that has it)
    for row in ("THEME", "LIGHTS", "NOTES OUT", "BT MIDI", "AUDIO TO"):
        commands.append(f"row {row}")
        for direction in (1, -1):
            commands.extend([f"turn ALGO {direction}", "wait 80", f"fbdump {frame:03}.fb"])
            frame += 1
    # (the computer is chosen at a fresh start: SEL on AUDIO DEVICE takes the refused path, which says why and opens no list)
    commands.extend(["row AUDIO DEVICE", "tap SEL", "wait 100", f"fbdump {frame:03}.fb",
                     "wait 800", f"fbdump {frame + 1:03}.fb"])
    return commands


def run(host, commands, folder, full=False, stats=True):
    folder.mkdir(parents=True, exist_ok=True)
    script = folder / "input.xy"
    script.write_text("\n".join(commands + (["liststats"] if stats else [])) + "\n")
    env = dict(os.environ)
    env.pop("LOOM_LIST_FULL", None)
    if full:
        env["LOOM_LIST_FULL"] = "1"
    result = subprocess.run([str(host), str(script), str(folder)], cwd=ROOT, env=env,
                            capture_output=True, text=True)
    (folder / "host.log").write_text(result.stdout + result.stderr)
    assert result.returncode == 0, result.stdout[-2000:] + result.stderr
    frames = {p.name: p.read_bytes() for p in folder.glob("*.fb")}
    assert len(frames) == sum(c.startswith("fbdump ") for c in commands)
    found = re.findall(r"liststats full (\d+) partial (\d+) rows (\d+) pixels (\d+)", result.stdout)
    return frames, tuple(map(int, found[-1])) if found else None


def compare(actual, expected, case):
    assert actual.keys() == expected.keys(), case
    for name in actual:
        if actual[name] != expected[name]:
            changed = sum(a != b for a, b in zip(actual[name], expected[name]))
            raise AssertionError(f"{case}/{name}: {changed} framebuffer bytes differ")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline", type=Path)
    args = parser.parse_args()
    total = 0
    regular = {}
    # This fork deliberately ignores the historical large-type flag. Exercise that
    # saved setting too, without claiming a second font/layout is supported.
    for large in (0, 1):
        # A new project's tracks are the hybrid, whose LFO is off: the LFO page lists one knob (its type) until one is
        # chosen, and a list of one row has no selection to walk. Pick a wave so the page has its knobs to move through.
        cases = [(button.lower(), navigation(button, large, ("knob 2 ltype 1",) if button == "LFO" else ()))
                 for button in ("HOME", "EDIT", "ENV", "LFO", "FX", "SEQ")]
        cases.append(("changing", changing(large)))
        for name, commands in cases:
            case = f"{name}-{'legacy-large-ignored' if large else 'regular'}"
            folder = OUT / case
            fast, fast_stats = run(HOST, commands, folder / "partial")
            full, full_stats = run(HOST, commands, folder / "full", full=True)
            compare(fast, full, case + "/full")
            if large:
                compare(fast, regular[name], case + "/ignored-setting")
            else:
                regular[name] = fast
            if args.baseline:
                before, _ = run(args.baseline.resolve(), commands, folder / "before", stats=False)
                compare(fast, before, case + "/before")
            assert fast_stats and full_stats
            if name != "changing":
                assert fast_stats[1] > 0, (case, fast_stats)
                assert fast_stats[2] < full_stats[2], (case, fast_stats, full_stats)
            total += len(fast)
            print(f"  ok    {case}: {len(fast)} frames identical; LCD pixels {fast_stats[3]} / {full_stats[3]}")
    # One move inside the viewport should transfer exactly two 240x20 row canvases,
    # not the whole list. Count both row rectangles and cleared/background pixels.
    # (A wave on the LFO: the page lists its knobs, not only its type, and the move has two rows to shift.)
    commands = ["wait 300", "projnew", "knob 2 ltype 1", "turn ALGO 1", "tap LFO", "tap SEL", "wait 80", "liststats",
                "turn SELECT 1", "wait 80", "liststats", "fbdump move.fb"]
    folder = OUT / "single-move"
    for full in (False, True):
        target = folder / ("full" if full else "partial")
        run(HOST, commands, target, full=full, stats=False)
        stats = re.findall(r"liststats full (\d+) partial (\d+) rows (\d+) pixels (\d+)",
                           (target / "host.log").read_text())
        before, after = (tuple(map(int, row)) for row in stats)
        delta = tuple(b - a for a, b in zip(before, after))
        if not full:
            assert delta == (0, 1, 2, 9600), delta
            partial_pixels = delta[3]
        else:
            assert delta[0] == 1 and delta[3] > partial_pixels, delta
            print(f"  ok    single selection move: {partial_pixels} LCD pixels / {delta[3]} full redraw")
    print(f"  ok    sel-render: {total} framebuffer comparisons per reference")


if __name__ == "__main__":
    main()
