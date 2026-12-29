#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Writes tests/fixtures/store_riser.bin and store_riser_heard.txt: make_riser.xy run on the host of PARENT, a build whose
# song risers led into their slot (before pattern.h SONG_ENDS), built from a `git archive`, then each project played and
# its riser (expect rise: 0 none, 1 rising, 2 its tail) taken every sixteenth. Both are frozen from the day they are
# written, as store_p64.bin is: this script is how they were made, not a step of the suite.
#   tests/fixtures/make_riser.sh      (needs git, the build's environment: PYTHON, AC79_SDK, PI32V2_LLVM)
set -eu
cd "$(dirname "$0")/../.."
PARENT=ff24743b
D=build/host/riser-src
rm -rf "$D"
mkdir -p "$D"
git archive "$PARENT" | tar -x -C "$D"
( cd "$D" && sh tools/build.sh --host ) >"$D/build.log" 2>&1 || { tail -5 "$D/build.log"; echo "the parent's host did not build"; exit 1; }
H=$D/build/app/host/reson8_host
sed "s|@STORE@|$PWD/$D/store.bin|" tests/fixtures/make_riser.xy > "$D/make.xy"
LOOM_LOAD=0 "$H" "$D/make.xy" "$D" >"$D/make.log" 2>&1 || { tail -5 "$D/make.log"; echo "the store was not written"; exit 1; }
: > "$D/heard.txt"
for k in 1 2 3 4; do
    { printf 'storeload %s/store.bin\npresetsreload\nprojload %d\nturn SELECT 1\nwait 300\ntap PLAY\nwait 60\n' "$PWD/$D" "$k"
      i=0; while [ $i -lt 160 ]; do printf 'expect rise 9\nwait 125\n'; i=$((i + 1)); done; } > "$D/heard.xy"
    LOOM_LOAD=0 "$H" "$D/heard.xy" "$D" >"$D/heard.log" 2>&1 || true      # (every line "fails": it prints what it got)
    sed -n 's/^FAIL expect rise == 9, got \([0-9]\)$/\1/p' "$D/heard.log" | tr -d '\n' >> "$D/heard.txt"
    echo >> "$D/heard.txt"
done
[ "$(wc -c < "$D/heard.txt")" -eq 644 ] || { tail -5 "$D/heard.log"; echo "the risers were not read"; exit 1; }
cp "$D/store.bin" tests/fixtures/store_riser.bin
cp "$D/heard.txt" tests/fixtures/store_riser_heard.txt
