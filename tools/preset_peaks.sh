#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Every factory preset's peak (tools/preset_peaks.c), into build/host/preset_peaks.txt and on stdout.
#   tools/preset_peaks.sh
set -e
cd "$(dirname "$0")/.."
. tests/host/dsp_srcs.sh
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
. tests/host/res_gen.sh                        # the region's payload and fm1_res.h
"$PY" tools/gen_presets.py build/gen/presets.h
${CC:-cc} -O2 -ffp-contract=off -std=c99 -DPLAT_HOST -Iapp/dsp -Iapp -Ibase/include -Ibuild/gen -Itests/host \
    -o build/host/preset_peaks tools/preset_peaks.c app/dsp/synth.c app/dsp/drumline.c $DSP_MODS app/instruments.c -lm
build/host/preset_peaks | tee build/host/preset_peaks.txt
