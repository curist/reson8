#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# engine.c's places on the host (tests/host/engine_slot_test.c): eng_slot_place gives every place its slot in the
# pool's claim order, eng_slot_has answers the host's spelling for a send and for the master, and the master's refusal
# passes its signal dry -- a project load (project.c project_apply) as the audio interrupt sees it: its tempo before
# its commands, the sends sized at it -- and the master's colour's audio through engine_render: granted, granted but
# uncleared, refused, and after a heal. The test includes engine.c and project.c for their statics (as eng_bench
# includes synth.c), so the engine's set links beside it: the DSP modules, the sequencer, the container and the
# instruments' region, as split_bench.sh builds them.
# -Wno-unused-parameter/-function: the whole engine and project are in the test's file, and only their places and the
# load are exercised.
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
. tests/host/res_gen.sh                      # the region's payload and fm1_res.h
"$PY" tools/gen_presets.py build/gen/presets.h
"$PY" tools/gen_kits.py build/gen/kits.h >/dev/null   # project.c includes kits.h and bands.h: made here, not left by
"$PY" tools/gen_bands.py build/gen/bands.h            # an earlier test (a whole run starts from an empty build/gen)
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -Wno-unused-parameter -Wno-unused-function \
    -DPLAT_HOST -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen -Iapp -Iapp/seq \
    -o build/host/engine_slot_test tests/host/engine_slot_test.c app/dsp/synth.c app/dsp/drumline.c \
    $DSP_MODS app/seq/seq.c app/seq/pattern.c app/container.c app/instruments.c -lm
build/host/engine_slot_test
