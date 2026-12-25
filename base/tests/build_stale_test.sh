#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Charles Vestal
# A build's package leaves once its name is known, before the firmware.json, tool and SDK checks (tools/build.py,
# upstream's 21eb94d and this tree's move of it): a firmware build with an older NAME.fwsc and NAME-res.bin in build/
# and an SDK that refuses leaves neither behind -- an installer cannot pick up the last build as this one -- and a
# refused build where there was no build/ leaves no package either. (A toml refused before the name is known -- a bad
# ble_stack, id_prefix or --release -- never gets as far as the name, so its older package stays; that is the boundary.)
#
# The package's names come from the app's fm1.toml (name = "BKTEST" lowercased: bktest.fwsc, bktest-res.bin), the refusal from
# --sdk pointing nowhere (fm1pkg_make's "no uboot.boot"), which is the first thing after the package's name is known.
set -eu
cd "$(dirname "$0")/.."
PY=${PYTHON:-python3}
D=$(mktemp -d)
trap 'rm -rf "$D"' EXIT HUP INT TERM
app() {                                    # a minimal app: the name, and a build/ holding the last build's package
    mkdir -p "$1/build"
    cp tests/backup_app/fm1.toml "$1/fm1.toml"
    : > "$1/build/bktest.fwsc"
    : > "$1/build/bktest-res.bin"
    : > "$1/build/bktest-res2.bin"
}
app "$D/stale"
if "$PY" tools/build.py "$D/stale" --sdk "$D/no-sdk" > "$D/out" 2>&1; then
    echo "FAIL a build with no SDK was expected to refuse"
    exit 1
fi
grep -q "uboot.boot" "$D/out" || { echo "FAIL refused for another reason:"; cat "$D/out"; exit 1; }
for f in bktest.fwsc bktest-res.bin bktest-res2.bin; do
    if [ -e "$D/stale/build/$f" ]; then
        echo "FAIL $f is still there after a refused build (an installer would install it as this build)"
        exit 1
    fi
done
echo "a refused build removed the older package: ok"
# where there was no build/ at all, a refused build leaves no package either (it does write firmware.json there
# before the SDK's files are read: that file describes the build for the hubs, and is not installed)
mkdir -p "$D/fresh"
cp tests/backup_app/fm1.toml "$D/fresh/fm1.toml"
if "$PY" tools/build.py "$D/fresh" --sdk "$D/no-sdk" > "$D/out2" 2>&1; then
    echo "FAIL a build with no SDK was expected to refuse"
    exit 1
fi
for f in bktest.fwsc bktest-res.bin bktest-res2.bin; do
    if [ -e "$D/fresh/build/$f" ]; then
        echo "FAIL $f appeared from a refused build"
        exit 1
    fi
done
echo "a refused build left no package: ok"
echo "the stale package's test: all passed"
