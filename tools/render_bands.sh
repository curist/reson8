#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# A new project's bands (tools/bands.py), for the owner's ear and the host's load model: each band plays the same
# four bars (C - Am - F - G at 120 BPM, a note on every track), recorded to OUT/<band>.wav, then the modelled load
# over 4 s of it (model_avg, model_peak: the host's model, never a hardware figure).
#   sh tools/render_bands.sh [OUT]                         every band, by number (bandnew K); OUT build/app/bands
#   sh tools/render_bands.sh OUT HOST "projnew" NAME       one start of another build's simulator (the "before" row)
set -eu
cd "$(dirname "$0")/.."
OUT="${1:-build/app/bands}"
H="${3:+$2}"
H="${H:-build/app/host/reson8_host}"
mkdir -p "$OUT"
phrase() {                                     # the four bars, every track: the same for every band
    cat <<'EOF'
bpm 120
pat 1 1 64
pat 2 1 64
pat 3 1 64
pat 4 1 64
pat 5 1 64
pat 6 1 64
pat 7 1 64
pat 8 1 64
hits 1 1 1 x...x...x...x...x...x...x...x...x...x...x...x...x...x...x...x...
hits 1 1 2 ....x.......x.......x.......x.......x.......x.......x.......x...
hits 1 1 3 o.o.o.o.o.o.o.o.o.o.o.o.o.o.o.o.o.o.o.o.o.o.o.o.o.o.o.o.o.o.o.o.
notes 2 1 1 8 90 C4 E4 G4
notes 2 1 9 8 80 C4 E4 G4
notes 2 1 17 8 90 A3 C4 E4
notes 2 1 25 8 80 A3 C4 E4
notes 2 1 33 8 90 F3 A3 C4
notes 2 1 41 8 80 F3 A3 C4
notes 2 1 49 8 90 G3 B3 D4
notes 2 1 57 8 80 G3 B3 D4
EOF
    for b in 1 3 5 7 9 11 13 15; do echo "notes 3 1 $b 1.5 100 C4"; done
    for b in 17 19 21 23 25 27 29 31; do echo "notes 3 1 $b 1.5 100 A3"; done
    for b in 33 35 37 39 41 43 45 47; do echo "notes 3 1 $b 1.5 100 F3"; done
    for b in 49 51 53 55 57 59 61 63; do echo "notes 3 1 $b 1.5 100 G3"; done
    cat <<'EOF'
notes 4 1 1 16 70 C4 E4 G4
notes 4 1 17 16 70 A3 C4 E4
notes 4 1 33 16 70 F3 A3 C4
notes 4 1 49 16 70 G3 B3 D4
notes 5 1 1 4 90 E5
notes 5 1 5 4 90 G5
notes 5 1 9 8 90 C5
notes 5 1 17 4 90 E5
notes 5 1 21 4 90 C5
notes 5 1 25 8 90 A4
notes 5 1 33 4 90 F5
notes 5 1 37 4 90 A5
notes 5 1 41 8 90 C5
notes 5 1 49 4 90 D5
notes 5 1 53 4 90 B4
notes 5 1 57 8 90 G4
EOF
    s=1
    for n in C5 E5 G5 E5 C5 E5 G5 E5 A4 C5 E5 C5 A4 C5 E5 C5 F4 A4 C5 A4 F4 A4 C5 A4 G4 B4 D5 B4 G4 B4 D5 B4; do
        echo "notes 6 1 $s 1 75 $n"; s=$((s + 2))
    done
    for s in 7 23 39 55; do echo "notes 7 1 $s 2 80 C6"; done
    for s in 3 11 19 27 35 43 51 59; do echo "notes 8 1 $s 1 70 C5 G5"; done
}
render() {                                     # render START NAME
    xy="$OUT/$2.xy"
    { echo "wait 300"; echo "$1"; echo "wait 40"; phrase
      echo "wav band.wav"; echo "tap PLAY"; echo "wait 8000"; echo "wavstop"
      echo "meter 4000"; echo "tap PLAY"; } > "$xy"
    mkdir -p "$OUT/$2"
    "$H" "$xy" "$OUT/$2" > "$OUT/$2.log" 2>&1 || { tail -5 "$OUT/$2.log"; exit 1; }
    mv "$OUT/$2/band.wav" "$OUT/$2.wav"                     # (the simulator writes under its output folder)
    printf '%-10s %s\n' "$2" "$(grep -i 'meter\|model' "$OUT/$2.log" | tail -1)"
}
if [ $# -ge 4 ]; then
    render "$3" "$4"
    exit 0
fi
"${PYTHON:-python3}" tools/gen_bands.py --json > "$OUT/bands.json"
k=0
for name in $("${PYTHON:-python3}" -c "import json,sys; print(' '.join(b['name'] for b in json.load(open(sys.argv[1]))))" "$OUT/bands.json"); do
    render "bandnew $k" "$name"
    k=$((k + 1))
done
