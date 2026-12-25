#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# the format's container (app/container.c): the frame, its table and its validator, the matrix the design names
# (docs/superpowers/specs/2026-11-17-format-v1-design.md 5). The unit links nothing but itself: it owns the app's
# one CRC-32, so container.c is the only source.
#   sh tests/host/container_test.sh
set -eu
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
mkdir -p build/host
$CC -O2 -std=c99 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter -DPLAT_HOST -Iapp -Iapp/dsp -Iapp/seq \
    -Ibase/include -Ibuild/gen \
    -o build/host/container_test tests/host/container_test.c app/container.c
build/host/container_test
