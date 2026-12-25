#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The wavetable engine's nine tables as this tree builds them (tools/gen_wavetables.py -> build/gen/wavetables.h):
# tests/host/frames_tables_test.c checks the shape the engine and the picture will read, and this script checks the
# bytes, by hashing the region the test wrote out against the fork's at 83f206e (tests/host/frames_ref/tables.sha256,
# the fork's own 36,864 decoded int8 samples). Both halves are the task: the digest pins the samples, the metadata is
# what the engine reads them by. The generators and the digest run through dsp_srcs.sh's py(), so a caller's PYTHON
# (one path, a space in it or not) runs or, unset, this tree's uv.
#   tests/host/frames_tables_test.sh
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh                      # build/gen/wavetables.h, as every host build that includes it gets it
CC="${CC:-cc}"
mkdir -p build/gen build/host
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen \
    -o build/host/frames_tables_test tests/host/frames_tables_test.c
build/host/frames_tables_test build/host/frames_tables.bin
got=$(py -c 'import hashlib, sys; print(hashlib.sha256(open(sys.argv[1], "rb").read()).hexdigest())' \
      build/host/frames_tables.bin)
want=$(cat tests/host/frames_ref/tables.sha256)
if [ "$got" != "$want" ]; then
    echo "frames tables: the table region is not the fork's (sha256 $got, want $want)" >&2
    exit 1
fi
echo "9 tables, 16 frames, 256 samples: 36,864 B; the fork's bytes"   # the counts the test asserted, digest and all
