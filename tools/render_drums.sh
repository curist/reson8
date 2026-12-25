#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Listening renders of the kit's per-key envelopes and filters (tools/render_drums.c: the unit dry), into
# build/drum_renders/ with index.html (a player for each) and index.txt. Silent: nothing is played.
#   tools/render_drums.sh
set -e
cd "$(dirname "$0")/.."
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
OUT=build/drum_renders
mkdir -p "$OUT" build/gen build/host
"$PY" tools/gen_kits.py build/gen/kits.h
$CC -O2 -std=c99 -DPLAT_HOST -Iapp/dsp -Ibase/include -Ibuild/gen -o build/host/render_drums tools/render_drums.c \
    app/dsp/drumline.c app/dsp/digisophie.c -lm
rm -f "$OUT"/*.wav
build/host/render_drums "$OUT"
"$PY" - "$OUT" <<'EOF'
import html, sys
from pathlib import Path
out = Path(sys.argv[1])
rows = [l.split("\t") for l in (out / "index.txt").read_text().splitlines() if l.strip()]
page = ["<!doctype html><meta charset=utf-8><title>LOOM-8 drum renders</title>",
        "<style>body{font:15px system-ui;margin:24px;max-width:860px}td{padding:4px 8px;vertical-align:middle}"
        "audio{height:30px}</style><h1>LOOM-8: per-key envelopes and filters</h1>",
        "<p>Dry from the units (no FX, no master) unless it says so.</p><table>"]
for name, peak, what in rows:
    page.append(f"<tr><td><b>{html.escape(name)}</b><br>{html.escape(what)}</td><td>{html.escape(peak)} dBFS</td>"
                f"<td><audio controls preload=none src='{html.escape(name)}.wav'></audio></td></tr>")
page.append("</table>")
(out / "index.html").write_text("\n".join(page))
print(f"renders: {out}/index.html ({len(rows)} renders)")
EOF
