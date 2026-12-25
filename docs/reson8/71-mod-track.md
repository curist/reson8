<!-- SPDX-License-Identifier: MPL-2.0 -->
# 71 — Landing 6: the MOD track

**Status: done 2026-12-05 on branch `landing-6-mod` (`44a333e8`..`d1b5788b` off `main` `7e540d8b`, then these records);
reviewed (the final review, its fix wave and re-review, and a merge-prep review); merged into `main` with these records.
Unit 1 runs it (MOD stays on unit 1).** Design: the
spec; plan: the plan;
the programme's row: [53](53-upstream-capability-programme.md); the port's record: [SYNC](../upstream/SYNC.md) "Landing
6". The unit's runs and installs are in the workspace memo (`../../../FM1-HISTORY.md`, 2026-12-05), not here.

Upstream LOOM's MOD as it stands at `0c03d2b`, ported as close to its code as the tree allows (the owner's rule,
2026-12-04): the same names, structures, field layouts and function boundaries, adapted only at the seams below. MOD is
control-rate sequencer logic through the lock path, once a block; nothing of it runs in `voice_chunk` or in RAM code.

## 1. What shipped

- **The data** (`b9038013`; LOOM `118ed9c`, `63da01e`, `cb24f02`, `50fa4c3`). Upstream's `pattern.h` block: `AUX_MOD`
  (13, the track's number in `proj.trk_sel` alone), `MOD_BIT` (10, its mute bit), `LANE_MOD`, `MODT_MST`, `NMODL` 8,
  `modpat_t`; `patterns_t` ends `mod[8]` and `scene_mod[32]` (48 B). A MOD lane is a pool lane, so MOD and the p-locks
  share the project's 96. `pattern.c`'s `modpats_init`, `mod_lanes`, `mod_lane_find`, `mod_lane_add`,
  `mod_lane_retarget`. The store's rule (§3), `settings_valid` keeping `trk_sel == AUX_MOD`, `patterns_clamp`'s MOD
  branch, the host's data words, the dump's MOD lines.
- **The playing** (`ea661b22`; `118ed9c`, `ce0514d`, `50fa4c3`, `8e49f3f`). `mod_tick` a sixteenth after the riser's plan,
  `mod_update` a call before the lock ramps, a glide's curve (the five shapes, `lane_curve`'s float branch) once a block;
  a pattern lock waits under a lane (`mod_owner`) and comes back (`mod_under`); a hand on a knob takes the target until
  the lane's next value (`seq_mod_hand`, the queue of 4); a scene's MOD pattern, carried across scenes that pick the same
  one; the mute.
- **The engine** (`ff480372`; `118ed9c`). The master's values through `s_lock`, held while the second core has the master
  (`mst_modm`/`mst_modv`) and given after its keys (since the data-centric render's step 2b: `mst_write_val`, queued
  with the keys in one event-ordered queue while a master is pending); Master FX's knobs reach its slot (S7); the hands from `apply_param`
  and `C_MASTER`.
- **The targets** (`9a9d2b17`; `b7681e5`, `cb24f02`, `fdfddc0`, `fdb18f4`). Upstream's `mod_target_ok` and its pickers,
  with "a target nothing reads is excluded" (S10, S10b) and our slot pages' words (S28); the walk (§5); `kitslots.py`'s
  MOD cases.
- **The page** (`160c2e9f`; `b7681e5`, `2a7a649`, `867b8aa`, `50fa4c3`, `3574aca`, `e8292bc`, `59d5eef`). `P_MOD`,
  "Lanes", the 33rd page (64-bit page masks); Arrange's `MD` row and black key 11; Arrange's KNOB 4 "MOD PAT"; the keys,
  LEDs and reader lines; `U_MOD` (§4); `mod_drawn`, the frame's copy, and the band lint's five names (S27).
- **The SEL list, LEARN and REC** (`f0f84675`, fixed by `0277b267`, `cb54917a`; `b7681e5`, `cb24f02`, `30032b4`,
  `59d5eef`). "lanes", "this lane", "new lane"; ADD LANE, LEARN and LEARN TARGET from a knob turned by hand (`cc_hand`; a
  CC does not learn); REC writing a lane while playing, a take one undo.
- **Undo and the lane drop** (`62522546`..`fedff206`): §4.
- **MOD VIEW for the lanes** (`9767d346`, `ed90fda2`; `2a7a649`, `5a5942c`, `867b8aa`, `fdfddc0`). A knob a lane holds
  shows the value playing with a tick at its own, on its page, the Master and Master filter pages (`mod_shown`, 5b's
  carry), a slot's picture and Mix; the hand takes over from the value playing and its undo returns the knob's own value.
- **The manual** (`b83a70b8`; `4498eb1`, `82a0fb4`, `bc9b433`, `4de2234`). Upstream's paragraphs with our pages,
  targets, undo and lane drop; `screen-mod.png` and the Arrange screenshot from our screens.
- **The final review's fixes** (`bbcd9a4f`, `2fbbf896`, `56d3e3d5`) and the merge prep (`e196e6ba`, `d1b5788b`): §9.
- **songkit's MOD and a demo song** (`15f62e3c`, `af5f64cf`): §12.
- **The undo guard fails the run** (`44a333e8`, the landing's first commit): a scenario that marks a saved change with
  no undo stage fails, not only the three that assert `dirtywarn` (a recurring failure made a rule).
- Two of `main`'s fixes, picked into the branch because they meet MOD's ranges: `17ad4874` (`33aa3ec6`, `lock_range`;
  MOD's clamp routed through it by `12a1dcb0`) and `d56dcde3` (`ac7a318e`, `aux_top`): §10.

## 2. The seams

Every difference from upstream's MOD at `0c03d2b`. S1-S27 are the spec's §3; S10b and S28-S39 were rulings in the
landing's ledger and are rows of the spec's §3 table now too, so a later sync reads all of them in one place. Task 11's
function diff (every MOD function and every hook's MOD lines, both trees) found no other. S40 came after the landing (owner,
2026-12-06), in both tables.

| # | What | Why | Where |
|---|---|---|---|
| S1 | PATT: `RAW_LEN` or upstream's `RAW_LEN31` prefix; any other length refused with no slot | §3 below | `project.c` `load_stream`, `project_load`; `RAW_LEN31`, `mod_last` assert |
| S2 | `settings_valid` keeps `trk_sel <= AUX_MOD` | ours refused the whole settings (upstream's `63da01e`) | `project.c` `settings_valid` |
| S3 | `patterns_clamp`'s MOD branch before our drop | `lane_top` is slices' | `project.c` `patterns_clamp` (with S36) |
| S4, S5 | `lock_put` without `SL_CUSTOM`; `lane_gone` without `lane_is_cuts` | no slices | `seq.c` `lock_put`, `lane_gone` (with S30) |
| S6 | pattern ramps' `hold` by our `udiv100` | landing 3's codegen | `seq.c` `apply_locks` |
| S7, S8 | Master FX's values through `mst_slot_set()`, directly and in the drain after our `c2_tail` and late start; one helper `mst_slot_par()` holds the two bounded ranges for `s_lock`, the drain and `C_MASTER` | our `master_set` leaves the slot to the engine; our master runs a tail on the second core | `engine.c` `s_lock`, `mst_finish`, `mst_slot_par` |
| S9, S10 | our choice ids; a target nothing reads excluded | our slot ids; spec §7 | `pages.c` `mod_target_ok` |
| S10b | a kit key's knobs on a non-kit; a kit's porta, volume, filter envelope, low cut | the walk found no reader | `pages.c` `mod_target_ok` |
| S11 | the master's slot map, `mst_base` | landing 5a | `pages.c` `mod_knob_v`, `mod_page_param` |
| S12 | MOD VIEW's slow rate in Q8 | our guard | `pages.c` `MV_SLOW` |
| S13 | `ui.in.*` paths | our input state | `pages.c` `knob_target`, `mod_knobs`; `ui.c` editors |
| S14, S15 | 64-bit page masks; `P_MOD` after `P_STATUS` | the 33rd page | `pages.c` `PG`, the enum |
| S16 | `MD` row inks | our Arrange rows | `pages.c` `draw_arrange` |
| S17 | `P_MOD` in our keys-on-time exclusion (`e8292bc`'s, in our form) | our `key_plays` | `ui.c` `key_plays` |
| S18, S19 | `mod_tick` after our `riser_plan`; `mod_new` in our `do_start` | the same order; loop a change restarts MOD | `seq.c` `six_tick`, `do_start` |
| S20 | `draw_master`, `draw_mfilt` through `mod_shown(MODT_MST, …)` | 5b's carry | `pages.c` |
| S21 | `scenemute` on our `hnum` loop | ours | `host.c` |
| S22 | `U_MOD`, a kind of its own | owner, 2026-12-04 | `ui.c` `undo_regs`, `undo_mod`, `mod_lanes_get/set`, every editor |
| S23 | a sound taking a synth track drops its MOD lanes whose knob changes meaning, in `U_XL` | owner, 2026-12-04 | `ui.c` `xl_dead`, `x_locks_drop` (with S35) |
| S24 | the dump prints MOD | ours | `dump.c` |
| S25 | the manual with our facts | ours | `docs/MANUAL.md` (with S38) |
| S26 | `migrated` not ported | one format here | — |
| S27 | `mod_drawn`, the frame's copy; the band lint | banded pages tear | `pages.c` `mod_drawn_take`, `mv_take`; `tools/lint_band_reads.py` |
| S28 | a slot's knobs by our slot page's words; FX I/II's page 2 a list; `kmod` through `mod_knob_v`; `slot_seen` | our `tp_info_par` misnames them; our picture reads `slot_get` | `pages.c` `mod_slot_pg`, `slot_knob_v`, `mod_target_ok`, `mod_knob_v`, `kmod`, `slot_seen` |
| S29 | a lane's value sent again after `C_ALL`, `C_FX` or the master's all-again; `engine_master_all` | §9 (I1, N1) | `seq.c` `seq_mod_resend`; `engine.c` `C_ALL`, `C_FX`, `C_MASTER`'s `b`, `engine_master_all`; `ui.c` U_MASTER's apply; `project.c` `project_apply` |
| S30 | `lane_gone` matches the record's target and parameter, not the generation alone | §9 (merge prep). **A later sync must not revert it**; `loadlanes.xy` is its test | `seq.c` `lane_rt_trk`, `lane_gone` |
| S31 | the kind's slice while MOD is picked | our input slices | `ui.c` `track_select` |
| S32 | `PAGES[P_MOD]`, `mod_preset`; `page_knobs` falling through to MOD VIEW's lines | our page table | `ui.c` `PAGES`, `mod_preset`; `pages.c` `page_knobs` |
| S33 | refusals before the undo stage; `mod_learned` returns int; the scene edits' undo order | our history drops an empty stage | `ui.c` `mod_add`, `mod_retarget`, `mod_learned`, `scene_go`, `act_paste_scene`, `act_clear_scene`, `arrange_knob` |
| S34 | the REC take's staging; REC's step read once under `plat_lock`; `take_stage` | a take one undo; a takeover undoes to the knob's own; a tear fixed | `ui.c` `mod_knob`, `undo_run`, `rec_begin`, `take_stage`, `set_tp`, `master_to`, `knob` |
| S35 | `lane_alloc_at`; `gen` as pool index in undo images; `U_XL`'s image locks first, MOD lanes in the room left | lanes back in place; a sound change's undo keeps its locks (I2) | `pattern.c` `lane_alloc_at`; `ui.c` `xl_room`, `xl_mod_in`, `undo_regs`' and the apply's `U_XL` |
| S36 | `mod_lo`/`mod_hi` and S3's clamp through `lock_range`; refused targets dropped at load | `tp_info_par` misreads FX tracks; the walk's rule | `pages.c` `mod_lo`, `mod_hi`; `project.c` `patterns_clamp`, `lock_range`, `aux_top` |
| S37 | `cv_blit(0, MAIN_Y)` for `main_blit()`; `draw_mod`, `draw_master` `noinline`; `mod_drawn_take` under `plat_lock`; `NPAGES <= 64`, `NLANE <= 255` asserts | no `main_blit` here; the stack check's tables; one moment | `pages.c` `draw_mod`, `draw_master`, `PG`; `ui.c` `mod_lanes_get` |
| S38 | three refusal texts shortened; the manual's CC sentence | our header; upstream's code sends a MIDI track's CC knob | `ui.c` `mod_add`, `action_run`; `docs/MANUAL.md` |
| S39 | host words of ours | tests of our seams | `host.c` |
| S40 | the lane ALGORITHM picks on Lanes is not said; the reader reads the page again on a lane change | the page names the lane; the alert said it again | `ui.c` `track_step`, `sp_trk_sig`; `modtrack.xy` |

Not seams, upstream's behaviour kept: a pattern shortened mid-glide finishes the glide's step, then wraps (ruling, Task
3); master knobs show no red dot with MOD VIEW off; the hands' queue keeps 4 distinct targets a block, a 5th dropped
(pinned by `seq_test` `t_mod_hand_cap`); a slot's mix taken while the slot is off.

## 3. The store

**PATT carries the whole struct.** MOD's 48 B are `patterns_t`'s last, as upstream's: a save writes `RAW_LEN`, 48 B
longer before packing (empty, `mod[]` packs to a few bytes and `scene_mod[]` to a run of zeros). A load accepts `RAW_LEN`
or `RAW_LEN31` (`offsetof(patterns_t, mod)`): a `RAW_LEN31` PATT loads with `modpats_init`, an empty MOD track, which is
upstream's prefix rule kept as the bare-minimum fallback. **A PATT of any other length is refused with no slot**
("OLD FORMAT", `proj_slot` `NPROJ`, never written over), decided by length before any decompress and never through the
torn-save path. The reason, plainly: backward compatibility is not a feature, but a project must never silently open
empty and then be written over, and a bisect across a length change is the likely way to meet one. A torn save keeps a
known length and fails its CRC, so it still takes the previous copies. **`PROJ_FORMAT` is unchanged**; `PROJ_OWN` (5),
`SETG_RESERVE` and `unknown_section` too; no converter; upstream's `migrated` not ported (S26). The rule is in
[54](54-store-rules.md).

**The limit that remains**: a build older than landing 6 reading a project this build saved meets a length it does not
know and runs its own torn path (the slot opens empty and stays owned). Nothing here can change an older build; the
store's backup (`make backup`, before any install) is the safety there, and a song crosses a format change as a score
(54). The unknown-length refusal fires whether PATT's entry agrees with object 0's header or not: an unknown length in
either (a corrupt store) is refused the same way (`patt_len_known`; closed 2026-12-09, `store_migrate`'s
`mod_unknown_dispute_case`).

Tests: `store_migrate_test.py` (each store written by this build's host; `pattlen N` makes the next save's PATT `N`
bytes): the round trip, a `RAW_LEN31` PATT with an empty MOD track, `RAW_LEN31 + 1` refused with the slot's objects
byte for byte after a save attempt, a torn save taking the previous copy, the clamp case (stray bits, a param past
`NTP`/`NMS`, values past the range, lanes on refused targets dropped); `modsave.xy`; a project saved with MOD picked
opens with MOD picked.

## 4. Undo, and a sound taking a track

**`U_MOD`, a kind of its own** (S22). `r[0]` is `mod[]` and `scene_mod[]` together (48 B,
contiguous by upstream's layout, asserted); with `k.n`, `r[1]` is MOD pattern `k.pt`'s lanes as an `UNDO_IMG` image
(`mod_lanes_get`/`mod_lanes_set`, each lane's target and shape kept, put back at its pool index by `lane_alloc_at`).
Every MOD edit that marks dirty opens one: the Lanes keys and knobs, PRESETS, every SEL action, LEARN and LEARN TARGET,
a REC take (one stage held over the take), the scene's MOD pattern from Lanes and Arrange, a scene made, pasted or
cleared (joined above `U_ARR`). LEARN is one undo (the knob's own stage joined to the lane's); a knob taken over from a
lane undoes to its own value, LEARN armed or not (`take_stage`). The banner reads "MOD P<n>". `UH_BYTES` is unchanged
(5,076 B; `U_MOD`'s largest stage, 1,800 B, is under `UNDO_STAGE_MAX`'s largest term). `modundo.xy` runs every edit,
undoes and redoes each byte for byte (`expect snap`) and expects `dirtywarn 0`; `modtake.xy` the takes; `modknobs.xy`
the takeover.

**The lane drop** (S23). A sound taking a synth track (an engine change, a preset, a sound pasted)
drops the MOD lanes on that track whose knob changes meaning (`xl_dead`'s rule, as a lock's), in the same `U_XL` stage
as its locks; one undo brings the sound, the locks and the lanes back. FX I, FX II and Master FX picking another effect
drop nothing, as upstream's: a lane keeps its knob's place and moves the new effect's knob there (S29 keeps it moving).
**`U_XL`'s image** (S35, final review I2) holds the tracks' locks first (more than 25: no stage, as before landing 6),
then the MOD lanes in the room left, so a sound change's undo keeps its locks whatever MOD lanes the track has. The limit:
a dropped MOD lane past the room is not restored (`modxl.xy` (4): 18 locks and 8 dropped lanes bring back 7).

Limits of the history, stated rather than changed: a group holds two stages, so a REC take across a scene change to
another MOD pattern is two undos; undoing the clear of the playing scene does not restore the playing scene (pre-existing,
§10).

## 5. Targets: the walk's rule and its waivers

`mod_target_ok` is upstream's with S9, S10, S10b and S28. **The rule is "a target nothing reads is excluded"**: a lane on
a knob whose lock reaches no reader moves nothing, and LEARN would take it without a word. Out: the choices (upstream's),
`TP_CHAN`, `TP_BRAIN`, a player's knobs (`TP_PLAYER..TP_AP4`, `TP_RUP`), `TP_BEND`, `TP_O2FINE`; on a kit its sends, its
track LFO (`TP_LTYPE..TP_LX2`), `TP_PORTA`, `TP_VOLUME`, `TP_FA..TP_FR`, `TP_HPF`; a kit key's knobs on a track that is
not a kit; on a MIDI track every knob but its eight CCs; the master's type, pump source and accent; COND, THROW, WEAVE.

**The guarantee is a test**, `tests/host/mod_targets_test.py` (`make test`'s `mod-targets`), on the host word
`modtargets`: every track kind (a synth on each of our six engines, a kit, a MIDI track, FX I with a delay, FX II with a
plate, the master with a chorus; COND, THROW and WEAVE have no target) × every page `mod_pages` offers and every knob
LEARN reaches.
- **Rule 1**: every exclusion and every `PK_NAMES` knob is refused; every target taken is found by `mod_locate`, except
  the `LIST_ONLY` ones (taken, on no page knob, reached by LEARN through a SEL row): Insert 2's chorus width
  (`TP_I2X1`), FX I's delay fine (`TP_E2`), FX II's plate damp (`TP_E4`), the master's release and level (13, 15) and
  Master FX's extras (17-20).
- **Rules 2 and 3**: each target taken gets a lane at its lo and at its hi; the value must arrive where something reads
  it (`liveT.P`, `eparT.P`, `mlive.KEY`, a MIDI CC out), and for the synth, kit and FX kinds the two renders must differ.
- **`WAIVED` is empty.** Setups a script can make (an LFO's depth on, a filter type, a kit key's filter, a short shaker,
  pulse's osc 2, frames' scan envelope, pm's index fall) make every target audible in one bar. A stale `WAIVED` or
  `LIST_ONLY` entry fails.
- Result: 11 kinds, 454 targets taken, 908 lane runs, 431 checks, 0 failed.

The kit and MIDI rows depend on the track's engine, as `tp_info_par` does; a lane made on a synth and left on it after
the track became a kit or a MIDI track is dropped by S23 when its knob changes meaning, and otherwise plays into a knob
nothing reads, as a lock does.

## 6. The budget, against Task 0

`BASE` is `7e540d8b` (built in a scratch worktree for Task 11); the final tree is `d1b5788b`, build `F61ACCA5`.

| | `BASE` | Final | Change | The spec's expectation |
|---|---|---|---|---|
| Image | 565,912 B | 587,160 B | +21,248 B (MOD alone +21,116 B: the two picks carry +56 and +76) | +13 to +19 KB: **over by ~2 KB**, accepted (the Lanes page and SEL list are 14.7 KB of it, and the undo and REC-take work grew past §4.1's estimate); the app slot (597,948 B) keeps 10,788 B |
| Free SRAM | 42,560 B | 42,280 B | -280 B | ~180-250 B, free ≥ 42,300 B: **20 B under the floor**, accepted (upstream's `mod_drawn` and `mv_snap` fields kept whole, ~26 B of linker packing); the 8,192 B gate untouched |
| RAM code | 30,160 B | 30,160 B | 0 | 0 |
| `UH_BYTES` | 5,076 B | 5,076 B | 0 | unchanged |
| `patterns_t` / `seq_t` / `ui` | 71,572 / 8,616 / 528 B | 71,620 / 8,664 / 536 B | +48 / +48 / +8 | 48 / ~48 / 8 |
| `dsp_hash` | 672 cases | 672 cases, 0 differ or gone, 0 new | — | 672 / 0 / 0 new |

Stacks (the fix wave's tree): main 7,296 of 12,288 B, interrupt 3,848 of 5,120 B, the second core 2,072 of 2,560 B. 172
scenarios run under the undo guard. Image by task: the data +352, the playing +3,792, the engine +320, the targets -20, the
page +9,280, the SEL list and REC +5,424, REC's fixes with undo and the lane drop +544, MOD VIEW +880 and its fix +168,
then the manual, the final review's fixes and the merge prep's.

**`lane_count`s** (each score to its first `tap PLAY`, then `expect lanes`): ramps 32, arcade 7, funk_strut 6, dusk_dub 3,
paper_lantern 3, slow_tide 3, dust 2, and 0 for engines_song, glass_tide, harbor, mirrorball, porchlight,
rubber_squelch, sugarglass, underpass and whale; the stress pattern adds 8; long_exposure holds 16. Unit 1's backups
could not be counted: their older slots read "an older project format" since 2026-12-02 (slot 3's song comes from its
score, `rubber_squelch.py`).

The host's model (`LOOM_WORK`, instruction counts, never a hardware claim): MOD idle 46.4 against `BASE`'s 46.4-46.5 on
harbor; the stress pattern about +2.0 points of mean over the chorus alone, the worst block unchanged.

## 7. The unit

On unit 1 at 320 MHz, `load_probe --song`, 60 s a run; the figures are the workspace memo's
(`../../../FM1-HISTORY.md`, 2026-12-05), the bar the owner's (spec §11.1: landing 4's form, no under-runs with the
stress pattern, idle MOD within the parent's spread).

- **The parent** (`90A601A3`, `main`'s code at `7e540d8b`): harbor 58.00, whale 57.74, rubber_squelch (slot 3's song)
  52.53 `aud all`.
- **MOD idle** (the branch at `56d3e3d5`, harbor with no MOD pattern): 58.29.
- **The stress pattern** (spec §11.1 (b): a chorus on the master and eight smooth lanes a sixteenth a step on two
  synths' cutoffs, a kit key's cutoff, FX I's first knob, Master EQ low, the drums' filter, Master FX's amount and
  Master out), three runs each: harbor 72.04-72.07, whale 70.42-70.44, rubber_squelch 66.84-66.85. Drops 0, guard 0,
  no crash, in every run. **The bar is met.**
- **Controls** on harbor, against MOD idle: the chorus alone +7.1 (Master FX's cost, not MOD's); the chorus and four
  track lanes +1.5 over the chorus; the stress pattern's lanes without the chorus (seven: Master FX's amount has no
  effect to move) +6.8, of which the mix's share +3.2, the sequencer's +1.9 and the master's +1.1.

Unit 1 kept the branch; its store is the run's first backup with long_exposure in slot 4.

## 8. The owner's decisions

2026-12-04, in the design:
1. **The store**: upstream's prefix rule as the bare-minimum fallback, an unknown length refused with no slot,
   `PROJ_FORMAT` not bumped, `migrated` not ported (§3).
2. **Undo covers MOD, and a sound change drops MOD lanes as it drops locks** (§4).
3. **The CPU bar is landing 4's form** (§7).

During the landing: slot 3's song is `tools/demos/rubber_squelch.py` (2026-12-04); fix the FX lock clamp on `main` and
pick it here (2026-12-04); tighten the conductor's lock ranges on `main` and fix the pre-existing issues one by one after
it (2026-12-05); the unit run's slots 4-8 (2026-12-05). **MOD stays on unit 1, and the landing is merged** (2026-12-05).

## 9. The final review, and the merge prep

The final review (over `7e540d8b..b83a70b8`) found two Important issues; a fix wave and a re-review closed them, and the
merge prep closed what the re-review and the cherry-pick found.

- **I1, S29: a lane's held value lost on a fresh write of its target.** `C_ALL` (a sound, an effect picked, an undo, a
  load) clears a track's locks and `lock_put` sends only a change, so a lane on a kit or FX knob lost its value. The fix
  wave found two more holes: `C_FX` (every FX I/II knob turn rewrites `E1..E4`) and the master's undo, which sent 25 hands
  into a queue of 4. Fix (`bbcd9a4f`): `seq_mod_resend` sends each owned lane's value again at once through the sink;
  `engine_master_all` writes every master value with no hand (`C_MASTER`'s spare `b`). `modresend.xy`; the host's
  `emst.NAME` reads the engine's master value.
- **I2: a sound change's undo lost its locks** once `U_XL` counted the track's MOD lanes toward the image's 25. Fix
  (`2fbbf896`): locks first, MOD lanes in the room left (S35). `modxl.xy`.
- The minors taken (`56d3e3d5`): refused targets dropped at load, REC's read under `plat_lock`, a stale comment, the two
  asserts, `mod_learned`'s comment, the hands' cap pinned. Two minors named upstream's behaviour wait (m2, m5).
- **N1: a stale value for one block after a sound change or load** (the re-review): the resend sent a lane the UI had
  just dropped, a stray CC 74 on a MIDI track. Fix (`e196e6ba`): a lane is sent only while `lane_gone` says it is there
  and its target is the one read. `modresend.xy` (6), (7).
- **S30: a load could leave the old target at its MOD value** (found fixing N1; upstream's too). The loaded project's
  lane took the same pool slot and generation, `lane_gone` compared the generation alone, and the stop let go of the new
  lane's knob: a synth's cutoff stuck at the old lane's 30, a MIDI CC never went back to the knob's 64, and a pattern's
  lock did the same. Fix (`d1b5788b`): `lane_gone` also matches the record's target and parameter, the one identity rule
  for `apply_locks`, `mod_under`, `mod_read`, `mod_plan` and the resend. Control rate, no RAM. **A departure from
  upstream on purpose; a later sync must not revert it.** `loadlanes.xy` (a MOD lane on a synth and on a MIDI track, a
  pattern's lock) fails without it.

The merge-prep review (over `56d3e3d5..d1b5788b`) found it ready to merge; its minors are §11's, and the stale comment
at `mod_lo`/`mod_hi` is fixed (`9400d6f8`).

## 10. Pre-existing issues found

| Issue | Status |
|---|---|
| A lock on FX I/II clamped by the hybrid's ranges at load (`tp_info_par` took the effect id for an engine: a delay time of 120 cut to 5) | **fixed on `main`** (`33aa3ec6`; picked as `17ad4874`): `lock_range`, a lint, `fxlock_load.xy` |
| The conductor's locks held to 0..127 where its knobs stop lower (a key of 100) | **fixed on `main`** (`ac7a318e`; picked as `d56dcde3`): `aux_top`, one table for the knobs and `lock_range`, `condlock_range.xy` |
| "An FX I/II hand turn overwrites a pattern's locks on `E1..E4`" (`C_FX`) | **not reachable on `main`** (no FX lanes play; `lock_on` is always 0 for an FX track); on MOD's lanes S29 sends the value again after `C_FX` |
| `set_tp` clamps an aux knob at 127, so a CC can set the conductor's key to 100 (its readers wrap `% 12`, its name clamps) | **open**: route it through `aux_top` (the to-do) |
| Undoing a clear of the playing scene does not restore the playing scene (`proj.scene` is outside `U_ARR`'s regions) | **open**: the owner asked for it next on `main` (the to-do) |
| A SNAP byte of 64 from an older save loads as on | open, minor (`ac7a318e`'s review) |
| Eleven of the manual's screenshots are stale on `main` (the same bytes regenerated from `7e540d8b`) | open: a docs commit on `main` |

## 11. Deferred minors still open

- ~~The store: the unknown-length refusal only when PATT's entry agrees with the header (§3).~~ Closed 2026-12-09.
- The FX tracks' page-2 targets are a list (S28) beside `tp_page_param`'s F2 table: a later F2 knob would silently not
  be a target; the walk has no "on a page and named → taken" direction, and S28's exclusions (the reverb's type, an
  `EK_LIST` knob, a slot off) are not exercised by it; its checks counter undercounts.
- ~~The `LIST_ONLY` comments for the master's 18-20 say "its SEL row" where a chorus has none.~~ Closed 2026-12-09.
- Closed 2026-12-09: the FX tracks' page-2 targets and names come from the page's table (`FX_P2`, `fx_p2_knob`), so a
  later F2 knob is a target; `loadlanes.xy` has kit-key, FX and master cases; `scenario_run.sh` names every probe line.
- `loadlanes.xy` lacks kit-key, FX and master cases; `seq_mod_resend` carries a redundant clause.
- Closed 2026-12-20. Arrange includes the MOD length in the redraw check. MD uses its own playhead on a
  full-width line, like the other rows (`arrange_bars.xy`).
- Tests: `t_mod_after_riser`, `t_mod_lock_waits`, `t_mod_shorten` red inferred, not seen apart; the shorten case's margin
  picked by hand; the S8 test covers only the late-start route; `modtake.xy` pins a sound change mid-take, not
  `scene_go`; `modundo.xy` case 26 checks the let-go after `wait 55`, not within a block.
- `scenario_run.sh` reports only the first probe line; `scenario_guard_test.sh` names the host's path.
- `lint_lock_ranges.py` is a regex heuristic (a by-value `tp_info_t`, a nested index, a helper's clamp escape it);
  `pages.c`'s knob display reads `tp_info_par`'s lo for a track that may be aux.
- `seq.h`'s MOD prototypes sit after `seq_keys_live`; songkit's `Song.lanes()` answers (-1, -1) for a song without MOD.
- The manual's example says "1/2 smooth, 32 bars" where its screenshot shows "1/1 smooth, 4 bars".
- The final review's m2 and m5 (upstream's behaviour).

## 12. The demo song, and songkit's MOD

**songkit** (`15f62e3c`): `mod_pat(length, scale, *lanes)`, `lane(target, param, shape, steps=, bars=)` and a part's
`mod` and `modmute`. MOD lines are written as the project's data before the scenes, so before the first `tap`. A score is
refused when built for a target `mod_target_ok` refuses or a value out of range (asked of the host's `modtargets`, a
lane's parameter number from its `paramno`: songkit keeps no ordering of the parameter table of its own), a
ninth lane or pattern, a step past the length, a bar between steps, or locks and lanes over 96. `Song.mod_roundtrip()`
saves, dumps and compares the MOD lines; `songkit_test.py` covers both sides.

**long_exposure** (`af5f64cf`, `tools/demos/long_exposure.py`, project `long_exp`): deep house in A minor, 122 BPM, 64
bars, one four-bar turn on the dusty band. Its long moves are on the MOD track: five patterns a bar a step (the mix's
low-pass opening over the intro, the hook's swell, the drums held muffled through the break, the high-pass and delay
push of the build, the outro closing), 16 lanes, no locks. Load peak 74 % (`--check`), 11 of 16 voices, round trip clean;
render -28.6 LUFS, peak -13.9 dBFS, nothing clipped. It is in slot 4 of unit 1's store.

## 13. Commits

`44a333e8` the undo guard; `b9038013` the data; `ea661b22` the playing; `ff480372` the engine; `17ad4874`, `12a1dcb0` the
lock-range pick; `9a9d2b17` the targets; `160c2e9f` the page; `f0f84675`, `0277b267`, `cb54917a` the SEL list and REC;
`62522546`, `80c422e5`, `75ba5ce0`, `6e0d5b97`, `fedff206` undo and the lane drop; `9767d346`, `ed90fda2` MOD VIEW;
`b83a70b8` the manual; `bbcd9a4f`, `2fbbf896`, `56d3e3d5` the final review's fixes; `15f62e3c`, `af5f64cf` songkit and
long_exposure; `e196e6ba` N1; `d56dcde3` the conductor pick; `d1b5788b` S30; `9400d6f8` a comment; then these records.
