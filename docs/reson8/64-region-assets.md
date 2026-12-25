<!-- SPDX-License-Identifier: MPL-2.0 -->
# 64 — The frames wavetables and the builtin piano in the resource region

**Status: built and run on unit 1, 2026-12-02, and kept there (owner); branch `region-assets`, merged into `main` with the
owner's go after the piano's ear check.** Design: the spec.
This record holds the baseline and what moved (§1), the figures a task (§2), the decisions the build kept to (§3), what is
reduced (§4), the unit's load and boot (§5) and the spec's done-when, line by line (§6).

## Baseline

`main` at `d40c7cac`: build `2F460ACC`, image 583,800 B, region file 43,164 B (of 22 sectors), free SRAM 42,216 B, RAM code
30,556 B, `dsp_hash` 603 cases, 0 differ.

## 1. What moved

- **The frames engine's nine wavetables** (`WT[9][16][256]`, 36,864 B) left the image. `tools/gen_wavetables.py` now
  writes `wavetables.h` (the sizes) and `wavetables_data.h` (the data, for host tests and `frames_match`), and
  `region_bytes()` the 36,864 B the region carries as a directory entry (family `HBS_FAM_WT`, `instr_wavetables()`).
  `synth_wt`, a `const int8_t *volatile`, is set by the app (`app_init`, before `engine_init`, and each `app_ui_init`);
  `wt_prep` latches it once a chunk into the voice's `wt_t` and `wt_run` reads only the latch (`frames.h`'s fifth
  adaptation, written into its contract). A latched 0 gives a silent sub-block; the Engine page's picture draws nothing.
- **The hybrid's builtin piano** (`grand`: record 1,696 B, attack stream 7,872 B, checkpoints 492 B) left the image
  as identity 1 of the keys family (`instr_builtin()`). `hyb_builtin_hook` is set beside `hyb_bank_hook`;
  `hyb_builtin_retry()` (called from `app_ui_init`) parses it once if the region was missing at boot, writes the state
  last behind a compiler barrier, and until the state reads 1 a note gets the exciter.
- **The region** went from 22 to 27 sectors: `0xC1000..0xDC000`, 110,592 B (payload at most 110,560 B), taking the five
  sectors at `0xD7000` that [40](40-flash-map.md) §4 named. The store pool (`0x97000..0xC1000`, 42 sectors) and the presets
  (`0xDE000`) did not move. HBS1 is version 2 (version 1 and 3 refused).
- **The host reads the same path.** `tests/host/res_base.h`'s `res_base()` sets the tables and the piano hook; every host
  program that renders a synth voice calls it, and `tools/lint_hybrid_region.py` (`make lint`) fails one that neither calls
  it nor carries a waiver with its reason (a hybrid-only program must set `hyb_builtin_hook = instr_builtin;`). A
  host script's `res 0` therefore behaves as a unit without its region: `tests/scenarios/res_missing.xy` plays a held
  frames note, which reads -45 dB, falls to -120 under `res 0` and returns to -45 after `res 1`.

## 2. The figures, a task

| Commit | What | Image, B | Region file, B | Free SRAM, B | RAM code, B |
|---|---|---|---|---|---|
| `d40c7cac` (`main`) | baseline | 583,800 | 43,164 | 42,216 | 30,556 |
| Task 1 | the region at 27 sectors | 583,800 | 43,164 | 42,216 | 30,556 |
| `25eb4c35` Task 2 | the tables generated beside the header | 583,800 | 43,164 | 42,216 | 30,556 |
| `30eb83d7` Task 3 | both as directory entries, still compiled in | 583,860 (+60) | 90,136 | 42,216 | 30,556 |
| `5415aada` Task 4 | the wavetables read in place | 546,916 (-36,944) | 90,136 | 42,184 (-32) | 30,584 (+28) |
| `912274c9` Task 5 | the piano read in place | 537,060 (-9,856) | 90,136 | 42,176 (-8) | 30,584 |
| `74dcfc0d` | the review's comment and test fixes | 537,060 | 90,136 | 42,176 | 30,584 |

Totals against `main`: **image 583,800 -> 537,060 B (-46,740 B of linked flash)**, region file 43,164 -> 90,136 B (payload
90,104 B of 110,560 B, about 20 KB spare), free SRAM 42,216 -> 42,176 B (-40), RAM code 30,556 -> 30,584 B (+28),
`dsp_hash` **603 cases, 0 differ or gone, 0 new at every commit**. The app slot's spare, about 14 KB before, is about 61 KB.

Where the 40 B of SRAM went: `synth_wt` 4 B and the hybrid's two published words 4 B (the spec's 8 B), and `wt_run`'s guard,
inlined into `eng_run`, +28 B of RAM code, which comes out of SRAM too (spec §6 anticipated "a few dozen bytes at most";
the plan's -4 B was short of it). Task 3's +60 B is the two new accessors linking before their callers existed; no later
figure carries it.

## 3. What the build decided

- **No fallback** (owner). Upstream plays a 256 B sine while its tables are missing; here a missing or wrongly sized tables
  entry gives silence (frames) or the exciter (a piano note), an empty picture, and no crash. `instr_wavetables()` answers 0
  unless the entry's length is exactly `WT_NTABLE * WT_NFRAME * WT_FRAME`; the "SOUNDS - missing: reinstall" boot report is
  the only word about it.
- **One path.** The device, the host, the web and `dsp_hash` all read the region; nothing keeps `WT` or `HYB_PIANO_*`
  compiled into the image (`llvm-nm`: no `WT` symbol, no `HYB_PIANO` symbol). `dsp_hash` stayed 603/0 because the region's
  bytes are `gen_wavetables.py`'s and `gen_hybrid.py`'s own, which a byte-for-byte test pins (`gen-wavetables`, `instr_test`).
  `fm1.toml` still generates `hybrid_set.h` for the tests to compare against; the image no longer contains it.
- **The base and its lint.** What used to be compiled in is now a base every host synth program gets (`res_base()`); the
  region's other sets stay opt-in through `hyb_bank_hook`. A new instance fails `make lint` (`tests/lint_hybrid_region_test.py`
  has a case each for the base and the piano). Waivers, each with its reason in the file: `frames_match`, `frames_tables_test`
  (they read `WT` from the data header), `factory_test` (does not link `synth.c`), `drumline_test` (kit voices only),
  `slew_test`, `lineup_test`. Ruling (parked): the lint checks that `res_base()` is present, not that it comes first in `main`.
- **The latch.** A voice mid-chunk when `synth_wt` changes finishes the chunk on the table it latched and goes silent at the
  next; `res_missing.xy` plays a frames note across `res 0` and `res 1`.
- **The piano's publish.** One-sided, as `audio_ring` is: the state is written last behind a barrier (the disassembly of
  `hyb_builtin_retry` stores the id, then the state), and `hyb_resolve` has no read-side barrier. Ruling (parked): the worst
  case is one note on the exciter during the single post-repair retry, never a half-parsed set.
- **Region readers.** `flash_map_test.py` accepts the new families by rule and now checks the directory as a whole: unique
  identities, exactly one identity-1 entry in the keys family, exactly one tables entry. Two of its self-checks ("second
  tables entry", "no tables entry") are also caught by `_entry_ok`, so they do not isolate the count clause (parked polish).
- **The migration review** (spec §3) holds as written: only the update loader and the host's `RES_REQ` write the five sectors;
  an older package writes its own 22-sector region and the five keep newer bytes nothing reads; the way back is the older
  `.fwsc` plus the store. The loader and packager limit `0xE0000` needed no change.
- **`tools/load_probe.py` gained `--song`** (`ddb4e287`): it plays the whole song from the Song page. Arrange's PLAY loops the
  open scene only, so a loop measures part of a song; the songs here were measured whole. **The figures in §5 are therefore not
  comparable with [61](61-lock-ramps.md) §5's** (slots 3 and 8 differ most: 29.71 there, 54.11 here for the owner's song, whose
  whole is heavier than its loop).

## 4. What is reduced

**Linked firmware (flash): 46,740 B** (-36,944 B the wavetables, -9,856 B the piano, +60 B Task 3's accessors, which later
tasks absorbed). Not source (the generators and the lint grew), not RAM (-40 B of free SRAM), not runtime efficiency: the
two tables are read from flash through the same XIP cache as before, only the address changed (§5 is the unit's figure).

## 5. The unit

Unit 1, 2026-12-02. The install, the backup, the way back and the keep decision are in the workspace memo's 2026-12-02
entry (`../FM1-HISTORY.md`), not here. Parent: the installed `2F460ACC` (merged `1554e148`). Change: `F034C2E3`, built by
`make flash` from a clean worktree at `ddb4e287` (`74dcfc0d`, the review's fix commit, changes only comments and tests; its
build reads `7333EDA5`, so the installed id is not the merged head's). `make flash` ended "The instruments' region: on the
FM-1": the loader wrote the region, and no RESOURCES-screen fallback was noticed.

Boot on the change: no crash recorded, `clock boot sys 02`, `rails boot 0B 1B now 0B 1B x0`, `power boot FB 44 A5 C0 fix 0`,
`instruments: OK`, and no "missing". After all the runs `ring 2 min 1 under 0`. Bluetooth audio streaming to the A2+ in both builds.

`tools/load_probe.py --song`, 60 s of audio a run, the parent and the change measured in turn (the parent's pass was cut by
the owner after slots 5 to 7's first run: one run each there). Slot 8 holds the ramp score (frames on T6), slot 3 the owner's
song. `all` is the mean of `aud all` (each run in brackets), `worst` its worst:

| slot | parent all (runs) / worst | change all (runs) / worst | guard, drops |
|---|---|---|---|
| 8 ramps (frames on T6) | 33.66 (33.66 33.66) / 49.4 | 33.65 (33.66 33.64) / 49.5 | 0, 0 |
| 3 rubber+sq (the owner's song) | 54.11 (54.10 54.11) / 102.8 | 53.92 (53.93 53.91) / 103.4 | 0, 0 |
| 4 harbor | 60.55 (60.56 60.55) / 105.9 | 60.48 (60.47 60.49) / 104.9 | 0, 0 |
| 5 mirrorball | 59.79 (59.79) / 118.0 | 59.81 (59.81 59.81) / 118.9 | 0, 0 |
| 6 dust | 58.63 (58.63) / 89.0 | 58.59 (58.59 58.59) / 88.5 | 0, 0 |
| 7 whale | 55.54 (55.54) / 79.7 | 55.79 (55.79 55.79) / 83.5 | 0, 0 |

Every mean is within +0.3 points of its parent (the largest +0.25, slot 7: layout noise, AGENTS's
"code layout alone moves the slowest block by ~2 points"). The figures are higher than 61 §5's because the songs now play
whole (§3). Slot 8 reads `voices_max` 1 in both builds, so the probe's voice count does not show that score's frames density;
the score does play frames on T6, and its mean is the frames engine reading its tables from the region.

**The store.** The runs autosaved slots 3 to 8's settings objects (object 0 of each). A restore of the pre-run backup
(`build/backups/20261201T234308.951682Z`), then a backup (`20261202T002106.191422Z`), read byte-exact.

## 6. Done when (spec §6), line by line

- **`make build`: the image drops by about 46.9 KB; the payload is about 90.1 KB of 110,560 B; free SRAM and RAM code change by
  a few dozen bytes, stated; every check `ok`.** Yes (§2): -46,740 B, payload 90,104 B, free SRAM -40 B, RAM code +28 B.
- **`make test`: `dsp_hash` 603/0; the byte-for-byte test; `instr_test` and `res_test` at 27 sectors; `res_missing.xy`; the
  builtin-missing case in `hybrid_test.c`; the lint holds every driver to the base.** Yes (§1, §3): all pass at every commit.
- **`make check`: the docs and lint pass.** Yes, on the branch's last commit and on this one.
- **On unit 1: the boot log as the memo states, no "missing"; the demos and the owner's song play as before; `aud all` means
  within layout noise and `ring ... under` 0; a restore brings the store back byte-exact; the run in the workspace memo.**
  Boot, load and store: yes (§5), the run is in the memo. **The owner's ear check: the piano, "all good"** (2026-12-02).
  Frames had no separate listen: its "as before" rests on `dsp_hash` 603/0 (the region's table bytes are the compiled-in
  ones, §2) and on slot 8's load.
- **A record; doc 40's tables at 27; the to-do's row 29 closed; the roadmap updated.** Yes: this record, [40](40-flash-map.md)
  (Task 1, its `app.h` cite corrected to `:70-75` here), the to-do, the roadmap, [SYNC](../upstream/SYNC.md) (`f9b381b`,
  `9cd658e`: taken our way) and `BUILDING.md`.
- **The review gate.** The final whole-branch review ran over Tasks 1 to 5 before the unit run; its fix wave (`74dcfc0d`) took
  the stale comments and `flash_map_test`'s directory checks. This commit, docs only, has its own task review.
