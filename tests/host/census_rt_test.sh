#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The census's hook runtime (tests/host/census_rt.c) through its compiler wrapper (tools/census_cc.sh), on a fixture:
# a static inline sq called 3, 0 and 5 times in three blocks (stand-in engine_render), block 2's calls from inside a
# stand-in voice_render. The records must give the block count 3, sq's counts 3 and 5 in blocks 0 and 2 under the
# contexts '-' and 'V', and no record for block 1. A second fixture enters a marker and never leaves it: the run must
# fail and say the stack is unbalanced.
#   tests/host/census_rt_test.sh
set -eu
cd "$(dirname "$0")/../.."
PY="${PYTHON:-python3}"
O=build/host/census_fx
rm -rf "$O" && mkdir -p "$O"
cat > "$O/fx.c" <<'EOF'
static inline float sq(float x) { return x * x; }
static int blk;
float acc;
void voice_render(int n) { for (int i = 0; i < n; i++) acc += sq((float)i); }
void engine_render(void)
{
    if (blk == 0) for (int i = 0; i < 3; i++) acc += sq((float)i);
    if (blk == 2) voice_render(5);
    blk++;
}
int main(void) { for (int b = 0; b < 3; b++) engine_render(); return acc < 0.0f; }
EOF
cat > "$O/stuck.c" <<'EOF'
#include <stdlib.h>
void voice_render(void) { exit(0); }      /* leaves through exit: its exit hook never runs */
void engine_render(void) { voice_render(); }
int main(void) { engine_render(); return 0; }
EOF
fns() {                                      # CENSUS_FNS for a binary: sq (m), engine_render (B), voice_render (V)
    nm "$1" | awk '$3 == "_sq" { print $1, "m" } $3 == "_engine_render" { print $1, "B" }
                   $3 == "_voice_render" { print $1, "V" }' > "$1.fns"
}
CENSUS_LINK_MATCH=fx sh tools/census_cc.sh -O2 -o "$O/fx" "$O/fx.c"
CENSUS_LINK_MATCH=stuck sh tools/census_cc.sh -O2 -o "$O/stuck" "$O/stuck.c"
fns "$O/fx"
fns "$O/stuck"
grep -q ' m$' "$O/fx.fns" || { echo "census-rt: FAIL sq not found in the fixture (inlined away?)"; exit 1; }
CENSUS_FNS="$O/fx.fns" CENSUS_OUT="$O/fx.rec" "$O/fx"
"$PY" - "$O/fx.rec" "$O/fx.fns" <<'EOF'
import struct, sys
data = open(sys.argv[1], "rb").read()
sq = next(int(l.split()[0], 16) for l in open(sys.argv[2]) if l.split()[1] == "m")
assert data[:4] == b"MCS1", data[:4]
nb, = struct.unpack_from("<I", data, 4)
assert nb == 3, f"block count {nb}"
got = {}
for off in range(8, len(data), 25):
    b, fn, site, ctx, n = struct.unpack_from("<IQQBI", data, off)
    if fn == sq:
        got[(b, chr(ctx))] = got.get((b, chr(ctx)), 0) + n   # (an unrolled loop: one line, several call addresses)
assert got == {(0, "-"): 3, (2, "V"): 5}, got
print("census-rt: ok   counts by block and context")
EOF
if CENSUS_FNS="$O/stuck.fns" CENSUS_OUT="$O/stuck.rec" "$O/stuck" 2> "$O/stuck.err"; then
    echo "census-rt: FAIL an unbalanced stack passed"; exit 1
fi
grep -q "unbalanced" "$O/stuck.err" || { echo "census-rt: FAIL no 'unbalanced' message:"; cat "$O/stuck.err"; exit 1; }
echo "census-rt: ok   an unbalanced stack fails"
