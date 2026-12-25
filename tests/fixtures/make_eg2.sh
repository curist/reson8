#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Writes tests/fixtures/store_eg2.bin and store_eg2_dump.txt: make_eg2.xy run on the host of PARENT, the commit before
# the engine order (container version 2: frames 6, h1 7, vox 8), built from a `git archive`. Both files are frozen from
# the day they are written, as store_p64.bin is: this script is how they were made, not a step of the suite.
#   tests/fixtures/make_eg2.sh      (needs git, the build's environment: PYTHON, AC79_SDK, PI32V2_LLVM)
set -eu
cd "$(dirname "$0")/../.."
PARENT=dd8022df
D=build/host/eg2-src
rm -rf "$D"
mkdir -p "$D"
git archive "$PARENT" | tar -x -C "$D"
( cd "$D" && sh tools/build.sh --host ) >"$D/build.log" 2>&1 || { tail -5 "$D/build.log"; echo "the parent's host did not build"; exit 1; }
H=$D/build/app/host/reson8_host
sed "s|@STORE@|$PWD/$D/store.bin|" tests/fixtures/make_eg2.xy > "$D/make.xy"
LOOM_LOAD=0 "$H" "$D/make.xy" "$D" >"$D/make.log" 2>&1 || { tail -5 "$D/make.log"; echo "the store was not written"; exit 1; }
printf 'storeload %s/store.bin\npresetsreload\nprojload 2\ndump %s/dump.txt all\n' "$PWD/$D" "$PWD/$D" > "$D/dump.xy"
LOOM_LOAD=0 "$H" "$D/dump.xy" "$D" >"$D/dump.log" 2>&1 || { tail -5 "$D/dump.log"; echo "the dump failed"; exit 1; }
cp "$D/store.bin" tests/fixtures/store_eg2.bin
cp "$D/dump.txt" tests/fixtures/store_eg2_dump.txt
