<!-- SPDX-License-Identifier: MPL-2.0 -->
# 35 — The shared voice path: before, ranking, after

**Status:** record, 2026-11-18. Design: `docs/superpowers/specs/2026-11-18-shared-voice-path-design.md`; plan:
`docs/superpowers/plans/2026-11-18-shared-voice-path.md`. Every figure is unit 2's (0FD2) with **Bluetooth audio
(A2DP) off** (owner, during the run): not comparable with `32-pm-pulse-landing-2026-11-17.md` §5 or earlier records.
The runs themselves are in the workspace memo.

## 1. Before

Build `81D50459` (this branch's head after the plan's Tasks 1–5: the tools and the probe, no DSP change; RAM code
31,072 B, free SRAM 19,480 B, image 455,160 B — the item's RAM baseline). Three runs of each case; no crash, guard trip
or dropout in any. `load` is core 0's (the Status page, 1 % steps); "voices both cores" is the profiler's synth0 +
synth1 (% of one core); slowest blocks are % of a block's budget.

| case | before runs | median | spread |
|---|---|---:|---:|
| chordstart hybrid 60 bpm 60 s: load | 14 / 14 / 14 | 14.0 | 0.0 |
| chordstart hybrid 60 bpm: slowest block | 80.6 / 78.7 / 77.6 | 78.7 | 3.0 |
| chordstart pm 60 bpm 60 s: load | 15 / 14 / 14.5 | 14.5 | 1.0 |
| chordstart pm 60 bpm: slowest block | 57.2 / 56.9 / 56.9 | 56.9 | 0.3 |
| chordstart pulse 60 bpm 60 s: load | 15 / 15 / 14.5 | 15.0 | 0.5 |
| chordstart pulse 60 bpm: slowest block | 40.9 / 40.6 / 40.4 | 40.6 | 0.5 |
| hybrid x1: load | 18 / 18 / 18 | 18.0 | 0.0 |
| hybrid x3: load | 22 / 22 / 22 | 22.0 | 0.0 |
| hybrid x6: load | 27 / 27 / 27 | 27.0 | 0.0 |
| hybrid x6: voices both cores | 25.9 / 25.7 / 25.8 | 25.8 | 0.2 |
| pm x1: load | 18 / 18 / 18 | 18.0 | 0.0 |
| pm x3: load | 22 / 22 / 22 | 22.0 | 0.0 |
| pm x6: load | 27 / 27 / 27 | 27.0 | 0.0 |
| pm x6: voices both cores | 28.1 / 28.1 / 28.1 | 28.1 | 0.0 |
| pulse x1: load | 16 / 16 / 16 | 16.0 | 0.0 |
| pulse x3: load | 18 / 18 / 18 | 18.0 | 0.0 |
| pulse x6: load | 21 / 21 / 21.5 | 21.0 | 0.5 |
| pulse x6: voices both cores | 16.9 / 16.9 / 16.9 | 16.9 | 0.0 |
| retrig hybrid x6: slowest block | 61 / 60 / 60 | 60.0 | 1.0 |
| retrig hybrid x6: voices both cores | 41.4 / 41.3 / 41.4 | 41.4 | 0.1 |
| retrig pm x6: slowest block | 35 / 36 / 35 | 35.0 | 1.0 |
| retrig pm x6: voices both cores | 22.3 / 21.3 / 22.3 | 22.3 | 1.0 |
| retrig pulse x6: slowest block | 29 / 29 / 29 | 29.0 | 0.0 |
| retrig pulse x6: voices both cores | 12.3 / 12.3 / 12.3 | 12.3 | 0.0 |
| sixteen hybrid 120 bpm, 60 s: slowest block | 77.8 / 78.2 / 78.7 | 78.2 | 0.9 |
| sixteen hybrid 120 bpm: load | 59 / 58.5 / 57.5 | 58.5 | 1.5 |
| sixteen hybrid 120 bpm: load 60 s | 56 / 54 / 55 | 55.0 | 2.0 |
| sixteen hybrid 120 bpm: voices both cores | 85.7 / 85.5 / 85.5 | 85.5 | 0.2 |
| sixteen hybrid 180 bpm, 60 s: slowest block | 79.2 / 79.1 / 78.4 | 79.1 | 0.8 |
| sixteen hybrid 180 bpm: load | 60.5 / 60 / 59.5 | 60.0 | 1.0 |
| sixteen hybrid 180 bpm: load 60 s | 57 / 58 / 57 | 57.0 | 1.0 |
| sixteen hybrid 180 bpm: voices both cores | 87.3 / 87.2 / 87.4 | 87.3 | 0.2 |
| sixteen pm 120 bpm, 60 s: slowest block | 60.9 / 60.9 / 60.8 | 60.9 | 0.1 |
| sixteen pm 120 bpm: load | 49 / 49 / 49 | 49.0 | 0.0 |
| sixteen pm 120 bpm: load 60 s | 49 / 49 / 49 | 49.0 | 0.0 |
| sixteen pm 120 bpm: voices both cores | 70.2 / 70.2 / 70.2 | 70.2 | 0.0 |
| sixteen pm 180 bpm, 60 s: slowest block | 60.8 / 60.9 / 60.7 | 60.8 | 0.2 |
| sixteen pm 180 bpm: load | 49.5 / 50 / 50 | 50.0 | 0.5 |
| sixteen pm 180 bpm: load 60 s | 49 / 50 / 49 | 49.0 | 1.0 |
| sixteen pm 180 bpm: voices both cores | 70.3 / 70.3 / 70.3 | 70.3 | 0.0 |
| sixteen pulse 120 bpm, 60 s: slowest block | 44.4 / 44.4 / 45.9 | 44.4 | 1.5 |
| sixteen pulse 120 bpm: load | 34 / 34 / 34 | 34.0 | 0.0 |
| sixteen pulse 120 bpm: load 60 s | 34 / 34 / 34 | 34.0 | 0.0 |
| sixteen pulse 120 bpm: voices both cores | 40.5 / 40.5 / 40.5 | 40.5 | 0.0 |
| sixteen pulse 180 bpm, 60 s: slowest block | 44.6 / 44.5 / 45.1 | 44.6 | 0.6 |
| sixteen pulse 180 bpm: load | 34 / 34.5 / 34 | 34.0 | 0.5 |
| sixteen pulse 180 bpm: load 60 s | 34 / 34 / 34 | 34.0 | 0.0 |
| sixteen pulse 180 bpm: voices both cores | 40.5 / 40.5 / 40.6 | 40.5 | 0.1 |
| song engines: aud all mean | 42.4962 / 42.5138 / 42.5271 | 42.5 | 0.0 |
| song engines: guard+drops | 0 / 0 / 0 | 0.0 | 0.0 |
| song engines: slowest block | 68.0815 / 67.4477 / 68.8424 | 68.1 | 1.4 |
| song engines: voices both cores | 48.9453 / 48.9821 / 48.9902 | 49.0 | 0.0 |
| song session: aud all mean | 53.0719 / 53.0334 / 53.0487 | 53.0 | 0.0 |
| song session: guard+drops | 0 / 0 / 0 | 0.0 | 0.0 |
| song session: slowest block | 81.5922 / 82.8634 / 82.5877 | 82.6 | 1.3 |
| song session: voices both cores | 69.2856 / 69.2152 / 69.2349 | 69.2 | 0.1 |

Notes: `sixteen hybrid`'s run 2 stopped on a screen-navigation flake the first time and was re-taken alone after
run 3. `chordstart hybrid` sounds 8 of its 16 voices: the load admission (`LOAD_ADMIT`) holds
the rest back at the start, which is the guard working, so its slowest block is the guard's ceiling, not sixteen
voices'.

### The split (the probe build, `XY_VPROF=1`, one run each)

Ticks a voice-sample (% of one core × 5.442 / voices; the probe's own clock reads included):

| case | engine | sub-block set-up | per-sample loop | chunk, held | chunk, fresh |
|---|---:|---:|---:|---:|---:|
| PM `e-piano` ×6 | 8.53 | 1.39 | **11.91** | 2.29 | 0.00 |
| PM ×16, 120 BPM | 8.51 | 1.49 | **11.90** | 1.89 | 0.00 |
| pulse `reed` ×6 | 1.83 | 1.40 | **8.57** | 1.71 | 0.00 |
| hybrid `grand` ×6 | 13.18 | 1.35 | 5.60 | 1.43 | 0.00 |
| hybrid ×16, 120 BPM | 19.90 | 1.44 | 5.72 | 1.19 | 0.00 |

The ~6 ticks the recon could not place are the per-sample loop itself: the filter and the outputs measured apart are
4.55 + 2.82 ticks, the loop that does both with the ramps, the sends and the meter **13.9** (bench below). A fresh
voice's chunk is ~600 ticks once (sixteen of them ~1.8 % of one block): the chord start's set-up is not where a worst
moment goes; the slowest chord-start blocks are the sixteen voices' steady cost plus the sequencer's note firing
(`seq` 8–15 % in those blocks). (`--only sixteen --engine16 pulse` on the probe build stopped on the same navigation
flake; the pulse's split above is from ×6 and chordstart.)

### Bench (`XY_BENCH=1`, three runs, ticks a sample; the runs agree within 0.1)

| kernel | ticks | | kernel | ticks |
|---|---:|---|---|---:|
| `svf24` | 4.55 | | `loop24` | 13.92 |
| `svf12` | 2.75 | | `loop24 quiet` | 10.85 |
| `out` | 2.82 | | `loop12` | 11.58 |
| `voice` | 12.07 | | `loop12 quiet` | 7.66 |

## 2. Ranking

- **The settled loop (spec §6.1): built.** Its gate: the bench saves 3.07 ticks a sample (lp24) and 3.92 (lp12)
  against the 0.5 needed (an overstatement: the bench's full kernel runs the sends, which a voice that qualifies never
  does — the final review's catch; §3's on/off on the unit is the figure to trust), and the host counts the condition in 99.5 % of the sixteen-voice PM and pulse cases'
  mono sub-blocks (`SYNTH_COUNT`). Sixteen PM voices: ~49 ticks a sample, ~9 % of one core over both.
- **A held chunk's reads (§6.3): dropped before building.** 1.4–2.3 ticks a voice-sample go to a held voice's
  chunk on the quick path. The candidate was to keep the engine's eight knob reads, the octave and the character's
  type and mix when nothing moved (the quick path's signature `CQ_P` leaves them out). But a read (`P()`) is two loads
  and a compare: the eleven of them are ~100 cycles a chunk, ~0.1 tick a voice-sample — under every case's run spread,
  and extending `CQ_P` adds seven reads a track to every stretch's set-up. What else runs there: the pitch's sums, the
  engine's own chunk (PM's `pm_ctl`, whose fall moves every chunk: an engine's kernel, a non-goal), and `voice_chunk`
  itself runs from the flash (6.5 KB; our LOOM fork's 2026-11-04 probe saw ~125 cycles a `pf()` there, mostly not
  arithmetic). Where the 1.4 ticks go needs a split of `voice_chunk`'s parts on the unit; moving it into RAM does not
  fit this item's 2 KiB cap. Left open.
- **A fresh voice's set-up (§6.2): dropped.** ~0 in every split.
- **The sub-block set-up: looked at, no exact candidate.** 1.4 ticks a voice-sample: two envelope steps, the ramps'
  steps, the coefficients only when the cutoff moves (already memoised).

## 3. After: the settled loop (build `CC407B84`)

Build `CC407B84` = the settled loop (`38b1bb4`) on §1's tools: RAM code 32,188 B (+1,116), free SRAM 18,360 B. The
same cases, three runs each, A2DP off; no crash, guard trip or dropout. Before / after medians and the difference
(`load` rows at 1 % steps omitted where "voices both cores" says more):

| case | before runs | median | spread | after median | spread | delta |
|---|---|---:|---:|---:|---:|---:|
| chordstart hybrid 60 bpm: slowest block | 80.6 / 78.7 / 77.6 | 78.7 | 3.0 | 64.8 | 15.7 | -13.9 |
| chordstart pm 60 bpm: slowest block | 57.2 / 56.9 / 56.9 | 56.9 | 0.3 | 53.2 | 1.3 | -3.7 |
| chordstart pulse 60 bpm: slowest block | 40.9 / 40.6 / 40.4 | 40.6 | 0.5 | 37.9 | 1.2 | -2.7 |
| hybrid x6: voices both cores | 25.9 / 25.7 / 25.8 | 25.8 | 0.2 | 25.1 | 0.2 | -0.7 |
| pm x6: voices both cores | 28.1 / 28.1 / 28.1 | 28.1 | 0.0 | 25.2 | 0.0 | -2.9 |
| pulse x6: voices both cores | 16.9 / 16.9 / 16.9 | 16.9 | 0.0 | 14.1 | 0.0 | -2.8 |
| retrig hybrid x6: slowest block | 61 / 60 / 60 | 60.0 | 1.0 | 61.0 | 0.0 | +1.0 |
| retrig hybrid x6: voices both cores | 41.4 / 41.3 / 41.4 | 41.4 | 0.1 | 40.5 | 0.2 | -0.9 |
| retrig pm x6: slowest block | 35 / 36 / 35 | 35.0 | 1.0 | 35.0 | 0.0 | +0.0 |
| retrig pm x6: voices both cores | 22.3 / 21.3 / 22.3 | 22.3 | 1.0 | 20.2 | 0.0 | -2.1 |
| retrig pulse x6: slowest block | 29 / 29 / 29 | 29.0 | 0.0 | 29.0 | 0.0 | +0.0 |
| retrig pulse x6: voices both cores | 12.3 / 12.3 / 12.3 | 12.3 | 0.0 | 10.4 | 0.1 | -1.9 |
| sixteen hybrid 120 bpm, 60 s: slowest block | 77.8 / 78.2 / 78.7 | 78.2 | 0.9 | 77.0 | 3.0 | -1.2 |
| sixteen hybrid 120 bpm: load 60 s | 56 / 54 / 55 | 55.0 | 2.0 | 55.0 | 1.0 | +0.0 |
| sixteen hybrid 120 bpm: voices both cores | 85.7 / 85.5 / 85.5 | 85.5 | 0.2 | 83.5 | 1.5 | -2.0 |
| sixteen hybrid 180 bpm, 60 s: slowest block | 79.2 / 79.1 / 78.4 | 79.1 | 0.8 | 76.9 | 1.3 | -2.2 |
| sixteen hybrid 180 bpm: load 60 s | 57 / 58 / 57 | 57.0 | 1.0 | 57.0 | 2.0 | +0.0 |
| sixteen hybrid 180 bpm: voices both cores | 87.3 / 87.2 / 87.4 | 87.3 | 0.2 | 85.5 | 0.3 | -1.8 |
| sixteen pm 120 bpm, 60 s: slowest block | 60.9 / 60.9 / 60.8 | 60.9 | 0.1 | 61.0 | 0.1 | +0.1 |
| sixteen pm 120 bpm: load 60 s | 49 / 49 / 49 | 49.0 | 0.0 | 50.0 | 0.0 | +1.0 |
| sixteen pm 120 bpm: voices both cores | 70.2 / 70.2 / 70.2 | 70.2 | 0.0 | 71.1 | 0.0 | +0.9 |
| sixteen pm 180 bpm, 60 s: slowest block | 60.8 / 60.9 / 60.7 | 60.8 | 0.2 | 61.3 | 0.2 | +0.5 |
| sixteen pm 180 bpm: load 60 s | 49 / 50 / 49 | 49.0 | 1.0 | 50.0 | 0.0 | +1.0 |
| sixteen pm 180 bpm: voices both cores | 70.3 / 70.3 / 70.3 | 70.3 | 0.0 | 71.1 | 0.0 | +0.8 |
| sixteen pulse 120 bpm, 60 s: slowest block | 44.4 / 44.4 / 45.9 | 44.4 | 1.5 | 44.9 | 0.2 | +0.5 |
| sixteen pulse 120 bpm: load 60 s | 34 / 34 / 34 | 34.0 | 0.0 | 34.0 | 0.0 | +0.0 |
| sixteen pulse 120 bpm: voices both cores | 40.5 / 40.5 / 40.5 | 40.5 | 0.0 | 41.3 | 0.0 | +0.8 |
| sixteen pulse 180 bpm, 60 s: slowest block | 44.6 / 44.5 / 45.1 | 44.6 | 0.6 | 45.2 | 0.3 | +0.6 |
| sixteen pulse 180 bpm: load 60 s | 34 / 34 / 34 | 34.0 | 0.0 | 34.0 | 1.0 | +0.0 |
| sixteen pulse 180 bpm: voices both cores | 40.5 / 40.5 / 40.6 | 40.5 | 0.1 | 41.3 | 0.0 | +0.8 |
| song engines: aud all mean | 42.4962 / 42.5138 / 42.5271 | 42.5 | 0.0 | 40.9 | 0.0 | -1.6 |
| song engines: slowest block | 68.0815 / 67.4477 / 68.8424 | 68.1 | 1.4 | 68.0 | 0.9 | -0.1 |
| song engines: voices both cores | 48.9453 / 48.9821 / 48.9902 | 49.0 | 0.0 | 45.9 | 0.0 | -3.1 |
| song session: aud all mean | 53.0719 / 53.0334 / 53.0487 | 53.0 | 0.0 | 52.4 | 0.0 | -0.6 |
| song session: slowest block | 81.5922 / 82.8634 / 82.5877 | 82.6 | 1.3 | 83.1 | 1.5 | +0.5 |
| song session: voices both cores | 69.2856 / 69.2152 / 69.2349 | 69.2 | 0.1 | 68.0 | 0.0 | -1.2 |

`chordstart hybrid`'s after-spread (15.7) is the load admission letting a different number of its sixteen voices in
from run to run: not a measure of the voice path.

### The same binary, the loop on and off (the probe build, `synth_vp_mask` bit 0; two passes each, agreeing)

| case | loop off | loop on | difference |
|---|---:|---:|---:|
| PM ×6: the per-sample loop, % of one core | 13.23 | 10.00 / 10.10 | **−24 %** |
| PM ×6: voices both cores | 30.1 | 27.0 | −3.1 |
| pulse ×6: the per-sample loop | 9.89 / 9.90 | 6.92 / 6.91 | **−30 %** |
| pulse ×6: voices both cores | 18.7 | 15.8 | −2.9 |
| PM chordstart: slowest block | 60.7 / 60.5 | 56.2 / 56.2 | −4.4 |

### Verdict (spec §7)

**Kept.** Bit-identical (`dsp_hash` 0 changed; 319,295 settled sub-blocks compared with the full loop on the host).
Held voices' time −2.8 to −2.9 points for six PM or pulse voices (−10 %), the engines song −3.1 (its mean −1.6), the
chord starts' slowest blocks −2.7 to −3.7, all beyond the runs' spread; the same binary on and off confirms it is the
change and not the layout. **One case worse beyond its spread, looked into:** `sixteen pm` / `pulse` +0.8 to +0.9.
That case re-strikes all sixteen with the pool full, so every new note steals; a steal's fade-in ends at 0.9999997, not
1, and the first condition wanted exactly 1, so those voices never took the settled loop and paid for its test. On
the host the re-strike case (`vp pm restrike16`, new in `dsp_hash`) is settled in 25 % of its sub-blocks against 99.5 %
for held chords. §4 takes that.

## 4. The steady steal gain

The settled loop keeps the steal gain's multiply and needs only that it is not moving (`sg_step == 0`), not that it is
exactly 1: `sg + 0` is `sg`, and the product is the same expression as the full loop's, so the bits are the same. On
the host the re-strike case is settled in 97.4 % of its sub-blocks (171,600 of 176,128); 502,871 settled sub-blocks
compared with the full loop, no difference; a deliberate one-ulp fault in the settled branch alone aborts the check at
once. The re-strike case's fingerprint is the pre-loop synth's (`d2fb781ab4c574a3`, rendered at `a506776`).
The unit's numbers for this step: §5.

## 5. The steady steal gain on the unit (build `7EB27E73`, `60e32f2`)

One short pass of the cases it touches (owner: fewer runs, then wrap up), against §1's three-run medians and §3's.
RAM code 32,180 B (+1,108 over §1's baseline; the cap 2,048), free SRAM 18,392 B. No crash, guard trip or dropout.

| case | before | §3 (first form) | this build | before → this |
|---|---:|---:|---:|---:|
| sixteen PM 120: voices both cores | 70.2 | 71.1 | **62.5** | **−7.7 (−11 %)** |
| sixteen PM 120: load (60 s) | 49 | 50 | 45 | −4 |
| sixteen PM 120: slowest block | 60.9 | 61.0 | 56.3 | −4.6 |
| sixteen pulse 120: voices both cores | 40.5 | 41.3 | **35.4** | **−5.1 (−13 %)** |
| sixteen pulse 120: load (60 s) | 34 | 34 | 31 | −3 |
| sixteen pulse 120: slowest block | 44.4 | 44.9 | 42.1 | −2.3 |
| PM ×6: voices both cores | 28.1 | 25.2 | 25.1 | −3.0 |
| pulse ×6: voices both cores | 16.9 | 14.1 | 15.0 | −1.9 |
| engines song: `aud all` mean | 42.5 | 40.9 | 41.0 | −1.5 |
| engines song: voices both cores | 49.0 | 45.9 | 46.0 | −3.0 |
| engines song: slowest block | 68.1 | 68.0 | 68.8 | +0.7 (before's spread 1.4) |

One run, so its own spread is unknown; the held and re-struck cases moved by far more than §1's spreads (0–0.5).
`pulse ×6` reads 0.9 above §3's; one run cannot say whether that is the extra multiply or layout.

**Verdict: kept.** The re-struck sixteen, the case §3 left worse, is now the largest gain. The session song and the
chord-start cases were not re-run on this build.

## 6. What the item leaves

- **Headroom gained** (both cores' voice time): sixteen held-and-re-struck PM voices −7.7 points of one core, pulse
  −5.1; a song of the new engines −3.0 (its mean −1.5); the hybrid little (−0.6 to −2: its loop is the cheap part of
  its voice). Not spent here.
- **Open:** the held chunk's 1.4–2.3 ticks a voice-sample (§2: a split of `voice_chunk` on the unit first); the
  sub-block set-up (1.4, no exact candidate); the sound-changing candidates of the spec's §6.4, only if the owner
  wants more. The stereo loops have no coverage and no user (no engine sets `c.stereo`).
- **Deferred minors from the final review:** the settled loop's host check (`SYNTH_QUICK_CHECK`) is not in
  `run_tests.sh`; `vs_check` compares `amp_cur` with `!=`; the device's denormal mode for `glc` is assumed (the audio
  the same either way); `SYNTH_COUNT` copies `vs_settled`'s condition without its filter and character guards;
  `dsp_hash` calls `vp hybrid chord` stereo (it renders mono); the probe's split windows in `eng_split` / `retrig`
  are slightly off their frames; a stale release-time comment in `measure_load`'s sixteen case; `gen_build` takes
  any `XY_VPROF` other than `1` as off, silently.
