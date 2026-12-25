#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The generated region's inputs for the host tests: VOX's tables (vox_tab.h, vox_glot.bin and the host-only compiled
# reference vox_glot_ref.h) and the instruments' payload with the pick and glottal entries (gen_instruments.py
# --vox). Every host script writes the region here and only here, with the same arguments, because the suite runs in
# parallel and a payload written with other arguments would replace one test's bytes between its header and its read
# (tests/host/res_gen.sh, tests/host/dsp_srcs.sh; gen_out.py keeps each file whole, not the same).
#   tests/host/gen_region.sh            build/gen: the one-run payload, and vox_tab.h (the host builds' -Ibuild/gen)
#   tests/host/gen_region.sh --split    build/gen2: run A and run B, and their vox_tab.h (the split fixture)
# (res_gen.sh's --two combines the one-run payload here with a caller's run B; it generates nothing itself.)
set -e
cd "$(dirname "$0")/../.."
PY="${PYTHON:-python3}"
gen_one() {
    mkdir -p build/gen
    "$PY" tools/gen_vox.py build/gen/vox_tab.h --region build/gen/vox_glot.bin --c-table build/gen/vox_glot_ref.h
    "$PY" tools/gen_instruments.py build/gen/instr_res.bin --pick tools/hybrid/steel/pick.pcm --vox build/gen/vox_glot.bin >/dev/null
}
gen_split() {
    mkdir -p build/gen2
    "$PY" tools/gen_vox.py build/gen2/vox_tab.h --region build/gen2/vox_glot.bin --c-table build/gen2/vox_glot_ref.h
    "$PY" tools/gen_instruments.py build/gen2/instr_res.bin --split build/gen2/instr_res2.bin \
        --pick tools/hybrid/steel/pick.pcm --vox build/gen2/vox_glot.bin >/dev/null
}
case "${1:-}" in
    "") gen_one ;;
    --split) gen_split ;;
    *) echo "gen_region: usage: tests/host/gen_region.sh [--split]" >&2; exit 2 ;;
esac
