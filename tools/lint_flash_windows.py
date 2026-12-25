#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Every flash erase and page program the main loop can run while the app is live uses the sliced path, with 200 us
windows, whatever audio route is chosen.

Why: the 10 kHz timer ISR runs the key and light scan (one LED column a tick, the mid level one frame in 8, the quarter
level one frame in 4, the glow a pulse a tick). With the interrupts off for a 1.5-2 ms page program or a 1 ms erase
window the scan loses whole frames, so the mid and quarter LED levels flicker and the glow dims. On 2026-12-05 and
2026-12-09 (fm1-base c191340, felucca-bsp 34a15b9) the store's erases and page programs were sliced at 200 us for this
and for USB audio; the 2026-12-12 upstream round (fm1-base 2f03579, felucca-bsp b0f067d) took 1 ms windows and whole
page programs unless a computer was on USB audio, so a save over Bluetooth or the speaker flickered the lights again;
the restore's journal record (rs_rec_erase / rs_rec_prog) had stayed on the update's one-window ota_erase / ota_prog.
The lint pins the policy: `FLS_SLICE_NOW()` is a constant no more than MAX_SLICE_US, no live flash window depends on
whether USB audio is taken, and the store, data and journal paths call the sliced wrappers.

    tools/lint_flash_windows.py [--root DIR]
"""
import argparse
import re
import sys
from pathlib import Path

MAX_SLICE_US = 250
# (file, function, the sliced wrapper it must call)
REQUIRED = (
    ("base/device/unity.c", "st_prog", "fl_write_sliced("),
    ("base/device/unity.c", "rs_rec_erase", "data_erase("),
    ("base/device/unity.c", "rs_rec_prog", "fl_write_sliced("),
    ("base/device/plat_fm1.c", "plat_data_write", "fl_write_sliced("),
)
DEV_FILES = ("base/device/unity.c", "base/device/plat_fm1.c")


def no_comments(text):
    """The code with block and line comments blanked (newlines kept), so a name in prose is not a hit."""
    out = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    return re.sub(r"//[^\n]*", "", out)


def function_body(text, name):
    """The brace-balanced body of `int name(...)` or None."""
    m = re.search(r"\bint\s+" + re.escape(name) + r"\s*\(", text)
    if not m:
        return None
    i = text.find("{", m.end())
    if i < 0:
        return None
    depth, j, n = 0, i, len(text)
    while j < n:
        c = text[j]
        if c == "/" and j + 1 < n and text[j + 1] == "*":
            e = text.find("*/", j + 2)
            j = n if e < 0 else e + 2
            continue
        if c == "/" and j + 1 < n and text[j + 1] == "/":
            e = text.find("\n", j + 2)
            j = n if e < 0 else e
            continue
        if c == '"':
            j += 1
            while j < n and text[j] != '"':
                j += 2 if text[j] == "\\" else 1
        elif c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return text[i + 1:j]
        j += 1
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=str(Path(__file__).resolve().parents[1]))
    args = ap.parse_args()
    root = Path(args.root)
    bad = []

    texts = {}
    for rel in DEV_FILES:
        p = root / rel
        if not p.is_file():
            bad.append(f"{rel}: missing (the rule cannot check itself)")
            continue
        texts[rel] = p.read_text(errors="replace")

    unity = texts.get("base/device/unity.c")
    if unity is not None:
        code = no_comments(unity)
        m = re.search(r"(?m)^[ \t]*#define[ \t]+FLS_SLICE_NOW\(\)[ \t]+(.+)$", code)
        if not m:
            bad.append("base/device/unity.c: FLS_SLICE_NOW() is not defined: no sliced window policy to check")
        else:
            expr = m.group(1).strip()
            v = re.fullmatch(r"(\d+)[uU]?", expr)
            if not v:
                bad.append(f"base/device/unity.c: FLS_SLICE_NOW() is `{expr}`, not a constant: a live flash window must "
                           f"not depend on the audio route (USB audio or not); it is {MAX_SLICE_US} us or less")
            elif int(v.group(1)) > MAX_SLICE_US:
                bad.append(f"base/device/unity.c: FLS_SLICE_NOW() is {expr}, over {MAX_SLICE_US} us: a 1 ms erase window or "
                           f"page program holds the 10 kHz LED scan a whole frame, so the mid/quarter lights flicker "
                           f"(the 2026-12-12 regression, fm1-base 2f03579)")

    for rel in DEV_FILES:
        text = texts.get(rel)
        if text is None:
            continue
        for n, line in enumerate(no_comments(text).splitlines(), 1):
            if re.search(r"\busb_audio_taken\b", line):
                bad.append(f"{rel}:{n}: a live flash window depends on usb_audio_taken: the scan needs the 200 us "
                           f"windows whatever AUDIO TO is")

    for rel, fn, call in REQUIRED:
        text = texts.get(rel)
        if text is None:
            continue
        body = function_body(text, fn)
        if body is None:
            bad.append(f"{rel}: {fn} not found (the rule cannot check itself)")
            continue
        if call not in no_comments(body):
            bad.append(f"{rel}: {fn} does not call {call.rstrip('(')}: a live store/data/restore flash path must use the "
                       f"sliced 200 us windows (the restore's journal too, not ota_erase / ota_prog)")

    for b in bad:
        print(f"lint_flash_windows: {b}")
    if not bad:
        print(f"Flash windows: {MAX_SLICE_US} us slices for every live store/data/restore path.")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
