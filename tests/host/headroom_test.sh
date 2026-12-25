#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The integer sinks' headroom (tools/headroom.py; data-centric render spec 1.4, 5): every contribution's peak by kind
# and sink, over dsp_hash's cases (a build of its own: dsp-hash and dsp-quick write theirs under one name) and the
# worst cases through the simulator (LOOM_LOAD=0 LOOM_WORK=1, as tools/mix_dumps.sh runs them: no host timing reaches a
# sample), each with LOOM_PEAKS; then headroom.py over them all -- no peak past a quarter of its sink's limit, and each
# kind's pick by the rule. The worst cases: the hot mix (tests/scenarios/hot_mix.xy: the loudest preset, sixteen notes,
# sends and returns full), sends_fx.xy, and the demo song ramps (made now by tools/demo_scores.py), the largest voice
# into the track bus. With HEADROOM_FULL=1 (make lint-headroom) every demo song runs too: a survey of the content, not
# of the code -- run it when a change touches tools/demos/, tools/presets/ or app/dsp/fixq.h (CODING_STANDARDS.md);
# a song that sets a kind's largest peak becomes a worst case here. A score's verdict (exit 1) is not this test's;
# a script error (exit 2: a score that stops early) or a crash (a signal, or an exit past 2) fails it -- every
# remaining score runs to its end (the fifteen LOOM-era ones that stopped early were retired 2026-12-10). Needs the
# host simulator (make test builds it first).
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
H=build/app/host/reson8_host
[ -x "$H" ] || { echo "headroom: no $H (make host)"; exit 2; }
D=build/host/headroom
rm -rf "$D" && mkdir -p "$D/run" build/gen build/host
. tests/host/res_gen.sh
"$PY" tools/gen_presets.py build/gen/presets.h
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen \
    -o build/host/dsp_hash_peaks tests/host/dsp_hash.c app/dsp/synth.c app/dsp/drumline.c $DSP_MODS \
    app/instruments.c -Iapp
LOOM_PEAKS="$D/dsp_hash.txt" build/host/dsp_hash_peaks > "$D/dsp_hash.log"
J="$(sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 4)"
WORST="ramps"                                   # (the demo songs among the worst cases: see above)
if [ "${HEADROOM_FULL:-0}" = 1 ]; then WORST=""; fi   # (none named: every song)
S=$("$PY" tools/demo_scores.py $WORST) || { echo "headroom: the demo scores were not made"; exit 2; }
export D H
{ printf '%s\n' $S; ls tests/scenarios/hot_mix.xy tests/scenarios/sends_fx.xy; } |
    xargs -P "$J" -n 1 sh -c 'n=${1##*/}; n=${n%.xy}; mkdir -p "$D/run/$n";
        rc=0; LOOM_LOAD=0 LOOM_WORK=1 LOOM_PEAKS="$D/$n.txt" "$H" "$1" "$D/run/$n" > "$D/run/$n/log.txt" 2>&1 || rc=$?;
        case $rc in
        0|1) ;;
        2) echo "headroom: $1 stops early, a script error: $(tail -1 "$D/run/$n/log.txt")"; exit 255 ;;
        *) echo "headroom: $1 crashed (exit $rc) ($D/run/$n/log.txt)"; exit 255 ;;
        esac;
        [ -s "$D/$n.txt" ] || { echo "headroom: $1 wrote no peaks ($D/run/$n/log.txt)"; exit 255; }' sh
rc=0
"$PY" tools/headroom.py "$D"/*.txt || rc=$?
case $rc in
0) ;;
3) echo "headroom: a kind is past its margin (tools/headroom.py exit 3)"; exit 1 ;;
*) echo "headroom: tools/headroom.py itself failed (exit $rc)"; exit 1 ;;
esac
