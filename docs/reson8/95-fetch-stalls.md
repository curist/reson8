<!-- SPDX-License-Identifier: MPL-2.0 -->
# 95 · Instruction-fetch stalls: smaller hot audio code

**2026-12-22 · Open.** On unit 1 about two fifths of the audio render's cycles are spent waiting for code from flash.
This record holds the evidence and tracks eight ways to cut that wait, one row each.

## 1 · What was measured

The AC79 has a stall counter per core (the SDK's `csfr.h` corex2 block: `C0_`/`C1_` `IF_UACNT`, `RD_UACNT`,
`WR_UACNT` beside `TL_CKCNT`, started by `DBG_CON` bits 0-2 and 8-10 as `cpu_effic_init` does). Nothing in the
firmware read them. A probe build on branch `lo-opt` (`d3491054`, `XY_VPROF=1`, the profiler's part 9) reads them.

- **Calibration.** A 100,000-iteration loop that stays in the cache takes 1.30 M cycles with 244 to 513 fetch-stall
  cycles (0.0 %), so `IF_UACNT` counts stalls and not fetches. `RD_UACNT` ticks once per load (100,003 for 100,000),
  so it is load latency, not misses.
- **afterswim playing** (the project in unit 1's slot 6, `main` `4A016620`'s code with the probe), AUDIO TO BT:

| Where | Share of its core | Fetch stalls |
|---|---|---|
| Core 0, `engine_render` | 61.4 % | 41.6 % |
| Core 1, `fx_job_timed` (the sends; chains into the voices' job) | 33.9 % | 34.6 % |
| Core 1, `core2_job` (voices) | 10.3 % | 31.9 % |
| Core 1, `bta_job` (SBC encode) | 6.0 % | 21.6 % |
| Core 1, `mst_job` | 1.9 % | 29.2 % |

  With the transport stopped, the render is 53 % fetch stalls. Core 0 is awake the whole time while playing (30 %
  stopped), so whole-core figures include the main loop; the table's are the render's own.

- **Why.** Code runs from flash through the instruction cache (32 KB, shared by both cores: §4) and is
  decrypted on fetch. Flash `.text` is about 603 KB and RAM code 38.6 KB; the code each block runs
  does not fit. The host's instruction model cannot see this, which is why felt costs about 11 points of a core on the
  unit (the probe's part 7) and a trace on the host.

pi32v2 LLVM 23.1.8-4 made the code smaller (image −3,680 B, RAM code −532 B) and the load flatter: on five songs the
mean rose 0.43 to 1.01 points and every song's worst block fell, by 0.8 to 7.3 points (`../../../FM1-HISTORY.md`
2026-12-22).

## 2 · The levers

Each lever is measured the same way: fetch-stall share (part 9) and `load_probe --song` on afterswim and sparekey,
one run per build. A lever that changes no sample needs only `dsp_hash` and the unit figures. A lever that moves
samples needs a listen.

| # | Lever | What changes | Feasible | Moves samples | Status |
|---|---|---|---|---|---|
| 1 | **Hot/cold splitting** | Set-up, retrigger and edge-case paths out of the hot functions (`noinline`, `cold`), so a hot function's cache lines hold its loops | yes | no | **traced, small in flash** (about 1.7 KB of lines, §5); neither a compiler's split nor a profile's branch weights gain anything (§6) |
| 2 | **One loop where we copied several** | Near-identical specialised loops (per-mode engine variants; `hyb_seg` and `hyb_seg4`'s fresh-note loops were one such pair, now `hyb_fresh`: the hybrid's share down 3 to 6 % on three songs, far less than its instruction count) folded into one loop driven by a small table, where the copies cost more in fetch than they save in-cache | yes, case by case | no, if the expression is kept | open |
| 3 | **Hot code placed together** | The functions a block runs laid out contiguously in flash, in call order (linker input-section order), so they do not evict one another | yes | no | **measured, no gain** (§3) |
| 4 | **Size optimisation where fetch-bound** | Hot flash code that does not stay cached built for size (`tools/size_fns.py` already does per-function minsize); unrolling and inlining kept for what stays cached | yes | no | **measured, worse** (§3) |
| 5 | **Work ordered for reuse** | Voices of one engine rendered back to back, effects in one pass, so an engine's code is fetched once a block and not once a voice. Each item already renders into its own output and joins in fixed order ([78](78-data-centric-render.md)), so the order does not change the sum | yes; interacts with core balance | no | **measured, no gain** (§3) |
| 6 | **Less code per block** | Control-rate work (coefficients, glides, knob follows) every few blocks where it does not need every block | yes | yes: per parameter, a listen | open |
| 7 | **More of the hot path in RAM** | RAM code by [70](70-ram-for-cpu.md)'s rule. SRAM to free for it: the step pool (`pats`, 71.9 KB: 80 pages of 64 twelve-byte steps, one for every pattern, 61,440 B; a smaller step is a store-format migration under [54](54-store-rules.md), about 20 KB at 8 bytes, and fewer pages caps a project), the effects' memory (`efx_mem`, 135 KB, sized for the worst case), or data-cache ways as RAM for data (`fm1_cache_ram.h`; experimental, and flash data reads slow down as ways are taken). At 0.35–0.65 points a KB, 8–20 KB is roughly 3–10 points | yes, within SRAM; freeing it is a change of its own | no | open |
| 8 | **Code per core** | If the two cores share the instruction cache's capacity, give each a distinct code set (core 1 RAM-only, say) so one does not evict the other's lines | only if the cache is shared: a probe decides first | no | **the cache is shared** (§4): core 1's flash code evicts core 0's, its RAM code does not |

## 3 · Results

**The hot set** (the probe's PC histogram, branch `lo-opt` `7a2c14c3`, checked against the stage profile: synth0 48.7 %
of the render's ticks against 44.7 % of its time, prep 13.7 against 14.8). The flash code that holds 90 % of core 0's
flash samples is 123 KB on afterswim and 92 KB on sparekey; RAM code's 90 % is four functions, 21 KB
(`master_process_core`, `voice_render`, `hyb_seg`, `synth_bus_out`). The hottest flash functions on afterswim:
`engine_render` 9.3 %, `voice_chunk` 4.6 %, `tide_loop_other` 3.5 %, `synth_prepare` 3.4 %, `meng_run` 2.9 %,
`hyb_tune` 2.5 %, `efx_ins_run` 2.2 %.

**Lever 3, placement** (unit 1, one run a build, A then B; A the same code linked as it is): the 201 hottest flash
functions (142 KB) linked first, densest first (`--symbol-ordering-file`). afterswim `aud all` 67.45 → 67.07, sparekey
68.44 → 68.50; no stage moved; the render's fetch-stall share 38.6 → 40.0 % and 35.6 → 35.7 %. Not kept: the hot set is
four times the cache, and order does not make it fit.

**Lever 7, a first RAM move:** `hyb_tune` and `tide_loop_other` into RAM (+6.7 KB RAM code) gave 67.45 → 66.74 and
68.44 → 67.49, about 0.12 points a KB, under [70](70-ram-for-cpu.md)'s 0.5. Not kept.

**Where SRAM could come from** (a host survey of 42 demo scores; estimates): the main stack and the kept spare (~2.5
KB); the effects pool, already 2 KB blocks refused dry when full, 66 → 63 blocks (6 KB; the busiest demo holds 63);
the canvas 60 → 40 rows (9.6 KB, the UI's speed of 2026-12-13); step pages 80 → 64 with the stored format kept by
mapping pages at save and load (12 KB; the busiest demo holds 62); two data-cache ways as RAM for main-loop data (8 KB,
a unit A/B); per-mode PSX reverb rings, 58 blocks (16 KB; first_light's delay 1/8D → 1/8, a listen); an 8-byte step,
the tricks moved to a project table as the kits' hits are (15–20 KB, a store migration under [54](54-store-rules.md)).
`step_t`'s fields need 86 bits, so no bit packing alone reaches 8 bytes. Lush cannot shrink without a compare-wrapped
ring (audio CPU: not planned). At 0.12 points a KB none of this pays yet; it waits for the probe below.

**What the counter counts** (probe part 12 on `lo-opt` `0a678f9e`, `tools/stall_cal.py`; core 0, interrupts off):

| Kernel | Cycles | Fetch-stall count |
|---|---|---|
| 64 multiply-adds, flash, warm | 613 a call | 0.1 a call |
| the same in RAM | 613 a call | 9.9 a call |
| the flash kernel once, after 3 ms of the render | 8,300 a call | 8,060 a call |
| a loop with one taken branch an iteration, flash / RAM | 12.0 an iteration, both | 0 / 2.6 an iteration |
| RAM code on core 0 beside core 1's RAM loop | unchanged | unchanged |

So: in flash code the count is cache misses, about 250 cycles (0.8 µs) a 32-byte line; in RAM code it is an artefact
that costs no cycle (the same cycles as the flash copy). A taken branch costs about 7 cycles wherever it runs, outside
the count. The cores do not contend for SRAM measurably. The render's ~40 % then splits as about 29 points (26-39) of
flash misses and about 11 of the RAM artefact: about 235,000 line misses a second.

**Why placement and single RAM moves gained little.** The hot flash code is 92-123 KB against a cache of about 32 KB:
moving 6.7 KB of it, or ordering it, leaves the rest thrashing. Misses fall only as the flash code a block runs shrinks
toward the cache's size. Levers 1, 2 and 4 count for the lines they take out of the hot set (not for branches), and 7
for the share of the set it moves.

**Lever 5, engine-grouped order** (branch `lever5-engine-order` `a80c7aee`, host byte-identical; unit 1, one run a
build): afterswim `aud all` 67.12 → 67.49, sparekey 68.64 → 68.74; the render's fetch-stall share unchanged (40.1 /
38.6 % → 39.9 / 41.6 % in matched windows). Not kept: an engine's code does not survive between its voices anyway.

**The names.** Until 2026-12-22 these runs were labelled by the workspace memo's slot list (slot 6 "loworbit", slot
4 "long_exp"); the unit's screen says slot 6 holds afterswim and slot 4 sparekey. The figures are the projects
played; the names above are corrected.

**The flash code one block runs** (whole functions, core 0 alone; §5 counts the lines touched, on both cores)
(branch `lever4-size` `df72582e`: the host built with `-finstrument-functions`,
`tools/block_trace.c` and `tools/block_set.py` over the unit's own slots 6 and 4, sizes from the device ELF). Core 0,
median per block: 80 / 78 KB of functions entered, 54 / 49 KB counting only the 256-byte cells the PC histogram hit;
the code run in 99 % of blocks is 52 / 51 KB (39 / 36 KB in hit cells). From one block to the next the set is the
same (median ~100 %): the misses are capacity, not new code. About 1,375 misses a block (~43 KB of line fills) sits
between the cache and the set. Every block: `engine_render` 10.8 KB, `voice_chunk` 10.4, `meng_run` 9.4, `render_head`
4.0, `synth_prepare` 3.6, `seq_advance` 2.4, `hyb_tune` 1.6 and about 220 small functions; in 40-70 % of blocks
`fx_source` 11.8, `efx_ins_run` 9.2, `x_render` 6.9, `render_voice` 3.8. So the set is 1.5-2.5 times the cache.

**Lever 4, the hot flash set built for size** (`size_fns.py` `FETCH`, off by default, `XY_FETCH=1`): 114 functions
84,440 → 68,262 B, image −13,784 B, the per-block set 80 → 71 and 78 → 69 KB. Unit 1, one run a build: slot 6 `aud
all` 67.12 → 73.14, slot 4 68.65 → 73.27. Core 0's fetch-stall cycles fell 0.6 points of the core and its other
cycles rose 6.8 (inlining and unrolling lost); core 1's effects job rose 118.5 → 141.4 Mcyc/s. Not kept: while the set
stays over the cache, size alone does not pay for slower code. `dsp_hash` 0 differ, though the host does not run
`size_fns.py`.

## 4 · The cache, measured

Unit 1, 2026-12-23, probe build `B3FCE0CD` (branch `hotcold-cache-probe-main` `1ddf5706`, never merged: no Bluetooth, the store
read only), three rounds that agree; the unit went back to its firmware after (`../../../FM1-HISTORY.md` 2026-12-23).

- **Size: 32 KB**, 8 ways of 4 KB, 32-byte lines. Straight-line code run warm costs 0.3 stall cycles a line up to 31 KB,
  3.7 at 32 KB, 71 at 33 KB, 134 at 34 KB and 248 from 36 KB on. A set of 8 lines loses all of them to a ninth, which is LRU's
  shape. JieLi's AC7911BA datasheet V1.1 (an AC791N part; the FM-1's own package is not confirmed) says the same: "32KB
  I-Cache 8way".
- **One cache for both cores.** Core 0's warm 20 KB costs 0.3 stall cycles a line with core 1 idle, in RAM code or running the
  same code, and 240 with core 1 running another 20 KB of flash code. The cores run in turn agree: core 1 warms core 0's
  code, and evicts it.
- **A miss** costs about 250 cycles a line in straight-line code, which is the line's transfer time at the flash's clock
  (64 clocks at 80 MHz; worked out, not measured apart), so decryption adds nothing visible. Lines 1 to 4 KB apart cost about 700
  each; that may include fetching the line after. So §3's 235,000 misses a second, which took 250 cycles for every one, is an
  upper bound.

## 5 · What a block touches

Host runs mapped onto the device ELF of `0178d824`, not unit measurements (branch `worktree-agent-a35c4d980f278c26d`
`bed57ee9`: `tools/heat_trace.c`, `tools/heat_map.py`; tables in `build/hotcold/heat/`). Source coverage read around every
`engine_render`, afterswim and sparekey from the unit's store, and 42 demo scores for what is cold. Another way of mapping
a basic block moves core 0's figure from 35 to 37 KB. The SBC encoder (at most 2 KB more), the interrupts and the screen code are not in
it. No cell of the unit's PC histograms called never run held a sample, over the third to half of the samples that could be matched.

| Flash lines a block, median | KB |
|---|---:|
| Core 0 | 35.1 |
| Core 1 | 23.1 |
| Both, shared lines once | 44.4 (1,422 lines; the cache holds 1,024) |
| Both, after a realistic split (runs of 64 B or more, cold in all 44 songs) | 42.7 |
| Both, only the bytes run, perfectly packed | 34.4 |

- **It is capacity, not placement.** The median set has 11 lines for its 8 places, and 115 of the 128 sets are over. 98 % of the
  lines are in runs of two or more. The gain should come set by set as each drops to 8 lines (inferred).
- **Splitting the flash code** takes out about 1.7 KB of lines: most cold code is already in long runs no block fetches.
  `engine_render` is the largest target: 207 lines a block, 5.0 of its 10.8 KB run in 90 % of blocks or more (`drain`,
  `render_sub`'s rare paths and `midi_mods` go).
- **RAM code: about 6.7 KB of the 30.8 KB mapped** ran in under 10 % of the blocks of every one of the 44 songs. The largest:
  `voice_samples`' character types (1,232 B) and its filter arms with the character on (600 B), `fx_riser` (1,134 B, kept by
  the owner on a unit figure, [70](70-ram-for-cpu.md)), `knot_render`'s noise and strike (~800 B), `sample_loop`'s HP12, BP12 and
  LPBP full arms (742 B), `koi_render`'s water and drops (~470 B). A song that uses one would run it from the flash.
- **Lever 2's best case** is the fresh-note loops of `hyb_seg` and `hyb_seg4`: one body for both, about 650 B of RAM code
  (estimate).
- **Flash code worth its RAM**, by lines a block for its size: `core2_job` 862 B for 27 lines, `synth_order` 690 B for 21,
  `fx_filt_coefs` 824 B for 19, `synth_prepare` 3,576 B for 59; in some songs only, `delay_extras` 2,712 B for 81 and `do_lush` 2,828 B
  for 47.

## 6 · Room in the RAM, and the compiler

**The room** (`main` `0178d824`; size builds in a scratch copy, no tests and no unit run; `build/hotcold/ram/`). RAM code is
38,432 B and 14,568 B of SRAM is free, 12,520 B over the 2,048 B the build keeps spare. Each step adds to the one above:

| Step | RAM code | Usable SRAM | Image, room in the slot | Who pays |
|---|---:|---:|---:|---|
| Today | 38,432 B | 12,520 B | 1,008 B | |
| A: the voice's mono loops for the character types that run on the bus only (`char_stage`; `char_prep` lets ring and tape through), two clock routines | 37,032 B | 13,928 B | 1,692 B | nobody |
| B: one `hyb_tail_block` for its two inlined copies, `prepare_bus_gains` and `fx_riser` to the flash | 33,504 B | 17,448 B | 2,960 B | felt (not measured), a sounding riser (at most 0.69 points) |
| C: KNOT to the flash | 30,708 B | 20,232 B | 1,856 B | 9 demo songs, up to 3 points at sixteen voices; no project on unit 1 |

felt (7 of unit 1's 8 projects), KOI (5) and the SBC filter stay. felt's 8.6 KB in RAM was never measured on its own. Core 1's small
every-block functions in the flash are 3,052 B for 88 lines a block: `render_pieces`, `core2_job`, `ret_into`, `mst_job`, `fx_set_keep`,
`fx_ensure_timed`, `qm_log2`, `fx_width`.

**The compiler: nothing to gain** (branch `hotcold-P` `3c1a8386`, an experiment, not for `main`; `build/hotcold/compiler/`; host profiles over
the device's IR, static estimates, nothing run on the unit). Expected flash lines a block against `main`, all audio code counted,
over 290 cases profiled one by one (33 demo songs, the 165 factory presets, every filter type and effect):

| Variant | Lines a block | |
|---|---:|---|
| Branch weights from one summed profile of songs | +0.6 to +2.2 % | worse in every case; the rule below exists because it also favours the songs' engines: PM's sample loop left the RAM code |
| Weights only where every case agrees (95/5, ten cases or more), none on a branch that picks an engine, preset value, filter or effect | -0.3 to -0.4 % | 43 branches, 4 to 7 lines: less than moving the code by 8 bytes does. Not built for the unit |
| LLVM's machine function splitter | not counted over all code | over the slot by 1,160 B, fails the stack check |

`-hot-cold-split` split none of the five hot flash functions. A first count of the summed profile (-6 %) looked at those five alone
and missed the code moved out of them into helpers.

## 7 · On the unit

**What every block runs, in RAM** (branch `hotcold-R` `61514544`, build `6BC1AC87`; `tools/size_fns.py` `RAM_MORE`, no source changed). Functions
that run in 90 % of the blocks or more of every one of 44 songs and belong to no engine, preset or effect: `engine_render`'s
trunk, `core2_job`, `render_pieces`, `synth_order`, `fx_filt_coefs` and about 65 small ones. RAM code 38,432 -> 50,420 B, free SRAM
14,568 -> 2,168 B, image 629,708 -> 627,176 B. Host trace: 333 to 360 flash lines fewer a block in each song (median 1,305 -> 955; 32 of
44 songs at or under the cache's 1,024, 1 before). Unit 1, 2026-12-23, the first minute of each song, one run a build, over BT:

| | afterswim | sparekey | lexp dx |
|---|---:|---:|---:|
| `aud all`, `main` | 67.64 | 70.33 | 74.19 |
| the same, R | **59.87** (-7.77) | **62.38** (-7.95) | **70.17** (-4.02) |
| slowest block of a 2 s window, mean | 101.9 -> 87.5 | 97.6 -> 86.0 | 104.4 -> 96.8 |
| voices stolen / trimmed | 10 / 47 -> 3 / 5 | 44 / 12 -> 9 / 0 | 190 / 121 -> 143 / 54 |

`seq`, `prep` and `fxj` fall by 2.4 to 2.9 points each in all three songs. lexp dx's voices cost 7.1 points more, with fewer of
them stolen or trimmed and 13 at once against 9: R plays more of the song (inferred). That is 0.66, 0.68 and 0.34 points a KB. No crash,
no drop, no guard trip; the store unchanged by the runs.

Thirteen more songs the same day, the same way (`build/hotcold/session1/`, `tab.py`): the unit's other projects, and demo songs put
in its store for the run. `main` measured twice on afterswim gave 67.64 and 67.63.

| Song | `aud all`, `main` -> R | | slowest block, mean | stolen + trimmed |
|---|---:|---:|---:|---:|
| sunferry | 63.70 -> 57.27 | -6.43 | 93 -> 82 | 3 -> 0 |
| linenhours | 68.60 -> 62.14 | -6.46 | 96 -> 84 | 33 -> 7 |
| skippingsto | 63.85 -> 57.32 | -6.53 | 98 -> 83 | 23 -> 1 |
| windowseat | 62.12 -> 54.92 | -7.21 | 102 -> 85 | 11 -> 0 |
| loosechange | 66.00 -> 59.13 | -6.87 | 96 -> 85 | 70 -> 16 |
| Cut Glass (VOX) | 62.36 -> 54.88 | -7.47 | 94 -> 80 | 1 -> 0 |
| Dust (KNOT) | 55.11 -> 48.17 | -6.94 | 79 -> 67 | 0 -> 0 |
| Tirta (KOI) | 52.84 -> 44.19 | -8.65 | 68 -> 59 | 0 -> 0 |
| Harbor | 59.82 -> 53.38 | -6.45 | 93 -> 81 | 7 -> 0 |
| Funk Strut | 65.89 -> 58.10 | -7.79 | 109 -> 90 | 15 -> 0 |
| Rainy Sunday | 70.62 -> 64.46 | -6.16 | 98 -> 88 | 74 -> 47 |
| Waterdrum | 69.35 -> 62.95 | -6.40 | 98 -> 87 | 44 -> 2 |
| Whale | 62.21 -> 56.32 | -5.89 | 77 -> 68 | 2 -> 0 |

All 16 songs are faster: -4.02 to -8.65, median -6.70. Voices stolen or trimmed, all songs: 707 -> 287. No crash, drop or guard
trip on either build. Long Exposure, a variation of lexp dx, was the lighter of the two on R (68.59 against 70.17) and was left out.

**The songs for later rounds**: lexp dx (the heaviest, gained least, no felt), Rainy Sunday (the second heaviest), loosechange (a
typical gain) and Cut Glass (VOX). R's figures above are R2's baseline.

**The flash's quad I/O read** (branch `flash-mode-probe` `6b023c1e`, build `7CAE2C07`; `build/hotcold/flash-mode/run1.txt`). EBh in place of 6Bh,
switched at run time and put back: 7.9 MB read over the whole window, every sum right, at one temperature. A scattered miss costs 80 cycles
less, code (717 -> 637, entered at a line's end) and data (493 -> 413); line after line stays at 256. A code miss fills the line after it too, which is
why scattered code costs more than scattered data. At most 3.4 points of core 0's render before R, if every miss were
scattered. For good it is the bootloader's to set, with saves, updates, temperature and the newer units' flash part to test.

**R2** (branch `hotcold-R2` `c6f5a446`, build `A9AE7847`): the canvas at 40 rows, cold branches and dead loops out of the RAM code (2,976 B back), and
4,000 B spent on the hot parts of `synth_prepare`, `seq_advance` and small helpers. Host trace: 122 to 246 lines fewer a block than R (median 955 -> 826).
RAM code 51,596 B, free SRAM 10,456 B, image 626,872 B. Unit 1, the same way, against R:

| | lexp dx | Rainy Sunday | loosechange | Cut Glass |
|---|---:|---:|---:|---:|
| `aud all`, R | 70.17, 70.45 | 64.46 | 59.13 | 54.88 |
| R2 | 69.67 | 62.02 | 56.42 | 53.36 |
| slowest block of a window, mean | 97 -> 95 | 88 -> 86 | 85 -> 83 | 80 -> 77 |
| stolen + trimmed | 197, 205 -> 186 | 47 -> 35 | 16 -> 7 | 0 -> 0 |

About 0.46 points a KB for the 4,000 B: borrowed, to be taken back where the set-up stops running every block. The screen with lexp dx playing,
60 -> 40 rows: a full list redraw 67.8 -> 68.6 ms, the main area 11.7 -> 14.8 (slowest 18.0 -> 22.9), the knobs' row 5.8. The owner finds it snappy but
sees a full SEL list fill in from the top, which 60 rows did as slowly: 43 of the 69 ms are the sends (branch `list-redraw`).

**The stall counters, before and after R** (branch `probe-stalls-main` `0a28a61b`, never merged: `2A936713` with `RAM_MORE`, `DA18DC8F` without;
`build/hotcold/stalls/`). The four songs, a minute each. The counter also ticks in RAM code (§3), so a wait is a range. Core 0, lexp dx, points of the core:

| Stage | cycles, before -> R | waiting on fetch, before -> R |
|---|---:|---:|
| `seq` | 8.06 -> 4.66 | 6.5 -> 3.2 |
| `prep` | 9.64 -> 7.57 | 6.9 -> 4.6 to 5.0 |
| voices | 39.53 -> 42.40 | 3.7 to 7.7 -> 2.9 to 7.3 |
| the render | 74.16 -> 70.35 | 19.8 to 25.2 -> 12.5 to 19.4 |

In all four songs `seq` falls 3.4 points and `prep` 2.1 to 2.5, nearly all of it fetch waits. On R `seq` and `prep` are still 11 to 12 points of core 0, about
two thirds of them waits: what the deciding split should stop running. The voices wait 7 to 17 % of their time in lexp dx, so most of
their cost is work. On core 1 the effects' count falls 2.1 to 2.7 points. The time outside the render was not split out.

**The same code on both cores** (branch `spike-same-code` `24353ef7`, a model on the host, nothing built): no order of the voices gives a typical song
anything. The model that fits R's gain (-6.56 against -6.70 measured, median of 16 songs) has the cache empty at each block's start, so nearly every line
a block touches is fetched once and no order avoids that. If so, 1,024 lines is no finish line: each distinct line taken out counts.
Not proven on the unit. Two traces of §5 ran without `LOOM_LOAD`, so the guard read the host's clock; set `LOOM_LOAD=50`.

**The final build: a list's rows queued, fewer cut voices, less set-up a block** (`c1098e25`, build `C95494CE`; `tails-and-steals`,
`spike-decide-render`'s first piece and `list-redraw` on R2). Unit 1, a song's first minute, one run a build, lexp dx two:

| Song | `aud all` R2 -> final | stolen + trimmed R2 -> final |
|---|---:|---:|
| lexp dx | 69.67, 69.14 -> 66.87, 67.24 | 186, 165 -> 63, 75 (trims 50, 48 -> 0) |
| Rainy Sunday | 62.02 -> 60.44 | 35 -> 28 |
| loosechange | 56.42 -> 54.69 | 7 -> 4 |
| Cut Glass | 53.36 -> 52.40 | 0 -> 0 |

No dropouts, guard or overload trips. lexp dx's slowest block stays at about 113 %.

- **Voices**: a release ends at -60 dB (was -80), a trim needs two blocks over in a row, and a tail below -40 dB is swapped in 4 ms. A track with an
  insert that lifts, and anything after the voices that lifts (Master FX, a high compressor or tape, FX I/II, a level stack over 6 dB), keeps
  -80 dB and 15 ms (the plan's `lift` byte). Alone (`7F872DDC`): lexp dx 67.61, 81 stolen, 0 trimmed.
- **Set-up**: an effect slot's numbers are made only when its bytes move, and a track's eight engine knobs come from the plan. About 45 of 838 lines a
  block, bit-identical. Alone (`5EC28D21`): 0.4 to 1.1 points.
- **The list**: four transfers queued, the next started by the 10 kHz tick. A full list redraw with lexp dx playing 68.6 -> 44.2 ms (slowest 80.3 -> 69.4),
  the main area 14.8 -> 15.8, the knobs' row 5.8 -> 5.7. The first version (`C896F20C`, `CE75AB38`: do not install) froze the main loop for 1.7 to 1.9 s:
  `lcd_sync` read the queue twice and the tick emptied it in between, so it waited for a transfer already done. Now it is read once, and the log
  counts waits that run out (`lcd late`, 0 on the unit).

**A voice with a character in one pass, tried and not kept** (branch `voice-fuse`; static counts from the disassembly, no unit
figure). Such a voice runs three loops over a sub-block: the filter, the character, the outputs. One loop for all three holds about 25
values in 16 registers. A whole 16-sample sub-block, set-up included, in instructions a sample, and in brackets with 6 more for each
taken branch (§3's figure):

| Loops | lp24 + tape | lp12 + tape |
|---|---:|---:|
| before: three loops | 80.7 (98.7) | 68.4 (86.4) |
| one loop, steady gains | 82.8 (88.8), 14 reloads a sample | 66.4 (72.4), 9 reloads |
| that loop two samples a turn | about 91 (94), 21 reloads | about 70 (73), 15 reloads |
| **kept**: three loops, tape two samples a turn, the steady outputs four | 70.2 (80.7) | 58.0 (68.5) |

The short loops keep every value in a register. The kept form also shares one set-up between the six filter loops, and takes 282 B less
RAM code than before.

## 8 · Next

- **The engine and effects round of 2026-12-24** took Long Exposure from 65.6 to 59.4 and afterswim from 55.3 to 51.9 of `aud all`:
  figures and the rules it followed in [96](96-loop-splits.md). A second round the same day (the master, the
  tracks' posts, the chorus, the PSX reverbs, the block's set-up) took them to 54.6 and 47.0, and Long Exposure's slowest block to 96.9.
  A third (the drums, the notes' starts, the master at rest) took them to 52.7 and 45.9, and that block to 93.2. Next: the kit in short stretches.
- **How far to go**: enough headroom to build songs freely, not the lowest load. Say what else the RAM could buy: two more voices (18) are
  about 3.2 KB by a first estimate, but the load guard, not the 16 voices, is what cuts notes in the heavy songs today.
- **Deciding split from rendering**: the first piece is on `main`; stopped there. The next pieces (the pool claims, about 25 lines a block; a still
  voice's chunk) are worth about half a point each and carry more risk
  (design).
- **RAM for the engines and effects a song uses** ([87](87-swappable-ram-code.md) (f); branch `spike-ram-cache` `3efdb092`, nothing on the unit).
  It works on the host and in the emulator: 18 kernels move whole, a build check proves each copy's relocations, one flash copy is source and
  fallback, and samples stay identical under constant eviction. Twelve kernels in a 9,216 B area take 0 / 56 / 204 lines a block (min, median,
  max of 44 songs) out of `main`: about 6 lines a KB against R's 30, so it comes after R2. To do before it is real: crash addresses inside a
  copy, generated line counts, and a unit run (whether new RAM code needs a cache flush).
- **The app slot** can grow with no cut and all 42 store sectors kept: 2,752 B from the packager's blank tail (no migration), 12,288 B more
  with the kits' pair moved to `0xE5000` and `0xDB000`, `0xDE000` and `0xDF000` given to the pool (simulated; one backup and restore, and the review
  the layout rule asks for; `build/hotcold/flash-map/`). Taken when code needs it.
- **Not tried:** `ICACHE_WAY`'s two 8-bit masks. The SDK writes both halves alike and nothing in it shows them to be one a core; to find out is a
  register experiment of its own.
- A whole-firmware reimagination study (not yet in the repository) is being revised to weigh fetch stalls; structural
  changes it proposes get their own design, not rows here.
