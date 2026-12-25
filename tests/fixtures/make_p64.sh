#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Writes tests/fixtures/store_p64.bin and store_p64_dump.txt: tests/fixtures/make_p64.xy run on the host of PARENT, the
# commit this landing branched from (main before the page pool: patterns hold 64 steps of their own, PATT 71,620 B),
# built from a `git archive` (a worktree would leave the repository's state behind). Both files are frozen from the day
# they are written, as store_v1.bin is: this script is how they were made, not a step of the suite.
#   tests/fixtures/make_p64.sh      (needs git, the build's environment: PYTHON, AC79_SDK, PI32V2_LLVM)
set -eu
cd "$(dirname "$0")/../.."
PARENT=d6d69775
D=build/host/p64-src
rm -rf "$D"
mkdir -p "$D"
git archive "$PARENT" | tar -x -C "$D"
( cd "$D" && sh tools/build.sh --host ) >"$D/build.log" 2>&1 || { tail -5 "$D/build.log"; echo "the parent's host did not build"; exit 1; }
H=$D/app/build/host/reson8_host   # lint_build_out: the parent commit builds into its app/build
sed "s|@STORE@|$PWD/$D/store_p64.bin|" tests/fixtures/make_p64.xy > "$D/make.xy"
LOOM_LOAD=0 "$H" "$D/make.xy" "$D" >"$D/make.log" 2>&1 || { tail -5 "$D/make.log"; echo "the store was not written"; exit 1; }
printf 'storeload %s/store_p64.bin\ndump %s/dump.txt 2\n' "$PWD/$D" "$PWD/$D" > "$D/dump.xy"
LOOM_LOAD=0 "$H" "$D/dump.xy" "$D" >"$D/dump.log" 2>&1 || { tail -5 "$D/dump.log"; echo "the dump failed"; exit 1; }
cp "$D/store_p64.bin" tests/fixtures/store_p64.bin
cp "$D/dump.txt" tests/fixtures/store_p64_dump.txt
ls -l tests/fixtures/store_p64.bin tests/fixtures/store_p64_dump.txt
