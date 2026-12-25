#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# LOOM-8 undo history tests: build and run tests/host/undo_test.c, which includes app/undo.c (a 256-byte history,
# so eviction and the swap fallback are reached with small arrays).
#   sh tests/host/undo_test.sh
set -eu
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
mkdir -p build/host
# the app's own floor is 2 (app/pages/state.c UNDO_FLOOR) and this harness's default 3: both, as the plan asks
for floor in 3 2; do
    printf 'floor %s\n' "$floor"
    $CC -O2 -std=c99 -Wall -Wextra -Werror -DPLAT_HOST -DUH_BYTES=256 -DPLAT_POOL= -DUNDO_FLOOR=$floor \
        -Iapp -o build/host/undo_test tests/host/undo_test.c
    build/host/undo_test
done
