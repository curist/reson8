<!-- SPDX-License-Identifier: MPL-2.0 -->
# 86 · Euclid, SEQ's third page

2026-12-17 · landed on `euclid` (tip `0ee6a1f9`, merge `92936e90` into `main`); unit 1 ran the trial and passed
its gates, and is back on `045A1CBD` · landing 5 of [81](81-loom-v037-programme.md) · after [85](85-no-pattern.md) ·
Design ·
Plan ·
[Source and adaptations](../upstream/SYNC.md#024298d7-euclid-landing-5-of-81-2026-12-17)

**Euclid gives a track hits of its own, spread evenly over a length.** SEQ gains a third page after Steps and Feel
named "Euclid": PULSES, LENGTH (the pattern's loop or 1..64 of its own), OFFSET and VELOCITY. A kit has one entry per
sound, picked by a black key; a synth or MIDI track has one note. The sequencer adds the hits to a copy of the step as
it fires, so the step's locks, chance, condition, tricks, groove and nudge apply to them and a sound already on the step
plays once. Steps and Feel outline the hits in empty cells. ROTATE turns the pattern and the hits with it. Upstream
LOOM's `024298d7`, `5ecfceaa`, `a675e8a1` and `9599d5d2`'s Euclid strings are the source record 81's landing 5
order follows. The branch carried the landing, the whole-branch review's fixes and the trial's scores; `dsp_hash`
reports 0 differ on all 1,030 cases, the suite is 400 tests, and the unit trial passed the A/B gates listed below.

## What landed

- **The lane and its store** (`app/seq/pattern.h`, `app/project.c`, `app/dump.c`, `app/host.c`). `LANE_EUC 0xFFFA`
  with `EU_AT`, `EU_PULSES`, `EU_LEN`, `EU_ROT`, `EU_VEL`, `EU_NOTE = EU_AT(NDRUM) = 44`, `EU_MAX 64` and `eu_hit`;
  `lane_is_pool` takes it. `patterns_clamp` keeps one lane per pattern on tracks 1..8, only page 0, with each field
  in range and drops a lane left with no PULSES. `lane_byte` (0..`LANE_BYTE_MAX` = 254) with `DLEN_MAX` defined as it
  and `tools/lint_lane_bytes.py` in `make lint`; `drum_len_put`'s waiver says why. The dump prints `T1 P1 euc d1 4/p
  ...`; the host has `euc T PAT E PULSES LEN OFFSET VEL [NOTE]` (bounds T1..T8, LENGTH ≤ EU_MAX, VELOCITY/NOTE ≤ 127,
  PULSES/OFFSET ≤ 254), `expect euc` and `noteons`.
- **The sequencer** (`app/seq/seq.c`, `seq.h`, `pattern.h`). Design option B: `lane_masks_make` sets `eu_any` once a
  call; `eu_at` keeps the lane index in `tr->eu_k`; `eu_lane_now` rechecks `used`, `LANE_EUC`, the track and the pattern
  and rescans only when the cached lane moved. `seq_trk_t` grows 376 → 392 B. `kit_step`, `kit_emit` and the ratchet
  paths play the hits with the step's own values; `apply_locks` returns an unlocked lane to its knob on a Euclid hit
  (seam 17). A sound with a drum length of its own judges and plays its hits from its own step (`kit_step`'s own-length
  loop and `fire_sub`'s `alone` branch).
- **The page** (`app/pages.c`, `app/ui.c`). `P_EUC` after `P_BAR`; `PAGES[P_EUC]`, `eu_entry`/`eu_get`/`eu_step`/
  `eu_len`, `eu_put`/`eu_knob`/`eu_knobs`; the footer says "BLACK choose sound|KEYS play" on a kit and "KEYS set the
  note" on a synth, "ALGO choose another track" on aux tracks; `eu_knobs` shows PULSES/LENGTH/OFFSET/VELOCITY with
  PULSES top `min(n, 254)`, K3 stepping over 255; Steps' `steps_cell` outline and `draw_steps_as`'s hash; `draw_euclid`
  and its page tag `0x45`; the reader's line (`sp_main`: "hat: 28 of 64, spread across your pattern", "Euclid works on
  T1 to T8." for T9/T10, FX and WEAVE, the `-` sentence "Turn PRESET to choose."); the help card; the manual's Euclid
  section after Feel, Feel's ROTATE sentence, SEL's ROTATE row, the controls and page tables and the undo-lane limit 26.
- **ROTATE** (`app/ui.c`). `eu_rotate` turns every entry (or the chosen sound's on Feel), rounding each length or the
  pattern's loop, writing through `lane_byte`. It is called from `mv_put`, not `pat_rotate`: after a successful preview
  the total turn is written (`smv.d`), after a refused preview the old offset is put back (`oldd`) when the restoring
  `mv_apply` succeeds; a failed `mv_restore` writes nothing.
- **Edits elsewhere** (`app/ui.c`, `app/pages.c`). A sound change across kinds drops the track's Euclid lanes in the
  `U_XL` stage, and only then (`UXL_KIND`): same-kind changes stage locks alone, so they never count Euclid against
  `xl_room`/`UNDO_LANES`. `pat_first_empty` sees a Euclid lane, so COPY TO EMPTY and KEEP WEAVE skip it. `UNDO_LANES`
  is 26. `act_double` doubles a pattern-length entry's PULSES (`eu_hit(2k, 2n, r)` is `eu_hit(k, n, r)` twice), keeping
  OFFSET; own-length entries are untouched.
- **The trial's scores** (`tools/demos/euclid_trial.py`, `tests/host/euclid_trial_test.py`). From `harbor.xy` the script
  writes `harbor-euc.xy` and `harbor-hits.xy` with their `# songkit project:` lines: T1 entries on every T1 pattern
  harbor uses (LENGTH pattern, VELOCITY none, densities scaled to each pattern's length from the plan's per-16
  examples: hat 28, open hat 24, rim 20, clap 8 offset 16, low tom 12, high tom 20 offset 8) and T6 5/16 on its
  non-empty patterns 2–4 at each pattern's first note; the hits version writes the same hits as `hits` strings (`x` on
  an empty step, `1` under any step's velocity on a occupied step) and T6 `notes` at 100 on empty steps. T1 written
  hits go 550 → 1,106 (2.01×); both play the same 16 bars on the host (drumhits 811, noteons 509).

## The seams (design §4), and their tests

| # | Adaptation here | Test |
|---|---|---|
| 1 | `eu_any`/`eu_k`/`eu_lane_now` cache the step's lane (option B) | `seq_test` `t_euclid` (stale index cleared and reused as a velocity lane) |
| 2 | No hits past T8 (`eu_lane`'s bound; `patterns_clamp` drops such a lane) | `euclid_store.xy` (track 10 dropped) |
| 3 | Own drum length: `kit_step` asks the own step and plays in the own-length loop | `seq_test` own-length case; `euclid_dlen.xy` |
| 4 | `EU_ROT` is the stage offset plus the preview's total, after every `mv_put` | `euclidrot.xy` (total, back to 0, refused page and lane pools, REC take, 256-step loop) |
| 5 | `PAGES[P_EUC]` row; `eu_put`/`eu_knob`/`eu_knobs` | `euclid_page.xy`; `lane_loops_test.py` (`eu_get: 1`) |
| 6 | PRESETS picks the pattern; black keys pick the sound | `euclid_page.xy`, `euclid_edits.xy` |
| 7 | `EU_NOTE` writes: `undo_keep` first, `mark_dirty` after; REC-armed key joins the stage | `euclid_page.xy` (key + undo) |
| 8 | `ui.in.dsound`, `hash_u`, `cv_blit(0, MAIN_Y)`, `say_no` | `euclid_page.xy`; `layout_sweep.py` |
| 9 | Hash includes the shown entry in `draw_steps_as` | `euclid_page.xy`; `euclid.xy` |
| 10 | Host/scenario gestures: `row`, HOME + OCT− | all `euclid*.xy` and `rotate*.xy` |
| 11 | Host `euc`: `hnum`, field bounds, T1..T8, ≤255 rules | `euclid_store.xy`; `host_numbers_test.sh` (`euc-*`) |
| 12 | `patterns_clamp` checks at load | `euclid_store.xy` (malformed `rawlane` cases) |
| 13 | Kit footer "BLACK choose sound\|KEYS play" | `euclid_page.xy`; layout sweep |
| 14 | `lane_byte` in every write; `min(n, 254)`; K3 over 255; lint | `euclid.xy`, `euclidrot.xy`, `lane_steps_test.py`, lint task |
| 15 | A kind change drops Euclid lanes in the `U_XL` stage; `UXL_KIND` keeps same-kind changes out of the count | `euclid_edits.xy` (kit→synth, synth→kit, 27-lane synth→synth undo) |
| 16 | `pat_first_empty` sees a Euclid lane | `euclid_edits.xy` (COPY TO EMPTY, KEEP AS PATTERN) |
| 17 | `apply_locks` returns an unlocked lane to the knob on a Euclid hit (`eu_mask`) | `seq_test` seam-17 case (Euclid off and on) |
| 18 | `UNDO_LANES` 26; `uh_buf` one lane larger | `euclid_edits.xy` (26 lanes); `drumlen_edits.xy`, `modxl.xy`, `undopages.xy` limits moved |
| 19 | DOUBLE doubles a pattern-length entry's PULSES, OFFSET kept | `seq_test` `t_eu_hit`; `euclid_edits.xy` (hat and own-length kick) |
| 20 | Every Euclid edit goes through `pat_edit` (the NO PATTERN gate); PRESET leaves "-" | `euclid_page.xy` (K1..K4 on "-"); `pat_edit` lint; `euclid_edits.xy` |

`euclid_store.xy`, `euclid.xy`, `euclid_dlen.xy`, `euclid_page.xy`, `euclidrot.xy`, `euclid_edits.xy`, the `seq_test`
cases and `tests/host/euclid_trial_test.py` make up the new suite; `rotate*.xy`, `barsteps.xy`, `stepsband.xy`,
`lookahead_test.sh`, `mod_targets_test.py`, `lane_loops_test.py` and `layout_sweep.py` were extended where their
assumptions met the third page.

## Budgets

Parent `main` `652f3218` (build `AD1F87D1`) to tip `0ee6a1f9` (build `CB1D1156`):

| Figure | Parent | Tip | Change |
|---|---|---|---|
| Image | 618,616 B | 622,096 B | +3,480 B |
| Slot free (630,716 B) | 12,100 B | 8,620 B | −3,480 B |
| Free SRAM | 11,904 B | 11,584 B | −320 B (`.data+.bss` 103,336 → 103,656) |
| Main stack (static) | 8,172 / 12,288 B | 8,316 / 12,288 B | +144 B |
| Interrupt stack | 4,964 / 5,888 B | 4,968 / 5,888 B | +4 B |
| CPU1 stack | 2,008 / 2,560 B | 2,008 / 2,560 B | 0 |
| `dsp_hash` | 1,030 cases | 1,030 cases | 0 differ |

Per task the image moved +164 (1), +664 (2), +172 (3), +2,056 (4), +228 (5), +196 (6), 0 (7, 8 and the review
fixes after comment/doc edits); free SRAM −160 at Task 2 and −160 at Task 6's `UNDO_LANES` 26; main stack +144 at
Task 6 (two nested `lanes[UNDO_BUF]` frames on the deepest path — the plan's +70 per frame estimate missed the second
frame and the frame layout). At Task 6's pre-fix commit the image was 622,108 B and the `UXL_KIND` fix left it
622,096 B. Build IDs: `DB261EAA`, `D7D05665`, `C673E8C8`, `8E132068`, `BAFD93D1`, `A9C7D34E`, `F1553738`/`CB1D1156`
(Task 7 fix + header), `CB1D1156` (Task 8 and merged tip).

## Unit 1 trial

R = `main` `652f3218` (build `AD1F87D1`, image 618,616 B); E = `euclid` `0ee6a1f9` (build `CB1D1156`, image
622,096 B). Start backup `reson8/build/euclid-unit/store-before-20261217T225437.bin` (42,971 B). Each build was
installed with `fm1_install.py --no-resources` + `fm1_resources.py`, both healthy: no crash, rails `0B 1B now 0B 1B
x0`, clock `sys 02`, power `FB 44 A5 C0 fix 0`, instruments OK, streaming to Audioengine A2+. `load_probe --song`, one
60 s run each. R slots: 1 harbor, 2 harbor-hits; E slots: 1 harbor-euc, 2 harbor-hits, 3 harbor; one `song_to_unit`
write per build (owner SEL). On the unit, E slot 1's T1 Euclid page showed the hat with PULSES 28.

| Slot / song | Build | `aud all` mean | `fire` share | guard | drops | `ring … under` | heals | trips |
|---|---|---|---|---|---|---|---|---|
| harbor | R | 58.93 | 1.00 | 0 | 0 | 0 | 0 | 0 |
| harbor-hits | R | 64.02 | 1.02 | 0 | 0 | 0 | 0 | 0 |
| long_exp | R | 73.10 | 1.02 | 0 | 0 | 0 | 0 | 0 |
| rainysunday | R | 78.71 | 0.88 | 0 | 0 | 0 | 0 | 0 |
| harbor | E | 59.09 | 1.01 | 0 | 0 | 0 | 0 | 0 |
| harbor-hits | E | 64.15 | 1.03 | 0 | 0 | 0 | 0 | 0 |
| harbor-euc | E | 64.22 | 1.10 | 0 | 0 | 0 | 0 | 0 |
| long_exp | E | 73.11 | 1.04 | 0 | 0 | 0 | 0 | 0 |
| rainysunday | E | 78.21 | 0.90 | 0 | 0 | 0 | 0 | 0 |

Judging (A/B, ε 0.2 points):

1. **No cost where Euclid is unused:** long_exp E 73.11 vs R 73.10 (+0.01); rainysunday E 78.21 vs R 78.71 (−0.50) —
   pass.
2. **Harbor:** E 59.09 vs R 58.93 (+0.16) — pass.
3. **No more than the hits written:** harbor-euc E 64.22 vs harbor-hits E 64.15 (+0.07) — pass.
4. **Not a gate:** harbor-euc ran clean (guard 0, drops 0, `ring … under` 0, heals 0), so no optimisation round was
   needed.
5. **Reported:** harbor-euc − harbor on E = +5.13 points at 320 MHz, the cost of the added voices (fire 1.10 vs
   1.01).

Every run's store changed (Setup's autosave). At the end `045A1CBD` was reinstalled with its sidecars (healthy log,
streaming); the start backup was restored (owner SEL) and read back byte for byte identical
(`reson8/build/euclid-unit/store-after-restore.bin`). Unit 1 runs `045A1CBD` as before.

## Left, and why

- **MIDI file export / web export / cards:** upstream's `app/render.c`, `app/web.c`, `app/web/export/render.js`,
  `tests/host/export_web.mjs`, `export_midi.xy` and `tools/gen_cards.py` hunks are not ported: this tree has no file
  export or generator, and help cards come from `app/pages.c`'s `CARD[]`.
- **Deferred review minors:** `tools/lint_lane_bytes.py` only sees `step_val_put` calls, not direct `.val[...]`
  writes (`act_double` writes through `lane_byte` directly); Task 2's `t_euclid` red evidence was a compile error
  rather than a behavior failure for the two stale-index/seam-17 cases (both reasoned and pinned in the suite);
  `eu_knob` calls `mark_dirty()` unconditionally; `tests/host/euclid_trial_test.py`'s under-14 velocity guard is
  unreachable from `hits` lines and one assertion message prints `out[-400]` instead of the output tail.
- **Trial density ruling:** the trial script used LENGTH "pattern" with the plan's 16-step densities scaled to
  harbor's 64-step patterns rather
  than literal 16-step own lengths, so T1 hits roughly double (2.01×) without a drift against the pattern.
