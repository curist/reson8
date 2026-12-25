#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The Song page's tag band is pixel-identical for a named project and an unnamed one while REC is held: the
record-settings tag replaces the Song tag, so draw_tag must not split off a project name that page_tag never wrote.
Run after ./build.sh --host:  python3 tests/host/songname_render_test.py"""
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HOST = ROOT / "build/app/host/reson8_host"
TAG_Y, TAG_H = 144, 14                  # bands_t BANDS[0]: the normal band's tag row
BAND = (TAG_Y * 240 * 2, (TAG_Y + TAG_H) * 240 * 2)


def tag_band(work: Path, name: str, setup: str) -> bytes:
    d = work / name
    d.mkdir()
    script = (f"wait 300\n{setup}\nturn SELECT 1\nexpect page Song\npress REC\nwait 100\n"
              f"fbdump tag.fb\nrelease REC\n")
    (d / "s.xy").write_text(script)
    r = subprocess.run([str(HOST), str(d / "s.xy"), str(d)], cwd=ROOT, capture_output=True, text=True)
    assert r.returncode == 0, (r.stdout[-500:], r.stderr[-500:])
    return (d / "tag.fb").read_bytes()[BAND[0]:BAND[1]]


def main() -> int:
    with tempfile.TemporaryDirectory(prefix="songname_render_", dir=ROOT / "build/app") as td:
        work = Path(td)
        named = tag_band(work, "named", "projsave 1 sunferry\nwait 50\n")
        plain = tag_band(work, "plain", "wait 50\n")
        assert named == plain, "REC held on a named Song page drew its tag band differently from an unnamed one"
    print("  ok    songname render: REC held draws the plain record-settings tag for named and unnamed projects")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
