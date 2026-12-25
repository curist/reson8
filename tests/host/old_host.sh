#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# An older commit's host simulator, for the tests that read this build's files with an older build (old_reader_test.sh,
# store_migrate_test.py): its path printed, built from `git archive COMMIT` the first time and kept after that.
#   sh tests/host/old_host.sh COMMIT LOG      (the build's output in LOG; nothing printed and exit 1 if it fails)
# A pinned commit's build is the same program every time: it is kept by the commit and the compiler's --version under
# build/cache/old-host/, so a run does not build those trees again (some 5 s of fonts and tables each, once the
# compiles were kept: tools/hcc). Made in a directory of its own and renamed into place, so a test that finds it finds
# all of it.
set -eu
cd "$(dirname "$0")/../.."
[ $# -eq 2 ] || { echo "usage: old_host.sh COMMIT LOG" >&2; exit 2; }
sha=$(git rev-parse --verify "$1^{commit}")
key=$sha-$(${CC:-cc} --version | head -1 | shasum | cut -c1-12)
dir=$PWD/build/cache/old-host/$key
if [ ! -x "$dir/reson8_host" ]; then
    mkdir -p build/cache/old-host
    tmp=$(mktemp -d build/cache/old-host/.make.XXXXXX)
    mkdir "$tmp/src" "$tmp/out"
    git archive "$sha" | tar -x -C "$tmp/src"
    if ! ( cd "$tmp/src" && sh build.sh --host ) > "$2" 2>&1; then
        rm -rf "$tmp"
        exit 1
    fi
    old="$tmp/src/app/build/host/reson8_host"   # lint_build_out: a commit before 2026-12-18 builds into its app/build
    for h in "$tmp/src/build/app/host/reson8_host" "$old"; do
        [ -x "$h" ] && cp "$h" "$tmp/out/" && break
    done
    [ -x "$tmp/out/reson8_host" ] || { echo "old_host: $sha built no reson8_host" >> "$2"; rm -rf "$tmp"; exit 1; }
    [ -d "$dir" ] || mv "$tmp/out" "$dir"     # (unless another run kept the same build first)
    rm -rf "$tmp"
fi
echo "$dir/reson8_host"
