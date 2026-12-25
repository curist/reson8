<!-- SPDX-License-Identifier: MPL-2.0 -->
# 85 · "-", no pattern, in a scene

2026-12-17 · landed on `loom-meter` (landing 4's tip: `83ed60c1`, on landing 3's `38c76ca9`); not yet merged, and not
yet on a unit · landing 4 of [81](81-loom-v037-programme.md) · after [84](84-time-signature.md) ·
Design ·
Plan ·
[Source and adaptations](../upstream/SYNC.md#no-pattern-c69dfbf0-and-its-four-landing-4-of-81-2026-12-17)

**A scene can give a track no pattern.** Arrange's KNOB 4, turned below P1 on tracks 1 to 8, shows "-": the track stops
there, nothing runs under it, and the next scene that gives it a pattern starts it from step 1. Steps shows "No pattern"
and says where to pick one. Upstream LOOM's `c69dfbf0` is the source, with `2a46ab6c`, `d1f1981d`, `571b4a3e`, the
reader part of `44dbf976` and the manual's sentence of `5f072357`. The port's real work is twofold. The look-ahead
predicts the line that stops a track, so a step nudged early onto that line must not be heard. And a stopped track must
never have its pattern written: upstream's editors refuse one entry point at a time, and the reviews kept finding
entry points still open. The owner ruled that "-" be safe by construction (R11): every pattern write goes through one
gate, `pat_edit`, and a lint keeps writers off the display accessors. `dsp_hash` reports 0 differ on all 1,030 cases.
The landing costs 2,296 B of flash and 32 B of SRAM over landing 3's end, and the unit has not heard it yet.

## What landed

- **The sequencer** (`app/seq/seq.c`, `seq.h`, `pattern.h`). `PAT_NONE 0xFF`, a scene's byte for tracks 1 to 8.
  `seq_trk_t.none` (376 to 380 B a track; no padding to take it from) holds whether the track is stopped; `trk_off` is
  the scene playing's byte. `restart` and `tracks_go` set `none = trk_off` before their `step_at`; `bar_end`'s compare and
  `seq_advance`'s scene restart a track whose stopped state changes, so the next scene that gives it a pattern starts
  it from step 1 even on the pattern "-" reads as (P1).
- **The pages** (`app/pages.c`, `app/ui.c`). `pat_none`; `k_pat` shows "-" (Arrange's KNOB 4, Steps' KNOB 1); Arrange's rows
  go faint with no "mute"; the tag reads `>-` with no `>woven`; the Weave page says "T2 -" and "T2 is stopped in this
  scene"; Steps shows "No pattern" and upstream's sentence (`d1f1981d`, with `571b4a3e`'s buffer, 64 B here); the screen
  reader's branch (`44dbf976`, `sp_main`). `pattern_step` is the one function for Arrange's KNOB 4, Steps' KNOB 1 and
  PRESET on Steps going into and out of "-".
- **The store, the dump, the host.** `patterns_clamp` keeps `PAT_NONE` on tracks 1 to 8 (upstream's condition; on COND,
  THROW or past `NPATT` a byte loads as P1 as before). The dump prints `-`. The host's `scenedef` takes `-` on T1..T8;
  ours are `rawscenepat S T V` (a scene's byte as a store could hold it) and `expect cueT`.
- **The manual**: upstream's scene sentence with `c69dfbf0`'s "-" ending; Arrange's KNOB 4 with free play's timing; a
  "No pattern" section (Steps, what says NO PATTERN and where to pick, a kit's sound pages); a REC bullet.
- **The scenarios**: `nopat.xy` is upstream's final form with one commented adaptation (our simulator starts on Arrange, where upstream's starts on a page HOME takes to Arrange, so upstream's HOME is left out and `turn SELECT 1` alone reaches Song); `nopat_edits.xy` is ours, a case for
  each guard.

## Adaptations (ours), and why

1. **`step_at` gives a stopped track `NEVER`** (`!clock_on(s) || tr->none`), in place of upstream's four call sites
   (`restart`, `tracks_go`, `ext_ticks`, the clock in's end). Every countdown goes through `step_at` here (one clock), so
   the one place covers them.
2. **The look-ahead predicts the stop.** `line_plan` also returns the tracks the line stops (`*none`): "-" in the scene
   the line reads, or in the scene playing when it reads none; in the cue-only branch, a track the line switches
   (`pcue != ppat`, which six_tick restarts) counts as `trk_off`, the others as they are. `fire_step` gives a step that
   belongs to such a line `mute_ov = 3` ("stopped at the line"): muted, and no `sw_pat`, so a step 1 nudged early onto
   the line is not heard. `trk_muted` reads `mute_ov != 1`; the ghost-note paths skip 3, so a stopping track keys no PUMP,
   duck or meter. The line block cancels a restart on a matching `sw_pat` only when the stopped state is unchanged, so a
   "-" written after the prediction still stops the track.
3. **Nothing is recorded into a stopped track, and no fills run under it.** `rec_key_on`, `rec_step1`, `rec_count_in`,
   `seq_rec_knob` and `rec_key_off` return before any write when `trk_off`; `seq_step_rec` and `seq_step_add_notes` the
   same. It is `trk_off`, not `none`, because in a count-in `tracks_go` has not run. REC's wait still starts the
   transport and a key's own sound stays. `fire_fills` skips a track with `none` (upstream plays a THROW fill from
   pattern 1's notes, which the track is not playing).
4. **Every pattern edit goes through `pat_edit(trk, ms)`** (R11; below).
5. **Our undo.** `pattern_step` calls `undo_aside` (picks are performance and take no stage; upstream's `undo_arr` would); a take on that
   track goes on into the pattern picked. A scene undo's `scene_follow` cues nothing into "-" and out of it follows
   `pattern_step`'s rule; `scene_go`'s take maps "-" to 0.
6. **A kit's sound pages on "-"** (R12; below).
7. **`arrange_large` is never drawn here** (R7, as in [84](84-time-signature.md)): no cells for "-".
8. **`latch.xy` loses one `turn K1 -5`** on Steps after a velocity hold: it was a no-op (P1 clamped) and now goes to "-".

## Free play's timing (R6)

"-" keeps upstream's timing, ported as is. **Into "-"** on a playing track waits for the next `bar_end`: each bar line in
a song or with a scene cued, otherwise track 1's span end (T1's loop; a 256-step T1 waits sixteen bars). **Out of "-"**
to another pattern comes at the next bar line, and back to P1 (what a stopped track already plays) waits like "into".
The manual says it.

## Every edit through one gate (R11)

The first plan was a guard per entry point: `pat_none` checked where a UI edit might write. That is a deny-list. The tree
has about 75 `tpat()` uses and 26 `pat_none` checks. The task review found four ways into a stopped track's pattern 1
that the list had missed, all on a kit's sound pages (a white key outside the Steps guard, a held key and a knob through
`lock_knob`, PRESET through `held_sounds`) or reached from them. The read-only survey then found seven more: `tap_copy_at`, the SEL step list
on a kit's sound page, KEEP AS PATTERN's weave, COPY TO EMPTY, `rec_key_off` (confirmed real: a key held across the
line that stops its track wrote its length into pattern 1's step) and two sequencer functions with no app caller. Eleven
holes after a list called itself complete is the evidence that a list cannot be made complete.

The owner chose safety by construction. A UI edit gets the pattern it may write from **`pat_edit(trk, ms)`**. It refuses a
stopped track (NO PATTERN, with where the pattern is picked from the page shown: Steps' KNOB 1, Arrange's KNOB 4, Feel's
"Steps' KNOB 1", else "SEQ, then KNOB 1") and returns -1; otherwise it opens the U_PAT stage and returns the only pattern
the caller may write. `undo_keep` is gone (its 28 callers take their pattern from `pat_edit`, and the gate moved ahead of
any `pat_stw`: `step_toggle` used to write a page before its stage); `tpat()` is const; every write that went through
it, such as `kit_pitch`, `kit_vel`, `step_pitch` and `drum_len_put`, now takes `pat_edit`'s pattern. The display keeps
`cur_pat`.

**`tools/lint_pattern_none.py`** keeps it that way (`make lint`). It fails a write primitive given `cur_pat()` or `tpat()`
as the pattern it writes, a store into `pats.pat[t][cur_pat(t)]`, a lane value store (`pats.lane[..].val[..]`), a store
through a `tpat_t *` or `step_t *` local (a field store, `memset`, a step mutator), a call to `mv_apply`, `mv_reset`,
`step_back`, `mv_restore_lanes`, `lanes_set` or `undo_img_put`, a local taken from `cur_pat()` or `seq.ppat[]` in a
writing function that never calls `pat_edit`, and `undo_pat` called directly. Each fails unless waived on its line with
`lint_none: <why>`; a waiver with no reason, or with nothing to waive, fails. The waivers left say why: a take's stage,
KEEP AS PATTERN's and COPY TO EMPTY's empty destinations, chord mode's selection, the move's pattern, and `mv_trial` (a
preview into the pattern `cur_pat` names, taken back; its callers `step_move` and `pat_rotate` refuse "-" before it, so
Feel's KNOB 3 no longer previews into pattern 1). What failed and when (2026-12-17): four ways into a stopped track's
pattern 1, found by the reviews after a deny-list called itself complete. On `a0089f6e`'s tree the first form gives 53
findings and the widened form (after the second review: lane values, pointer stores, move helpers, `seq.ppat[]`) 69;
on `17983874` it finds `mv_trial` alone.

Redundant guards were retired (`knob_do`'s Steps and Feel test, `rec_knob`'s, Arrange K3's, SEQ + OCT's, `step_rec_key`'s,
`midicc`'s). Guards that stay are earlier prompts or non-write refusals: `key_down`/`key_plays`, `list_open`, `rec_tap`, the
count-in, REC + OCT armed, `knob_clear`, `act_paste`, `ed_check`.

## A kit's sound pages on "-" (R12)

On a kit with "-", EDIT, ENV, FX and LFO are not step keys, as upstream's Steps page is not. `kit_step_keys` is false, so a
white key **plays the kit's sound** and shows no pattern 1 lights (`key_plays` predicts it). Anything that would write says
NO PATTERN and writes nothing: SEQ + a key, a key while recording or with step record armed, a held key with a knob,
PRESET or SEL (`kit_none_held`). The black keys keep their glow (n-1: `leds()` hid the whole lights block with the step
lights; it now runs on `kit_none_page` with the step loops skipped).

## The scene readers, short form

The first report's table was wrong in one row ("step edits ... refused: keys (`key_down`)": on a kit's sound pages
`key_down` never refused, and pattern 1 was written). Corrected, by what a reader does with "-":

| Reader or way in | "-" there |
|---|---|
| The sequencer: `trk_off`, scene reads, `line_plan`, `seq_init`, `tpat`, the record paths, ext | the mapping gives 0; the `none` flag stops the track; record paths return on `trk_off` |
| The store (`patterns_clamp`), the dump, the host's `scenedef`, `rawscenepat`, `pat2`/`spatS.T` | kept on T1..T8; `-`; the host's `spat` gives 256 as upstream's tests expect |
| `scene_follow`, `scene_go` | nothing cued into "-"; out of it as `pattern_step`; a take maps "-" to 0 |
| Arrange rows, the tag, `k_pat`, the Weave page | faint "-", `>-`, "-", "T2 -" and the stopped sentence |
| Steps' grid, `shown_own`/`shown_len`, `draw_steps_as` | "No pattern" returns before the grid |
| Every UI write (the 28 old `undo_keep` sites, `step_toggle`, `lock_knob`, `step_knob`, `bar_knob`, `knob_clear`, the list actions, `tap_copy_at`, `act_paste`, `mv_begin` and ROTATE, `pattern_shift`, `step_rec_key`) | refused at `pat_edit`: NO PATTERN with the page's hint, no stage |
| A kit's sound pages: a plain key / SEQ + key, a held key with a knob, PRESET, SEL | plays the kit; NO PATTERN; NO PATTERN; NO PATTERN |
| Weave's KEEP AS PATTERN, COPY TO EMPTY | refused |
| Feel's knobs, Steps' KNOB 2 to 4 and DRM LEN, Arrange's KNOB 3 AMOUNT | NO PATTERN with the page's hint (Steps "turn KNOB 1", Feel "Steps' KNOB 1", Arrange "turn KNOB 4") |
| `rec_key_off`, `seq_step_rec`, `seq_step_add_notes` | nothing written (`trk_off`) |
| `arrange_large`, the draw of Steps' bar count in large type | not drawn here (R7), large type is off |
| The display: Steps' key lights, a sound page's lock dot and values, Steps' KNOB 2 to 4 values, the Weave rows | still pattern 1's, display only, upstream's |

## Tests, and which were red first

| Test | Pins | Red before |
|---|---|---|
| `seq_test` `t_nopat` (a), (b) | a stopped track never fires (start, scene now, bar line, a clock in and its end, a tempo change); the next scene with the same pattern starts it from step 1 | a 12-step T2 played from 0 |
| (c), (d), (g) | "-" at a predicted line: T2's step 1 nudged -6 ticks not heard (and no ghost, melodic and kit); a "-" set after the prediction still stops; a meter of another bar length in the sixteenth before the line | pattern 0's step 1 at 86,821 (6 ticks before the line); pattern 1's 72 at 88,200 without the line block's test; notes at 47.75 |
| (h) | a pattern cue alone with "-" on the scene playing: no cued note, no ghost, stopped after the line | the cued pattern's step 1 at 86,821 and the track not stopped |
| (e), (f) | a key while recording, a knob, the count-in's key and REC's wait write nothing on T2; THROW's fill is T3's, not T2's | a lane, step 1 written, `ext_noted`, T2's fill |
| (i) | a key held across the line that stops its track writes nothing into pattern 1 | pattern 1's step 16 length changed |
| `nopat.xy` (upstream's) | Arrange K4, Steps K1, the reader's sentence, NO PATTERN on a step key | `spat2.2 == 256` got 1; the sentence missing |
| `nopat_edits.xy` | each guard removed in turn goes red (key_down, key_plays, knob_clear, knob_do, rec_knob, list_open, rec_tap, the count-in, SEQ + OCT, OCT armed, `key_midi`'s velocity, ed_check); the kit sound pages, KEEP AS, PRESET down from "-", the tag `>-`, Feel's hint, the undo (`expect cue2 0`), the latched editor a redo ends; R12's section and n-1's glow `#----------` | each case red on the tree without its guard; R12 red on `17983874`; n-1 red on `14647ea9` (black keys dark) |
| `store_migrate_test` `nopat_case` | 0xFF on T2 kept (`T2 -`), 0xFF on COND and 9 on T3 load as P1 | T2 loaded as P1 |
| `lint_pattern_none_test.py` | one case per shape the reviews found, the gate, a const pointer only read, waivers, no reason, stale | red on a stub rule first; the widened shapes red on the first form |

`make test` ran 393 tests at landing 4's end, `make check` clean; `t_song_drift`, `t_step_stale*` and `t_meter_ahead` pass
unchanged.

## Budgets

Against `main` `d07ade53`, and against landing 3's end (`38c76ca9`):

| | base | landing 3 | landing 4 (`83ed60c1`) | on the base |
|---|---|---|---|---|
| image | 614,016 B | 616,320 B | 618,616 B | +4,600 B |
| free slot (630,716 − image) | 16,700 B | 14,396 B | 12,100 B | −4,600 B |
| RAM code | 39,960 B | 39,960 B | 39,960 B | 0 |
| free SRAM | 12,032 B | 11,936 B | 11,904 B | −128 B |
| main stack | 8,168 / 12,288 | 8,172 | 8,172 | +4 |
| interrupt stack | 4,964 / 5,888 | 4,964 | 4,964 | 0 |
| CPU1 stack | 2,008 / 2,560 | 2,008 | 2,008 | 0 |

By group: the sequencer +384 B and 32 B of SRAM (`none`: 40 B, aligned), the pages and guards +1,204 B, the gate
(`pat_edit`, hints, the refusals) +540 B (the survey had priced 300 to 450), the second round's lint and R12 +164 B,
n-1 +4 B, the manual none. The 2,048 B SRAM spare is kept. No audio path.

## Gates

- `dsp_hash`: 1,030 cases, 0 differ or gone, 0 new.
- The look-ahead test, three legs ok.
- **The 4/4 WAV gate** (`LOOM_LOAD=0`, base `d07ade53`'s host from a detached worktree): `harbor` (29,837,356 B), `tirta`
  (39,840,812), `funk_strut` (37,053,484), `dusk_dub` (34,799,660) and `late_landing` (14,832,684) are `cmp`-identical;
  the control (the base's host twice on `harbor`) is identical.
- The final review is the branch's whole (R14), after these records.

## Known limits

- **A dropped "-" prediction can sound once** when a meter change lands at least a sixteenth before the line (a step
  longer than a sixteenth, e.g. TS_2, predicted at 46 for 48, the meter written in 46 and latched at 47): the step
  nudged early onto 48 fires at 47.75 with `mute_ov` dropped and plays, then 48 stops the track. This is landing 3's
  rule for every dropped prediction. The case with the change in the sixteenth before the line is clean and pinned.
- **The cue-only early switch.** A pattern cue's early switch has fired, then "-" is written before the line: the track
  runs until the next `bar_end`. The window is at most the nudge (Guideline 8).
- **A "-" undone after a stop prediction loses one step**, as any wrong mute prediction does.
- **Continue after a scene now while stopped** resumes a track that leaves "-" from its frozen position, not step 1.
- **(a)'s clock-in check is loose** (`count(E_ON, 0) >= 1`).
- **Display only, upstream's:** Steps on "-" lights pattern 1's steps on the key lights; a sound page's lock dot and
  Steps' KNOB 2 to 4 show pattern 1's values (turning them says NO PATTERN); the Weave page's rows draw pattern 1's
  steps under "T2 -".
- **R12's price.** On a kit's sound page on "-", a knob turned with a key held says NO PATTERN, so a player cannot shape
  the sound while auditioning a held key; a knob with no key held works. Holding the page button and turning a knob or
  PRESET refuses even a sound-only edit (n-2).
- **Two fixes have no observable red:** Feel's KNOB 3 no longer previews into pattern 1 (m-a), and CLEAR notes and locks
  says NO PATTERN once with no CLEARED (m-c). The first is pinned by the lint waiver and its callers' order, the second
  by `nopat_edits`' unsaid and snap checks.
- **The lint rule (b) reads whole functions.** In a function that calls `pat_edit` anywhere (`action_run`, through CLEAR
  SOUND), every local taken from `cur_pat` passes, so it relies on that function's other uses being reads (COPY's clip
  source). The docstring says so.
- **The lint's blind spots** (final review, no violation today): `lane_clear` and stores through a `lane_t *` (as in
  `step_vals_off`, `step_hit_off`) do not count as writes; inside a gated function it does not check that a write comes
  after `pat_edit` or uses its pattern; `seq.c`'s record paths' `trk_off` checks are held by no rule. Widen it when the
  next lane writer appears.
- **PASTE PATTERN and a few list actions read the shown pattern before the gate** (`act_paste_pat`, the preflights of
  `act_dup_bar`, `act_del_bar`, `act_double`, CLEAR SOUND). If "-" arrives while Steps' list is open (a song's scene
  change), PASTE can say PASTED and the others NO ROOM or CAN'T CLEAR before NO PATTERN. Nothing is written.
- **Steps' KNOB 1 turned fast down from P3 lands on P2** (`pattern_step(trk, -1)` moves one pattern; `main` went to P1).
  The next click corrects it; no data effect.
- **`seq_bar_step` has no callers left**, and its range moved from 0..15 to 0..bar-1; drop it in a later tidy.
- **The Weave page's "T2 -" and its sentence have no assertion**: the screen reader reads its knobs, not that text. The
  tag is pinned (`expect tag T2_hybrid>->S1`).

## Decisions

- **Free play's timing is upstream's** (R6, owner).
- **The pattern gate by construction, in place of a deny-list** (R11, owner): four missed entry points, then seven more;
  the gate and the lint.
- **A kit's sound pages on "-" play the kit and refuse writes** (R12, owner), over refusing every key (NO PATTERN on a
  tap) and over leaving the keys as step keys that refuse at the gate.
- **Black keys' glow kept on those pages** (R13): a visible regression, cheap, fixed in G8 before the gates ran.
- **The whole-branch review is landing 4's** (R14).
- **Three extra guards beyond the plan's list** (SEQ + OCT, OCT while step record is armed, `key_midi`'s velocity write),
  each with a red case; they became part of the gate's class.

## Unit figures

Not yet run. The unit run waits on the owner's go. Landing 4 is control rate: 2,296 B of flash and 32 B of SRAM over
landing 3, no audio path, so no `aud all` shift is expected, but that is not measured.

## Not done, and why

- **MIDI file export.** Upstream's `app/render.c`, `app/web.c` and `app/web/export/render.js` hunks have no counterpart
  here: n/a. `44dbf976`'s card parts (a card's comma, large type's pill) were already taken in round R.
- **Two manual wordings** the G8 review left for the final review ("up to four bars on a 64-step T1" read as a cap; fixed
  to "the end of T1's loop"): the NO PATTERN list's hint is named as "Steps' KNOB 1, Arrange's KNOB 4" where other
  pages say "SEQ, then KNOB 1", and a scenario comment on the glow.
- **Large type**: no "-" cells (R7).
