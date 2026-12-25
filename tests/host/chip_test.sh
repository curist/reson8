#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The chip section's kernel (app/dsp/lofi.h, tests/host/chip_test.c): every behaviour it takes from the
# reference Felucca-Engines d026007 src/eng_lofi.c, including the ones that look like faults. A header-only kernel
# with no libm and no synth under it, so the tree's float rules are the whole of the build; -Ibase/include is
# fastmath.h's, which app/dsp/pulse.h (the kernel's own phase) includes.
#   tests/host/chip_test.sh
set -e
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
mkdir -p build/host
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST \
    -Itests/host -Iapp/dsp -Ibase/include -o build/host/chip_test tests/host/chip_test.c
build/host/chip_test
