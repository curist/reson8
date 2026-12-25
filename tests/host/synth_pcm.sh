#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The hybrid through the synth (tests/host/synth_pcm.c): the arena (a block a voice, sixteen), a steal, the
# seventeenth note, a retrigger, the attack caches, the two core ranges, sends and width, and partition independence.
# hybrid_render gates the engine alone; this gates the arena, cache, chunk and mix paths that carry it.
#   tests/host/synth_pcm.sh save    the reference (tests/fixtures/synth_pcm.ref)
#   tests/host/synth_pcm.sh check   compare against it (exit 1 on any difference)
# Reference history (each re-baseline: the move, and the largest sample difference measured against the previous build):
#   (2026-11-29, the track bus, landing 2a: the level leaves each voice's gain for the bus (synth.c synth_bus_out), so
#    its product sits on the summed pair once instead of on each voice; the dry gains' ramp then runs on the pre-level
#    gain, so its float path differs by the same reassociation. Eleven of the fifteen lines moved -- every hash, the
#    energies and the two "the same" lines unchanged. Measured against a2845c20 over the eight cases: the largest
#    sample difference was 5.36e-7, -125.4 dBFS from full scale, "five felt notes" R; the settled stretches are
#    3.4e-7, -141 dBFS. bus_floor_test's -144.5 / -150.5 dBFS holds the level's placement alone, from identical voice
#    state, and dsp_hash's ULP moves are the same evidence at exact bits)
#   (2026-12-10, the data-centric render's step 3: a track's bus is a Q8.24 integer sink, each voice's samples rounded
#    to nearest even as they are added (app/dsp/fixq.h fq_put). Eleven of the fifteen lines moved -- every hash, the
#    energies and the two "the same" lines unchanged. Measured against d3ba25c7 over every hashed sample: the largest
#    difference was 2.38e-7, -132.5 dBFS)
#   (2026-12-10, step 4: synth_render's group sinks -- the melodic group's pair and sends -- are Q12.20 integer sinks,
#    each track's post rounded to nearest even into them. Eleven of the fifteen lines moved, as at step 3. Measured
#    against step 3's merge f7e524fa over every hashed sample: 23,298 of 44,032 moved, the largest 1.73e-6,
#    -115.2 dBFS (0.028 of a 16-bit LSB), within four tracks' half steps (4 x 4.77e-7: the seventeenth note's four))
#   (a stolen voice's note starts at once at full gain, after a fade of 6 ms or less (LOOM fdd5480): one line moved, the
#    seventeenth note's after the steal)
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host tests/fixtures
. tests/host/res_gen.sh                        # the region's payload and fm1_res.h
"$PY" tools/gen_presets.py build/gen/presets.h
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen \
    -Iapp -o build/host/synth_pcm tests/host/synth_pcm.c app/dsp/synth.c app/dsp/drumline.c $DSP_MODS \
    app/instruments.c -lm
case "${1:-check}" in
save)  build/host/synth_pcm > tests/fixtures/synth_pcm.ref
       echo "synth_pcm: $(wc -l < tests/fixtures/synth_pcm.ref | tr -d ' ') lines saved to tests/fixtures/synth_pcm.ref" ;;
check) [ -f tests/fixtures/synth_pcm.ref ] || { echo "synth_pcm: no reference (tests/host/synth_pcm.sh save)"; exit 1; }
       build/host/synth_pcm > build/host/synth_pcm.now
       if diff tests/fixtures/synth_pcm.ref build/host/synth_pcm.now; then echo "synth_pcm: bit-identical"; else
           echo "synth_pcm: DIFFERS"; exit 1; fi ;;
*)     echo "usage: synth_pcm.sh save|check"; exit 2 ;;
esac
