#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Writes tests/fixtures/store_octup.bin: make_octup.xy run on the host of PARENT, a build from before the arp's HITS
# (tests/host/old_host.sh). Frozen from the day it is written, as store_p64.bin is: this script is how it was made, not a
# step of the suite. Prints the notes that build plays of it (store_migrate_test.py octup_case has them).
#   tests/fixtures/make_octup.sh      (needs git, the build's environment: PYTHON, AC79_SDK, PI32V2_LLVM)
set -eu
cd "$(dirname "$0")/../.."
PARENT=ff24743b
D=build/host/octup
rm -rf "$D"
mkdir -p "$D"
H=$(sh tests/host/old_host.sh "$PARENT" "$D/build.log") || { tail -5 "$D/build.log"; echo "the parent's host did not build"; exit 1; }
sed "s|@STORE@|$PWD/$D/store.bin|" tests/fixtures/make_octup.xy > "$D/make.xy"
LOOM_LOAD=0 "$H" "$D/make.xy" "$D" >"$D/make.log" 2>&1 || { tail -5 "$D/make.log"; echo "the store was not written"; exit 1; }
printf 'storeload %s/store.bin\npresetsreload\nprojload 1\nwait 300\ntap PLAY\nwait 4000\nexpect noteons 0\n' "$PWD/$D" > "$D/heard.xy"
LOOM_LOAD=0 "$H" "$D/heard.xy" "$D" 2>&1 | sed -n 's/^FAIL expect noteons == 0, got /notes: /p'
cp "$D/store.bin" tests/fixtures/store_octup.bin
