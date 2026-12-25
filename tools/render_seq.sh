#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# A phrase as the sequencer plays it (tools/render_seq.c): a track's steps through seq.c into the voice path, mono
# float32 at 44.1 kHz, for the bass articulation spike. Built and run:
#   tools/render_seq.sh OUT.f32 [--preset NAME] [--set key=val ...] [--bpm N] [--steps N] [--passes N] STEP...
set -e
cd "$(dirname "$0")/.."
. tests/host/dsp_srcs.sh                      # hybrid_set.h, instr_sets.h (the DSP modules' headers)
. tests/host/res_gen.sh                       # the instruments' region payload (fm1_res.h)
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
"$PY" tools/gen_presets.py build/gen/presets.h
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST \
    -Itests/host -Iapp/dsp -Iapp/seq -Iapp -Ibase/include -Ibuild/gen \
    -o build/host/render_seq tools/render_seq.c app/dsp/synth.c app/dsp/drumline.c $DSP_MODS app/instruments.c app/seq/seq.c app/seq/pattern.c -lm
exec build/host/render_seq "$@"
