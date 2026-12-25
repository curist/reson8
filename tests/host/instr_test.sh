#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# the instruments' directory (app/instruments.c): the header's checks, and the payload tools/gen_instruments.py writes for the
# region; instr_vox() is checked on the one-run fixture and on the split fixture (run A + run B to build/gen2). The unit
# links nothing but itself: the test provides the region (plat_res), so instruments.c is the only source.
#   sh tests/host/instr_test.sh
set -eu
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
. tests/host/dsp_srcs.sh                       # the generated headers: wavetables(_data).h, hybrid_set.h and the payload below
mkdir -p build/host
. tests/host/res_gen.sh                        # build/gen/instr_res.bin and its fm1_res.h (FM1B_RES_LEN/CUT)
$CC -O2 -std=c99 -Wall -Wextra -Werror -DPLAT_HOST -Iapp -Ibase/include -Ibuild/gen -o build/host/instr_test \
    tests/host/instr_test.c app/instruments.c
build/host/instr_test build/gen/instr_res.bin
RES_GEN_MODE=split
. tests/host/res_gen.sh                        # build/gen2: run A and run B, the two-run fm1_res.h
$CC -O2 -std=c99 -Wall -Wextra -Werror -DPLAT_HOST -Iapp -Ibase/include -Ibuild/gen2 -Ibuild/gen \
    -o build/host/instr_test_split tests/host/instr_test.c app/instruments.c
build/host/instr_test_split build/gen2/instr_res.bin build/gen2/instr_res2.bin
