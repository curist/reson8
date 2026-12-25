#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/lint_flash_windows.py: live store/data/restore flash windows stay sliced at 200 us whatever AUDIO TO is.

Fixtures are copies of the tree's base/device/unity.c and plat_fm1.c with one edit each: a 1 ms window or a window
chosen by USB audio fails, a live path that drops the sliced wrapper fails, and the tree passes.

  uv run --no-project python tests/lint_flash_windows_test.py
"""
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools/lint_flash_windows.py"
UNITY = (ROOT / "base/device/unity.c").read_text()
PLAT = (ROOT / "base/device/plat_fm1.c").read_text()


def lint(files):
    with tempfile.TemporaryDirectory() as d:
        for name, text in files.items():
            p = Path(d) / name
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text(text)
        r = subprocess.run([sys.executable, str(TOOL), "--root", d], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           text=True)
        return r.returncode, r.stdout


def edit(text, old, new):
    assert old in text, f"the fixture's anchor is not in the tree: {old!r}"
    return text.replace(old, new, 1)


bad = []


def expect(label, unity, plat, rc_want, needle=None):
    rc, out = lint({"base/device/unity.c": unity, "base/device/plat_fm1.c": plat})
    if rc != rc_want or (needle is not None and needle not in out):
        bad.append(f"{label}: rc {rc} (wanted {rc_want}), output {out!r}")


expect("the tree", UNITY, PLAT, 0)
expect("a 1 ms window",
       edit(UNITY, "#define FLS_SLICE_NOW() 200u", "#define FLS_SLICE_NOW() 1000u"), PLAT, 1, "FLS_SLICE_NOW")
expect("a window chosen by USB audio",
       edit(UNITY, "#define FLS_SLICE_NOW() 200u",
            "#define FLS_SLICE_NOW() (usb_audio_taken() ? 200u : 1000u)"), PLAT, 1, "FLS_SLICE_NOW")
expect("st_prog with the whole-page program",
       edit(UNITY, "    return fl_write_sliced(off, src, n);   /* (the main loop's, as st_erase's windows",
            "    return fl_write(off, src, n);   /* (the main loop's, as st_erase's windows"), PLAT, 1, "st_prog")
expect("the journal erase on ota_erase",
       edit(UNITY, "    return data_erase(RS_REC);", "    return ota_erase(RS_REC);"), PLAT, 1, "rs_rec_erase")
expect("the journal program on ota_prog",
       edit(UNITY, "    return ota_in_area(RS_REC + off, n) ? fl_write_sliced(RS_REC + off, (const uint8_t *)src, n) : -8;",
            "    return ota_prog(RS_REC + off, src, n);"), PLAT, 1, "rs_rec_prog")
expect("plat_data_write with the whole-page program",
       UNITY, edit(PLAT, "fl_write_sliced(off, src, n) : -1;", "fl_write(off, src, n) : -1;"), 1, "plat_data_write")
expect("a live path naming usb_audio_taken",
       edit(UNITY, "    return fl_write_sliced(off, src, n);",
            "    if (usb_audio_taken())\n        return fl_write_sliced(off, src, n);"), PLAT, 1, "usb_audio_taken")

if bad:
    sys.exit("lint_flash_windows_test: " + "; ".join(bad))
print("lint_flash_windows_test: ok")
