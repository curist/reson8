#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The factory preset list (tests/host/factory_test.c): one sound, "grand" on the hybrid.
set -eu
cd "$(dirname "$0")/../.."
mkdir -p build/host build/gen
PY="${PYTHON:-python3}"
"$PY" tools/gen_presets.py build/gen/presets.h
${CC:-cc} -O2 -std=c99 -Wall -Wextra -Werror -DPLAT_HOST -Iapp/dsp -Ibase/include -Ibuild/gen \
    -o build/host/factory_test tests/host/factory_test.c
build/host/factory_test
