#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Where the update loader (loader/ldr_core.c) erases and programs: tests/ldr_bounds_test.c, with the defaults
# (0x93000 slot, no slot switch), with a firmware's bigger slot (FL_APP_END, LDR_SLOT_SWITCH, LDR_CLEAR_END), and with
# the extra regions' windows closed as RESON-8's build closes them (LDR_XRES_CLOSED, the reserved band's sentinel)
# LDR_BOUNDS_CONFIG=N: the N-th of the configurations alone; =count: how many there are, and none run
set -eu
cd "$(dirname "$0")/.."
LDR_BOUNDS_TEST_DIR=$(mktemp -d)
trap 'rm -rf "$LDR_BOUNDS_TEST_DIR"' EXIT HUP INT TERM
# LDR_BOUNDS_SAN=none: without the sanitizers (the suite's own runs: they make this one five minutes of the eight it
# takes; ASan hangs at start-up on this Mac for the other BSP tests, and here it passes)
SAN="-fsanitize=address,undefined -fno-sanitize-recover=undefined"
[ "${LDR_BOUNDS_SAN:-}" = none ] && SAN=""
only=${LDR_BOUNDS_CONFIG:-}
i=0
for defs in "" \
    "-DFL_APP_END=0xB0000u -DLDR_SLOT_SWITCH=1" \
    "-DFL_APP_END=0xB0000u -DLDR_SLOT_SWITCH=1 -DLDR_CLEAR_END=0xD0000u" \
    "-DFL_APP_END=0xC0000u -DLDR_SLOT_SWITCH=1" \
    "-DLDR_XRES_CLOSED=1 -DLDR_X0_HI=LDR_X0_LO -DLDR_X1_HI=LDR_X1_LO"; do
    i=$((i + 1))
    [ -z "$only" ] || [ "$only" = $i ] || continue
    ran=1
    "${CC:-cc}" -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function $SAN \
        -Ichip $defs tests/ldr_bounds_test.c -o "$LDR_BOUNDS_TEST_DIR/t$i"
    "$LDR_BOUNDS_TEST_DIR/t$i"
done
[ "$only" != count ] || { echo $i; exit 0; }
[ -n "${ran:-}" ] || { echo "no configuration $only"; exit 1; }
