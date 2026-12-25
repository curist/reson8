#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# URCHIN's bounded sine fold (app/dsp/h1/urchin.c qsin_fold) against h1's own fold on [-0.5, 1.5), bit for bit: the
# exhaustive band around the 0.5 threshold, its neighbours and 0.5f itself, the domain's ends and a walk of the rest.
# The test includes urchin.c; the oscillators it calls are h1.c's, whose table names the other instruments.
#   tests/host/urchin_fold_test.sh
set -eu
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
mkdir -p build/host
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST \
    -Iapp/dsp/h1 -Iapp/dsp -Ibase/include -o build/host/urchin_fold_test tests/host/urchin_fold_test.c \
    $(ls app/dsp/h1/*.c | grep -v /urchin.c) -lm
build/host/urchin_fold_test
