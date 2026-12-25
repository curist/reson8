<!-- SPDX-License-Identifier: MPL-2.0 -->
# 79 · URCHIN and the flash budget for H1

2026-12-12 · `h1-urchin` · Port plan · [Source and adaptations](../upstream/SYNC.md#the-same-round-urchin)

**URCHIN is X1 position 6 of engine 7.** Its eight presets bring the factory total to 124, including 52 for H1.
Sharing setup math across the existing engines recovered **10,396 B of linked flash**. Build `4ABC1EF6` leaves
**11,488 B** for further work. Device load for this build still needs measurement.

## What changed

The port uses the sound half of h1 `c7734d9` under the MIT license. Each voice owns its parameters. One pass writes
the crossfade of the two modulators into the output buffer. One of five specialized carrier loops then consumes it.
The fourth phase advances in every wiring. Only CHAOS updates the feedback in `s[3]`. The amplitude ramp remains
active even when a warm switch enters BRASS below full amplitude. The separate flat loops and two bench rows
were deferred when the presets left 32 B in the slot. The owner skipped a separate listening round.

The render uses bounded sine folds where the phase range permits them and always consumes 32 frames.
The adapter copies a span at a time and applies gain on the copy for all H1 instruments. URCHIN reuses block
parameters while its algorithm and four knob values hold. It caches key scaling before CHAOS's pitch wobble
and frequency after it, with a separate pitch key for each.

| X2 | Factory preset | Nearest preset in the gate | Distance (dB) |
|---|---|---|---:|
| KEYS | urchin keys | urchin bell | 3.53 |
| BELL | urchin bell | urchin keys | 3.53 |
| BASS | urchin bass | lava hollow | 9.57 |
| BRASS | brass stack | urchin keys | 6.33 |
| ORGAN | organ stack | e-piano | 5.93 |
| GLASS | crystal | chaos | 7.65 |
| METAL | metal gear | digital | 9.22 |
| CHAOS | chaos | dusty keys | 4.38 |

All eight passed the 3.0 dB threshold and have a preset of their own.

## Linked flash

Native pi32v2 LLVM 23.1.7-2, `make build`, 597,948 B app slot. The rows are cumulative. Each figure includes
the packed RAM payload. URCHIN runs from flash throughout.

| Build or change | Image (B) | Change (B) | Free (B) |
|---|---:|---:|---:|
| Before URCHIN, `112E6F0F` | 592,516 | — | 5,432 |
| URCHIN with eight presets, `56ED8270` | 597,916 | +5,400 | 32 |
| Render and adapter changes through `6901d46c`, build `33B45DF7` | 596,856 | −1,060 | 1,092 |
| Share setup math in TIDE, PIP, LAVA and TURBO | 592,420 | −4,436 | 5,528 |
| Share drum and insert coefficient math | 590,272 | −2,148 | 7,676 |
| Share synth exponentials in flash | 587,192 | −3,080 | 10,756 |
| Share URCHIN's exponential, `4ABC1EF6` | 586,460 | −732 | 11,488 |

In `tools/size_fns.py`, the COLD list keeps the selected setup functions out of line and compiles them for size.
The linker folds the five flash instruments' identical `exp2fx` bodies into one 128 B function. TIDE also shares
`sin_turns` with PIP. KNOT and KOI retain their RAM placement. In `app/dsp/synth.c`, `sy_exp2` and `sy_exp` extend
the Character stage's approach to notes, chunk coefficients and display values. The RAM sub-block filter still
uses fastmath directly.

The four size changes leave RAM code at 39,512 B and free SRAM at 24,688 B, including the 8,192 B reserve.
The resource region still uses 109,760 of 110,592 B. The [flash map](40-flash-map.md), store and scheduler are
unchanged. Static stack depths remain 7,348 B main, 4,864 B interrupt and 2,020 B CPU1. The interrupt stack
fits its 5,888 B allocation but the existing margin warning remains at 6,080 B wanted.

## Verification and next measurements

- `make build` and `make check` passed. The pre-merge `make test` run passed all 335 tests including the web
  emulator with four workers and `HCC_KEEP=1200`. Earlier parallel runs hit a cache eviction race and a
  host instruction-count limit in the drumline test. The isolated reruns also passed.
- `h1_match` matched 410 cases byte for byte against the reference, including 57 URCHIN cases. All 757
  `dsp_hash` fingerprints matched and `synth_pcm` was bit-identical. The host checks exercise the C changes.
  The IR pass runs in the native firmware build.
- The earlier device baseline `56ED8270` recorded 60-second loads of 78, 83, 78, 83, 88, 83, 84 and 81 % in
  the table's X2 order at 16 voices and 120 bpm, with zero guard trips or dropouts. Those figures predate both
  the render changes and shared math. Compare the final build against `33B45DF7` with the same placement.
  Measure all eight presets, the other four affected H1 instruments, a Sophie sweep with inserts and a dense
  mixed song. Check mean load, worst blocks, guard trips and dropouts. Flag any preset over 80 % for the owner.
- An isolated INK sizing build reached 591,192 B
  (+4,732 B, 6,756 B free) with eight loops and eight placeholder presets. It omitted the final slide handoff
  and bench rows. The complete port must preserve the [read-only render plan](78-data-centric-render.md)
  and be measured again. ORBIT and HAUNT have no linked estimates yet. Revisit the
  N = 8 proposal against actual remaining space.
