#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# LOFI's and WHEEL's five patches, blind beside our nearest (the round of
# docs/superpowers/specs/2026-11-21-felucca-lofi-wheel-listen-design.md): builds the two renderers, then
# tools/fe_ladder.py writes build/felucca/<page>/ — listen/NN-A|B.wav, key.json and index.html, to open from disk.
#   tools/fe_ladder.sh [--page lofi|wheel] [--check]
# Closed, 2026-11-21: the round is heard and this wrapper is kept as its method; tools/fe_ladder.py says why a run
# writes no page (its docstring).
# Felucca-Engines' sources are included by path (FE=../Felucca-Engines by default): nothing of theirs is copied.
set -e
cd "$(dirname "$0")/.."
FE="${FE:-../Felucca-Engines}"
mkdir -p build/felucca
python3 "$FE/tools/gen_engine_tables.py" --fs 44100 build/felucca/fe_tables.h
${CC:-cc} -O2 -std=c99 -Wall -Wextra -Wno-unused-function -Wno-unused-parameter \
    -Ibuild/felucca -I"$FE/src" -o build/felucca/fe_render tools/fe_render.c
sh tools/render_par.sh /dev/null --preset reed 0:60:1:1 >/dev/null   # (builds build/host/render_par)
exec uv run --no-project --with numpy python tools/fe_ladder.py "$@"
