#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""On 2026-12-20 the VOX song probe stopped before PLAY on "Song 8, page 2 of 2".
Three tools required a comma immediately after Song. The title can include the open slot.
"""
import re
import sys
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS / "demos"))
import device_load as dl


def main():
    errors = []
    for path in sorted(TOOLS.rglob("*")):
        if path.suffix not in (".py", ".sh") or path == Path(__file__).resolve():
            continue
        for i, line in enumerate(path.read_text().splitlines(), 1):
            if re.search(r"""\.startswith\(\s*['"]Song,""", line):
                errors.append(f"{path.relative_to(TOOLS.parent)}:{i}: bare Song prefix misses numbered slots, "
                              "use device_load.is_song_page")
    for title in ("Song", "Song 1", "Song 8", "Song list", "Arrange", "Songbook"):
        if dl.is_song_page(title + ", page 2 of 2.") != (title in ("Song", "Song 1", "Song 8")):
            errors.append(f"device_load.is_song_page misreads {title!r}")
    for error in errors:
        print(error)
    return int(bool(errors))


if __name__ == "__main__":
    sys.exit(main())
