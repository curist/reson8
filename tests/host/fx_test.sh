#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Build and run the effects' host test (tests/host/fx_test.c): WAVs in build/host/fx_*.wav. dsp/fx.c's master runs its
# slot through the catalog's runner (dsp/efx.c, whose character stage is dsp/synth.c's), so the link is the catalog's
# (as efx_test.sh builds it: the engine set's sources and the instruments' region).
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
. tests/host/res_gen.sh                      # the region's payload and fm1_res.h
"$PY" tools/gen_presets.py build/gen/presets.h
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -DMST_HEADROOM=1.0f -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen \
    -Iapp -o build/host/fx_test tests/host/fx_test.c app/dsp/synth.c app/dsp/drumline.c tests/host/mfilt_ref.c \
    $DSP_MODS app/instruments.c -lm
build/host/fx_test
