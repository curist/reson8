#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The frames engine's kernel (app/dsp/frames.h) against our LOOM fork's frozen copy (tests/host/frames_ref): cases.txt's
# 24 rows, the same knobs, chunk and call sizes on both sides, byte for byte — each side deriving the Sub page's
# coefficients with its own copy of the fork's branch — and the roster this engine joins.
#   tests/host/frames_match.sh
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh                      # build/gen/wavetables.h, which frames.h includes (this tree's WT)
CC="${CC:-cc}"
mkdir -p build/host
. tests/host/frames_ref_src.sh                # (the reference with its patches: frames_ref.sh's own build)
frames_ref_src build/host/frames_match.src
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST \
    -Itests/host -Itests/host/frames_ref -Iapp/dsp -Ibase/include -Ibuild/gen \
    -o build/host/frames_match tests/host/frames_match.c build/host/frames_match.src/frames_ref.c
build/host/frames_match
