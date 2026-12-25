#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The instruments' region for a driver that includes tests/host/res_fixture.h (sourced: . tests/host/res_gen.sh): the
# payload the firmware ships, build/gen/instr_res.bin (through tests/host/gen_region.sh: tools/gen_vox.py --region and
# tools/gen_instruments.py --vox), and the header a host build checks it against, build/gen/fm1_res.h
# (tests/host/res_header.py). Not build/app/gen: make test runs these drivers before host-build, and the firmware's own
# header (build/app/gen/fm1_res.h) is base/tools/build.py's to write.
# With a second payload (a file argument: . tests/host/res_gen.sh PAYLOAD_B, or --two PATH) the one-run header stays
# in build/gen and the two-run header is written into build/gen2 over one-run A and PAYLOAD_B.
# With --split the two-run fixture comes from the real generator: build/gen2/instr_res.bin (run A),
# build/gen2/instr_res2.bin (run B) and build/gen2/fm1_res.h (tools/gen_instruments.py --split).
PY="${PYTHON:-python3}"
MODE="${RES_GEN_MODE:-}"           # (RES_GEN_MODE=split set before sourcing: arguments to "." are a bash extension)
TWO=""
if [ $# -ge 2 ] && [ "$1" = "--two" ] && [ -f "$2" ]; then
    TWO="$2"
elif [ $# -ge 1 ] && [ "$1" = "--split" ]; then
    MODE="split"
elif [ $# -ge 1 ] && [ -f "$1" ]; then
    case "$1" in
        *.bin) TWO="$1" ;;                       # (a caller's own argument such as OUT.f32 is not a payload)
    esac
fi
mkdir -p build/gen
sh tests/host/gen_region.sh
"$PY" tests/host/res_header.py build/gen/instr_res.bin build/gen/fm1_res.h
if [ "$MODE" = "split" ]; then
    mkdir -p build/gen2
    sh tests/host/gen_region.sh --split
    "$PY" tests/host/res_header.py build/gen2/instr_res.bin build/gen2/instr_res2.bin build/gen2/fm1_res.h
elif [ -n "$TWO" ]; then
    mkdir -p build/gen2
    "$PY" tests/host/res_header.py build/gen/instr_res.bin "$TWO" build/gen2/fm1_res.h
fi
