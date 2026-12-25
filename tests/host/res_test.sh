#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# the resource region's validator and transfer (tests/host/res_test.c: fm1-base's device/res.c on a simulated NOR,
# against the payload the firmware ships; its fm1_res.h from tests/host/res_header.py), compiled and run in both
# configurations: one run (run A alone, 19 sectors) and two runs (the split generator's run A and run B, 19 + 18
# sectors at 0xC9000 and 0xEA000).
set -eu
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/host build/res-test-two build/res-test-one
"$PY" tools/gen_instruments.py build/res-test-two/instr_res.bin --split build/res-test-two/instr_res2.bin >/dev/null
"$PY" tests/host/res_header.py build/res-test-two/instr_res.bin build/res-test-one/fm1_res.h
"$PY" tests/host/res_header.py build/res-test-two/instr_res.bin build/res-test-two/instr_res2.bin \
    build/res-test-two/fm1_res.h
$CC -O2 -std=c99 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter -DPLAT_HOST \
    -Ibase/device -Ibuild/res-test-one -DRES_TEST_A='"build/res-test-two/instr_res.bin"' \
    -o build/host/res_test tests/host/res_test.c
build/host/res_test
$CC -O2 -std=c99 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter -DPLAT_HOST \
    -Ibase/device -Ibuild/res-test-two -DRES_TEST_A='"build/res-test-two/instr_res.bin"' \
    -DRES_TEST_B='"build/res-test-two/instr_res2.bin"' -o build/host/res_test_two tests/host/res_test.c
build/host/res_test_two
