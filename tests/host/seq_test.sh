#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# LOOM-8 sequencer tests: build and run tests/host/seq_test.c against seq.c and pattern.c (no libm,
# no synth: the sequencer only needs synth.h's enums).
#   sh tests/host/seq_test.sh
set -eu
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
mkdir -p build/host
F="-ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Iapp -Iapp/seq -Iapp/dsp -Ibase/include"
# the sequencer as the firmware builds it (-O2); the test's own 8,000 lines at -O0, which took 6.5 s at -O2 and run
# 2.6 s slower without it -- 4 s less each time the test changes, and each object is compiled again only for its own
# change (tools/hcc)
$CC -O2 $F -c -o build/host/seq_test_seq.o app/seq/seq.c
$CC -O2 $F -c -o build/host/seq_test_pattern.o app/seq/pattern.c
$CC -O0 $F -c -o build/host/seq_test_main.o tests/host/seq_test.c
$CC -o build/host/seq_test build/host/seq_test_main.o build/host/seq_test_seq.o build/host/seq_test_pattern.o
build/host/seq_test
