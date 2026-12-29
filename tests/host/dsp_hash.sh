#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Fingerprints of the DSP's output (tests/host/dsp_hash.c), for changes that must not move a sample:
#   tests/host/dsp_hash.sh save     before the change: build/host/dsp_hash.ref
#   tests/host/dsp_hash.sh          after it: compare with the reference (exit 1 on a difference)
set -eu
cd "$(dirname "$0")/../.."
. tests/host/dsp_srcs.sh
CC="${CC:-cc}"
PY="${PYTHON:-python3}"
mkdir -p build/gen build/host
# the split payload the firmware ships (from Task 4 on, spec 2026-12-09-flash-map-n8): run A and run B in build/gen2, the
# two-run fm1_res.h there, and res_fixture.h pointed at both files
RES_GEN_MODE=split
. tests/host/res_gen.sh
"$PY" tools/gen_presets.py build/gen/presets.h
$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Itests/host -Iapp/dsp -Ibase/include \
    -Ibuild/gen2 -Ibuild/gen -DRES_FIXTURE_FILE='"build/gen2/instr_res.bin"' \
    -DRES2_FIXTURE_FILE='"build/gen2/instr_res2.bin"' \
    -o build/host/dsp_hash tests/host/dsp_hash.c app/dsp/synth.c app/dsp/drumline.c $DSP_MODS \
    app/instruments.c -Iapp
REF=tests/fixtures/dsp_hash.ref                    # (tracked: a missing reference must fail, not skip)
build/host/dsp_hash > build/host/dsp_hash.txt
if [ "${1:-}" = save ]; then
    cp build/host/dsp_hash.txt "$REF"
    echo "dsp_hash: $(wc -l < "$REF") cases saved to $REF"
else
    # a case of the reference that changed or is gone fails; a new one (an engine, a preset added) is only counted
    # (2026-11-21, the lofi engine: its 48 "synth 5 ..." cases are what a new engine adds - every filter type through
    # every character type, as each engine's are - and no existing case moved, so they were saved and none retired)
    # (2026-11-21, STEP's gate: those cases are STEP voices - every engine is fed E1 90, and lofi clamps it to CF_STEP -
    # and their amplitude moved from our ADSR to their staircase (synth.c's amp_gate), so the 48 lines were saved
    # again; no other engine's line moved, and none was retired)
    # (2026-11-21, lofi's five presets, the pulse's "chip" retired: the "chip" case went with the preset, "pulse stab"'s
    # partner was retargeted from it to "reed" by dsp_hash.c's rule, and the five new preset cases were saved - they are
    # the only cases that pin lofi outside STEP, the 48 "synth 5 ..." ones above all being STEP voices)
    # (2026-11-21, lofi's four more, an owner's ear round: the four preset cases were saved and no existing case moved --
    # the round's other two candidates were rejected and are no presets, so nothing was retired)
    # (2026-11-21, lofi's "sq 50", the 1-bit round's one keep: its preset case was saved and no existing case moved --
    # the round's other three candidates were not kept and are no presets, so nothing was retired)
    # (2026-11-23, the frames engine, the fork's wavetable kernel ported: its 48 "synth 6 ..." cases are what the engine
    # adds - the same six filter types through the same eight character types - and the 392 before them are the lines
    # they were, so they were saved and none retired. Its presets' cases wait for Task 6's recipes, and the partner
    # table with them)
    # (2026-11-23, the frames' eleven presets, our LOOM fork's jacquard set: the eleven preset cases were saved and no
    # existing case moved. The keys were compared before the write: every one of the 440 was present with its own line,
    # and the only additions were the eleven `preset ...` rows dsp_hash.c's partner table names) - the eleven are the
    # last, and 440 + 11 = 451
    # (2026-11-24, the bass spike's two presets: "rubber" and "squelch" -- two preset cases saved, and no
    # existing case moved: 469 before, the same 469 lines, 471 after)
    # (2026-11-24, the mono retrigger's floor: the nine factory presets that ship mono -- e-bass, fold punch, growl,
    # nasal lead, pm lead, pulse bass, throat bass, wobble, yow -- moved, each case's three overlapping notes being
    # restarts of a sounding voice, now at the floor's 4 ms; no other case moved, none was added or retired)
    # (2026-11-24, PM's re-strike: the two PM presets that ship mono -- e-bass, pm lead -- moved again, their index
    # ramping across the chunk after a restart instead of snapping; no other case moved)
    # (2026-11-25, a tie keeps the filter: e-bass, growl and pulse bass moved, a restart while the note is still held
    # no longer re-attacking the filter envelope; no other case moved)
    # (2026-11-25, a mono chord's second note: e-bass and pm lead moved, a restart arriving before a cold start reached
    # the engine now leaving it a cold start instead of turning it into a re-strike; no other case moved)
    # (2026-11-29, the shaker rebuilt (upstream's babeffb): its five cases moved and no other case did -- the grain is
    # differenced noise (DC and the lows under its band attenuated) through a band as wide as its centre, the swell
    # 0.5 .. 15 ms, and the shake back lifting the envelope to at least 0.32 (~-10 dB) on top of what still sounds,
    # instead of a restarted fade-in that flammed)
    # (2026-11-29, the track bus, landing 2a: the level leaves each voice's gain for the bus (synth.c synth_bus_out),
    # so its product sits on the summed pair once, not on each voice -- a reassociation, so every case with a synth
    # voice moved at ULP level, the multi-voice and send-bearing cases a little more (the sum's order, and the sends
    # tapped after it). 454 of the 603 cases moved and none was added or retired; the drums, the sends' effects and the
    # master are unchanged, and bus_floor_test's -144.5 / -150.5 dBFS is the evidence it is rounding, not sound)
    # (2026-11-29, the character's five types on the track's bus -- the landing's one designed sound change: drive,
    # fold, crush, tilt and sampler moved from a stage inside each voice to Insert 1's, on the summed, post-amp,
    # post-pan pair (synth.c synth_bus_out, efx.c efx_slot_run's char_bus). The moved set is every case whose project
    # uses one of the five at mix != 0: the 210 "synth <engine> <filter> <type>" cases of the five (42 a type: engines
    # 2..7 x the 7 filters; types 0 off, 4 ring and 6 tape are the lines they were, ring and tape still running on the
    # voices) and the 23 "preset A / B" cases where A or B has one -- squelch, growl, digi pluck, throat bass, throat
    # stab, radio, robot vox, prime bell, fold punch, fib bloom, chirp zap, the six pip presets (crush at amount 0: on
    # the bus a 16-bit crush rounds where a voice bypassed it, so their lines move at ULP level) and the six lava
    # presets paired with a pip one. 233 of the 603 cases moved; none was added or retired, and nothing outside that
    # set moved)
    # (2026-11-29, the delay's memory by its time: its line is 22,400 int16 a side (FX_DLY_LEN, was 11,200: 1.01 s, so a
    # 1/4 plays whole down to 60 BPM and a 1/4D down to 89) and its TIME has eleven divisions, 1/4 and 1/4D splitting
    # what 1/4's tenth of the knob was. ONE case moved: "fx delay 2", the hi knobs' 1/4 at 120 BPM -- time 120, fine
    # 110 = 0.59 s, which the old 0.5 s line halved to 0.295 s and the new one plays whole. Checked: built with FX_DLY_LEN
    # 11200 the whole reference is 0 differ, so the length is the only cause; no case was added or retired, and no
    # other case moved (upstream 22b7acd's own note, the same case))
    # (2026-12-02, landing 8: a kit's two slots are the catalog's -- the 14 "kit <type> <mix>" cases (the seven types at
    # mix 64 and 127) moved when they went through synth_kit_slots instead of char_bus: the slot's effect starts from
    # silence and its mix glides up (the first ~90 ms), mix 64 too (kit_floor_test measured 0 difference from frame
    # 4,096 on: the hashes move from the start fade in the first 4,096 frames, not afterwards), and ring at both mixes
    # throughout (its glide and phasor renormalisation once a 32-frame piece); kit_floor_test holds the shape.
    # "kit off" and "kit drive 0" did not move; four cases were added (kit i2 phaser, chorus, plate, ring); the 603 others are 0 differ)
    # (2026-12-02, landing 8: drumline_render takes a `kick` feed; the drum cases pass 0 and are 0 differ. One case was
    # added, "drum kick feed": the same kit as "drum kick 0", the feed hashed; the 623 others are 0 differ)
    # (2026-12-03, landing 7a: the envelopes past 127 to ENV_HI 146 (LOOM 6dc6ec2). Two cases were added, "env long amp R146"
    # and "env long filter A146" (one engine, the amp release / the filter attack at 146); the 640 others are 0 differ)
    # (2026-12-03, landing 7a: Play's retrig (LOOM befcf7b, our overlap). Two cases were added, "retrig felt" and "retrig pm"
    # (a held two-note phrase on a retrig track, one engine each); the 642 others are 0 differ)
    # (2026-12-03, landing 7c: the low cut (LOOM 69c6b13, TP_HPF). Fifteen cases were added, "lowcut 20 ft <n>" and "lowcut
    # 100 ft <n>" (one engine through each of the seven filter types, the character off) and "lowcut 100 ft 0 character"
    # (drive, lp24); the 644 others are 0 differ: the cut off is today's loop)
    # (2026-12-03, landing 5a: CLIP (LOOM 2597a49, 27b9ca0, d16ef2e, f956e9e), the master's last loop. Three cases were
    # added, "master push 64", "master push 127" and "master push stepped" (0 to 127 at block 60); the 659 others are 0
    # differ: CLIP 0 skips the stage)
    # (2026-12-03, landing 5a: Master FX (LOOM cb4bf4d), the master's slot on the one runner, the colour's kernel gone. Four
    # cases were added, "master fx tape 64", "master fx sampler 64", "master fx chorus" (the master with a slot bound and a
    # pool block, the runner's stage on its pair, tape's wow among it) and "send tape 64" (a send's tape through
    # efx_send_run_lag with its wow, a pool block); the 662 others are 0 differ: none sets the colour, the master's are off)
    # (2026-12-03, A6b, the owner: CLIP's knee and the soft ceiling on a cheap rational in place of tanh: the three cases
    # "master push 64", "master push 127", "master push stepped" were saved -- the only ones that reach the knee or the
    # ceiling; the 663 others are 0 differ)
    # (2026-12-04, O1 candidate 1: the runner skips the dry's copy and the mix's loop for a slot fully wet at rest. One case
    # was added, "master fx tape 64 mix 127" (the master's tape at mix 127; no case had one), its line the same before and
    # after the change; the 666 others are 0 differ)
    # (2026-12-04, landing 5b: the master's three DJ filters (LOOM b41d5db, fdfddc0, ae0f33d). Five cases were added, "master filter
    # mix lp 40", "master filter mix hp 90 res 100" (the mix's filter through master_process, the two passes), "master filter
    # drums lp 40 sends" (master_group_filter on a pair and loud sends), "master filter melodic hp 90 quiet sends" (the sends
    # skipped) and "master filter sweep" (the knobs across the centre mid-case: the fade out, the new side in); the 667 others are
    # 0 differ: a filter at the centre is off and every stage skipped)
    # (2026-12-05, landing 6b: the mod envelopes (LOOM 4c43de6, c45306c). 24 cases were added, "menv <engine> cut" and "menv
    # <engine> knob" for the six engines, "menv hybrid pitch", "menv pm res|fenv|ktrk|pan|lowcut", "menv both+lfo", "menv lock
    # target", "menv lock attack", "menv mono", "menv legato" and "menv release"; the 672 others are 0 differ: both off is today's loop)
    # (2026-12-05, landing 6b's O1-O4: two cases were added, "menv locks beside" (the octave's and the low cut's locks set and let go
    # under a running envelope: a kept overlay's staleness) and "menv slow" (four held notes on a slow decay: the optimisations' case);
    # the 696 others are 0 differ; the spike's four builds gave the same 702 lines, and O1-O3 are the code now)
    # (2026-12-07, the keys presets' release, owner: frames, glass keys, octave keys, soft square, e-piano and dusty keys
    # from 56-64 to 104 (~1.9 s). 17 cases moved and were saved again: the twelve "preset" pairs one of the six is in and
    # the five "vp" cases that play e-piano (chord16, restrike16, sends, steal, settle); the other 698 are 0 differ)
    # (2026-12-07, lofi's "soft keys", the owner's: its preset case, "preset soft keys / wave lead" (dsp_hash.c's rule,
    # seven places back), was saved and no existing case moved: 715 before, the same 715 lines, 716 after)
    # (2026-12-08, Play's carry, a fifth voice mode: one case was added, "carry chord change" (synth_test t_carry's chord
    # pair on a carry PM pad, portamento 60, 40 blocks after the change); the 716 others are 0 differ)
    # (2026-12-09, the hybrid's E2 and X4, owner: tone is a tilt at any velocity (it scaled the velocity's colour alone,
    # off from 96 up) and the hammer the strike's gain x0.25 .. x4 and tilt. 69 cases moved, each a hybrid sound with E2
    # at 30: the 56 "synth 2 ...", "menv hybrid cut|knob|pitch|width", "menv both+lfo", "menv slow" and the seven "lfo
    # ext" hybrid ones; none was added or retired, and the 648 others are 0 differ -- at 64 both knobs are the lines
    # they were, so no preset moved)
    # (2026-12-09, the same two knobs broader, owner: E2 below 64 the colour's corner, to the softest's 1.41 f0 at 0;
    # above, the tilt to a 14 dB shelf; the hammer x1/8 .. x8 and a +-2 tilt. 68 of those 69 cases moved again ("menv
    # hybrid knob" did not); the 649 others are 0 differ, and at 64 both knobs are still the lines they were)
    # (2026-12-09, the curated sets' presets ep200, harp and steel: their three preset cases were saved and
    # no existing case moved -- 720 cases, 0 differ; the sets themselves move nothing, since a case reaches a set only
    # through a preset)
    # (2026-12-09, the sends' effects a block behind, before a round of bit-identical CPU work on them: the fifteen
    # "fx <pick> lag" cases (fx_process_lag at a block's lag, the knobs turned mid-tail) were saved and no existing case
    # moved -- 729 before, the same 729 lines, 744 after. The engine runs a send's delay, plate and chorus on this path,
    # which no case reached)
    # (2026-12-09, h1's knobs locked note by note, before a round of bit-identical work on KOI's note starts: the four
    # "h1 locks ..." cases (dsp_hash.c h1_lock_cases: KOI's SINK, SINK with RIPPLE on RAIN, TIDE's GLOW and HALO, KNOT)
    # were saved and no existing case moved -- 744 before, the same 744 lines, 748 after. No case locked an h1 knob, so
    # no voice ringing on h1 glided to a lock)
    # (2026-12-09, X1 turned to KOI under TIDE's voices mid-glide, GLOW locked off its default: "h1 locks tide glow x1
    # to koi" saved, no existing case moved -- 748 before, 749 after. The quick path's filter for h1 reads the track's
    # X1, which is not in a held voice's key; the case pins what each make gives. X1 turned while a voice's knobs have
    # settled aborts the dsp-quick check on this tree as it stands (the filter stays quick with the old instrument's
    # offset, the long way drops it) -- an existing edge, reported in the round, not changed by it)
    # (2026-12-10, the data-centric render's step 3: a track's bus is a Q8.24 integer sink, each voice's samples rounded
    # to nearest even as they are added (app/dsp/fixq.h fq_put), the pair joined by an integer add and settled once
    # before the inserts. 551 of 749 cases moved, every one with a synth voice; none was added or retired. Measured
    # against the parent sample by sample (tools/bits_bound.py, DSP_HASH_DUMP, 16-bit LSBs of the output): plain cases
    # 0.1355 at most ("set-up moved", the rat insert's 0.024 next), juno's chorus 0.641; the quantisers -- the
    # sampler character 5.669 ("synth 3 2 7"), the delay 0.620, CT_CRUSH's presets 0.395 -- reported, not held)
    # (2026-12-10, step 4: the host's synth_render adds each track's post into Q12.20 integer sinks (the melodic
    # group's pair and sends, app/dsp/fixq.h FQ_GRP / FQ_SND), settled once. 551 of 749 cases moved, the same cases as
    # at step 3; none added or retired. Against step 3's merge f7e524fa (tools/bits_bound.py): plain 0.0312 at most
    # ("vp pad7 restrike16" and the other voice-pool cases: 2^-20 of the mix, one Q12.20 step), juno's chorus 0.016,
    # the quantisers 0.016 -- no case past 1/32 of a 16-bit LSB)
    # (2026-12-12, INK's eight presets: their eight preset cases -- dsp_hash.c's partner table, seven places back,
    # "preset ink brush / urchin bell" through "preset ink glitch / ink brush" -- were saved and no existing case moved:
    # 757 before, the same 757 lines, 765 after)
    # (2026-12-16, before the plate's lines change (landing 1 of 81): "master fx plate" and "send plate", the plate through
    # the master's slot and through efx_send_run_lag with its pool block, saved; no existing case moved -- 765 before,
    # the same 765 lines, 767 after)
    # (2026-12-16, the plate's lines half floats, landing 1 of 81 (LOOM 2e963287, 2d9b824a; [82]): the seven plate
    # cases moved by design -- every door to do_reverb's plate, the kit's Insert 2, the three knob sets, the lag, the
    # master's slot and a send's -- and no other; 767 cases. The tail now fades to about -100 dB where it stopped near
    # -45; fx_test's plate's tail and words say how)
    # (2026-12-16, before a round of bit-identical CPU work on felt's tails (rainy_sunday's keys): "felt ep200 rates
    # juno" -- ep200 with the song's juno on Insert 2, G3 on the 11.025 kHz tail and F#4 on the 22.05 kHz one, held past
    # the quiet cut with a bend, released and the damper turned off -- saved; no existing case moved: 767 before, the
    # same 767 lines, 768 after)
    # (2026-12-17, the drum start's coverage: 192 "drum cov ..." cases -- each x model with clang, sophie, the kick and
    # the snare as controls, through the kit's length at 0/63/64/65/127, random off / the kit's / the key's, a randomised
    # same-key retrigger with both flags, a choke, a held loop's restarts -- saved on the parent (87607919) before the
    # x models' skipped start work; no existing case moved, none retired. Then 60 more, "drum cov ... short": the short
    # flag alone at each length, then long alone, saved on the same parent; again none moved)
    # (2026-12-17, cheap maths, the tape's wow: its two LFOs from fm_sin_pi of a float phase to coupled-form phasors
    # (efx.c wow_run). Three cases moved, the three that run the master's or a send's wow -- "master fx tape 64",
    # "master fx tape 64 mix 127", "send tape 64" -- and no other; none added or retired. tools/drift.py against the
    # parent: level 0.08 dB at most, a third-octave band 0.49 dB, the difference 32 dB under the signal, which is
    # the parent's error, not the change's: the parent's float phase ran the wow 1.47 cents slow (a float's rounding of
    # each 0.55 Hz step), and against a build with exact sines (double phase) the parent shows those same figures while
    # the phasors are 103 dB under, level and bands within 0.0002 dB, pitch within 0.0002 cents. The three cases are
    # outside the budgets against the parent and were accepted by the owner, 2026-12-17)
    # (2026-12-17, cheap maths, KOI's partials: tsin a sample a partial to coupled-form phasors taken from the phase at
    # each render (app/dsp/h1/koi.c koi_rot; h1's reference patched alike, patches/koi-phasor.patch). 18 cases moved, the
    # ones with a KOI voice -- the eight KOI presets as case or partner and the three KOI locks -- and no other; none
    # added or retired. tools/drift.py against the parent: level 0.0031 dB at most, pitch 0.072 cents, the difference
    # 57 dB under, no new sound; one case outside, "preset urchin keys / tongue drum", a third-octave band 0.104 dB,
    # which is the parent's error, not the change's: tsin's harmonics (-60 dB) in a band of a quiet partial. Against a
    # build with exact sines (a double phase) the parent shows that same 0.104 dB while the phasors are 97 dB under or
    # more, level and bands within 0.0001 dB)
    # (2026-12-17, cheap maths, the wavetable's ripple: fm_sin_turns a sample to a coupled-form phasor taken from the
    # ripple's phase at each wt_run call (app/dsp/frames.h wt_rot; the frozen reference patched alike,
    # frames_ref/patches/ripple-phasor.patch). 75 cases moved, the frames engine's (the 56 "synth 6 ..." ones, its
    # presets as case or partner, its MOD and LFO cases) and no other; none added or retired. tools/drift.py against
    # the parent: 21 outside, at most level 0.22 dB, a band 1.98 dB, pitch 1.98 cents ("synth 6 1 3"), which is the
    # parent's error, not the change's: the parent's float phase stepped the ripple a sample at a time, a slow
    # ripple's step lost to its rounding. Against a build with exact sines (a double phase) the parent shows those same
    # 21 while the phasors are inside on all 75, 64 dB under or more, level within 0.0005 dB, pitch 0.0064 cents)
    # (2026-12-17, cheap maths, the sweep: every remaining audio-path site of fastmath.h's precise family to
    # app/dsp/qmath.h's forms, or kept precise with its reason on the line (tools/lint_qmath.py). 1,028 of 1,030 cases
    # moved; none added or retired. tools/drift.py against the parent: 123 outside, read again against a build with
    # every qm_ in double precision (-DQMATH_EXACT, tests/host/qmath_exact.h): 49 of them the parent is outside too
    # (Sophie's feedback, PIP and the quantisers: kernels that turn a change in the seventh digit into a moved step),
    # and 74 the change's own -- 34 quantisers (the crush and the sampler on a voice or a kit: their levels and clocks
    # stay precise, but a step pattern moves with any change before it, a band to 2.2 dB, level to 0.31 dB), 12 hybrid
    # (level 0.005 dB, a band 0.17 dB), 8 h1 (level 0.062 dB), 6 frames and 6 effects (level 0.013 dB, a band 0.13 dB),
    # 8 more (a band 0.29 dB at most); their pitch readings past 1 cent come with levels under 0.01 dB (a peak read on
    # another partial). Accepted by the owner, 2026-12-17)
    # (2026-12-18, the reverb modes and the delay's extras, spec 2026-12-18: 13 cases added -- fx shimmer 0/1/2/lag, fx
    # lush S 0/1/2/lag, master fx delay wobble 96 / smear 96 / wobble smear 64 width 40, master fx shimmer, master fx lush
    # S -- and no existing case moved (the plate's three slot cases pinned to its knobs when lush S became the default).
    # Then the delay's REPEATS map and its 40 Hz loop high-pass (LOOM eb136ead): exactly the delay
    # cases whose repeats reach the window moved -- insert delay tail, fx delay 0, fx delay 1 -- and the branch's three
    # delay cases above; fx delay 2 and fx delay lag (their echoes past the window) and every other case the same)
    # (2026-12-19, the delay at half rate throughout (LOOM d9c9ca4b): 13 cases moved by design, every one that runs a
    # delay into the window -- insert delay tail, insert1 delay tail, insert1 delay insert2 lofi, lfo ins2 k3 delay, lfo
    # ins1 k3 delay, set-up moved, fx delay 0/1/2/lag, master fx delay wobble 96, smear 96, wobble smear 64 width 40 --
    # and no other; none added or retired. "kit i1 delay" runs the delay but its first echo falls past its window (a
    # probe adding 0.001 to the delay's output moves it), so it is the line it was)
    # (2026-12-19, the delay's time chase snaps onto its target under half a frame (fx.c dl_chase): it stalled ~0.3 frames
    # short, the read between two slots for good. 2 cases moved, the two whose time glides to its end in the window --
    # master fx delay smear 96, master fx delay wobble smear 64 width 40 (SMEAR reads 522 frames sooner) -- and no other)
    # (2026-12-21, VOX's eleven expansion presets: their eleven preset cases were saved and no existing case moved --
    # 1137 before, the same 1137 lines, 1148 after)
    # (2026-12-23, the amp envelope's release ends at -60 dB, was -80 (synth.c AMP_TAIL_END): 557 cases moved, every one
    # whose release reaches the window -- a voice's last third of a release is gone -- and no other; none added or
    # retired. The difference's loudest 256 frames against the parent: -59.7 dBFS at most (vp pad chord stab, whose own
    # peak is +14.5), -70 or less on all but 8 of them (the pulse's chords and pads, pm chord16, insert jet far). The
    # kept ends did not move: STEP's gate, and a track with the drive, the fold, the autowah or the rat (a case with
    # one moved by its second track). The five delay and reverb tail cases end 2 blocks sooner, their window counted
    # from the last voice)
    # (2026-12-23, a track with a tilt or the rumble on an insert keeps the -80 dB end too (efx.h EF_LIFTS: each lifts a
    # quiet signal 6 dB or more): 35 cases moved, the 33 "synth E F 5" (tilt) whose release reaches the window and
    # insert rumble 0 / 1; none added or retired. Against the -80 dB parent the loudest difference stays -59.7 dBFS)
    # (2026-12-24, the plate: a comb's tap that rounds onto its line's end reads the line's start, where it read the word
    # past it (fx.c rv_comb): one case moved, "fx plate lag, a tap on its line's end", made to land there; no other)
    # (2026-12-24, a KOI partial under -100 dB is silent (koi.c KOI_QUIET): 7 cases moved, every one a KOI voice whose
    # partials die that far inside the window -- the presets kalimba, marimba, koi rain and metal gear (its partner is
    # koi rain), and the locks koi kalimba sink, koi rain sink ripple, tide glow x1 to koi; none added or retired. Two
    # songs rendered old against new, rainy_sunday and waterdrum: at most -90 dBFS)
    # (2026-12-25, "vp pad ring osc 3" added: a pulse with its osc 2 ringed and an osc 3 after it, which no case had; its line
    # is the one the code before the LFO's short chunk gives too. No other case moved)
    # (a stolen voice's note starts at once at full gain, after a fade of 6 ms or less (LOOM fdd5480): 3 cases moved, the
    # three where a steal happens -- vp steal, vp pm restrike16, vp pad7 restrike16; none added or retired)
    # (HAUNT's eight presets: their eight preset cases were saved and no existing case moved -- 1168 before, the same 1168
    # lines, 1176 after)
    # (ORBIT, X1's tenth instrument: "set-up locked h1 tide" and "... pip" moved, the two that lock X1 half way up its range
    # -- 6 of 0..8 was URCHIN, 7 of 0..9 is INK. No other case moved)
    # (ORBIT's seven presets: their seven preset cases were saved and no existing case moved -- 1176 before, 1183 after)
    # (VOX's four cases, "vox air legato", "restrike", "body lfo" and "body menv", saved from the code before soft, close and
    # BODY past 127; "set-up locked vox" keeps the ranges it was saved with; no other case moved)
    # (soft, close and BODY past 127: their three cases were saved, "vox soft close", "vox body 200 lfo" and "... menv", and no
    # existing case moved -- 1187 before, 1190 after)
    # (VOX's seven softer voices: their seven preset cases were saved and no existing case moved -- 1190 before, 1197 after)
    # (2026-12-26, the tail pool's eight slots: a track's bus takes 24 contributions, so it went from Q8.24 to Q9.23, each
    # voice's samples rounded to nearest one bit sooner. 712 of 1,197 cases moved, every one with a synth voice. Against
    # the build before it (tools/bits_bound.py, 16-bit LSBs of the output): plain 1 at most but for the jet phaser's five,
    # 2.66 (its feedback: -82 dBFS), juno's chorus 0.75, the quantisers 5.86)
    # (2026-12-26, supersaw's, aah pad's and monastery's releases longer, for the tail pool: the 8 cases that play one of the
    # three moved)
    # (a delay that starts again on the run it kept has it cleared: "set-up locked pm", "... lofi" and "... vox" moved, the
    # three whose delay is locked to a longer line and let go within its fade, which played the old line's echoes again.
    # With that clear left out no case moved)
    # (the pulse's stack as a climb and its jumps: the 23 cases that play one moved -- the fifteen presets' of two oscillators or
    # more or of one with a saw, "set-up locked pulse", "vp pad ..." and "vp pad7 ..." and two "lfo ext" saws -- by 0.06 of a
    # 16-bit LSB at most (tools/bits_bound.py), and no other case)
    # (2026-12-29, the hybrid's presets but bass ring longer once let go, their damper and the held ones' release: the 14 cases
    # that play one of them moved)
    [ -f "$REF" ] || { echo "dsp_hash: no reference ($REF: tests/host/dsp_hash.sh save)"; exit 1; }
    awk 'NR == FNR { k = $0; sub(/[ \t]+[^ \t]+[ \t]+[^ \t]+$/, "", k); ref[k] = $0; next }
         { k = $0; sub(/[ \t]+[^ \t]+[ \t]+[^ \t]+$/, "", k); seen[k] = 1; if (!(k in ref)) new++; else if (ref[k] != $0) { print "> " $0; bad++ } }
         END { for (k in ref) if (!(k in seen)) { print "< gone: " k; bad++ }
               printf "dsp_hash: %d cases, %d differ or are gone, %d new\n", FNR, bad, new; exit bad > 0 }' \
        "$REF" build/host/dsp_hash.txt > build/host/dsp_hash.diff || { head -20 build/host/dsp_hash.diff; exit 1; }
    tail -1 build/host/dsp_hash.diff
fi
