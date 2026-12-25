#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Upstream LOOM's screen-reader text beside ours, for the pages' divergence table (docs/reson8/55-pages-and-ui.md):
# upstream's tree at a commit (default 9ed457d, the 2026-11-27 round's head) with its fm1-base pin, both from the local
# clones by `git archive` (nothing downloaded, the clones untouched), its host simulator built there, then `speakdump`
# (every page, value and message as the reader gets them) from it and from ours, on a new project.
#   tools/upstream_speakdump.sh [COMMIT]     -> build/upstream/speak-up.txt, build/upstream/speak-ours.txt
# Needs ../fm1-loom and ../fm1-base (the workspace's clones), the host simulator (./build.sh --host) and PYTHON with
# Pillow and raqm (the workspace's tools/py-raqm.sh).
set -eu
cd "$(dirname "$0")/.."
UP=${1:-9ed457d}
D=build/upstream
T=$D/$UP
rm -rf "$T" && mkdir -p "$T"
git -C ../fm1-loom archive "$UP" | tar -x -C "$T"
BASE=$(git -C ../fm1-loom ls-tree "$UP" base | awk '{print $3}')
mkdir -p "$T/base"
git -C ../fm1-base archive "$BASE" | tar -x -C "$T/base"
( cd "$T" && sh build.sh --host ) > "$D/build-$UP.log" 2>&1 || { tail -5 "$D/build-$UP.log"; echo "upstream $UP: the host did not build"; exit 1; }
UPH=$(ls "$T"/app/build/host/*_host | head -1)   # lint_build_out: upstream LOOM builds into its app/build
[ -x build/app/host/reson8_host ] || sh build.sh --host
printf 'wait 300\nspeakdump\n' > "$D/speak.xy"
"$UPH" "$D/speak.xy" "$D" > "$D/speak-up.txt" 2>&1
build/app/host/reson8_host "$D/speak.xy" "$D" > "$D/speak-ours.txt" 2>&1
echo "  ok   $D/speak-up.txt ($(wc -l < "$D/speak-up.txt") lines, upstream $UP, base $BASE), $D/speak-ours.txt ($(wc -l < "$D/speak-ours.txt") lines)"
