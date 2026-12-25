#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# the score language's `names` listing (app/host.c names_list; songkit reads it to check a score at write time): every
# kind appears, with known members, one "<kind> <name>" a line, in one stable order (two runs alike), no line twice.
# From the repository:  sh tests/host/names_test.sh
set -e
H=build/app/host/reson8_host
D=build/app/tests/names
KINDS='knob|param|kitknob|mst|effect|insert|insert2|voicefx|master|fx|groove|trick|padscale|condscale|condmode|throw|preset|band|mixer|scene|setting|engine|value'
rm -rf "$D" && mkdir -p "$D/o"
printf 'wait 100\nnames\n' > "$D/n.xy"
"$H" "$D/n.xy" "$D/o" > "$D/a.out" 2>&1 || { tail -5 "$D/a.out"; exit 1; }
"$H" "$D/n.xy" "$D/o" > "$D/b.out" 2>&1 || { tail -5 "$D/b.out"; exit 1; }
grep -E "^($KINDS) ." "$D/a.out" > "$D/a.txt"
grep -E "^($KINDS) ." "$D/b.out" > "$D/b.txt"
cmp "$D/a.txt" "$D/b.txt" || { echo "names: two runs differ"; exit 1; }
d=$(sort "$D/a.txt" | uniq -d | head -3)
[ -z "$d" ] || { echo "names: lines twice: $d"; exit 1; }
for kind in $(echo "$KINDS" | tr '|' ' '); do
    grep -q "^$kind " "$D/a.txt" || { echo "names: no $kind line"; exit 1; }
done
for l in 'knob cut' 'knob i2ef' 'knob lowcut' 'param ctype' 'kitknob model' 'kitknob k5' 'mst clip' 'mst cx4' \
         'effect tremolo' 'insert drive' 'insert2 rumble' 'voicefx ring' 'voicefx tape' 'master tape' 'groove swing' 'trick flam' \
         'padscale 16' 'condscale minor' 'condmode diatonic' 'throw stutter' 'mixer solo' 'scene kmute' 'setting loop' \
         'engine 2 hybrid' 'engine 1 kit' 'value ftype ladder' 'value ltype wobble' \
         'value player arp' 'value d.model kick' 'value mst.pumpby kick' 'value fxmode plate' 'value brain diatonic'; do
    grep -qx "$l" "$D/a.txt" || { echo "names: no line /$l/"; exit 1; }
done
# (no 'mixer kmute': a kit's mutes are the scene's; Insert 1's list is the eight characters on any track)
! grep -qx 'mixer kmute' "$D/a.txt" || { echo "names: mixer kmute"; exit 1; }
! grep -q '^kitinsert ' "$D/a.txt" || { echo "names: kitinsert"; exit 1; }
# the order is the tables': the knobs first, the catalog from off
[ "$(sed -n 1p "$D/a.txt")" = "knob engine" ] || { echo "names: not the knobs first"; exit 1; }
[ "$(grep '^effect ' "$D/a.txt" | head -1)" = "effect off" ] || { echo "names: the catalog does not start at off"; exit 1; }
echo "names: $(wc -l < "$D/a.txt") lines ok"
