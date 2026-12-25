#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The Engine page's waveform holds still from frame to frame (tests/host/scope_view_test.c; app/scope_view.h).
set -eu
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
mkdir -p build/host
$CC -O2 -fsanitize=address,undefined -fno-sanitize-recover=all -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Iapp -Ibase/include \
    -o build/host/scope_view_test tests/host/scope_view_test.c -lm
build/host/scope_view_test
