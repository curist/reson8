#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# the store across the flash map's last change, both ways (tests/host/store_move_test.c)
set -eu
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
O=build/host/store_move
mkdir -p $O
for m in now before; do
    d=
    [ $m = now ] || d=-DMAP_BEFORE
    $CC -O2 -std=c99 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter -DPLAT_HOST $d -Iapp -Iapp/dsp -Iapp/seq \
        -Ibase/include -Ibase/device -Ibuild/gen -o $O/$m tests/host/store_move_test.c
done
fail() { echo "store_move: $1"; exit 1; }
# the way back: this build's store, the old loader's erase of the code above its own end, the old build
$O/now save $O/a.bin
$O/now list $O/a.bin 0 0 > $O/a.now
$O/before list $O/a.bin 0x9F000 0xA3000 > $O/a.back
[ "$(wc -l < $O/a.now)" -eq 34 ] || fail "this map lost an object"
cmp $O/a.now $O/a.back || fail "the way back does not find every object"
# forward: the old build's store, the application over its first sectors
$O/before save $O/b.bin
$O/before list $O/b.bin 0 0 > $O/b.before
$O/now code $O/b.bin
$O/now list $O/b.bin 0xA3000 0xC9000 > $O/b.erased
[ ! -s $O/b.erased ] || fail "an old copy is read after the loader's erase"
$O/now list $O/b.bin 0 0 > $O/b.kept
[ -s $O/b.kept ] && ! cmp -s $O/b.before $O/b.kept || fail "without the erase the old store should read in part"
echo "store_move: the way back finds all 34 objects; forward, none after the erase ($(wc -l < $O/b.kept | tr -d ' ') wrong or old without it)"
