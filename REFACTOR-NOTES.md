# Refactoring notes (local, rated-320 only)

> Historical: this describes the LOOM-8 fork RESON-8 was made from, not RESON-8. The engines it names (Melodee's among
> them) and its GPL-3.0 licence statement no longer apply; see [LICENSING.md](LICENSING.md).

Scanned 2026-10-24; rescanned 2026-10-28 against `rated-320` `a316fb3` (line numbers drift).

**Policy (2026-10-28): refactor freely.** The owner no longer keeps `rated-320` close to upstream to ease
rebases. Upstream LOOM changes are backported by hand when wanted, not rebased wholesale. So broad changes to
`ui.c` / `pages.c` are fine here; they need no upstream branch.

**Every refactor must be behaviour-identical** unless it says otherwise: `tests/run_tests.sh` passes, and
`build/app/scenarios/` (every scenario's screenshots and WAVs) is byte-identical to a copy taken before the change
(`cp -R build/app/scenarios <scratch>/base`, then `diff -rq`). Then `./build.sh`: `.ram_text ... no calls`, pool
headroom at least 8 KB; note the image size.

**The byte-identical check is only as good as what the scenarios run.** Measure it: build the simulator through a
wrapper that adds `-fprofile-instr-generate -fcoverage-mapping` (`CC=<wrapper> sh build.sh --host`), run every
scenario with `LLVM_PROFILE_FILE` set, merge with `xcrun llvm-profdata`, and list the changed lines (`git diff -U0`)
that `xcrun llvm-cov show` counts 0. For those, write a script that reaches them and run it on the old and new
simulators (each built in its own `git worktree`, `base` linked in): stdout and screenshots must match. Done for the
2026-10-28 refactors: 19 of 259 changed lines unrun; `tests/scenarios/unrun_paths.xy` now runs them, old = new.
Left: `A_COUNT_IN`'s list case (`ui.c`, no list adds that row: dead, upstream's) and host.c's `upgrade9`.

## Done

- 2026-10-28 (image 437,040 -> 436,848 B, RAM unchanged): `knob_do`'s Sends and Character branches merged;
  `page_knobs`'s Sends knobs read through `tp_page_param` like the knob turns (one source); the cued pattern
  ("1>2") one helper, `k_pat`, and one test, `pat_cued` (Arrange, Steps, the header); all eight `proj.rsv[2]`
  flags named in `app.h` beside `settings_t` (`REC_REPLACE` new; `DEV_FLAGS` the FM-1's), set through
  `proj_flag`; a dead buffer in `presets`.
- 2026-10-28 (image -> 436,768 B, RAM unchanged): `trk_t`'s `rsv[4]` named `wv_from`, `wv_pat`, `wv_rule`,
  `wv_plays` (same layout, asserted in `project.c`; the format migrations copy the four as a block); the count-in
  read through `count_in()`; `dsound_step` (PRESETS's kit key, twice); `knob_do`'s effect branch folded into the
  Sends/Character one (`page_trk` + `tp_page_param`; effects never recorded, as before); `rec_live()` (recording or
  counting in) for the eleven `seq.rec || seq.rec_wait` sites, one of which was `recording()` itself.
- 2026-10-28, page table step 1 (image -> 437,104 B, +336: the table and prologues; RAM unchanged): `page_t`
  (`pages.c`) and `PAGES[NPAGES]` (`ui.c`). Arrange, Song, Steps, Bar, Throws, Weave, Tempo, Master 1-3, GLO's LFO,
  Setup and Debug each have `*_knobs` (what the knobs show, moved out of `page_knobs`) beside `*_knob` (what they
  turn, out of `knob_do`'s switch; Throws' and Weave's new). `page_knobs` and `knob_do` check the modes (REC held,
  locks, tricks, held steps; the Follow page) first, then the table, then the shared code.
- 2026-10-28, page table step 2 (image -> 437,264 B, +160; RAM unchanged): `page_t` gains `preset` (PRESETS):
  Arrange, Song, Steps / Bar, Filter / Kit filter, Character, FX I / II, Mix their own; Throws, Weave and Tempo
  `no_preset` (they do nothing); a null part keeps `presets`' default (an effect track's effect, a kit's key, the
  sound's preset), as Master, GLO's LFO, Setup and Debug always had. The table now sits after `presets` in `ui.c`.
- 2026-10-28, eight project slots (not a refactor: a feature, RATED-320.md's eighth change; image -> 439,312 B, RAM
  +72 B): the project pool (19 objects, `projdir.c`), format 18, the sample bank's fourth window, backups version 2.
- Decided against: a command table for `host.c`'s `song_cmd` / `app_host_cmd`. Their arms are distinct and
  order-dependent (`preset T Uk` before `preset T NAME`); a table would only split them into one-use functions.

## The page table: where it stops

`page_t` holds what a page's knobs show, what they turn, and PRESETS: the parts that lived in two files and
could drift. Left as they are, on purpose:
- `draw_page` and `page_footer`: one switch each, display only, nothing elsewhere to drift from; a table would
  only add the pointers.
- The sound pages: already one source, `tp_page_param` (shown and turned through it).
- `key_down` / `key_up`: a priority chain, not a per-page switch. Tempo wins before an open list and HOME held;
  GLO's LFO and Bar take some keys and fall through to shared code; Arrange, Song, Steps and Bar set key modes
  `key_up` reads. A table would leave half the pages inline and read worse than the chain.

## Optimisation

- **Sequencer code in RAM: parked.** The CPU headroom is enough; the spare pool RAM (~14 KB over
  fm1-base's 8 KB) is kept for other uses. Found before stopping: `seq_advance` with its callees inlined overflows
  RAMTEXT by ~48 KB even at `ramtext_extra = 49152` (the transport, scene and key paths left in the flash), so it
  would need narrower roots (`fire_notes`, `apply_locks`, ...), not the whole advance. A light scene on the FM-1
  (mean ~29 %, worst block 41-43 %): seq 7-8 points of the worst block, ~4 of them firing steps, the rest the
  per-block upkeep (keys, punch, lock ramps, bends).
- **`synth_note_on` already runs from RAM** (7.7 KB at `01c...`); `voice_chunk` (19 KB) and the drum hit's
  `start` (14 KB) stay in flash. Shrinking their once-a-note set-up (hoisting per-engine set-up out of the
  chunk) would cut the cold-code volume without RAM.

## Leave alone

- The long DSP functions (`voice_chunk`, `render_voice`, `master_process`, ...) unless measured; check any change
  with `tests/host/dsp_hash.sh`.
- `settings_t`'s unused `swing` / `name`: kept so older projects load (`app.h`).
