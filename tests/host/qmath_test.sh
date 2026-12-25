#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The cheap maths against libm (tests/host/qmath_test.c; app/dsp/qmath.h, the cheap maths spec's 4.2): every stated
# bound and safety property; then each bound halved, which must fail every row (a bound with room to spare pins nothing).
set -eu
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
mkdir -p build/host
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -Wno-double-promotion -DPLAT_HOST \
    -Iapp/dsp -Ibase/include -o build/host/qmath_test tests/host/qmath_test.c -lm
build/host/qmath_test
build/host/qmath_test --tight > build/host/qmath_tight.txt || { cat build/host/qmath_tight.txt; exit 1; }
tail -1 build/host/qmath_tight.txt
