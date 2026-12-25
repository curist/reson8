#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The conversion's edges (tests/host/fixq_cvt_test.c; app/dsp/fixq.h fq_cvt, spec 1.4).
set -eu
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
mkdir -p build/host
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Iapp/dsp \
    -o build/host/fixq_cvt_test tests/host/fixq_cvt_test.c app/dsp/fixq.c -lm
build/host/fixq_cvt_test
