#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# the pluck splash's model (app/splash.c) against the lab (tests/fixtures/splash_ref.h) and the owner's rules
#   sh tests/host/splash_test.sh
set -eu
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
mkdir -p build/host
$CC -O2 -std=c99 -Wall -Wextra -Werror -Iapp -Itests/fixtures \
    -o build/host/splash_test tests/host/splash_test.c app/splash.c -lm
build/host/splash_test
