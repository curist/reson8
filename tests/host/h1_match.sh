#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The h1 engine's kernels (app/dsp/h1/) against h1's own code: cases.txt through H1_INST[], byte for byte with
# tests/host/h1_ref/golden (h1_ref.sh writes it from h1's frozen files), and the instruments' table.
#   tests/host/h1_match.sh
set -eu
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
O=build/host/h1_match.out
mkdir -p build/host "$O"
rm -f "$O"/*.f32
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Iapp/dsp \
    -Ibase/include -Ibuild/gen -o build/host/h1_match tests/host/h1_match.c app/dsp/h1/h1.c app/dsp/h1/tide.c \
    app/dsp/h1/knot.c app/dsp/h1/pip.c app/dsp/h1/lava.c \
    app/dsp/h1/turbo.c app/dsp/h1/koi.c app/dsp/h1/urchin.c \
    app/dsp/h1/ink.c app/dsp/h1/haunt.c app/dsp/h1/orbit.c
build/host/h1_match tests/host/h1_ref/cases.txt "$O"
. tests/host/h1_sums.sh
h1_sums "h1-match" "$O"
