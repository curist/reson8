#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The pulse pad's ladder and blind pairs (spec §7, plan Task 6): builds the two renderers (tools/render_par.c, the
# host app), then tools/pad_ladder.py writes build/pad/ — listen/NN-A|B.wav, key.json (not to be opened before the
# marks are in) and index.html, a page to open from disk.
#   tools/pad_ladder.sh
set -e
cd "$(dirname "$0")/.."
make --no-print-directory host >/dev/null
sh tools/render_par.sh /dev/null --preset reed 0:60:1:1 >/dev/null   # (builds build/host/render_par)
exec uv run --no-project --with numpy python tools/pad_ladder.py
