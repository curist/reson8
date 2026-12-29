#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The packed factory presets (app/presets.c) against the table tools/gen_presets.py packs them from: tests/host/presets_test.c.
# The pack and its headers are made in build/gen_presets, as the app's build makes its own.
#   sh tests/host/presets_test.sh
set -eu
cd "$(dirname "$0")/../.."
G=build/gen_presets
mkdir -p build/host "$G"
"${PYTHON:-python3}" tools/gen_presets.py "$G/presets.h" --region
${CC:-cc} -O2 -std=c99 -Wall -Wextra -Werror -DPLAT_HOST -DFM1B_RES=1 -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE -Iapp -Iapp/dsp \
    -Ibase/include -I"$G" -o build/host/presets_test tests/host/presets_test.c
build/host/presets_test "$G/presets.bin"
