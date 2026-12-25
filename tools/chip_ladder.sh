#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The LOFI listening page, faithful (design §9, docs/superpowers/specs/2026-11-21-lofi-engine-landing-design.md):
# builds their renderer, then tools/chip_ladder.py writes build/chip/faithful/ — listen/NN-A|B.wav, key.json and
# index.html, to open from disk. Our side is a factory preset, rendered by tools/render_par.sh as the page goes (it
# builds build/host/render_par and the preset table itself), so only theirs has to be built here.
#   tools/chip_ladder.sh [--page faithful] [--check]
# Their side is Felucca-Engines, included by path (FE=../Felucca-Engines by default): nothing of theirs is copied.
set -e
cd "$(dirname "$0")/.."
FE="${FE:-../Felucca-Engines}"
mkdir -p build/felucca
python3 "$FE/tools/gen_engine_tables.py" --fs 44100 build/felucca/fe_tables.h
${CC:-cc} -O2 -std=c99 -Wall -Wextra -Wno-unused-function -Wno-unused-parameter \
    -Ibuild/felucca -I"$FE/src" -o build/felucca/fe_render tools/fe_render.c
exec uv run --no-project --with numpy python tools/chip_ladder.py "$@"
