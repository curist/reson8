<!-- SPDX-License-Identifier: MPL-2.0 -->
# 84 · The time signature

2026-12-17 · landed on `loom-meter` (tip of landing 3: `38c76ca9`; branch point `main` `d07ade53`, the owner's answer
`abb150e4`); not yet merged, and not yet on a unit · landing 3 of [81](81-loom-v037-programme.md) ·
Design ·
Plan ·
[Source and adaptations](../upstream/SYNC.md#a552ed2e-the-time-signature-landing-3-of-81-2026-12-17) ·
landing 4 is [85](85-no-pattern.md)

**A project has a time signature.** HOME's SEL list on Arrange gains a TIME SIGNATURE row (4/4 by default; 3/4, 5/4,
6/4, 7/4, 6/8, 7/8, 12/8, and the rest of upstream's table). The bar is that signature's, and everything that counted
sixteen sixteenths now counts the bar: song slots, the cue to the next bar, FILL, the riser, the count-in, the click,
PAT LEN past 64, and WEAVE's PAT LEN. Turning the row fits every pattern of whole bars to the new bar. Upstream LOOM's
`a552ed2e` is the source. The sequencer here also predicts the bar lines ahead of time, which upstream does not, so
the port's real work is making that look-ahead follow a bar that changes length. In 4/4 nothing changes except two
cases that are listed below. `dsp_hash` reports 0 differ on all 1,030 cases, and five songs render byte for byte as
on the branch point. The change costs 2,304 B of flash and 96 B of SRAM at landing 3's end, and the unit has not
heard it yet.

## What landed

- **The model** (`app/seq/pattern.h`, `pattern.c`). Upstream's `MET_*` table with `METER_SIX`, `METER_MAX`,
  `meter_of` and `meter_beat`; `song_t.meter`, in the byte that was `rsv[0]`, so a song saved before reads as 4/4
  (0 is 4/4; no RESON-8 build ever wrote `rsv`, `git log -S`); `lens_t` with upstream's `lens_get`, `meter_len` and
  `meter_fit`, and ours, `lens_set`. `sizeof(song_t)` is asserted. `meter_of` clamps every read, so a byte torn by a
  take streaming into `pats` cannot index past the table.
- **The sequencer** (`app/seq/seq.c`, `seq.h`). `bar_now(s)` reads the latched `seq_t.meter`; `bar_steps` and
  `seq_bar_six` are upstream's. `in_bar` and the unmasked `bar16` count the bar. Upstream's hunks in `cond_plays`,
  `to_change`, `riser_plan` (`RISE_BARS` and the tail), `bar_len_update`, the extend and `ext_trim`, `rec_go`,
  `rec_count_in`, `seq_cue_left` and `six_tick` (count-in, change check, `line`, `wait`, click, `in_bar`) are in, hunk
  for hunk.
- **The pages and the list** (`app/pages.c`, `app/ui.c`). `A_METER` after SWITCH SCENES AT, `METER_NAME`; Arrange names a
  meter that is not 4/4 under the scene number and counts a cue's bar in it; Song's fill counts its bars (both clamped
  to 48, because the latched bar and the stored one differ for a sixteenth). `len_turn` and WEAVE's PAT LEN step by the
  bar past 64 (3/4: 64, 72, 84; WEAVE 12 to 60). CLEAR SONG keeps the meter.
- **The store, the dump, the host.** `patterns_clamp` takes a meter byte past the table as 4/4; the dump prints
  `song meter N/D` when it is not 4/4. The host gains `meter N/D` (the byte only, no fit; `meter MS`, the load model,
  stays, told apart by the slash), `rawmeter V`, `expect smeter`, `expect wvlenP`, and `bars N` / `song S:R` counting
  bars of the signature; `seqbench`'s bar, `per[]` and printout follow it.
- **The manual** (`docs/MANUAL.md`): the write-in-another-meter row, the Song page's bar sentence, "Time signatures", the
  HOME row. Landing 4's pass (G8) added the carried items: a scene switched at once, PAT LEN by the bar past 64, CLEAR
  SONG keeping the meter, the step table's scale and the 256 cap, undo to before the list opened, and DUPLICATE and
  PASTE BAR on a 16-step page.

## What changed in 4/4

Upstream's click and the throws' fills count the bar (`in_bar`), not track 1's span (`bar_six`), and a scene cued to the
next bar waits for the bar line rather than taking track 1's span end when that comes first. That differs from the old
behaviour in two cases, and nowhere else:

1. **Track 1's pattern is not whole bars** (a 20-step T1): the click's accent, the fills and the cue follow the bar, not
   track 1's span.
2. **A scene now in free play** (a white key pressed again while its scene waits, a clear's handover, an undo's
   follow-up) restarts track 1 between bar lines, which resets `bar_six`. Before, the click accent and the fills then
   followed track 1 and a cue took T1's span end. Now they follow the transport's bar and wait for the line.

No committed demo meets either case (`tirta`'s T1 is 20 steps and has no THROW steps; the demos are songs, with no
scene now and the click off), so the WAV gate cannot see them. `t_meter_ahead` (g) pins both. The manual's time
signature section says so.

## Adaptations (ours), and why

1. **One meter a sixteenth.** `bar_now` reads only `seq_t.meter`, latched at a start (before the SPP split, so SPP's
   bar is right) and in `six_tick` after the count-in block. The count-in keeps the meter it started in, and a change
   during it lands on the downbeat. Upstream reads the stored byte everywhere; here the look-ahead must see the same bar
   the sixteenth does.
2. **The latch drops predictions and re-places whole-bar tracks** (`meter_latch`). When the bar's length changes
   (3/4 and 6/8 move no line, so they do not: review M1, ruling R8), every track's `sw_pat` and `mute_ov` are dropped, so
   the next line decides as if nothing had been predicted. A running track whose span is whole bars and whose origin is
   off the new bars is put back on them (`org_tick` moved to the bar line at or before it; `resync`'s placement was
   factored into `grid_place` to do it). Without it, a track kept its off-bar phase for good after a meter change
   (`t_meter_ahead` (j), red: T1's step 1 at 44, not 48). A switch that already fired early (`early_sw`) stands.
3. **The playing MOD pattern is re-placed the same way** (review I1, N1). `meter_fit` resizes MOD patterns, but the MOD
   playhead is its own counter and a shortened length wrapped it at once: a 16-step pattern made 12 by 4/4 to 3/4 in
   sixteenth 29 wrapped at 30 and sat off the bars for good. The latch now puts its step 1 on the line at or before it
   and its playhead from there, and plans its lanes again (`mod_edit = 1`). It runs also when step 1 is already on a new
   line but the playhead is past the shortened span (N1). Cases (l), (n) and a lane in (l).
4. **The look-ahead's bar lines are the latched meter's** (`on_line`). `fire_step` and `line_plan` took 384 ticks and
   `& 15u`; they test `on_line`, six_tick's own test. The looped change's jump is counted as six_tick counts it
   (`cl_left` less the lines before the jump, `n = (line-1)/b - (first-1)/b`), exact under a meter changed inside the
   loop, and `cl_len` is gone.
5. **SPP, the count-in and the starts use the bar.** Round R's `const int bar = 16`, `bars_in * 32` and `tick0` take
   `bar_now`. The bar lint (below) is there because that line was written after the plan was.
6. **The undo is ours, and exact** (`UARR_METER`). Upstream's undo re-fits, so 4/4 to 7/4 (256 to 252) and back gives 144
   for a 256-step pattern and 16 for a 12-step one. Here the U_ARR stage holds one image of every length (`lens_get`,
   96 B) and the song; an undo writes the lengths (`lens_set`), a compiler barrier, the song without the meter, a
   barrier, then the meter byte last. The list writes in the same order (`meter_fit`, barrier, `pats.song.meter`)
   because `meter_latch` reads the lengths. `six_tick` runs in the audio interrupt on core 0, the UI's core, so a
   compiler barrier orders the stores. The stage's region is an image, not live bytes, so `uh_apply` changes nothing
   live (the review's I1: it had written the target meter before `lens_set`).
7. **The two Arrange/Song drawing adaptations.** `arrange_large` has no meter drawing (R7): `large_type()` returns 0 in
   this fork, the code never runs, and its ten cells fill the band. The meter is in the shared hash.
8. **A bar lint** (`tools/lint_seq_clock.py`, rule (d)): in `app/seq/seq.c`, outside `bar_now` and `bar_steps`, no bar
   arithmetic with a bar counter as an operand (`& 15u`, `% 16`, `% 384u`, `16u *`, `* 32`, with or without `u`) and no
   `bar = 16`. The only waiver is `fire_fills`' `% 16`, upstream's (the fills' figures are 16 sixteenths in every meter).

## Tests, and which were red first

Each landing-3 test was written by the group that made it green (ruling R1), and run red on the tree before that
group's code.

| Test | Pins | Red before |
|---|---|---|
| `seq_test` `t_meter` (upstream's four parts, plus a `lens_set` round trip) | the fit, a song in 3/4, a cue to the next bar of 28, 4/4 to 3/4 at sixteenth 5, a looped change in 3/4 | cannot be red: its symbols are new |
| `t_meter_ahead` (g) | the two 4/4 changes: click's downbeat at 20 and 6/22, the scene at T1's span end | red on `1c00b052`: `S.scene == 0`, accents at 0, 16, 20 |
| (j) | a whole-bar pattern put back on the bars | red without the re-placement: T1's step 1 at 44 |
| (e) | the count-in in 3/4 and 6/8 (REC, a bar of it, the click every 2 sixteenths, the downbeat at 12; 4/4 set during it counts from the downbeat) | red with `16u * count_in` in `tick0`, with the click on `& 3`, and with `beat` read from the stored meter |
| (a), (b), (d), (f) | a dropped prediction; a step 1 nudged early onto a 3/4 line; a looped change re-metered to 5/4 and 3/4; FILL in the last 12 sixteenths | red on `490c836c` (before the look-ahead): the step plays on the line, the nudged step twice, no FILL note |
| (c), (h), (i), (k) | the `in_bar` invariant; REC's extend and trim in bars of 12; SPP in 3/4 (its origin, below); an early switch whose line goes | pinned; (h) needs a step nudged six ticks early so the extend falls before the latch |
| (l), (m), (n) | the MOD pattern's step 1 at 36 and 48 and its lane planned again; 3/4 to 6/8 keeps a prediction and an off-bars track's phase; the playhead past the shortened span | red on `f2822d47`/`d25f1c0e`: `mod_pos` 5 at 35, the old pattern's step at 23.5, `mod_pos` 9 at 23; (l) red without `mod_edit` |
| `lint_seq_clock_test.py`, rule (d) | SPP's bar of 16, a mask, a counter times 16u, and nine more spellings; the waiver; a stale waiver; SPP's bar put back in a copy of the tree | red before the rule, and before the spellings: `expected exit 1, got 0` |
| `store_migrate_test` `meter_case` | a meter byte of 9 loads as 4/4; 3/4 round-trips | red before: `unknown command rawmeter`; made to bite by `expect smeter` (with `patterns_clamp`'s two lines out it reads 9) |
| `lookahead_test.sh`'s third leg (`lookahead_meter.xy`) | a cued pattern, 3/4 then 4/4 set mid-sixteenth: same MIDI out (553 lines) and same project off and on, and the meter heard | red before: `not a number "3/4"`; without the meter the MIDI differs (not vacuous) |
| `meter.xy` | the list row, the fit (plen 12, `smeter 1`), the bars leg (`six` 12 then 24) | red on `f9a1f148`: no row |
| `meter_undo.xy` | 7/4 gives 252 and undo 256; a 12-step pattern stays 12; WEAVE 48 to 56 and back; the full-pool limit | red with upstream's re-fit undo: `plen1 144` for 256 |

`make test` ran 390 tests at landing 3's end, `make check` clean. `make check` was red on `1c00b052` to `c66caaee`
(`lint_pattern_copy` misread `lens_get`'s length bytes; mended in `01eee4dc`): do not bisect onto those. `490c836c`
alone predicts 4/4 lines in a non-4/4 song (case (f)), also fixed by `c66caaee`.

## Budgets

Against `main` `d07ade53` (build `045A1CBD`), at landing 3's end (`38c76ca9`):

| | base | landing 3 | change |
|---|---|---|---|
| image | 614,016 B | 616,320 B | +2,304 B |
| free slot (630,716 − image) | 16,700 B | 14,396 B | −2,304 B |
| RAM code | 39,960 B | 39,960 B | 0 |
| free SRAM | 12,032 B | 11,936 B | −96 B (`met_lens`) |
| main stack | 8,168 / 12,288 | 8,172 | +4 |
| interrupt stack | 4,964 / 5,888 | 4,964 | 0 |
| CPU1 stack | 2,008 / 2,560 | 2,008 | 0 |

The flash is the sequencer's 760 B (3.3), 68 B (3.4), 1,308 B for the pages and the undo, then the review's fixes
(+164 B, −4 B). The 96 B of SRAM is the undo's image of every length, and it is the only SRAM. Reduction: none claimed;
this is a feature. Host timings and instruction counts say nothing about the unit.

## Gates

- `dsp_hash`: 1,030 cases, 0 differ or gone, 0 new, at every commit.
- The look-ahead test, three legs ok (recording; lock-ramp CCs 204 and 149; the meter leg).
- **The 4/4 WAV gate** (`LOOM_LOAD=0`; the branch point's host built in a detached worktree at `d07ade53`): `harbor`,
  `tirta`, `funk_strut`, `dusk_dub` and `late_landing` render `cmp`-identical to the branch point; the control (the
  branch point's host twice on `harbor`) is identical too. Run again at landing 4's end: the same five, identical.
- The final review of the branch is the whole branch's (ruling R14).

## Known limits

Each is stated here because a reader will meet it, and each was weighed against Guideline 8 (no machinery for a case the
engine barely produces).

- **`bar_len` keeps the old meter's floor until track 1 restarts.** Track 1's span follows at its next restart, as after
  PAT LEN; a floor changing mid-span would fire `top` early. Upstream is the same.
- **`meter_latch` snaps tracks that were started off `line_base`'s grid** (a page start, an SPP rest, a scene now) onto
  the new bars when their span is whole bars. A scene-now track going back onto the bar is what a player wants. For
  SPP it moves whole-bar tracks onto the press-relative bars, not the DAW's; that is the SPP origin below.
- **A dropped prediction sounds once.** A step whose prediction the latch dropped plays at its scheduled time with the
  offset it was scheduled with, once.
- **An early switch whose line went** (a step 1 nudged early by more than a sixteenth on a slow scale): the scene and the
  song catch up at the next real line; `early_sw` stays set until then, so free play's `top` and a cue to T1's end are
  off until track 1 restarts. Pinned by (k).
- **x/8 counts that are cosmetic or tooling:** the cued scene's key blinks on `step_tick & 3`, so in 7/8 the blink drifts
  against the bars; Arrange's "in N beats" counts quarters where the click clicks eighths; the riser tail's "a beat" is
  four sixteenths; the host's `seqfire` says "sixteenth SIX of the next bar" with `% 16u`. The first three are
  upstream's.
- **REC's extend with a meter change.** `ext_len0` holds the old meter's length, so a change during a take lets
  `ext_trim` bring the old length back; an extend inside an open meter stage (within `UNDO_RUN_MS`) is captured at
  close, so the meter's undo also reverts it; `met_lens` is stale if an extend grows a pattern while the list is open.
  Rare: a meter change while recording with extend.
- **DUPLICATE BAR and PASTE BAR grow a pattern by 16-step pages**, not by bars (R9; upstream's). In 3/4, DUPLICATE BAR
  on a 12-step pattern gives 32. The manual says they act on a page of 16 steps. Pages stay 16 keys.
- **The undo's limit on a full pattern memory.** Steps past a shortened end stay in the memory while it holds them, so
  the undo gives the length back exactly. If the memory was filled meanwhile (another track's step 70 took the quarter),
  the undo gives the length and the step is empty. The manual states it beside "steps past the end stay"; meter_undo.xy
  pins it.
- **Host artefacts.** `bars 1` from a fresh start ends one sixteenth before the line (its count is the absolute
  `step_tick`, which is 1 at the first sixteenth); `meter.xy` is written around it. The fit-then-meter write order has
  no test that can catch it (the host runs the sequencer synchronously); code, barriers and comments hold it.
- **The look-ahead leg uses one offset pair** (60 ms and 20 ms at 120 BPM, by the host's wall clock), unswept. It is red
  only on the missing command; its non-vacuity check (`mnone`) covers the leg.
- **Small:** `meter_latch` costs up to two divides a track, once per change; it ends a held loop and a kit's runtime as
  `resync` does; `seq_cue_left` reads `meter` and `in_bar` without a snapshot (the result is reduced modulo the bar and
  the pages clamp; leave the clamp); WEAVE's PAT LEN calls `seq_bar_six` three times (upstream's).

### SPP's origin (round R's, not fixed here)

`do_start` turns a pointer into a slot, bars and `rest` sixteenths, but starts `step_tick` and `in_bar` at 0. The next
bar line therefore comes a whole bar after the start, not after the sixteenths left in the DAW's bar. This is
upstream's and round R's, in 4/4 too. This landing takes the bar from `bar_now` and pins the origin (`t_meter_ahead`
(i)); it does not move it. The fix (`step_tick`, `in_bar` and `bar_six` from the pointer) is its own change, on
[the to-do list](TODO.md).

## Decisions

- **"-" in free play keeps upstream's timing** (R6): see [85](85-no-pattern.md).
- **No meter drawing in `arrange_large`** (R7): the code never runs.
- **The equal-bar meter changes** (3/4 and 6/8, 6/4 and 12/8) neither drop predictions nor re-place (R8): the lines do
  not move.
- **DUPLICATE and PASTE BAR stay on 16-step pages** (R9); the manual says it.
- **The x/8 counts, the extend with a meter change and `seq_cue_left`'s unsnapshotted read are recorded, not coded**
  (R10).
- **Subagents stood in for pi and GPT Astra** (R2): implementers on Claude Sonnet (Opus for the two sequencer groups),
  reviewers on Opus.

## Unit figures

Not yet run. The unit run waits on the owner's go. The quick round (one firmware, one song write, `load_probe` on the
usual songs, the restore at the end) is the plan's; landing 3's code is control rate and the 96 B of SRAM and 2,304 B of
flash are all it adds, so no audio-path figure is expected to move.

## Not done, and why

- **MIDI file export.** Upstream's `app/render.c`, `app/web.c` and `app/web/export/render.js` hunks have no counterpart
  here: n/a.
- **A fix for SPP's origin**, above.
- **Large type's meter**: R7.
- **Minors left:** `line_plan`'s inner `b` shadows the outer; `seq_test`'s `ma_invariant` repeats loop 3's body.
