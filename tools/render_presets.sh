#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Audition the factory presets: each one plays a short phrase (three notes, then a chord held) on
# track 2 of a new project in the host simulator, through the default FX 1 delay and FX 2 reverb
# and the master, into OUT/NN-engine-name.wav; then their levels (peak, RMS, the loudest
# 100 ms) into OUT/levels.txt and a page to listen through, OUT/index.html.
# Silent: nothing is played. With --roles each preset plays as its role
# is used (a bass a riff, a pad held chords, a pluck an arpeggio ...: tools/preset_scripts.c), into a directory of
# its own, build/presets-roles-<stamp>. The historical gate uses the common phrase (tools/preset_gate.py).
# OUT is this run's and only this run's: it is made here and refused if it is already there, and nothing in it is ever
# deleted (an earlier run's file could stand in for one that was not rendered). It is printed as soon as it exists.
# Exits 1 when a render clips, is silent, is missing, or is dry over and not waived: the five dry peaks the tree had
# before the frames engine existed are recorded by name in the sound gate's baseline, so a run that wants exit 0 for
# the whole factory passes it, with the directory named to match:
#   STAMP=$(date -u +%Y%m%dT%H%M%SZ)
#   tools/render_presets.sh --roles --out "build/roles-$STAMP" --baseline tests/fixtures/preset_gate_baseline.txt
#   uv run --no-project --with numpy python tools/preset_check.py "build/roles-$STAMP"
# (the bare `--roles` form renders into build/presets-roles-<stamp> but exits 1 on those five. --dry-ok is the gate's
# --record pass, which is recording them. The role checks can flag older sounds outside the common-phrase baseline.)
#   tools/render_presets.sh [--roles] [--engine NAME] [--out DIR] [--baseline FILE | --dry-ok]
# RENDER_HOST_BUILT=1: the host simulator is already this tree's, built by the caller (make test builds it before the
# tests that run it, tests/host/preset_gate_test.sh among them), so it is not built again here -- a build while the
# suite's other tests run it would rewrite build/app/gen under them.
set -e
cd "$(dirname "$0")/.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
OUT=""
default_out=build/presets
rest=""
lv_mode=""
lv_file=""
while [ $# -gt 0 ]; do
    case "$1" in
        --roles) default_out="build/presets-roles-$(date -u +%Y%m%dT%H%M%SZ)"; rest="$rest --roles"; shift ;;
        --out) OUT="$2"; shift 2 ;;
        --baseline) lv_mode=baseline; lv_file="$2"; shift 2 ;;  # (the levels step's waiver: tools/preset_levels.py)
        --dry-ok) lv_mode=dryok; shift ;;
        *) rest="$rest $1"; shift ;;             # (--engine NAME and its value: passed on to preset_scripts)
    esac
done
OUT=${OUT:-$default_out}
set -- $rest
# the directory this run's, made (not emptied) before the build: mkdir fails if it is already there, and a build that
# fails leaves a directory holding nothing to read. A listing that fails is not an empty directory: a mode 300 one
# hides an earlier run's WAV behind it, and that WAV would then be this run's render.
if [ -d "$OUT" ]; then
    if ! entries=$(ls -A "$OUT"); then
        echo "render_presets: cannot list $OUT: give a directory this run makes (a WAV in it could be counted as one" \
             "this run did not render)" >&2
        exit 1
    fi
    if [ -n "$entries" ]; then
        echo "render_presets: $OUT is not empty: give a directory this run makes (nothing here is deleted)" >&2
        exit 1
    fi
else
    mkdir -p "$(dirname "$OUT")" || exit 1
    mkdir "$OUT" || exit 1
fi
mkdir "$OUT/dry" || exit 1
mkdir -p build
echo "render_presets: this run's directory is $OUT"
[ "${RENDER_HOST_BUILT:-0}" = 1 ] ||
    PYTHON="$PY" sh build.sh --host >build/preset-build.log 2>&1 || { cat build/preset-build.log; exit 1; }
mkdir -p build/host
$CC -O2 -std=c99 -DPLAT_HOST -DNAMES_PLAIN_C -Iapp/dsp -Iapp -Ibase/include -Ibuild/app/gen -Itests/host \
    -DRES_FIXTURE_FILE='"build/app/gen/instr_res.bin"' -DRES2_FIXTURE_FILE='"build/app/gen/instr_res2.bin"' \
    -o build/host/preset_scripts \
    tools/preset_scripts.c app/dsp/synth.c app/dsp/drumline.c $DSP_MODS app/instruments.c -lm
names=$(build/host/preset_scripts "$OUT" "$@")
# no name is not an empty run: every engine the picker offers has presets, so this is a broken list, and a silent run
# of zero renders would pass a levels step that read only what it was given
[ -n "$names" ] || { echo "render_presets: the presets list is empty: nothing was rendered" >&2; exit 1; }
for n in $names; do
    build/app/host/reson8_host "$OUT/$n.xy" "$OUT" >"$OUT/render.log" 2>&1 || { cat "$OUT/render.log"; echo "render failed: $n"; exit 1; }
done
# the levels step, its waiver's path and this directory each one argument ($OUT and a checkout's path may hold a space)
if [ "$lv_mode" = baseline ]; then
    "$PY" tools/preset_levels.py "$OUT" $names --baseline "$lv_file"
elif [ "$lv_mode" = dryok ]; then
    "$PY" tools/preset_levels.py "$OUT" $names --dry-ok
else
    "$PY" tools/preset_levels.py "$OUT" $names
fi
echo "presets: $OUT/index.html, $OUT/levels.txt"
