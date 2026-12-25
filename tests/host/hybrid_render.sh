#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Felt's render set (tests/host/hybrid_render.c): bit-identity hashes, a null test, WAVs, the cost by window.
#   tests/host/hybrid_render.sh save              the hashes into build/host/hybrid_hash.ref, the PCM into build/host/felt-ref/
#   tests/host/hybrid_render.sh check             the hashes against the reference (the bit-identity gate)
#   tests/host/hybrid_render.sh null [DIR] [CFLAGS] the build against DIR's PCM (default build/host/felt-ref)
#   tests/host/hybrid_render.sh wav DIR [CFLAGS]  each case as a WAV
#   tests/host/hybrid_render.sh prof [CFLAGS]     the cost by window (tests/host/hybrid_prof.c; macOS)
set -e
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mode="${1:-check}"
[ $# -gt 0 ] && shift
dir=""
if [ "$mode" = wav ]; then dir="$1"; shift; fi
if [ "$mode" = null ]; then
    case "${1:-}" in
        ""|-*) dir=build/host/felt-ref ;;             # no directory: the reference, and the rest are CFLAGS
        *) dir="$1"; shift
           [ -d "$dir" ] || { echo "hybrid_render.sh: no such reference directory: $dir" >&2; exit 2; } ;;
    esac
fi
mkdir -p build/gen build/host
. tests/host/res_gen.sh                        # the region's payload and fm1_res.h
"$PY" tools/gen_hybrid.py build/gen/hybrid_set.h
bin=build/host/hybrid_render
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Werror -DPLAT_HOST "$@" -Iapp -Iapp/dsp -Ibase/include -Ibuild/gen \
    -o $bin tests/host/hybrid_render.c app/dsp/sample.c app/instruments.c -lm
case "$mode" in
prof)
    $CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Werror -DPLAT_HOST "$@" -Iapp -Iapp/dsp -Ibase/include -Ibuild/gen \
        -Itests/host -o build/host/hybrid_prof tests/host/hybrid_prof.c app/dsp/sample.c app/instruments.c -lm
    build/host/hybrid_prof ;;
save)
    $bin hash > tests/fixtures/hybrid_kernel.ref
    mkdir -p build/host/felt-ref
    $bin pcm build/host/felt-ref
    echo "hybrid_render: $(wc -l < tests/fixtures/hybrid_kernel.ref | tr -d ' ') cases saved" ;;
check)
    [ -f tests/fixtures/hybrid_kernel.ref ] || { echo "hybrid_render: no reference (tests/fixtures/hybrid_kernel.ref)"; exit 1; }
    $bin hash > build/host/hybrid_hash.now
    if diff tests/fixtures/hybrid_kernel.ref build/host/hybrid_hash.now; then echo "hybrid_render: bit-identical"; else
        echo "hybrid_render: DIFFERS"; exit 1; fi ;;
null)
    $bin null "$dir" ;;
wav)
    mkdir -p "$dir"
    $bin wav "$dir" ;;
*)
    echo "usage: hybrid_render.sh save | check | null [DIR] [CFLAGS] | wav DIR [CFLAGS] | prof [CFLAGS]"; exit 2 ;;
esac
