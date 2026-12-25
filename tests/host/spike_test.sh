#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The engine spikes' tests (dsp/spike/, tests/host/spike_test.c): each rung's pitch, DC, bound, ten-minute note, the
# rungs' agreement — then the alias measurement (tests/host/spike_alias.py, numpy through uv) on the sweeping cases.
# A rung is header-only and the test links nothing of the synth, so this needs neither dsp_srcs.sh nor the generated
# presets: -Iapp/dsp and the tree's float rules are the whole of it.
#   tests/host/spike_test.sh [--long]
set -e
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
mkdir -p build/host
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST \
    -Itests/host -Iapp/dsp -Ibase/include -o build/host/spike_test tests/host/spike_test.c -lm
build/host/spike_test "$@"
if command -v uv >/dev/null 2>&1; then
    uv run --with numpy python tests/host/spike_alias.py
else
    echo "spike-alias: skip (no uv: the measurement needs numpy)"
fi
