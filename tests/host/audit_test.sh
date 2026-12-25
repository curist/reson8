#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The host audit (app/dsp/audit.h; docs/superpowers/specs/2026-12-11-voice-path-ownership-design.md 7): what the voice
# path and the sink write, checked at run time by dirty pages against what each call owns by its identity.
# First its own test (tests/host/audit_self_test.c): a clean run, then one stray write per kind of memory planted inside
# a bracket, each of which must fail naming its symbol; a bracket with no write passes, one begun twice fails. Then the
# fixtures under LOOM_AUDIT=1 LOOM_LOAD=0 LOOM_WORK=1, each with the placement written ahead as shuffle_test.sh does (a
# `cores` line; usbtracks.xy, which carries its own, runs as it is), every run passing with no `audit FAIL` line:
#   plain host, `cores 0`: the engine families, each a fixture whose voices sound it -- the hybrid (monosteal.xy, a
#     steal), PM and the pulse (steal_cross.xy), the pulse alone (hot_mix.xy), lofi (tests/host/shuffle_voices.xy, the
#     one fixture whose lofi track sounds; its `cores CORES` line set as shuffle_test.sh sets it), frames (frames.xy),
#     h1 (h1.xy) -- then res_hybrid.xy (a hybrid note held across `res`), insert2.xy, sends_fx.xy, audit_mix.xy (both
#     inserts and both sends, a wet-only mute toggled: bus_out_any), usbtracks.xy (the USB tap), audit_kits.xy (two
#     kits sounding, one's Insert 2 ringing past their notes: synth_kit_ring's and synth_kit_slots' tail);
#   plain host, LOOM_C2_SEED=1, `cores 1`: the engine families and audit_kits.xy (both cores seeded);
#   Bluetooth host, LOOM_C2_SEED=1, `cores 1`: chain_race.xy and audit_kits.xy;
#   build/host/efx_test (efx_test.sh's: two synth_t's), not synth_test (it arms host taps and spike hooks that write its
#     own statics inside the brackets, which the audit rules out: spec 7's exclusions).
# Each armed run prints its counts at its exit (`audit voice N post N ring N slots N wet N tap N scope N`, then each
# identity seam's calls by its site: `vtake N von N cotake N coon N cpost N cring N cslots N`, AUDIT_V and AUDIT_CO at
# synth_take_voice and at synth_render_trk, AUDIT_SINK_CTX in the three sink wrappers; the self-test's clean run counts
# too, and is where the scope's and synth_render_trk's come from); the test sums them and fails unless every count is
# above 0, fails a run whose own counts it names (each audit_kits.xy's ring and slots, efx_test's voice and post) at 0
# or absent, and fails a run in which a bracket's kind and its seams' calls differ (vtake + von and cotake + coon the
# voice brackets, cpost, cring and cslots the post, ring and slots brackets): a seam deleted from its call site leaves
# the self-test's plants green, and this is where it shows. The hosts are run_tests.sh's host-build's (a missing or
# stale Bluetooth host fails, never rebuilt); efx_test is the efx test's (tests/run_parallel.py AFTER). A compiler whose audit.h decides AUDIT_ON 0 (not
# this Mac's: no __APPLE__) has no audit to run: skipped, before anything is built; a probe that errors or answers
# neither 0 nor 1 fails.
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
on=$(printf '#include "audit.h"\nAUDIT_ON\n' | $CC -E -P -DPLAT_HOST -Iapp/dsp -x c -) ||
    { echo "  FAIL $CC could not preprocess app/dsp/audit.h for AUDIT_ON"; exit 1; }
case $(printf '%s\n' "$on" | tail -1) in
1) ;;
0) echo "  skip audit (app/dsp/audit.h decides AUDIT_ON 0 here: the audit is this Mac's host's alone)"; exit 0 ;;
*) echo "  FAIL app/dsp/audit.h's AUDIT_ON is neither 0 nor 1 under $CC: $(printf '%s\n' "$on" | tail -1)"; exit 1 ;;
esac
HP=build/app/host/reson8_host
HB=build/app/host-bt/reson8_host
EFX=build/host/efx_test
for h in "$HP" "$HB" "$EFX"; do
    [ -x "$h" ] || { echo "  FAIL no $h (make host, FM1B_BT_AUDIO_SIM=1 make host, tests/host/efx_test.sh)"; exit 1; }
done
if [ -n "$(find app \( -name '*.c' -o -name '*.h' \) -newer "$HB" -print | head -1)" ]; then
    echo "  FAIL stale Bluetooth host ($HB is older than an app source): FM1B_BT_AUDIO_SIM=1 make host"; exit 1
fi
mkdir -p build/gen build/host
. tests/host/res_gen.sh                        # the region's payload and fm1_res.h
"$PY" tools/gen_presets.py build/gen/presets.h
$CC -O2 -ffp-contract=off -std=gnu99 -Wall -Wextra -Wdouble-promotion -Werror -Wno-unused-function -DPLAT_HOST \
    -Itests/host -Iapp/dsp -Ibase/include -Ibuild/gen -Iapp -o build/host/audit_self_test tests/host/audit_self_test.c \
    app/dsp/drumline.c $DSP_MODS app/instruments.c -lm
D=build/host/audit
rm -rf "$D" && mkdir -p "$D"
bad=0
if LOOM_AUDIT=1 build/host/audit_self_test > "$D/self.log" 2>&1; then
    grep '^  ok' "$D/self.log"
else
    cat "$D/self.log"; bad=1
fi
FAM="tests/scenarios/monosteal.xy tests/scenarios/steal_cross.xy tests/scenarios/hot_mix.xy tests/host/shuffle_voices.xy
     tests/scenarios/frames.xy tests/scenarios/h1.xy"
PLAIN="$FAM tests/scenarios/res_hybrid.xy tests/scenarios/insert2.xy tests/scenarios/sends_fx.xy
       tests/scenarios/audit_mix.xy tests/scenarios/usbtracks.xy tests/scenarios/audit_kits.xy"
pos() {   # SUMMARY KIND: the summary names KIND, its count a positive integer
    case $(printf '%s\n' "$1" | awk -v k="$2" '{ for (i = 2; i < NF; i += 2) if ($i == k) { print $(i + 1); exit } }'
          ) in
    "" | *[!0-9]*) return 1 ;;
    *[1-9]*) return 0 ;;
    *) return 1 ;;
    esac
}
has() {   # NAME LOG KIND...: the run's own summary has each KIND above 0 (the sum hides its zero or absence)
    n=$1 lg=$2
    shift 2
    s=$(grep '^audit voice ' "$lg" | tail -1)
    for k in "$@"; do
        pos "$s" "$k" || { echo "  FAIL $n: no $k counted in its own run"; bad=1; }
    done
}
seams() {   # NAME LOG: each bracket of a kind passed its identity seam, in the run's own summary
    n=$1 lg=$2
    s=$(grep '^audit voice ' "$lg" | tail -1)
    w=$(printf '%s\n' "$s" | awk '{ for (i = 2; i < NF; i += 2) c[$i] = $(i + 1)
        if (c["vtake"] + c["von"] != c["voice"]) printf " voice %d, vtake + von %d;", c["voice"], c["vtake"] + c["von"]
        if (c["cotake"] + c["coon"] != c["voice"])
            printf " voice %d, cotake + coon %d;", c["voice"], c["cotake"] + c["coon"]
        if (c["cpost"] != c["post"]) printf " post %d, cpost %d;", c["post"], c["cpost"]
        if (c["cring"] != c["ring"]) printf " ring %d, cring %d;", c["ring"], c["cring"]
        if (c["cslots"] != c["slots"]) printf " slots %d, cslots %d;", c["slots"], c["cslots"]
        if (!("cslots" in c)) printf " no seams counted;" }')
    [ -z "$w" ] || { echo "  FAIL $n: brackets and their identity seams differ:$w"; bad=1; }
}
for s in "" "audit voice 320" "audit voice 320 post" "audit voice 320 post 0" "audit voice 320 post 00" \
        "audit voice 320 post x" "audit voice 320 ring 1 slots 1"; do
    ! pos "$s" post || { echo "  FAIL pos takes '$s' for a post count"; exit 1; }
done
pos "audit voice 320 post 208 ring 0" post || { echo "  FAIL pos refuses post 208"; exit 1; }
# the self-test's clean run renders through synth_render_on, posts, rings and slots: each of those seams counted there
has audit_self_test "$D/self.log" von coon cpost cring cslots
seams audit_self_test "$D/self.log"
one() {   # NAME HOST SCRIPT CORES [VAR=VALUE]: one armed run, its log in $D/NAME/log.txt
    n=$1 h=$2 sc=$3 c=$4
    shift 4
    o=$D/$n
    mkdir -p "$o"
    if grep -q '^cores CORES$' "$sc"; then sed "s/^cores CORES$/cores $c/" "$sc" > "$o/run.xy"
    elif grep -q '^cores ' "$sc"; then cp "$sc" "$o/run.xy"
    else { echo "cores $c"; cat "$sc"; } > "$o/run.xy"; fi
    if env LOOM_AUDIT=1 LOOM_LOAD=0 LOOM_WORK=1 "$@" "$h" "$o/run.xy" "$o" > "$o/log.txt" 2>&1 &&
            ! grep -q '^audit FAIL' "$o/log.txt" && grep -q '^audit voice ' "$o/log.txt"; then
        echo "  ok   $n: $(grep '^audit voice ' "$o/log.txt")"
        seams "$n" "$o/log.txt"
    else
        echo "  FAIL $n ($o/log.txt)"; grep '^audit FAIL' "$o/log.txt" | head -5 | sed 's/^/       /'
        tail -3 "$o/log.txt" | sed 's/^/       /'; bad=1
    fi
}
for f in $PLAIN; do b=${f##*/}; one "plain-${b%.xy}" "$HP" "$f" 0; done
for f in $FAM tests/scenarios/audit_kits.xy; do b=${f##*/}; one "seed-${b%.xy}" "$HP" "$f" 1 LOOM_C2_SEED=1; done
for f in tests/scenarios/chain_race.xy tests/scenarios/audit_kits.xy; do
    b=${f##*/}; one "bt-${b%.xy}" "$HB" "$f" 1 LOOM_C2_SEED=1
done
for p in plain seed bt; do has "$p-audit_kits" "$D/$p-audit_kits/log.txt" ring slots; done
if LOOM_AUDIT=1 "$EFX" > "$D/efx.log" 2>&1 && ! grep -q '^audit FAIL' "$D/efx.log" && grep -q '^audit voice ' "$D/efx.log"
then
    echo "  ok   efx_test: $(grep '^audit voice ' "$D/efx.log")"
    has efx_test "$D/efx.log" voice post
    seams efx_test "$D/efx.log"
else
    echo "  FAIL efx_test, armed with no audit FAIL and its counts printed ($D/efx.log)"
    grep '^audit FAIL' "$D/efx.log" | head -5 | sed 's/^/       /'; bad=1
fi
# every kind of bracket and every sink branch reached somewhere: the counts summed over the runs
sum=$(cat "$D"/self.log "$D"/efx.log "$D"/*/log.txt | grep '^audit voice ' | awk '
    { for (i = 2; i < NF; i += 2) c[$i] += $(i + 1) }
    END { printf "voice %d post %d ring %d slots %d wet %d tap %d scope %d vtake %d von %d cotake %d coon %d " \
          "cpost %d cring %d cslots %d", c["voice"], c["post"], c["ring"], c["slots"], c["wet"], c["tap"], c["scope"],
          c["vtake"], c["von"], c["cotake"], c["coon"], c["cpost"], c["cring"], c["cslots"] }')
echo "       summed: $sum"
for k in voice post ring slots wet tap scope vtake von cotake coon cpost cring cslots; do
    case " $sum " in *" $k 0 "*) echo "  FAIL no $k counted in any run"; bad=1 ;; esac
done
[ $bad = 0 ] && echo "  ok   the audit: every plant failed as named, every run clean, every count above 0"
exit $bad
