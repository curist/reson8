#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# the simulator's dump (app/dump.c; tools/loom_dump.py): tests/host/dump_make.xy's project, saved, its store loaded back
# and dumped; the text against tests/fixtures/dump_expected.txt, twice the same, no line twice. From the repository:
#   sh tests/host/dump_test.sh          check
#   sh tests/host/dump_test.sh save     the fixture rewritten from this build (read its diff before committing)
set -e
H=build/app/host/reson8_host
D=build/app/tests/dump
F=tests/fixtures/dump_expected.txt
rm -rf "$D" && mkdir -p "$D/make" "$D/a" "$D/b"
"$H" tests/host/dump_make.xy "$D/make" > "$D/make.out" 2>&1 || { tail -5 "$D/make.out"; exit 1; }
printf 'storeload %s/dump.store\ndump %s/a.txt all\n' "$D" "$D" > "$D/a.xy"
printf 'storeload %s/dump.store\ndump %s/b.txt all\n' "$D" "$D" > "$D/b.xy"
"$H" "$D/a.xy" "$D/a" > "$D/a.out" 2>&1 || { tail -5 "$D/a.out"; exit 1; }
"$H" "$D/b.xy" "$D/b" > "$D/b.out" 2>&1 || { tail -5 "$D/b.out"; exit 1; }
cmp "$D/a.txt" "$D/b.txt" || { echo "dump: two runs differ"; exit 1; }
d=$(grep -v '^$' "$D/a.txt" | sort | uniq -d | head -3)
[ -z "$d" ] || { echo "dump: lines twice: $d"; exit 1; }
for s in 3 4 5 6 7 8; do
    grep -qx "slot $s: empty" "$D/a.txt" || { echo "dump: slot $s not empty"; exit 1; }
done
# the scenario's lines: T2's name shared with its user preset (the guess), an engine changed (no preset: MIDI, its
# knobs named by the CCs they send), the kit, the steps, a lock, the scene, the song, the user presets, the T7 set's
# own name
for re in '^name golden song$' '^T2 engine hybrid$' '^T2 preset "grand" 2 candidates; closest user U1 "grand" \(a guess\) as loaded$' \
          '^T4 preset "grand" 2 candidates; closest factory #1 "grand" \(a guess\) edited$' '^T4 edited res \(.+\) .+ -> .+$' '^T3 engine midi$' '^T3 preset none$' '^T3 e1 \(cc 74\) ' '^T1 kit ".*"$' '^T1 d1\.model \(.+\) .+$' '^conductor ' '^weave ' \
          '^T2 P1 len 16 ' '^T2 P1 S1 notes C3 E3 len 1 vel 100 cond always$' '^T2 P1 S1 trick pulse ' \
          '^T2 P1 S5 notes G3 len 2 vel 80 cond 1:2$' '^T2 P1 S5 lock cut \(cutoff\) .+$' '^T1 P1 S1 hits d1 ' \
          '^T4 P3 empty$' '^scene 2 patterns ' '^scene 2 mute T1$' '^song 1 scene 1 bars 2$' '^song 2 scene 2 bars 4$' \
          '^song loop on$' '^user U1 "grand" engine hybrid$' '^user U2 empty$' \
          '^throws P1 S1 fx stutter/drums stutter/melodic len 1 vel 100 cond always$' '^T2 P2 S3 lock cut ' \
          '^user U1 m1tgt \(target\) cutoff$' '^conductor P2 empty$' '^T7 e1 \(set\) piano$' \
          '^fx1 i2x2 1$' '^fx1 i2x3 2$'; do
    grep -Eq "$re" "$D/a.txt" || { echo "dump: no line /$re/"; exit 1; }
done
# a step's locks in the parameters' order, not their lanes' (the same content, the same lines)
c=$(grep -n '^T2 P3 S1 lock cut ' "$D/a.txt" | cut -d: -f1); r=$(grep -n '^T2 P3 S1 lock res ' "$D/a.txt" | cut -d: -f1)
[ -n "$c" ] && [ -n "$r" ] && [ "$c" -lt "$r" ] || { echo "dump: T2 P3 S1's locks out of order ($c, $r)"; exit 1; }
if [ "${1:-}" = save ]; then
    cp "$D/a.txt" "$F"
    echo "  saved $F ($(wc -l < "$F") lines)"
    exit 0
fi
[ -f "$F" ] || { echo "dump: no $F (sh tests/host/dump_test.sh save)"; exit 1; }
diff -u "$F" "$D/a.txt" > "$D/diff.txt" || { head -40 "$D/diff.txt"; exit 1; }
echo "  ok    dump: $(wc -l < "$F") lines"
