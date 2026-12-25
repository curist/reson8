#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# A sound's own bytes, rendered (tools/render_par.c): a track's dry voice output as mono float32 at 44.1 kHz, for the
# engine spikes' comparison and the bake-off. Built and run:
#   tools/render_par.sh OUT.f32 [--spike NAME] [--preset NAME] [--set key=val ...] EVENT...
set -e
cd "$(dirname "$0")/.."
. tests/host/dsp_srcs.sh                      # hybrid_set.h, instr_sets.h (the DSP modules' headers)
. tests/host/res_gen.sh                       # the instruments' region payload (fm1_res.h)
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
"$PY" tools/gen_presets.py build/gen/presets.h
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST \
    -Itests/host -Iapp/dsp -Iapp -Ibase/include -Ibuild/gen \
    -o build/host/render_par tools/render_par.c app/dsp/synth.c app/dsp/drumline.c $DSP_MODS app/instruments.c -lm
exec build/host/render_par "$@"
