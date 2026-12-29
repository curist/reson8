#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# LOOM-8's tests: the units' own (the synth, the Braids engines, the drumline, the FX, the sequencer: tests/host/*_test.sh; the DSP's
# fingerprints when a reference was saved: tests/host/dsp_hash.sh save), the update path
# against LOOM-8's package (./build.sh first), the whole app in fm1-base's simulator (tests/scenarios/*.xy: UI,
# patterns, persistence, backup and restore; screenshots and audio in build/app/scenarios/, the layout audit), and
# the browser build. Silent: the audio is written to WAV files, never played. fm1-base's own tests (the platform,
# storage, backup and restore, the installer): base/tests/run_tests.sh.
#   tests/run_tests.sh
#   ONLY=<name>[,...] tests/run_tests.sh     run these tests only (a task's own gate while it works; it builds
#                                            nothing for you: the host is `sh build.sh --host` as ever)
#   LIST=1 tests/run_tests.sh                print the test names in this file's order, running none
# make test runs them side by side (tests/run_parallel.py: the order between tests that share files is there);
# this script run alone is the same suite one test at a time.
set -u
cd "$(dirname "$0")/.."
# the tests' compiler keeps its outputs by what went into them (tools/hcc): a program none of whose sources changed is
# not compiled again. CC set by the caller is used as it is.
CC="${CC:-$PWD/tools/hcc}"
export CC
PY="${PYTHON:-python3}"
export AC79_SDK="${AC79_SDK:-$HOME/fw-AC79_AIoT_SDK}"   # the package's SDK files, as ./build.sh
B=build/app
OUT=$B/tests
FAIL=0
ONLY="${ONLY:-}"
LIST="${LIST:-0}"
# a whole run starts from an empty build/gen, so a test whose script forgets a generator fails here and not only in
# a fresh tree (engine_slot ran for days on a hand-made bands.h); an ONLY= run keeps what earlier runs wrote (make
# test empties it once, before its first test)
[ -n "$ONLY" ] || [ "$LIST" = 1 ] || rm -rf build/gen
mkdir -p "$OUT" $B/scenarios build/gen
# (LIST=1: every name is printed here, and none runs)
want() {
    [ "$LIST" = 1 ] && { echo "$1"; return 1; }
    [ -z "$ONLY" ] && return 0; case ",$ONLY," in *",$1,"*) return 0 ;; esac; return 1
}
run() {
    name="$1"; shift
    want "$name" || return 0
    if "$@" > "$OUT/$name.log" 2>&1; then
        echo "  ok   $name"
    else
        echo "  FAIL $name (see $OUT/$name.log)"
        tail -15 "$OUT/$name.log" | sed 's/^/       /'
        FAIL=1
    fi
}
# the hybrid engine's calibration tool and its committed set (tools/hybrid_cal.py, tools/hybrid/: the record, the
# attacks, the size; numpy, through uv), and the held family's reference model with the Iowa scale cutter
# (tools/hybrid_held.py, tools/iowa_cut.py)
if command -v uv >/dev/null 2>&1; then
    run hybrid-cal uv run --with numpy python tests/host/hybrid_cal_test.py
    run hybrid-held uv run --with numpy python tests/host/hybrid_held_test.py
    run vox-twin uv run --no-project --with numpy python -m unittest tests/host/vox_twin_test.py
else
    echo "  skip hybrid-cal, hybrid-held, vox-twin (no uv: they need numpy)"
fi
# the one-time wipe's image (tools/loom_empty_backup.py), for tests/scenarios/slots_wipe.xy
run empty-backup "$PY" tools/loom_empty_backup.py build/gen/empty.bkp
# a pre-format-v1 backup (R8BK version 1): refused at its head, nothing erased (scenarios/backup_v1.xy)
run backup-v1 "$PY" tools/loom_empty_backup.py build/gen/backup_v1.bkp 1
# the device probe's arithmetic (tools/load_probe.py: a frame-weighted mean, the target's cut, the run's slowest block)
run load-probe "$PY" tests/host/load_probe_test.py
run unit-guard "$PY" tests/host/unit_guard_test.py   # a unit run's settings over the settings frame (tools/unit_guard.py), against a fake FM-1
run c1-stack "$PY" tests/host/c1_stack_test.py   # CPU1's stack: its jobs and far calls through their pointers, an unfollowed call fails
run cache-ram-reach "$PY" tests/host/cache_ram_reach_test.py   # what may live in the cache RAM: a second-core job's pointer to it, a register given its address and an initial value each fail
run loop-census "$PY" tests/host/loop_census_test.py   # the register-pressure census: innermost loops, their sp operands, loops over --max counted
run census-rt sh tests/host/census_rt_test.sh   # the maths census's hooks: calls counted by block and context, an unbalanced stack fails
run maths-census "$PY" tests/host/maths_census_test.py   # the maths census's tables: means over every block, heavy blocks, sites by line, nested calls unranked, points
run drift uv run --no-project --with numpy python tests/host/drift_test.py   # the drift metric (tools/drift.py): a phase drift passes, a gain, a pitch, a band past budget fail
run qmath sh tests/host/qmath_test.sh   # the cheap maths (app/dsp/qmath.h) against libm: every stated bound, each halved must fail
run gen-build "$PY" tests/host/gen_build_test.py   # the build id names the compiler and the IR pass (and XY_PADMAX)
run size-fns "$PY" tests/host/size_fns_test.py   # the IR pass's NOINLINE: a name gone or an interrupt's stops the build; cold code is inlined into cold code only
run gen-wavetables "$PY" tests/host/gen_wavetables_test.py   # the tables' one source: wavetables.h the sizes, wavetables_data.h the array, region_bytes() the region's copy
run gen-instruments "$PY" tests/host/gen_instruments_test.py   # the region payload's --split: the cut on a set boundary, the wavetables in B, and B's 0xF06/0xF07 tail rule
run pulse-saved "$PY" tests/host/pulse_saved_check_test.py   # the pulse pad's saved-data check reads a dump
run gen-presets "$PY" tests/host/gen_presets_test.py   # a recipe's roles: the second one in the byte's high half, the main one again or an unknown one refused; what is packed reads back
run presets sh tests/host/presets_test.sh   # the packed factory presets (app/presets.c) against the table, without the region, and packs that are damaged
run gen-bands "$PY" tests/host/gen_bands_test.py   # a new project's bands (tools/bands.py): resolved by name, a typo refused
run songkit "$PY" tests/host/songkit_test.py   # a song in Python to its score (tools/demos/songkit.py)
# songkit --check's ear: levels under the mix, a sound dying under its held notes, the gaps (tools/demos/analyze.py)
run analyze-levels uv run --no-project --with numpy --with scipy python tests/host/analyze_levels_test.py
# (each demo score is what its script writes: tools/lint_demos_xy.py, make lint's -- not run here as well)
run demos-xy-discovery "$PY" tests/host/lint_demos_xy_test.py
run score-diff "$PY" tests/host/score_diff_test.py   # two scores compared as music (tools/demos/score_diff.py)
run song-to-unit "$PY" tests/host/song_to_unit_test.py   # songs into chosen slots, nothing else changed (tools/song_to_unit.py, offline)
run euclid-trial "$PY" tests/host/euclid_trial_test.py   # the Euclid trial's scores: harbor-euc and harbor-hits through song_to_unit and the host
run instruments sh tests/host/instr_test.sh                 # the region's directory (app/instruments.c): its checks, gen_instruments.py's payload
# the units' own tests, written beside them (their WAVs in build/host/)
run mute-echo sh tests/host/mute_echo_test.sh   # the ring that tells a mute's own CC coming back (app/mute_echo.h)
for t in synth bus mixmute store8 store_move drumline fx efx engine_slot slew seq record factory hybrid undo chords; do
    run "$t" sh "tests/host/${t}_test.sh"
done
# the six residual rows against upstream's kernels, frozen (tests/host/efx_ins_ref: 6bcf91c), through the slot runner;
# a row this build lacks prints absent. With its controls: the reference against itself, and skewed (landing 4)
run efx-ins-match sh tests/host/efx_ins_match.sh
run menv-walk sh tests/host/menv_walk_test.sh   # the mod envelopes' targets, each proved to move the voice (landing 6b, spec §7)
run kit-floor sh tests/host/kit_floor_test.sh   # a kit's character moved from the drumline's stage to its slot: the start fade and rounding (landing 8)
# the sequencer's clock rules (tools/lint_seq_clock.py, make lint): countdowns from positions, the deadlines declared
# once -- a fixture for each rule, then the tree's own app/seq
run lint-seq-clock "$PY" tests/lint_seq_clock_test.py
# the split's clear order (tools/lint_split_ready.py, make lint): render_sub clears the first core's pair after the
# drums, before its voices -- the drums use it as scratch until then
run lint-split-ready "$PY" tests/lint_split_ready_test.py
run lint-eng-core "$PY" tests/lint_eng_core_test.py   # an engine stage hands its core through ENG_CORE, checked on the host (step 7 Task 10: a guard beside the call checked its own literal)
run lint-band-reads "$PY" tests/lint_band_reads_test.py   # a banded page draws the render's state from a once-a-frame copy
run lint-band-names "$PY" tests/lint_band_names_test.py   # every factory name fits Band whole, beside its engine's and in its track's row
run lint-contrast "$PY" tests/lint_contrast_test.py   # every theme keeps what is written on its colors readable
run lane-loops "$PY" tests/host/lane_loops_test.py   # every loop over the lanes reviewed for MOD lanes (trk LANE_MOD + target; LOOM 0c03d2b's, landing 6)
run lane-steps "$PY" tests/host/lane_steps_test.py   # a lane's value is indexed through LV(step), never the step (2026-12-06: a lane holds one page; make lint runs it too)
run lint-master-ranges "$PY" tests/lint_master_ranges_test.py   # an MS_* index tested from below is bounded above (landing 5b: master_set, drain)
run lint-lock-ranges "$PY" tests/lint_lock_ranges_test.py   # a lane written is ranged through lock_range, never a tp_info_t's lo / hi (2026-12-04: FX 1's lock cut at load)
run lint-pattern-copy "$PY" tests/lint_pattern_copy_test.py   # a track pattern is copied with pat_copy, never assigned (2026-12-06: two patterns would name one page)
run lint-pattern-none "$PY" tests/lint_pattern_none_test.py   # a UI edit writes a pattern only through pat_edit (2026-12-17, R11: a stopped track's cur_pat() is pattern 1)
run lint-host-numbers "$PY" tests/lint_host_numbers_test.py   # the host reads a script's numbers through hnum, never atoi (S3: `param d3.ftype lp` stored 0)
run host-numbers sh tests/host/host_numbers_test.sh   # a word where a number goes ends the host run, nothing stored as 0
# the base and the region's sets (tools/lint_hybrid_region.py, make lint): a host program that builds the synth calls
# res_base() or says why not, and binds the sets or says why not
run lint-hybrid-region "$PY" tests/lint_hybrid_region_test.py
# the instruments' region: fm1-base's validator (device/res.c) on a simulated NOR - good, torn, foreign, absent
run res sh tests/host/res_test.sh
run container sh tests/host/container_test.sh   # the format's frame and validator (app/container.c)
run splash sh tests/host/splash_test.sh         # the pluck splash's model against the lab and the owner's rules (app/splash.c)
# the engine set: the numbers are pinned, the set drives eg_valid, the picker walks the numbers, a hole falls back
# to the hybrid
run lineup sh tests/host/lineup_test.sh
# the frames engine's frozen reference (our LOOM fork at 83f206e): 24 kernel cases and 5 lifetime sequences, byte for
# byte against tests/host/frames_ref/golden (its --emit is the only writer; frames_match.sh, beside dsp-hash, is the
# port's own gate against the same goldens)
run frames-ref sh tests/host/frames_ref.sh
# the tables the engine plays, as this tree builds them: the fork's nine, sample for sample (tools/gen_wavetables.py)
run frames-tables sh tests/host/frames_tables_test.sh
# the port's own gate against that fork: the same 24 rows through app/dsp/frames.h, byte for byte, and the roster
run frames-match sh tests/host/frames_match.sh
run frames-drift sh tests/host/frames_drift.sh     # the cheap-maths patches against the reference without them: drift.py inside the budgets
# the h1 engine's frozen reference (h1 c7734d9's TIDE and KNOT, unchanged): 144 cases byte for byte against
# tests/host/h1_ref/golden (its --emit is the only writer), then the port's kernels against the same goldens
run h1-ref sh tests/host/h1_ref.sh
run h1-match sh tests/host/h1_match.sh
run h1-drift sh tests/host/h1_drift.sh             # the cheap-maths patches against the reference without them: drift.py inside the budgets
run efx-ins-drift sh tests/host/efx_ins_drift.sh   # the cheap-maths patch against upstream's frozen rows without it (drift.py; the hits' octave readings: the report's own)
# URCHIN's bounded sine fold against h1's own: for every binary32 argument in [-0.5, 1.5) -- exhaustively in the band
# around the 0.5 threshold -- qsin_fold is qsin_x(p - floor(p + 0.5)) bit for bit, and the floor is 0 or 1 there
run urchin-fold sh tests/host/urchin_fold_test.sh
# URCHIN's 32-frame contract: every h1 kernel render call site in the tree passes H1_CTRL (the adapter, the gate, the
# voice-path driver), so the kernel's loops may take the constant and its steps the exact 1.0f / 32.0f
run h1-render-n "$PY" tests/host/h1_render_n_test.py
# the format's direction that matters: the build before engine 6 (a pinned archive, 6e8db7d9) refuses this build's
# project with a frames track and hides its user preset; the same store's hybrid project and preset are its controls
if git cat-file -e '6e8db7d9^{commit}' 2>/dev/null && git cat-file -e 'd6d69775^{commit}' 2>/dev/null; then
    run old-reader sh tests/host/old_reader_test.sh
else
    echo "  skip old-reader (it builds two older commits, which are not in this repository's history)"
fi
# the sound gate's own refusals (tools/preset_gate.py): a renderer that writes clean renders and then fails stops it,
# and an existing --dir is refused with its contents untouched (both were regressions once)
# (its renders use the host make test built, RENDER_HOST_BUILT: a build of it here would rewrite build/app/gen while
# the tests that run the host read it)
run preset-gate env RENDER_HOST_BUILT=1 sh tests/host/preset_gate_test.sh
run dsp-hash sh tests/host/dsp_hash.sh              # (its reference is tracked: absent = FAIL)
# the quick loops against the full one, bit for bit (SYNTH_QUICK_CHECK; dead unnoticed for a while)
run dsp-quick env CC="$CC -DSYNTH_QUICK_CHECK" sh tests/host/dsp_hash.sh
# a held voice's short chunk against the whole one over random playing, every engine (the same check, its own build)
run chunk sh tests/host/chunk_test.sh
# the tail pool (app/dsp/tail.h): each decaying preset's tail in a slot against the same tail in its voice, what stays in
# its voice, the slots' own life, the load's rule; and the same under the sanitizers
run tail sh tests/host/tail_test.sh
# felt's long renders, bit for bit (the gate for changes meant to keep its output)
run felt-hash sh tests/host/hybrid_render.sh check  # (the engine alone: tracked reference)
run synth-pcm sh tests/host/synth_pcm.sh check      # (the engine through synth.c's slots, caches and mix)
run spike sh tests/host/spike_test.sh               # the engine spikes' rungs: pitch, DC, bounds, aliasing (numpy)
run pad-alias uv run --no-project --with numpy python tests/host/pad_alias.py   # the pulse pad's saw: naive vs band-limited
run engines-match sh tests/host/engines_match.sh   # PM and the pulse: the twenty presets against their frozen patches
run vox sh tests/host/vox_test.sh                  # VOX's cost-spike kernel: bounded, split calls bit-identical, AIR 0 no breath
# the landing's fidelity (tools/lofi_ref.py): lofi's five presets render the sounds captured before it - four identical,
# `step lead` exempt because STEP is the mode the ladder's page stood in for
run lofi-ref uv run --no-project --with numpy python tools/lofi_ref.py --check
# the packager lays the app area out at its slot, not APP_SLOT (synthetic apps, no build: tests/host/flash_image_slot_test.py)
run flash-image-slot uv run --no-project python tests/host/flash_image_slot_test.py
# the update path, against LOOM-8's package (fm1-base's tests; ./build.sh first)
if [ -f $B/reson8.fwsc ]; then
    run ota-entry sh -c "$CC -w -o $OUT/ota_test base/tests/ota_test.c && $OUT/ota_test $B/reson8.fwsc"
    # (the loader built for the old 0x97000 slot, installing its own package over itself: the generic path)
    run update-loader sh -c "head -c 200000 $B/reson8.bin > $OUT/old_app.bin && \
        $PY base/tools/fm1pkg_make.py $OUT/old_app.bin $B/loader/ota.bin $OUT/old.fwsc --app-end 0x97000 >/dev/null && \
        cp $OUT/old.fwsc $OUT/old2.fwsc && \
        $CC -w -DFL_APP_END=0x97000u -DLDR_SLOT_SWITCH=1 -o $OUT/ldr_test base/tests/ldr_test.c && \
        $OUT/ldr_test $OUT/old.fwsc $OUT/old2.fwsc"
    # the N = 8 map (spec §2, §5): the old package at 0x97000 installed over by the new one at app_end: the
    # pool clear [app_end, 0xC9000), both packaged runs at 0xC9000/0xEA000, a same-slot reinstall with a nonempty pool,
    # an invalid head that clears nothing, and the run B tail rule's first and later sectors
    run update-loader-n8 sh -c "head -c 200000 $B/reson8.bin > $OUT/old_app_n8.bin && \
        $PY base/tools/fm1pkg_make.py $OUT/old_app_n8.bin $B/loader/ota.bin $OUT/old_n8.fwsc --app-end 0x97000 >/dev/null && \
        $CC -w \$(cat $B/loader/defines.txt) -DTEST_POOL_N=38u -o $OUT/ldr_test_n8 base/tests/ldr_test.c && \
        $OUT/ldr_test_n8 $OUT/old_n8.fwsc $B/reson8.fwsc"
    # and from the map before this one, whose area ended at 0x9F000 (spec 2026-12-26-flash-map-n12)
    run update-loader-n12 sh -c "head -c 200000 $B/reson8.bin > $OUT/old_app_n12.bin && \
        $PY base/tools/fm1pkg_make.py $OUT/old_app_n12.bin $B/loader/ota.bin $OUT/old_n12.fwsc --app-end 0x9F000 >/dev/null && \
        $CC -w \$(cat $B/loader/defines.txt) -DTEST_POOL_N=38u -o $OUT/ldr_test_n12 base/tests/ldr_test.c && \
        $OUT/ldr_test_n12 $OUT/old_n12.fwsc $B/reson8.fwsc"
    # an install cut off at any flash operation, resumed with the same package (base/tests/ldr_cut_test.c): the package
    # over one of the slot before this one, the largest of the list below the build's own end. A 29th of the operations
    # between the ends of each area (coprime with a sector's 17, so every page's turn comes); without the last argument
    # it takes every one, some five minutes
    run update-loader-cut sh -c "end=\$(sed -n 's/^-DFL_APP_END=\(0x[0-9a-fA-F]*\)u*\$/\1/p' $B/loader/defines.txt); old=; \
        for e in 0x93000 0x97000 0x9F000; do [ \$((e)) -ge \$((end)) ] || old=\$e; done; \
        tail -c 500000 $B/reson8.bin > $OUT/old_app_cut.bin && \
        $PY base/tools/fm1pkg_make.py $OUT/old_app_cut.bin $B/loader/ota.bin $OUT/old_cut.fwsc --app-end \$old >/dev/null && \
        $CC -O2 -w \$(cat $B/loader/defines.txt) -o $OUT/ldr_cut_test base/tests/ldr_cut_test.c && \
        $OUT/ldr_cut_test $OUT/old_cut.fwsc $B/reson8.fwsc 29"
    # the package as installed: the region's bytes, its address and the reset plan (tests/host/flash_map_test.py)
    run flash-map uv run --no-project python tests/host/flash_map_test.py
    # the bootloader's update-request scan: no byte of the app or the region reads as one (tools/check_boot_records.py)
    run boot-records uv run --no-project python tests/host/boot_records_test.py
else
    echo "  skip update path (no $B/reson8.fwsc: ./build.sh)"
fi
# (the Bluetooth host beside it, build/app/host-bt/reson8_host: c2_seed_test.sh, shuffle_test.sh run it, never build it)
# (first: a host build regenerates build/gen, and the plain host must be the later one)
run host-build sh -c 'FM1B_BT_AUDIO_SIM=1 sh build.sh --host && sh build.sh --host'
run identity sh tests/host/identity_test.sh   # (local) storage identity: no LOOM object is read
run damaged-project "$PY" tests/host/damaged_project_test.py   # a stored project that will not load is said and never written over; a restore without the open slot opens another
run sections "$PY" tests/host/sections_test.py   # (format v1) an unknown inline section survives a save
run capacity sh tests/host/capacity_test.sh   # (format v1) MEMORY FULL at the settings section's ceiling
run sel-render "$PY" tests/host/sel_render_test.py
run names sh tests/host/names_test.sh         # the score language's names listing (app/host.c names_list; songkit's validation)
run chordhead-speak sh tests/host/chordhead_speak.sh   # COND's reader names the chord its headline does, on its own pages alone
run dump sh tests/host/dump_test.sh       # (local fork) the store as text (app/dump.c): tests/fixtures/dump_expected.txt
run store-migrate "$PY" tests/host/store_migrate_test.py   # (format v1) a store saved at 5024c10f loads (tests/fixtures/store_v1.bin)
run project-backup "$PY" tests/host/project_backup_test.py   # one project of a backup by itself (tools/project_backup.py): older versions convert as in a whole one, the rest untouched
run audition "$PY" tests/host/audition_test.py   # the audition's project side (project_take_*)
run knob-names sh tests/host/knob_names_test.sh   # the host's value names: a miss refused, an inert knob's plain list alone
run loom-dump "$PY" tests/host/loom_dump_test.py   # (local fork) tools/loom_dump.py: a backup through it, the refusals
# make flash's contract (tools/device.py): the instruments' region on the FM-1, or a failed flash naming the repair
run install-contract uv run --no-project python tests/host/install_contract_test.py
run pan "$PY" tests/host/pan_test.py $B/host/reson8_host $OUT/pan    # (both ends of a track's pan: LOOM #170)
run lookahead sh tests/host/lookahead_test.sh    # (needs the simulator just built)
run host-operand sh tests/host/host_operand_test.sh   # expect shed's operand forms: the wrong ones must FAIL the run
run split-drums sh tests/host/split_drums_test.sh   # (local fork) the drums shared between the cores: the same sound
# the seeded second core (app/host.c LOOM_C2_REFUSE, LOOM_C2_SEED): each mode deterministic for its seed (the same mix
# dump twice), and the seeds move the placement (LOOM_C2_DIMS) -- the shuffle test's machinery (data-centric render)
run c2-seed sh tests/host/c2_seed_test.sh
# the shuffle test (data-centric render, step 1): every fixture under randomised placement (REFUSE, SEED; DEFER=2's
# counters) in both hosts, its float mix dump against the run no placement reached, byte for byte; today's differences
# in tests/host/shuffle_expect.txt, each tagged with the task that clears it (SHUFFLE_FULL=1: 16 seeds, the demo scores)
run shuffle sh tests/host/shuffle_test.sh
# the lagged sends' job in resumable pieces (Part 2, Task 7): short_stretch, send_moves and chain_race in both hosts under
# the default placement, LOOM_C2_SEED=1, LOOM_C2_REFUSE=1 and cores 0 -- the sliced job, the whole job up front
# (LOOM_FX_UPFRONT=1) and a damaged plan word (LOOM_BAD_PLAN=1) give one float mix dump byte for byte, every item once
run fx-slice sh tests/host/fx_slice_test.sh
# its voice level (data-centric render, step 5): each track of shuffle_voices.xy alone, shared between the cores at a
# seeded meeting point and backwards (LOOM_VREV), the one core's mix dump byte for byte; a failing second core holding
# a shared track's part renders every item once
run vq-voices sh tests/host/vq_voices_test.sh
# the host audit (app/dsp/audit.h, voice-path ownership spec 7): the voice path's and the sink's writes checked by dirty
# pages against what each call owns -- its own test's planted writes, then fixtures in both hosts, one core and seeded
run audit sh tests/host/audit_test.sh
# the integer sinks' conversion (app/dsp/fixq.h fq_cvt, data-centric render 1.4): ties to even, the limit's ends, NaN
# and +-inf, the flag once a loop and on its core only
run fixq-cvt sh tests/host/fixq_cvt_test.sh
run scope-view sh tests/host/scope_view_test.sh
# a NaN voice and a runaway voice each silence their block and heal (engine.c heal, spec 1.4), and the heal's host cost
# with every track slot a reverb or a delay (Review Focus 7: a guide; the device's is eng_heal_cyc, when a heal happens)
run heal sh tests/host/heal_test.sh
run save-cuts sh tests/host/save_cuts_test.sh   # a project's saves cut or failed, one after another (project.c over storage.c): always a whole save
# no direct float write into an integer sink before its settle (tools/lint_fq.py, make lint): fixtures, then the tree
run lint-fq "$PY" tests/lint_fq_test.py
# the voice path and the sink own by parameter (tools/lint_voice_path.py, make lint, own 6): each rule's fixtures, the
# fault shapes and what catches each, the tree, and one copy of it carrying four mutations
run lint-voice-path "$PY" tests/lint_voice_path_test.py
# the shared C reader of the lints that walk calls (tools/csrc.py): the device's conditional-compilation view, three-valued
run csrc "$PY" tests/csrc_test.py
# the integer sinks' headroom (tools/headroom.py, spec 1.4): the contributions' peaks by kind over dsp_hash's cases
# and the worst cases (hot_mix, sends_fx, ramps), none past a quarter of its sink's limit; each kind's pick by the rule
# (the track bus: Q9.23). Every demo song: make lint-headroom
run headroom sh tests/host/headroom_test.sh
if command -v emcc >/dev/null 2>&1 && command -v node >/dev/null 2>&1; then   # the browser build, when it can be built
    run emu sh -c "sh build.sh --web >/dev/null && node tests/host/emu_test.mjs $B/emu/app.wasm"
else
    echo "  skip emu (no emcc or node)"
fi
# our pages load no outside host and the fonts are bundled (fm1-base 61ab59e): sources only -- the build writes its
# page from these and copies base/web/fonts, which fm1-base's own test already scans
run outside-hosts "$PY" tests/host/outside_hosts_test.py
# every scenario through tests/host/scenario_run.sh: a saved change marked with no undo stage fails it (the undo
# guard, app/ui/say.c mark_dirty_at), not only in the scenarios that expect dirtywarn; the runner's own check first
# (named scenario-runner: scenario-guard is tests/scenarios/guard.xy's)
run scenario-runner sh tests/host/scenario_guard_test.sh
for s in tests/scenarios/*.xy; do
    n=${s##*/}; n=${n%.xy}      # (no basename: make test runs this script once a test, and that was 201 forks each)
    if [ "$n" = bluetooth ] && grep -q '^ble = false' app/fm1.toml; then   # (rated-320: no Bluetooth)
        echo "  skip scenario-bluetooth (ble = false)"
        continue
    fi
    want "scenario-$n" || continue
    rm -rf "$B/scenarios/$n" && mkdir -p "$B/scenarios/$n"
    run "scenario-$n" sh tests/host/scenario_run.sh $B/host/reson8_host "$s" "$B/scenarios/$n"
done
# the USB audio input's ten channels as usbtracks.xy recorded them: the tracks in their own, at their level, before their pan
run usb-channels "$PY" tests/usbtracks_check.py "$B/scenarios/usbtracks"
# a USB capture against the host's render (tools/capture_compare.py): usbtracks' usbwav copied at an offset, one sample
# changed, a slip, a gain, other containers; its refusals (numpy, through uv)
if command -v uv >/dev/null 2>&1; then
    run capture-compare uv run --with numpy python tests/host/capture_compare_test.py "$B/scenarios/usbtracks"
else
    echo "  skip capture-compare (no uv: it needs numpy)"
fi
# the wavetable engine's picture, in frames.xy's dumps: the voice's while MOD VIEW reads the track, the panel's
# otherwise, compared in the picture's box alone (tests/host/frames_pic_test.py)
run frames-pic "$PY" tests/host/frames_pic_test.py "$B/scenarios/frames" "$B/scenarios/frames_reset"
# a silent fourth kit's Engine page: its pads flat and faint, no red line in the header (tests/host/kit_silent_pic_test.py)
run kit-silent-pic "$PY" tests/host/kit_silent_pic_test.py "$B/scenarios/kits4"
run arrange-bars-pic "$PY" tests/host/arrange_bars_test.py "$B/scenarios/arrange_bars"
# the Song tag band while REC is held: a named project draws the same record-settings tag as an unnamed one
run songname-render "$PY" tests/host/songname_render_test.py
# a header message, the undo hint and a touched knob end on time, across the clock's wrap too, and do not come back weeks
# later (the simulator's clock moved: "uptime MS")
run uptime "$PY" tests/host/uptime_test.py
# the slot page's pictures, a row's own against the slot off and every other row's, and moving with the knob it reads
# (tests/host/slot_pic_test.py: the rows' scenarios' dumps, in the picture's box alone)
run slot-pic "$PY" tests/host/slot_pic_test.py "$B/scenarios"
# a kit's inserts follow a MOD lane, a step's lock and the shared LFO (the record that LOOM fdb18f4's defect is not
# ours: its slots are told from epar, where locks, lanes and the LFO land)
run kit-slots "$PY" tests/kitslots.py $B/host/reson8_host "$B/scenarios/kitslots"
# MOD's targets walked (spec §7, S10): every kind's every parameter -- the exclusions refused, each target taken on a
# page ADD LANE offers, its lane arriving where the engine keeps it and heard (tests/host/mod_targets_test.py)
run mod-targets "$PY" tests/host/mod_targets_test.py $B/host/reson8_host "$B/scenarios/mod_targets"
# h1.xy's voice path: the filter, the Character and the LFO each reach an h1 track's sound (each stage differs, none silent)
run h1-voicepath "$PY" tests/h1_voicepath_check.py "$B/scenarios/h1"
# the acceptance case's own text in tools/measure_load.sh, on a stubbed clock and screen: it runs, it holds its 60 s
# window (no FM-1: the first device run must not be the first time the case executes)
run measure-load-sixteen "$PY" tests/measure_load_sixteen_test.py
# (the shared voice path) the engine cases, sixteen and chordstart load their sounds by name; chordstart measures
run measure-load-cases "$PY" tests/measure_load_cases_test.py
# (the shared voice path) the probe build's split, on the host and as perf_read reads it
run vprof sh tests/host/vprof_test.sh
run perf-read-vprof "$PY" tests/perf_read_vprof_test.py
# (the profiler reply) a firmware of another stage count is refused, not read shifted
run perf-read-part0 "$PY" tests/perf_read_part0_test.py
run lint-prof-reply "$PY" tests/lint_prof_reply_test.py   # PROF part 0 read through split_part0 alone (2026-12-17: a 24-stage reader misread a 37-stage probe)
run lint-flash-windows "$PY" tests/lint_flash_windows_test.py   # live flash windows stay sliced at 200 us (2026-12-22: a save over BT flickered the lights again)
run lint-deadline "$PY" tests/lint_deadline_test.py   # a millisecond deadline is never compared as a number (2026-12-26: an old message shown again after the wrap)
run lint-ms-stamp "$PY" tests/lint_ms_stamp_test.py   # a millisecond clock is never ORed with 1 (2026-12-26: a stamp 1 ms ahead, a 1 s wait skipped)
# the device readers' --port (perf_read.Port, hw_bench.py's and perf_read.py's): make info's name taken, or refused
run perf-read-port "$PY" tests/perf_read_port_test.py
# every page, engine and type, through the layout audit (tools/layout_sweep.py)
run layout-sweep sh -c '"$1" tools/layout_sweep.py build/gen/layout_sweep.xy && rm -rf "$2/scenarios/layout_sweep" &&
    mkdir -p "$2/scenarios/layout_sweep" && "$2/host/reson8_host" build/gen/layout_sweep.xy "$2/scenarios/layout_sweep"' \
    sh "$PY" "$B"
# the same with no resource region: every title, value and readout still drawn, in the small face (gfx_loom.c loom_bigface)
run layout-sweep-nores sh -c '"$1" tools/layout_sweep.py --no-region build/gen/layout_sweep_nores.xy &&
    rm -rf "$2/scenarios/layout_sweep_nores" && mkdir -p "$2/scenarios/layout_sweep_nores" &&
    "$2/host/reson8_host" build/gen/layout_sweep_nores.xy "$2/scenarios/layout_sweep_nores"' \
    sh "$PY" "$B"
# (rated-320: no large type, so no large-type sweeps)
[ "$LIST" = 1 ] && exit 0
[ $FAIL -eq 0 ] && echo "all tests passed" || echo "TESTS FAILED"
exit $FAIL
