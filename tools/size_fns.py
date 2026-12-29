#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Build the unity build's main-loop code for size (fm1-base's tools/build.py runs it: app/fm1.toml ir_pass): the
functions defined in SIZE_FILES (the UI, the pages, the drawing, the stores, the update, the backup, the screen
reader) get LLVM's `minsize` (about -Oz) while the rest of fm1-base's device/unity.c (the audio and timer
interrupts, the engine glue, USB, MIDI, libc) keeps -Os. The idea is Melodee's (github.com/keremimo/melodee,
tools/size_fns.py): the JieLi clang has no `#pragma clang attribute`, so the build compiles unity.c to LLVM IR
without the optimiser, this script adds `minsize` to those definitions, and the IR is then compiled at -Os
(without the edit the round trip is byte-identical to compiling unity.c directly).

Safety net: nothing an interrupt can reach is marked. The roots are the C bodies of the ISRs
(hal/fm1_isr.S: *_irq), the crash handlers and the second core's code; from them every function and
global they name is followed (a function pointer in a table counts as a call), and whatever is reached
keeps -Os, whichever file it is in. Functions placed in a section (.ram_text, .c1_text) are left alone.
SIZE_FILES are relative to the repository (the app's, and fm1-base's in base/).
Only these same main-loop definitions may be machine outlined. The rest of unity gets nooutline
so that sharing a repeated instruction sequence never adds a call on an interrupt path.

The DSP units (build.py O2_UNITS, built at -O2) name theirs in COLD: what runs once a note, a hit, a step
or a setting change (and the UI's text). Their COLD functions may be machine outlined too (upstream LOOM 4b22f80b:
build.sh's FM1B_OPEN_PASS_CFLAGS, every unit made from this pass's output); every other function of an o2 unit, so
all its per-sample and RAM code, is marked `nooutline`. A COLD function that the unit's other code, RAM code or
another unit calls stays a function of its own, so its code never goes into a fast one; the rest may be inlined into
each other. Exception: the FM drum port also uses minsize for its
sample path to fit the radio build; its on-device load check is required before acceptance. The same IR round trip.

Code built for size computes the same samples: the FPU is single precision only and no fused multiply-add
or reassociation is allowed at any level (-ffp-contract=off); only its speed differs.

Current placement (2026-11-07): the synth's per-sample render and eng_run remain in RAM. Note starts and the master/color
stage run from flash to fit ten-channel USB with the output ring. The earlier placement described below explains the
mechanism; RAM_SETS is the current selection.

The selected DSP code runs from RAM in section .c1_text.dsp, which
fm1-base's app.ld keeps in .ram_text's RAM (RAMTEXT, 24 KB; .c1_text*: the second core's RAM code, copied at boot,
inside the PC guard's window, and left out of the check that RAM code calls nothing in the flash: it runs only from the
audio interrupt and the second core's job, never while the flash is off). Out of the XIP cache's way, it leaves the
cache to the synth, the drums and the sequencer (on the FM-1, 2026-10-18: the master as fast either way, the rest
~10 % faster). A direct call does not reach from the XIP window to that RAM (R_PI32V2_LONG_JUMP_23M2: 4 MB) or back,
so the set is closed (RAM_INLINE: what both sides call is inlined into each) and engine.c calls in through a pointer
(DSP_FAR); the linker refuses any call that was missed.

    size_fns.py IN.ll OUT.ll [UNIT]        (XY_SIZE=0: copy unchanged; UNIT: an o2 unit, relative to app/)"""
import os
import re
import sys
from pathlib import Path

SRC = Path(__file__).resolve().parents[1]
SIZE_FILES = [*sorted(str(p.relative_to(SRC)) for d in ("app/ui", "app/pages") for p in (SRC / d).glob("*.c")),   # (every part)
              "app/undo.c", "app/project.c", "app/presets.c", "app/lz.c", "app/samples.c", "app/gfx_loom.c", "app/app.c",
              "app/plat_loom.c", "base/device/panel.c", "base/device/main_fm1.c", "base/device/gfx.c",
              "base/device/storage.c", "base/bsp/chip/ota.c", "base/device/announce.c", "base/device/backup.c"]
# (voice_chunk and voice_subblock left it 2026-11-14: a voice's set-up runs every 64 / 16 samples; at -O2 2.9 KB of
# flash, for the voices' share of a busy block)
# (seq.c's and pattern.c's per-step and per-note code built for size: none runs a sample)
COLD = {
    # Coefficients and pitch sweeps (Sophie updates its target every 16 samples).
    "dsp/drumline.c": ["qm_exp2", "qm_exp", "qm_expm1", "qm_log2", "qm_tan_pi",   # (qmath.h: was fastmath.h's four)
                       "start", "control", "knob", "drumline_filter", "drumline_hit", "reso_set", "drumline_init",
                       "drumline_shareable",   # (local fork 2026-11-04: once a stretch; and below, the room the
                                               # kit the cores share took: what runs at a knob or a heal)
                       "drumline_choke", "drumline_release"],   # (panic, an engine's change; a drum's key or step let go: LOOM d5149de6)
    "dsp/fx.c": ["fx_derive", "eq_coefs", "fx_filter", "fx_filt_coefs", "onepole_k", "fx_filt_set", "fx_width", "master_set", "master_init", "comp_coefs",
                 "fx_set", "fx_init", "biq_shelf", "fx_clear",
                 "delay_time", "delay_secs", "fx_delay_halves", "master_clear", "coef_ms", "master_pump_ms",
                 "master_filter_hz", "master_filter_db",   # (LOOM 59bfb7cb's kind: the master filters' Hz and their
                                                           # response for the page's picture, the UI's alone)
                 "fx_extras", "fx_fresh", "fx_smear_room", "delay_sleep", "fx_states", "fx_grant",
                 "lu_places", "lu_rdm", "spu_tick_m", "spu_derive"],   # (2026-12-18, the reverb modes and the delay's extras: their
                                                # numbers at a turn or a start, a sleeping delay once a piece, lush's
                                                # places once in hundreds of ticks, the reverbs' reads while a size
                                                # glides (lush's own, lu_turn since) -- the image's room for
                                                # the landing)
    "dsp/sample.c": [],                   # (the decoder alone since 2026-11-17: nothing here runs once a note)
    "dsp/digisophie.c": ["ds_voice_init"],   # (a hit's voice set up: drumline.c's start, LOOM 59bfb7cb)
    "dsp/hybrid.c": ["hyb_parse", "hyb_init", "hyb_resolve", "hyb_lookup", "hyb_resolve_all", "hyb_zone", "crc_bits",
                     "rec_crc", "hyb_start", "hyb_tail_new", "hyb_tune", "hyb_tail_begin", "hyb_stage", "hyb_step",
                     "hyb_partial_hz", "hyb_corner", "hyb_one_pole", "hyb_zone_f0", "hyb_rate_np", "hyb_colour_at",
                     "hyb_restrike", "hyb_setup", "hyb_dstep", "hyb_exciter",
                     "hyb_motion", "hyb_hold", "hyb_hgain", "hyb_pick_start",
                     "hyb_slot_take", "hyb_slot_move"],   # (the set's parser at boot,
                                                 # a note's start and set-up, the tunes, a re-strike's loop; the
                                                 # per-sample voice stays hot, in RAM below)
    "dsp/bench.c": [],
    "dsp/fixq.c": [],                     # (the conversion's flags: data only, its helpers inline in fixq.h)
    "dsp/audit.c": [],                    # (the host's audit, dsp/audit.h: empty on the device)
    "dsp/efx.c": ["efx_knob_name", "efx_knob_word", "efx_need", "efx_tempo", "efx_list_name",
                  "efx_extra_name", "efx_extra_top",
                  "efx_slot_need", "dl_bytes", "ask_defaults", "efx_slot_fits", "slot_claim", "run_move", "pool_pack",
                  # (a claim's helpers and the masks', a slot between two states, a delay's turn: at a change, or once a
                  # stretch while a delay waits for memory)
                  "efx_slot_time", "delay_keep", "slot_room", "efx_free_blocks", "efx_slot_held", "slot_resume",
                  "mark_fresh", "delay_turn", "efx_fit", "efx_mark", "efx_meets", "slot_unmark", "slot_give",
                  "efx_pool_reset",
                  "slot_lines", "efx_slot_set", "efx_slot_extras", "efx_slot_want", "efx_slot_clear",
                  "efx_place", "slot_start", "slot_defaults", "phaser_mode"],   # (2026-12-18: a slot's ask and its claim -- at a page, a load, once a block
                                        # a compare; the image's room for the reverb modes and the delay's extras)   # (the catalog: the
                                                # knobs' names, a list knob's value's name (the gate's pattern:
                                                # upstream's d3c06339 lists it), an extra's (the phaser's STYLE and SYNC:
                                                # upstream's 4734f38f slot_info: the pages', and once a stretch a
                                                # track's Insert 2 read, synth.c ins_own_extras) and a place's memory,
                                                # at a page or a project load)
    "dsp/efx_ins.c": ["qm_exp2", "qm_expm1",   # insert coefficients (qmath.h)
                      "efx_gate_levels"],   # (the gate's levels: a pattern or vary change, the page's picture --
                                            # control rate, as upstream's d3c06339 lists it)
    "dsp/h1/h1.c": ["h1_init", "h1_bp_set", "h1_draw01", "h1_fresh"],   # (the h1 engine: its instruments' table and their
                                          # tables at boot, a filter's set-up once a block, a note's start)
    # Flash renders share the block setup polynomials out of line (the linker folds identical bodies).
    # KNOT and KOI run from RAM, where ram_place inlines their helpers.
    "dsp/h1/tide.c": ["tide_note", "qm_exp2_fine"],
    "dsp/h1/knot.c": ["knot_note"],
    "dsp/h1/lava.c": ["qm_exp2_fine", "lava_note", "lava_seed"],
    "dsp/h1/turbo.c": ["qm_exp2_fine", "turbo_note", "turbo_seed"],
    "dsp/h1/koi.c": ["koi_note"],
    "dsp/h1/urchin.c": ["urchin_note", "qm_exp2_fine"],
    "dsp/h1/ink.c": ["ink_note", "qm_exp2_fine"],   # (mtof, in the render's set-up once a call: cold as the other
                                               # instruments' copies are, so the linker folds it: h1_dsp.h's mtof, qmath.h)
    "dsp/h1/haunt.c": ["haunt_note", "haunt_seed", "haunt_knobs", "haunt_setup",
                       "haunt_start", "qm_exp2_fine"],  # (haunt_setup calls no pass: what only a cold function calls is
                                               # built for size with it, a loop's noise a call a sample)
    "dsp/h1/orbit.c": ["orbit_note", "orbit_seed", "orbit_clock", "orbit_block", "orbit_setup", "qm_exp2_fine"],  # (orbit_setup
                                               # calls no pass, as haunt_setup)
    "dsp/h1/pip.c": ["qm_exp2_fine", "pip_note", "pip_init", "pip_seed"],
    "dsp/vox.c": ["vox_note", "vox_chunk", "vox_tone", "vox_vowel", "vox_poles", "vox_oct", "vox_gest", "vox_level",
                  "vox_slot_take", "vox_slot_start", "vox_slot_make", "vox_slot_move"],   # (VOX: a note's start, a chunk's control and what its
                  # knobs set, the resonators' set-up, a tail's cycle and turn: once a chunk at most; vox_run's and
                  # vox_slot_run's loops stay -O2)
    "dsp/synth.c": ["tp_text_i", "tp_text_par", "tp_info_par", "tp_text", "char_picture",
                    "synth_note_off", "synth_duck_trigger", "synth_all_off",
                    "sound_default", "synth_init", "eknob_init", "synth_prepare",
                    "synth_cut", "dknob_of", "tp_info", "hz_text", "ms_text",
                    # (LOOM 59bfb7cb: a steal's new note, once a note -- voice_subblock calls it through RAM_FAR's
                    # pointer -- and the mod envelopes' targets: a change of the
                    # envelope's settings (synth_prepare's test), the pages and a project's defaults)
                    "voice_steal", "menv_target_ok", "menv_target_par", "menv_targets", "menv_def", "menv_defaults", "lfo_target_at",
                    # (2026-12-23, the room for the LFO's target list: a note's start, once a note)
                    "synth_note_on", "find_voice", "find_taken", "voice_begin", "voice_take", "voice_request", "pend_put",
                    "note_mono", "note_carried", "lfo_restart", "retrig_key", "h1_stroke", "vox_legato",
                    # (the tail pool, tail.h and pulse_tail.h: a note's hand-over and a slot's turn, once a chunk; what runs a
                    # sample, tail_render's loops and the engines' runs, stays -O2)
                    "tail_sweep", "tail_quiet", "tail_follow", "tail_flt_move", "tail_flt_take", "pulse_tail_take", "pulse_tail_move",
                    "tail_par",
                    # (panic; a lock's or a MOD lane's value, as it changes; a project's defaults: LOOM e2e80d72)
                    "synth_choke_all", "synth_lock", "dfe_defaults"],
    "seq/pattern.c": ["pattern_init", "patterns_init", "lane_alloc", "lane_clear", "lane_count", "lane_pool_set",
                      "step_clear_locks", "pattern_clear_locks", "step_set_notes", "step_toggle_note",
                      "kit_set", "kit_toggle", "kit_add", "pattern_woven", "weave_step",
                      "notes_cross", "step_hit",
                      # (upstream LOOM 2df5732; the step pages: taken, freed, copied, counted; a write, never a read)
                      "pat_stw", "pat_page_new", "pat_free", "pat_free_q", "pat_copy", "pat_pages_free", "pat_pages_room", "pages_used",
                      "meter_fit", "mod_lane_retarget"],   # (the UI's edits, a recording's lanes, a step's weave)
    "seq/seq.c": ["fire_notes", "key_in", "seq_init", "bar_end", "do_start", "emit_drum", "rec_key_off",
                  "rec_key_on", "restart", "track_reset", "seq_rec_pos", "deg_to_note", "seq_cue_pattern",
                  "arp_stop", "arp_again", "seq_ext_from", "keys_all_off", "scene_read", "jump_set", "arp_fire", "kit_group",
                  "apply_locks", "kit_emit", "step_note", "brain_note", "next_pos", "roll_fire", "step_roll_fire",
                  "kit_lanes", "chord_at", "groove_vel", "fill_hit", "rand_wrap", "midi_on", "fill_collect",
                  "brain_chord_of_root", "fire_off", "add_off", "sounding_off", "grid_index", "loop_release",
                  "brain_set_near_notes", "lane_masks_make", "kit_rec_fresh", "tracks_go", "brain_shift", "arp_off",
                  "bar_len_update",
                  # (LOOM 07b07c1: event handlers kept out of seq_advance's hot body)
                  "fire_step", "six_tick", "fire_sub", "step_arp_end", "stop_now", "ext_ticks",
                  # (LOOM c0dcf3e: once-per-block bookkeeping, with fast exits when idle)
                  "keys_play", "punch_update", "players_follow_par", "brain_follow_par", "resync_all",
                  "bend_tick", "locks_tick",
                  # (LOOM 59bfb7cb: a note's degree in the scale, once a note, a chord or the brain's change)
                  "note_to_deg",
                  # (2026-12-23: a MOD lane's change, a pedal, a player's switch, the recorder's and the step recorder's
                  # writes: none runs every block)
                  "mod_plan", "mod_let_go", "lane_forget", "pedal_set", "player_switch", "seq_step_rec",
                  "seq_step_add_notes", "seq_rec", "seq_mod_resend", "ext_trim", "rec_pos", "tie_apply"],
}
# functions kept apart from their callers, by file. The compiler copies a function with one caller into it, and in a large one
# that often makes the two larger together. Which ones was found by trying each on the linked image, on top of those kept
# before (upstream LOOM a61f40d6, 942a629d, 9522284f; the list is our own code's). First the o2 units': COLD functions that
# stay out of their cold callers too (kit_step_hit is there for the interrupts' stack, 4 B). Then the unity build's, the main
# loop's code alone: a name that is gone stops the build, and so does one that an interrupt or RAM code reaches. Left out for
# speed: what one drawn frame calls more than 16 times (steps_page, tp_len); and engine_set_core2 and fm1_led_dim_level,
# which take data RAM for it
NOINLINE = {
    "dsp/fx.c": ["fx_delay_div"],
    "dsp/hybrid.c": ["hyb_zrow"],
    "dsp/vox.c": ["qm_pow"],
    "seq/pattern.c": ["pat_n"],
    "seq/seq.c": ["step_len_code", "pat_len", "rand_pool", "cut_start", "step_len_q", "rec_count_in", "cl_plan",
                  "kit_tune", "arp_style_pos", "rand_oct_lo", "kit_step_hit"],
    "app/app.c": ["splash_name_frame"],
    "app/audition.c": ["aud_released"],
    "app/bt.c": ["bt_state_word"],
    "app/engine.c": ["engine_transport"],
    "app/pages/cards.c": ["card_paint"],
    "app/pages/draw_engine.c": ["begin_main_wave"],
    "app/pages/draw_mix.c": ["draw_glfo", "draw_status"],
    "app/pages/draw_steps.c": ["steps_head"],
    "app/pages/footer.c": ["draw_footer_as"],
    "app/pages/knob_text.c": ["pump_by_text"],
    "app/pages/knobs.c": ["comp_knobs"],
    "app/pages/lists.c": ["list_sound"],
    "app/pages/mod_view.c": ["mod_shows"],
    "app/pages/slots.c": ["lt_aims"],
    "app/pages/state.c": ["until_in", "sm_parent"],
    "app/seq/pattern.h": ["lane_is_hit", "meter_of", "md_len_set"],
    "app/ui/lights.c": ["leds"],
    "app/ui/mod.c": ["mod_retarget_step"],
    "app/ui/saves.c": ["act_remove_note"],
    "app/ui/say.c": ["mark_dirty_at"],
    "app/ui/sound.c": ["tap_reset"],
    "app/ui/speak.c": ["sp_page"],
    "app/ui/stages.c": ["do_undo"],
    "app/ui/steps.c": ["tc_index"],
    "base/bsp/chip/ota.c": ["ota_wr32", "ota_boot_valid"],
    "base/bsp/chip/usb_host_desc.h": ["uh_parse_midi"],
    "base/bt/ble/ble_scan.c": ["ble_ad_parse"],
    "base/bt/br/bt_acl.c": ["ba_in"],
    "base/bt/br/bt_afh.c": ["bt_afh_classify"],
    "base/bt/br/bt_avrcp.c": ["bavr_in"],
    "base/bt/br/bt_inq.c": ["bti_clk_end"],
    "base/bt/br/bt_inq_con.c": ["bti_print_rx"],
    "base/bt/br/bt_page.c": ["bp_sec_tick"],
    "base/bt/br/bt_ssp.c": ["btp_iocap_spec"],
    "base/device/announce.c": ["ann_tick"],
    "base/device/backup.c": ["bu_wr32"],
    "base/device/bta_retry.h": ["bta_retry_stop", "bta_retry_start"],
    "base/device/main_fm1.c": ["boot_mark"],
    "base/device/plat_fm1.c": ["led_pos_init"],
    "base/device/radio.c": ["radio_boot_note"],
    "base/device/storage.c": ["st_pooled", "st_load"],
}
ONE_COPY = re.compile(r"^dsp/h1/(?!h1\.c$)")   # (the h1 instruments' cold functions all stay apart: each has the same
                                              # math, which the linker keeps once while it is a function)
# the two FX slots' and the master's per-sample code, closed under calls (~18 KB; the 24 KB RAMTEXT region holds
# .ram_text's ~3 KB and the second core's loop besides)
# the master's per-sample code (in RAM since 2026-10-18; the effects joined it then and left it 2026-10-23: they run on the
# second core at the block's start, beside the first core's sequencer, where its time hides; their 14 KB went to the
# kit's voices below, the first core's)
RAM_DSP = []                            # master/color back in flash: room for ten-channel USB plus the output ring
# EXPERIMENT (branch experiment/ramcode-b, owner's 2026-11-17 trial): the two
# per-sample bodies still in the flash — the master's chain (groups, pump, EQ, colour, comp/limiter: every sample of the
# bus) and the kit's character bus — with char_coefs (per chunk, 4,214 B) left behind in the flash. Measured on this tree:
# RAM code 28,388 + 7,4xx B; see the build report. Revert with the branch: nothing of it is settled.
RAM_DSP = ["master_process_core", "mst_groups", "mst_glide", "biq_block", "mst_comp", "mst_level", "mst_clip",
           "clip_bend", "mst_bend", "mst_limit", "lim_rest", "lim_ease", "lim_line", "lim_work", "mst_log2", "mst_db2lin"]   # (the last two: the compressor's
#   and the pump's dB once every MST_CR samples, out of line in the same RAM: fx.c)
RAM_DSP += ["fx_riser"]                # (the riser, 2026-12-04: harbor with a riser throughout, unit 1: +2.10 from
                                        # engine.c's flash, +1.41 here; 1,308 B, 0.53 a KB, kept by the owner)
# Note starts used to be in RAM too; they returned to flash for the 2026-11-07 USB port.
RAM_SETS = {"dsp/fx.c": (RAM_DSP, []), "dsp/synth.c": ([], [])}  # note starts back in flash too
# (local fork, rated-320) the per-sample voice path and the kit's render too, in the
# RAMTEXT that fm1.toml's ramtext_extra adds (fm1-base rated-320). Measured on the FM-1 at 320 MHz, 2026-10-24: a song's
# mean load 57 -> 50 %, its slowest block 88 -> 76 %. RAM_FAR: what they call that stays in the flash (per chunk or
# per note: rare, and too big for the RAM), called through a pointer, as is every other call across the line in
# either direction (far_calls): no source changes, so the fork rebases on upstream's synth.c / drumline.c / engine.c
RAM_SETS["dsp/synth.c"] = (RAM_SETS["dsp/synth.c"][0] + ["eng_run", "voice_render"] +
                            ["synth_bus_begin", "synth_bus_out", "bus_send", "bus_settle", "prepare_bus_gains"] +
                            # (the voice queue, data-centric render step 5: a take a voice on either core, the shared
                            # track's join after the wait -- beside voice_render and synth_bus_out, as the gate
                            # spike's synth_vq_voice was)
                            ["synth_take_voice", "synth_join_begin", "synth_join_post"] +
                            # (the profiler's per-voice row cleared at each block's start, in the audio interrupt:
                            # voice_own_t holds it since Task 8c, where engine.c wrote the arrays inline before --
                            # a per-block call beside the block's code; its readers, on the worst
                            # block's path alone, stay in the flash)
                            ["synth_vstat_clear"],
                            RAM_SETS["dsp/synth.c"][1])
# (data-centric render step 7, Task 14: synth_render_on was here, and renders only the drums group's tracks on the device
# -- one call a track, whose voices' loops are voice_render's, still in the RAM. The RAM rule, read the other way: RAM code
# that buys nothing measurable goes. The flash's synth_render_trk is that call, both builds; the host's range form,
# synth_render_on, is the host's alone)
RAM_SETS["dsp/drumline.c"] = ([], [])        # (drumline_render in the flash since 2026-11-03: Bluetooth's room)
RAM_FAR = {"dsp/synth.c": ["tail_render", "voice_steal", "scope_take", "tap_bus", "bus_out_any", "meng_note", "meng_run",
                              "bus_took", "bus_ranges",  # (the settled post's scope feed, and its ranges in a fault)
                              "was_take", "was_diff",   # (the scope's and the tap's snapshot of a group's pair: only
                                                        # while they read, data-centric render Task 16)
                              "hy_run", "low_cut",      # (felt's per-chunk driver, in the flash as meng_run, which calls it)
                              # (the voice's filter: once or a few times a chunk, its loops from the cache. In the RAM it is
                              # 1,152 B for 0.1 to 0.4 points at eight held notes: docs/performance.md)
                              "flt_pass"],
           "dsp/drumline.c": ["start"]}
# felt's per-sample voice: a call's segments, the tail's block and the attack's read (out of the
# XIP cache's way, like the synth's). What it calls once a chunk or a note stays in the flash: hyb_tune, hyb_setup, the
# join's hyb_tail_begin, a re-strike's hyb_restrike and hyb_tail_new, the damper's step, the exciter, a held voice's motion (and
# sample.c's smp_fill: another unit's, through a pointer like these)
# (hyb_fresh, both tail rates' fresh-note loops, and hyb_tail_block are named so that each is one copy and not one inlined
# at each call: the tail's block twice was 1.8 KB more, for a call a chunk)
RAM_SETS["dsp/hybrid.c"] = (["hyb_render_at", "hyb_seg", "hyb_fresh", "hyb_tail_block", "hyb_damped", "hyb_alone", "hyb_read2s", "hyb_read4s"], [])
RAM_FAR["dsp/fx.c"] = ["efx_slot_run_master", "efx_slot_run", "mst_front_rests", "mst_back_rests"]   # (Master FX: master_process runs the master's slot, the
                                          # catalog's runner, which stays in the flash of another unit: a far call, once a block,
                                          # wet or not. efx_slot_run is synth_bus_out's, kept named here for tools/c1_stack.py)
RAM_FAR["dsp/hybrid.c"] = ["hyb_tune", "hyb_tail_new", "hyb_setup", "hyb_tail_begin", "hyb_restrike", "hyb_dstep",
                          "hyb_exciter", "hyb_motion"]   # (a held voice's motion, once a chunk: hyb_seg calls it)
# EXPERIMENT (branch experiment/ramcode-b1, 2026-11-17, bisecting package B): the master's chain alone. char_bus went back
# to the flash: it returns at once unless the project turns the kit's character on (synth.c:1671-1680, TP_CMIX/CT_OFF) and
# no factory kit sets TP_CTYPE (build/gen/kits.h), so it was 2,432 B of RAM for a stage the default workloads never run.
# Measured: RAM code 28,388 + 4,828 = 33,216 B, free 20,136 - 4,832 = 15,304 B (8,192 kept spare: 7,112 B usable).
# Nothing of it is settled; the branch reverts it.
# the h1 engine's per-sample render, out of the XIP cache's way like the hybrid's (the h1 plan's Task 7 rung: sixteen
# voices measured from the flash at 97 % (KNOT pure) and 82.5 % (TIDE moon) on unit 1, 2026-11-25); its block() and
# note() run once a control block or a note and stay in the flash. The rule since 2026-11-26 (owner): an h1 render
# takes RAM only for a point of load a KB on its heaviest preset. KNOT's 2,844 B: pure 73 -> 70 %,
# kept; TIDE's 7,120 B bought aurora 81.5 -> 79 %, under half a point a KB, so it renders from the flash
RAM_SETS["dsp/h1/knot.c"] = (["knot_render"], [])
# KOI's render: sixteen voices of koi rain, its heaviest, 92.9 -> 90.2 %
# (aud all, unit 1, 2026-12-09) for 3,916 B: 0.68 points a KB, kept. Its block() and note() stay in the flash.
RAM_SETS["dsp/h1/koi.c"] = (["koi_render"], [])
# the master tape's per-sample path (rainy_sunday's master: Slot("tape", 45, 64, mix=60), core 1's master share ~6.6 points
# over the other songs'): efx.c's wow (once a block at rest), the dry's copy and the rest mix of each 32-frame piece, and
# synth.c's stereo tape stage with its mix whole (char_bus's, a slot's). The runner (slot_render) and the per-piece
# set-up (char_bus's coefficients) stay in the flash and call across through a pointer. Unit 1, 2026-12-09, rainy_sunday
# whole: master 15.07 / 15.05 (two runs of 95291358) -> 14.16, all 77.1 / 77.3 -> 76.3, for 960 B: about 0.95 points a
# KB, kept (soft: under 2 KB). The juno insert beside it (1,532 B) bought about 0.2 points, 0.13 a KB: left in the flash
RAM_SETS["dsp/efx.c"] = (["wow_run", "slot_dry", "slot_hold_mix"], [])
# (the chorus, 2026-12-12, unit 1, a 165 s song under a master chorus at mix 26: its master's settled loop and the pool's rest mix in the RAM code --
# cho_rest and slot_wet_mix, 596 B -- bought 0.15 points of the mean over the same code in the flash (72.35 against
# 72.50 %, after the modulation went a piece at a time), 0.25 a KB: under the RAM rule (docs/performance.md), so both run from the flash.
# The whole first loop, 2,132 B, had bought 0.80: 0.38 a KB)
RAM_SETS["dsp/synth.c"] = (RAM_SETS["dsp/synth.c"][0] + ["char_tape_whole"], RAM_SETS["dsp/synth.c"][1])
# lush's still tank and its half-band pair (lush, lush S and shimmer, on inserts and sends): Halation whole on the FM-1, two pairs of
# runs, the mean 0.8 points lower for 1,088 B (0.7 a KB), most of it in the sends; Long Exposure the same. A build that only shifted the
# flash code gained nothing. The slowest block is the same
RAM_SETS["dsp/fx.c"] = (RAM_SETS["dsp/fx.c"][0] + ["lu_pre", "lu_diffuse", "lu_wander", "lu_sway", "lu_half", "lu_taps", "hb_down", "hb_up"],
                        RAM_SETS["dsp/fx.c"][1])
RAM_UNITS = list(RAM_SETS)
# what every block runs, whatever engine, preset or effect a song uses (docs/performance.md): in the SRAM
# that was free, to take its lines out of the instruction cache both cores share. Each runs in 90 % or more of the
# blocks of every one of 44 songs (host runs) and is no engine's, instrument's, filter type's or effect's own (the
# delay's helpers run in every song too, as every song has a delay on a send: they are the delay's, and stay in the
# flash). unit -> (the functions, what they call of their own file that stays in the flash: through a pointer, as
# RAM_FAR's; what is in neither list is inlined into them, so a new cold helper of theirs goes in the second list).
# A poly note's start (synth_note_on, find_voice, voice_take, voice_begin) is the one part that is not every block's: it
# is in the slowest block's, a chord's start, where its lines are cold. Mono, carry, steals and prices stay in the flash.
# (On a unit, 1,176 B: 0.3 to 0.5 points off the windows' slowest blocks, for a KB and more; kept.)
# A voice's chunk (voice_chunk, eng_chunk: every sounding voice, each 64 samples; LOOM 46fbb9af) is 864 B of SRAM. Two songs
# whole on a unit, over Bluetooth, the mean against the same code in the flash: Halation 55.63 -> 55.54 %, Long Exposure
# 52.32 -> 51.87 %, so about 0.3 points a KB, at the rule and within what two runs of one build differ by. With the chunk of
# a voice its track's LFO or a glide moves as well (chunk_lone, chunk_pitch, tape_wow; 2,528 B in all) 55.71 and 51.48 %:
# half the rule over the two, so those stay in the flash.
# Two things to know when one is added: a call through the constant SINK becomes a direct one after this pass and
# does not reach (la_event, out of la_play, is there for that), and tools/stack_depth.py finds a far call's target by
# its name, so a helper must not share its name with a static of another file.
# XY_RAM_MORE=0 builds without them, XY_RAM_MORE=a,b,... with those alone
RAM_MORE = {
    "unity": (["engine_render", "core2_job", "mst_job", "guard_apply", "fx_job_timed", "fx_ensure_timed",
         "fx_publish_due", "fx_done", "ret_into", "ws_pack", "meter", "zero4", "glide_set", "tp_level_gain",
         "master_mix_busy", "add_glide_q", "grp_settle", "eng_slot_place", "la_place", "la_put",
         "metro_tick", "glfo_dest", "engine_glfo_now", "mst_finish", "midi_mods", "tap_c2", "song_place",
         "glfo_kits", "la_play", "out_conv"],
        ["bh_take", "block_fault", "dg_post", "drain", "eng_slot_bind", "glfo_kits_run", "heal", "kit_post2", "la_event", "la_flush",
         "metro_click", "midi_track_mods", "mst_here", "mst_writes", "out_silent", "prof_worst", "render_drums", "render_sub",
         "send_setup", "trace_keep", "ws_pre_get", "ws_q1_get"]),
    "dsp/synth.c": (["synth_order", "synth_idle", "fresh_fold", "trk_key", "synth_slot",
         "synth_voices_used", "synth_stretch_end", "synth_held", "synth_perf", "synth_tempo", "synth_glfo_now", "ins1_tails",
         "synth_prepare", "glfo_prepare", "h1_clocks", "synth_kit_set", "kk_move", "synth_kit_hears", "synth_voice_cost",
         "synth_note_on", "find_voice", "voice_take", "voice_begin",
         "voice_chunk", "eng_chunk"],
        ["chunk_lone", "chunk_pitch", "tape_wow", "chunk_moving", "chunk_lfo", "chunk_plan", "lfo_fade", "res_step",
         "fr_chunk", "pm_chunk", "lf_chunk", "pulse_chunk", "vx_chunk",
         "find_taken", "tail_sweep", "tail_end", "tail_quiet", "tail_render", "glfo_run", "h1_inst_check", "h1_track_clock", "hyb_tab_fill", "kit_tell", "lfo_restart", "h1_stroke", "mod_publish",
         "note_carried", "note_mono", "scope_note", "sy_coef", "track_ins", "track_voice", "track_mod",
         "track_lfo", "voice_request"]),
    "dsp/fx.c": (["fx_set_keep", "fx_filter", "fx_delay_page", "fx_tempo", "fx_process_lag", "master_pump_db",
         "master_clip_depth", "master_group_on"],
        ["delay_time", "fx_derive", "fx_extras", "fx_filt_set", "fx_source", "fx_width", "qm_exp"]),
    "dsp/efx.c": (["render_pieces", "efx_send_end", "efx_send_piece", "efx_slot_need", "efx_need", "efx_place",
         "efx_slot_lags", "efx_slot_run_in", "efx_slot_run_master", "efx_slot_rings",
         "efx_song_set", "efx_tempo", "efx_hears", "efx_slot_ef", "efx_slot_run_ef", "slot_pre"],
        ["delay_turn", "dl_bytes", "efx_ins_rings", "efx_send_begin", "slot_claim", "fx_rv_ring", "pieces_mix",
         "render_head", "slot_resume", "slot_run", "slot_lines", "slot_starts", "slot_wet_mix"]),
    "dsp/drumline.c": (["drumline_shareable", "drumline_amute"], []),
    "seq/seq.c": (["seq_song_inc", "seq_song_six", "seq_tempo", "seq_is_perc", "resync_all", "pat_sig_of",
         "brain_follow_par", "clk_realign", "seq_until_event", "players_follow_par", "seq_advance", "locks_tick", "lane_gone"],
        ["arp_follow_rate", "arp_regrid", "arp_speed", "arp_stop", "bend_tick", "brain_chord_from_deg", "clk_tick",
         "ext_gone", "ext_takes_over", "ext_ticks", "ext_wait_end", "find_off", "fire_off", "fire_step", "fire_sub",
         "grid_place", "keys_play", "lane_forget", "lock_ramp", "loop_len", "mod_hands", "mod_work", "pl_mark", "player_follow",
         "player_switch", "players_fire", "punch_update", "requests", "retime_tempo", "s_player", "s_pp", "six_tick",
         "sounding_off", "ts_halves"]),
}


def more_units(pick):
    """RAM_MORE as this build has it (pick: XY_RAM_MORE); a function left out stays in the flash"""
    if pick == "0":
        return {}
    want = set(pick.split(",")) if pick else {n for names, _ in RAM_MORE.values() for n in names}
    return {u: ([n for n in names if n in want], far + [n for n in names if n not in want])
            for u, (names, far) in RAM_MORE.items()}


MORE_UNITS = more_units(os.environ.get("XY_RAM_MORE"))


def ram_names(unit):
    """what of a unit runs from the RAM: RAM_SETS' and RAM_MORE's"""
    return RAM_SETS.get(unit, ([], []))[0] + MORE_UNITS.get(unit, ([], []))[0]


RAM_SECTION = ".c1_text.dsp"
ROOTS = re.compile(r"^(?:\w+_irq|fm1_fault_c|fm1_fatal_common|core2_job|plat_cpu2_run|plat_cpu2_wait|plat_cycles|"
                   r"boot_upkr)$")   # (the last four: upstream LOOM 4b22f80b's, the second core's hand-off once a block
                                     # and the boot's unpacker: kept -Os and whole, as an interrupt's code)
# the unity build's code outside SIZE_FILES that no interrupt reaches may be outlined (upstream LOOM 4b22f80b: the
# Bluetooth stack, USB, the platform's main loop), but not these: libc's mem* (the audio path's llvm.memcpy / memset
# become calls to them, which reachable() does not follow) and the flash driver (it programs the flash it runs beside)
KEEP_WHOLE = re.compile(r"^(?:memcpy|memset|memmove|memcmp|fl_\w+|fls_\w+)$")
DEF = re.compile(r"^(?:static\s+|inline\s+|const\s+|unsigned\s+|signed\s+|struct\s+\w+\s+|__attribute__\s*\(\(.*?\)\)\s*)*"
                 r"(?:void|int|char|float|uint\d+_t|int\d+_t|size_t|\w+_t)\s*\**\s*([A-Za-z_]\w*)\s*\(", re.M)
IR_DEF = re.compile(r"^define [^\n]*?@\"?([\w.]+)\"?\(", re.M)


ATTRS = re.compile(r"(?:__attribute__\s*\(\(.*?\)\)\s*)+")


def _past_parens(text, at):
    """the index just past the ')' matching the '(' at text[at]"""
    depth = 0
    for j in range(at, len(text)):
        if text[j] == "(":
            depth += 1
        elif text[j] == ")":
            depth -= 1
            if depth == 0:
                return j + 1
    return len(text)


def definitions(text):
    """the names of the functions a C file defines: a signature at column 0 (DEF) whose parameter list is followed,
    past any attributes, by a body ('{'), not by ';' (a declaration)"""
    code = re.sub(r"/\*.*?\*/|//[^\n]*", " ", text, flags=re.S)   # (comments out: a '(' in one would count)
    found = []
    for m in DEF.finditer(code):
        tail = code[_past_parens(code, m.end() - 1):][:200].lstrip()
        attrs = ATTRS.match(tail)
        if attrs:
            tail = tail[attrs.end():]
        if tail.startswith("{"):
            found.append(m.group(1))
    return found


def ir_bodies(ir):
    """name -> (header line, body text) of every function defined in the IR; name -> initialiser of every global"""
    funcs, glob = {}, {}
    for m in re.finditer(r"^(define [^\n]*\{)\n(.*?)^\}", ir, re.M | re.S):
        n = IR_DEF.match(m.group(1))
        funcs[n.group(1)] = (m.group(1), m.group(2))
    for m in re.finditer(r"^@\"?([\w.]+)\"? = ([^\n]*)$", ir, re.M):
        glob[m.group(1)] = m.group(2)
    return funcs, glob


def reachable(funcs, glob, roots=None):
    """everything the roots (the interrupts', or these) name, transitively (functions and globals)"""
    refs = {n: set(re.findall(r"@\"?([\w.]+)", b)) for n, (_, b) in funcs.items()}
    refs.update({n: set(re.findall(r"@\"?([\w.]+)", v)) for n, v in glob.items()})
    todo = [n for n in funcs if ROOTS.match(n)] if roots is None else list(roots)
    seen = set(todo)
    while todo:
        for r in refs.get(todo.pop(), ()):
            if r not in seen:
                seen.add(r)
                todo.append(r)
    return seen


def apart_names(funcs, glob, hot):
    """NOINLINE's functions of the unity build. A file with nothing in this build (backup.c without the backup) is
    passed over: none of its functions is in the IR. Any other name must be there, and be the main loop's alone"""
    ram = reachable(funcs, glob, [n for n, (h, _) in funcs.items() if " section " in h])
    out = set()
    for rel in NOINLINE.keys() - COLD.keys():
        names = set(NOINLINE[rel])
        if not names & set(funcs) and not set(definitions((SRC / rel).read_text())) & set(funcs):
            continue
        if gone := names - set(funcs):
            raise SystemExit(f"size_fns: NOINLINE: {rel} defines no {sorted(gone)}")
        if fast := names & (hot | ram):
            raise SystemExit(f"size_fns: NOINLINE: {rel}: an interrupt or RAM code reaches {sorted(fast)}")
        out |= names
    return out


def cold_helpers(funcs, glob, cold):
    """the unit's static functions that only its COLD ones call (and those that only they call, and so on), cold
    too: optimised at -O2 before being inlined into their cold caller, they came to it unrolled and expanded (a drum
    hit's set-up 17.6 KB, 3.8 KB without its models' at -O2). One a table or a hot function names is left alone"""
    refs = {n: set(re.findall(r"@\"?([\w.]+)", b)) for n, (_, b) in funcs.items()}
    named = {r for v in glob.values() for r in re.findall(r"@\"?([\w.]+)", v)}
    static = {n for n, (h, _) in funcs.items() if " internal " in h and n not in named}
    cold, more = set(cold), set()
    while True:
        add = {n for n in static - cold
               if (by := {c for c, r in refs.items() if n in r and c != n}) and by <= cold}
        if not add:
            return more
        cold |= add
        more |= add


def share_math(ir, cold):
    """fastmath.h's functions (fm_*) an o2 unit keeps out of line: one copy for all the units, as the linker keeps one
    linkonce_odr definition of a name (the same source, so the same code); a cold copy (built for size) and an -O2
    one apart (the function name + .cold or .o2)"""
    for n in set(re.findall(r"^define internal [^@\n]*@(fm_\w+)\(", ir, re.M)):
        new = f'@"{n}.{"cold" if n in cold else "o2"}"'
        ir = re.sub(rf"^define internal ([^@\n]*)@{n}\(", rf"define linkonce_odr hidden \1{new}(", ir, flags=re.M)
        ir = re.sub(rf"@{n}\b(?![.\w])", new, ir)
    return ir

def ir_type_split(text):
    """an IR list split at its top-level commas"""
    out, depth, cur = [], 0, ""
    for ch in text:
        depth += ch in "([{<"
        depth -= ch in ")]}>"
        if ch == "," and depth == 0:
            out.append(cur.strip())
            cur = ""
        else:
            cur += ch
    return [x for x in out + [cur.strip()] if x]


def ir_first_type(text):
    """the type a parameter starts with ([4 x float]*, %struct.x*, i32, void (i32)* ...)"""
    depth, i = 0, 0
    while i < len(text):
        ch = text[i]
        depth += ch in "([{<"
        depth -= ch in ")]}>"
        if ch == " " and depth == 0 and not text[i + 1:].startswith("("):   # (a function type: its parameters too)
            break
        i += 1
    return text[:i]


SIG = re.compile(r"^(?:define|declare) (.*?)@\"?([\w.]+)\"?\((.*)\)[^()]*$", re.M)
PARAM_ATTRS = {"noundef", "nocapture", "readonly", "readnone", "writeonly", "signext", "zeroext", "nonnull", "noalias",
               "returned", "inreg", "nofree", "immarg", "local_unnamed_addr", "unnamed_addr", "dso_local", "internal",
               "hidden", "fastcc", "ccc", "zeroext", "private", "linkonce_odr", "weak", "external"}


def fn_type(ir, name):
    """a function's type (ret (params)), from its define or declare line"""
    for m in SIG.finditer(ir):
        if m.group(2) != name:
            continue
        head = [t for t in m.group(1).split() if t not in PARAM_ATTRS and not t.startswith(("align", "dereferenceable"))]
        params = [ir_first_type(x) for x in ir_type_split(m.group(3))]
        if "..." in params or not head:
            raise SystemExit(f"size_fns: far call to {name}: a signature it cannot take ({m.group(0)[:80]})")
        return f"{head[-1]} ({', '.join(params)})"
    raise SystemExit(f"size_fns: far call to {name}: no define or declare")


def far_calls(ir, far, tag="far"):
    """each direct call that far(caller, callee) picks, through a pointer instead: a load of @far.callee (a global
    holding its address, so the code may sit anywhere) just before the call. The JieLi linker's direct calls reach
    4 MB (R_PI32V2_LONG_JUMP_23M2): not between the XIP window and the RAM"""
    funcs = ir_bodies(ir)[0]
    names = set(funcs) | {m.group(2) for m in SIG.finditer(ir)}
    used, n = {}, [0]

    def body(caller, text):
        def call(m):
            callee = m.group(3)
            if callee not in names or callee.startswith("llvm.") or not far(caller, callee):
                return m.group(0)
            if callee not in used:
                used[callee] = fn_type(ir, callee)
            n[0] += 1
            t = used[callee]
            return (f"{m.group(1)}%{tag}.{n[0]} = load volatile {t}*, {t}** @{tag}.{callee}, align 4\n"
                    f"{m.group(1)}{m.group(2)}%{tag}.{n[0]}(")
        return re.sub(r"^([ \t]*)((?:%[\w.]+ = )?(?:tail |notail )?call [^@\n]*?)@\"?([\w.]+)\"?\(", call, text, flags=re.M)

    def each(m):
        caller = IR_DEF.match(m.group(1)).group(1)
        return m.group(1) + "\n" + body(caller, m.group(2)) + "}"
    ir = re.sub(r"^(define [^\n]*\{)\n(.*?)^\}", each, ir, flags=re.M | re.S)
    for callee, t in used.items():
        ir += f"\n@{tag}.{callee} = internal global {t}* @{callee}, align 4\n"
    return ir


def ram_helpers(ir, names, more, stay):
    """RAM_MORE's functions (more), readied for ram_place: a helper of theirs (this file's, not in stay) that a flash
    function calls too gets a copy of its own for them (@"fn.more"), so the flash's callers keep their call of it:
    ram_place inlines a helper into every hot caller, which made synth_prepare 590 B longer"""
    funcs = ir_bodies(ir)[0]
    calls = {n: set(re.findall(r"call [^@\n]*@\"?([\w.]+)\"?\(", b)) & set(funcs) for n, (_, b) in funcs.items()}
    mine, todo = set(), list(more)
    while todo:
        for c in calls[todo.pop()] - set(names) - set(stay) - mine:
            mine.add(c)
            todo.append(c)
    away = set(re.findall(r"@\"?([\w.]+)", "\n".join(v for v in ir_bodies(ir)[1].values())))
    for n, (_, b) in funcs.items():               # (named outside: called by the flash or the older RAM code, or taken)
        if n not in more and n not in mine:
            away |= set(re.findall(r"@\"?([\w.]+)", b))
    both = set()                                  # (and what those call: the flash's copy needs it)
    todo = list(mine & away)
    while todo:
        n = todo.pop()
        if n not in both:
            both.add(n)
            todo += calls[n] & mine
    if not both:
        return ir
    to = re.compile(r'(call [^\n@(]*@)"?(' + "|".join(re.escape(x) for x in sorted(both, key=len, reverse=True)) +
                    r')"?(?=\()')

    def each(m):
        hdr, body = m.group(1), m.group(2)
        n = IR_DEF.match(hdr).group(1)
        own = to.sub(r'\1"\2.more"', body)
        if n in both:
            c = re.sub(r"^define (?:dso_local |internal |hidden |linkonce_odr )*", "define internal ", hdr, count=1)
            c = re.sub(r'@"?' + re.escape(n) + r'"?\(', f'@"{n}.more"(', c, count=1)
            c = re.sub(r" !dbg !\d+", "", c, count=1)
            return f"{hdr}\n{body}}}\n\n{c}\n{own}}}"
        return f"{hdr}\n{own if n in more or n in mine else body}}}"
    return re.sub(r"^(define [^\n]*\{)\n(.*?)^\}", each, ir, flags=re.M | re.S)


def ram_place(ir, names, inl, groups, marked, stay=(), cold=(), near=()):
    """the named definitions into section .ram_dsp; the inl ones, and whatever else this file defines that
    the placed ones call, always inlined (a group of their own), so the placed code calls only itself. stay: what they
    call that keeps its place in the flash; those calls, and any other across the line, go through a pointer.
    A helper the flash calls too, only from COLD functions (cold), is cloned for the RAM (@"fn.ram", always inlined)
    and the flash keeps its own copy as it was (upstream LOOM adc13b32): its cold callers call it, not a copy each.
    One a hot flash function calls stays always inlined everywhere, as before. near: other units' RAM code, called
    directly. marked: main()'s new attribute groups, each by the old one it comes from"""
    extra = {}
    funcs = ir_bodies(ir)[0]
    todo = [n for n in names if n in funcs]
    inl = set(inl)
    while todo:
        for c in re.findall(r"call [^@\n]*@\"?([\w.]+)\"?\(", funcs[todo.pop()][1]):
            if c in funcs and c not in names and c not in inl and c not in stay and not c.startswith("llvm."):
                inl.add(c)
                todo.append(c)
    if names:                                     # (a unit with no RAM_FAR may still be called into from its flash:
        ram = set(names) | inl                    # efx.c's slot_render calls wow_run; the same pointer for both ways)
        ir = far_calls(ir, lambda a, b: (a in ram) != (b in ram) and b not in near and
                       (a in names or b in names or a in inl))
    by = {}                                       # each inl helper's callers (or naming globals) outside the RAM set
    for n, (_, b) in ir_bodies(ir)[0].items():
        if n not in names and n not in inl:
            for c in set(re.findall(r"@\"?([\w.]+)\"?", b)) & inl:
                by.setdefault(c, set()).add(n)
    named = {r for m in re.finditer(r"^@[^\n]* = [^\n]*$", ir, re.M) for r in re.findall(r"@\"?([\w.]+)", m.group(0))}
    shared = {c for c, f in by.items() if f <= set(cold) and c not in named}
    if shared:
        alt = "|".join(re.escape(s) for s in sorted(shared, key=len, reverse=True))
        to_ram = re.compile(r'(call [^\n@(]*@)"?(' + alt + r')"?(?=\()')
        ram_call = r'\1"\2.ram"'

        def clone(m):                             # the RAM's copy, after the flash's (the same body, its calls the
            hdr, body = m.group(1), m.group(2)    # RAM's too); a placed function's or a RAM-only helper's calls to it
            n = IR_DEF.match(hdr).group(1)
            if n in shared:
                c = re.sub(r"^define (?:dso_local |internal |hidden |linkonce_odr )*", "define internal ", hdr, count=1)
                c = re.sub(r'@"?' + re.escape(n) + r'"?\(', f'@"{n}.ram"(', c, count=1)
                c = re.sub(r" !dbg !\d+", "", c, count=1)   # (one definition a DISubprogram)
                return f"{hdr}\n{body}}}\n\n{c}\n{to_ram.sub(ram_call, body)}}}"
            if n in names or n in inl:
                body = to_ram.sub(ram_call, body)
            return f"{hdr}\n{body}}}"
        ir = re.sub(r"^(define [^\n]*\{)\n(.*?)^\}", clone, ir, flags=re.M | re.S)

    def place(m):
        line = m.group(0)
        n = IR_DEF.match(line).group(1)
        if n in shared:
            return line                           # (the flash's copy: its own group, as the other flash code's)
        if n in inl or n.endswith(".ram") and n[:-4] in shared:
            g = re.search(r" #(\d+) ", line).group(1)
            if g not in extra:
                extra[g] = 1 + max([int(x) for x in groups] + [n for d in marked for n in d.values()] +
                                   list(extra.values()))
            line = line.replace(f" #{g} ", f" #{extra[g]} ", 1)
        if n in names and " section " not in line:
            head, dbg, sub = line[:-1].rstrip().partition(" !dbg ")   # (a build with line tables, tools/heat_map.py's:
            line = f'{head} section "{RAM_SECTION}"{dbg}{sub} {{'      # the section comes before the metadata)
        return line
    ir = re.sub(r"^define [^\n]* #\d+ [^\n]*\{$", place, ir, flags=re.M)
    # (a cold or a kept helper's new group: its attributes come later; its old ones)
    back = {str(v): k for d in marked for k, v in d.items()}
    for g, new in extra.items():
        src = groups[back.get(g, g)]
        src = " ".join(a for a in src.split() if a not in ("noinline", "minsize", "optnone", "inlinehint", "nooutline"))
        ir += f"\nattributes #{new} = {{ alwaysinline nooutline {src} }}\n"
    return ir


def main(src, dst, unit=None):
    ir = Path(src).read_text()
    if os.environ.get("XY_SIZE") == "0":
        Path(dst).write_text(ir)
        return 0
    funcs, glob = ir_bodies(ir)
    if unit:
        names, hot = set(COLD[unit]), set()
        missing = names - set(funcs)
        if missing:                   # renamed or gone: the list is out of date
            raise SystemExit(f"size_fns: {unit} defines no {sorted(missing)}")
        names |= cold_helpers(funcs, glob, names)
        if unit == "dsp/hybrid.c":
            # The tuning loop visits every partial each chunk. Keep its small helpers eligible for inlining
            # without pulling the pitch and setup math out of the size pass or changing RAM placement.
            names -= {"hyb_tune", "hyb_tail_move", "hyb_level_turn", "hyb_dead", "hyb_stage", "hyb_e1", "hyb_e2",
                      "hyb_zget", "hyb_crot", "hyb_srot", "qm_renorm", "fm_maxf", "hyb_hold", "hyb_hgain_at", "hyb_rate",
                      "qm_sqrt", "qm_rsqrt", "qm_exp", "qm_cx_exp", "qm_db2lin", "qm_exp2", "fm_clampf"}
    else:
        hot = reachable(funcs, glob)
        names = {fn for rel in SIZE_FILES for fn in definitions((SRC / rel).read_text())}
    pick = {n for n in names & set(funcs) if n not in hot and " section " not in funcs[n][0]}

    # each picked definition gets its own attribute group: the old one plus minsize
    groups = dict(re.findall(r"^attributes #(\d+) = \{ (.*) \}$", ir, re.M))
    nxt = max(map(int, groups)) + 1 if groups else 0
    made, kept, apart = {}, {}, {}
    alone = set()
    if unit:                          # what the unit's other code calls, or other units: functions of their own. The rest
        far = {*RAM_FAR.get(unit, ()), *MORE_UNITS.get(unit, ([], []))[1]}   # of COLD goes into its cold callers
        fast = set(funcs) - pick | set(ram_names(unit)) | far
        called = {r for n in fast & set(funcs) for r in re.findall(r"@\"?([\w.]+)", funcs[n][1])}
        called |= {r for v in glob.values() for r in re.findall(r"@\"?([\w.]+)", v)}
        alone = {n for n in pick if n in called or n in fast or " internal " not in funcs[n][0] or
                 ONE_COPY.match(unit)}
        alone |= set(NOINLINE.get(unit, ()))
        if gone := alone - pick:
            raise SystemExit(f"size_fns: NOINLINE: {unit} builds no {sorted(gone)} for size")
    else:
        alone = apart_names(funcs, glob, hot)

    def mark(m):
        nonlocal nxt
        n = IR_DEF.match(m.group(0)).group(1)
        g = m.group(1)                # (not picked: kept as it was, nooutline -- in an o2 unit its hot code)
        if (not unit and n not in pick | alone and n not in hot and " section " not in m.group(0) and
                not KEEP_WHOLE.match(n)):
            return m.group(0)         # (the unity build's main-loop code outside SIZE_FILES: -Oz, outlined as it is)
        table = apart if n in alone else made if n in pick else kept
        if g not in table:
            table[g] = nxt
            nxt += 1
        return m.group(0)[:m.start(1) - m.start(0)] + str(table[g]) + m.group(0)[m.end(1) - m.start(0):]
    ir = re.sub(r"^define [^\n]* #(\d+) [^\n]*\{$", mark, ir, flags=re.M)
    key = unit or "unity"
    more, far = MORE_UNITS.get(key, ([], []))
    other = {n for u in {*RAM_SETS, *MORE_UNITS} - {key} for n in ram_names(u)} - set(funcs)   # (a static of the same
                                      # name is this unit's own: h1_dsp.h's onepole_k)
    if more:
        if gone := set(more) - set(funcs):
            raise SystemExit(f"size_fns: {key} defines no {sorted(gone)}")
        ir = ram_helpers(ir, ram_names(key), more, {*far, *RAM_FAR.get(key, ())})
    if unit in RAM_SETS or more:
        ir = ram_place(ir, ram_names(key), RAM_SETS.get(key, ([], []))[1], groups, (made, apart, kept),
                       [*RAM_FAR.get(key, ()), *(far if more else ())], pick, other if MORE_UNITS else ())
    if unit:                          # a call from this unit's flash into another unit's RAM code (synth.c's hy_run
        mine = set(ram_names(unit))   # into hybrid.c's): a pointer
        ir = far_calls(ir, lambda a, b: b in other and a not in mine, "farx")
    elif not unit:                    # (local fork) the unity build's calls into the RAM code above
        ram = {n for u in {*RAM_FAR, *(u for u in MORE_UNITS if u != key)} for n in ram_names(u)}
        here = {n for n, (h, _) in ir_bodies(ir)[0].items() if 'section ".c1_text' in h or 'section ".ram_text' in h}
        ir = far_calls(ir, lambda a, b: b in ram and a not in here, "farx" if more else "far")
    if unit:
        ir = share_math(ir, pick)
    for g, new in [*made.items(), *apart.items()]:
        a = groups[g] if "optsize" in groups[g].split() else "optsize " + groups[g]
        if new in apart.values() and "noinline" not in a.split() and "alwaysinline" not in a.split():
            a = "noinline " + a           # (inlined, a cold function would take its hot caller's code with it; an
                                          # always_inline one is a single instruction's wrapper: the BSP's fm1_fpu.h)
        ir += f"\nattributes #{new} = {{ minsize {a} }}\n"
    for g, new in kept.items():
        ir += f"\nattributes #{new} = {{ nooutline {groups[g]} }}\n"
    Path(dst).write_text(ir)
    if unit:
        print(f"size: {unit}: {len(pick)} functions built for size")
    else:
        print(f"size: {len(pick)} main-loop functions built for size; {len(names & set(funcs) & hot)} in those "
              f"files reachable from an interrupt keep -Os")
    return 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:4]))
