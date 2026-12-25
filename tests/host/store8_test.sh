#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# the eight project slots on the pooled store (tests/host/store8_test.c: fm1-base's storage.c on app.h's map)
set -eu
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
mkdir -p build/host
$CC -O2 -std=c99 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter -DPLAT_HOST -Iapp -Iapp/dsp -Iapp/seq \
    -Ibase/include -Ibase/device -Ibuild/gen -o build/host/store8_test tests/host/store8_test.c
build/host/store8_test
