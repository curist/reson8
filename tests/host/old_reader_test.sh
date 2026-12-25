#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The format's direction that matters: a build older than this one must refuse what this build writes, not read it as
# something else. The container's version is 2 now (the effects list moved the FX picks, the delay's TIME and Insert 2),
# so the build before engine 6 (the pinned commit 6e8db7d9, 2026-11-22, whose container is version 1) refuses the store
# whole: both projects come back as the defaults' NEW and no user preset at all, and it says why ("a newer presets
# format"). This build reading its own store is the positive control that keeps a red meaningful -- an old build that
# failed everything (or an archive that did not build) fails this gate too: both projects by name, both presets
# (presetsreload 2; `uset`, a mask a bit per stored preset, 3). The older tree is a `git archive` of the commit: a
# worktree would leave the repository's state behind.
# The second leg (2026-12-06, the page pool: patterns' steps on pages, PATT 71,940 B instead of 71,620): the same direction
# for the project's patterns. The build before the pool (d6d69775, a `git archive` too) loads a store this build wrote
# with a project in slot 2: OLD FORMAT, no slot, and an edit with the autosave's wait leaves the store byte for byte as it
# was -- never opened empty and written over (54's length rule: PATT's length says its layout). The positive control: the
# same script on that build's own store loads slot 2 and the autosave writes.
#   tests/host/old_reader_test.sh      (needs the host simulator, ./build.sh --host, and git)
set -eu
cd "$(dirname "$0")/../.."
H=build/app/host/reson8_host
OLD=6e8db7d9
D=build/host/old-reader
bad=0
ok() { echo "  ok   $*"; }
no() { echo "  FAIL $*"; bad=1; }
rm -rf "$D"
mkdir -p "$D/new" "$D/old"
[ -x "$H" ] || sh build.sh --host
OH=$(sh tests/host/old_host.sh "$OLD" "$D/old-build.log") || {
    tail -5 "$D/old-build.log"; echo "  FAIL the old tree ($OLD) did not build"; exit 1; }
sed "s|@STORE@|$PWD/$D/store.bin|" tests/host/old_reader_make.xy > "$D/new/make.xy"
LOOM_LOAD=0 "$H" "$D/new/make.xy" "$D/new" >"$D/new/make.log" 2>&1 || {
    tail -5 "$D/new/make.log"; echo "  FAIL the store was not written"; exit 1; }
[ -s "$D/store.bin" ] || { echo "  FAIL no store at $D/store.bin"; exit 1; }

for side in new old; do
    uset=3; [ $side = old ] && uset=0
    sed -e "s|@STORE@|$PWD/$D/store.bin|" -e "s|@USET@|$uset|" tests/host/old_reader_read.xy > "$D/$side/read.xy"
    bin=$H; [ $side = old ] && bin=$OH
    if ! LOOM_LOAD=0 "$bin" "$D/$side/read.xy" "$D/$side" >"$D/$side/read.log" 2>&1; then
        tail -5 "$D/$side/read.log"; echo "  FAIL the $side build's read (an expectation above)"; exit 1
    fi
done

# the controls, first: the store is one this build wrote and reads back whole, and the older build sees its hybrid half
grep -qx 'presetsreload: 2' "$D/new/read.log" &&
    grep -qx 'projload: slot 2 "hybrid proj"' "$D/new/read.log" &&
    grep -qx 'projload: slot 1 "frames proj"' "$D/new/read.log" &&
    ok "this build: both user presets and both projects by name (\"frames proj\", \"hybrid proj\")" ||
    { sed 's/^/       /' "$D/new/read.log"; no "this build did not read its own store whole"; }
grep -qx 'presetsreload: refused: a newer presets format' "$D/old/read.log" &&
    ok "$OLD refuses the store whole, and says why (a newer presets format)" ||
    { sed 's/^/       /' "$D/old/read.log"; no "$OLD did not refuse the version 2 store at its head"; }

# the refusal reaches every object: both projects the defaults (NEW), never their own names
grep -q 'projload: slot 1 "NEW"' "$D/old/read.log" && grep -q 'projload: slot 2 "NEW"' "$D/old/read.log" &&
    ! grep -qE 'projload: slot [12] "(frames|hybrid) proj"' "$D/old/read.log" &&
    ok "$OLD refuses both projects: slots 1 and 2 are the defaults' NEW, never their names" ||
    { sed 's/^/       /' "$D/old/read.log"; no "$OLD read a version 2 project"; }

# ---- the second leg: the build before the page pool reads this build's project
OLD2=d6d69775
D2=build/host/old-reader-pool
rm -rf "$D2"
mkdir -p "$D2/new" "$D2/old"
OH2=$(sh tests/host/old_host.sh "$OLD2" "$D2/old-build.log") || {
    tail -5 "$D2/old-build.log"; echo "  FAIL the old tree ($OLD2) did not build"; exit 1; }
for side in new old; do                      # (each side's own store: this build's, then the old build's)
    sed "s|@STORE@|$PWD/$D2/$side/store.bin|" tests/host/old_reader2_make.xy > "$D2/$side/make.xy"
    bin=$H; [ $side = old ] && bin=$OH2
    LOOM_LOAD=0 "$bin" "$D2/$side/make.xy" "$D2/$side" >"$D2/$side/make.log" 2>&1 || {
        tail -5 "$D2/$side/make.log"; echo "  FAIL the $side build's store was not written"; exit 1; }
    [ -s "$D2/$side/store.bin" ] || { echo "  FAIL no store at $D2/$side/store.bin"; exit 1; }
done
# this build's store read by the old build: refused (the read script's expectations run: OLD FORMAT said, no slot)
sed -e "s|@STORE@|$PWD/$D2/new/store.bin|" -e "s|@AFTER@|$PWD/$D2/new/after.bin|" -e "s|@OPEN@|8|" \
    -e "s|@SAID@|said OLD FORMAT|" tests/host/old_reader2_read.xy > "$D2/new/read.xy"
# (the old build's storesave writes its own 59 objects: this build's file has two more, the user presets' objects
# before OBJ_BLE, so the two are compared over the old build's objects, the file's first 59)
same59() {
    "${PYTHON:-python3}" - "$1" "$2" <<'PY'
import struct, sys
def objs(p):
    d, at, out = open(p, "rb").read(), 0, []
    while at < len(d) and len(out) < 59:
        n = struct.unpack_from("<i", d, at)[0]
        out.append(d[at + 4:at + 4 + max(n, 0)] if n >= 0 else None)
        at += 4 + max(n, 0)
    return out
sys.exit(0 if objs(sys.argv[1]) == objs(sys.argv[2]) else 1)
PY
}
if LOOM_LOAD=0 "$OH2" "$D2/new/read.xy" "$D2/new" >"$D2/new/read.log" 2>&1; then
    same59 "$D2/new/store.bin" "$D2/new/after.bin" &&
        ok "$OLD2 refuses a store this build wrote: OLD FORMAT, no slot, and an edit with the autosave's wait leaves every object as it was" ||
        no "$OLD2 wrote over a store this build saved (a project of the pool's PATT length)"
else
    tail -5 "$D2/new/read.log"; no "$OLD2 did not refuse this build's project (an expectation above)"
fi
# the positive control: its own store loads slot 2, and the same edit and wait are written (a read that never writes would
# pass the case above whatever the build did)
sed -e "s|@STORE@|$PWD/$D2/old/store.bin|" -e "s|@AFTER@|$PWD/$D2/old/after.bin|" -e "s|@OPEN@|1|" \
    -e "s|@SAID@|wait 1|" tests/host/old_reader2_read.xy > "$D2/old/read.xy"
if LOOM_LOAD=0 "$OH2" "$D2/old/read.xy" "$D2/old" >"$D2/old/read.log" 2>&1; then
    same59 "$D2/old/store.bin" "$D2/old/after.bin" &&
        no "the control: $OLD2's own autosave wrote nothing (the leg above proves nothing)" ||
        ok "the control: $OLD2 loads its own project (slot 2) and its autosave writes (so the refusal above is the build's)"
else
    tail -5 "$D2/old/read.log"; no "the control: $OLD2 did not load its own store (an expectation above)"
fi
exit $bad
