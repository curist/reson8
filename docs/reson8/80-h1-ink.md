<!-- SPDX-License-Identifier: MPL-2.0 -->
# 80 · INK, the lead

2026-12-12 · `h1-ink`, merged as `8f78e627` · Port plan · [Source and adaptations](../upstream/SYNC.md#the-same-round-ink)

**INK is X1 position 7 of engine 7.** It is h1's lead: one voice a note, sliding to its pitch and shaking once it is
there. Its eight presets bring the factory total to 132, including 60 for H1. Build `1DFA0235` leaves **6,044 B** of
the app slot. On unit 1 every preset averages 80 % or under at sixteen voices. The optimisation round found nothing
the owner kept, so the merged kernel is the port as gated.

## What shipped

The port uses the sound half of h1 `c7734d9` `core/inst_ink.c` under the MIT license; the picture is not ported.

- **Eight loops, one an algorithm.** h1's per-sample switch became the loop's constant: the oscillator (BRUSH, ERHU and
  FUZZ a band-limited saw, REED a pulse, FLUTE and THEREMIN a sine, WHISTLE a sine an octave up, GLITCH a square), the
  breath, the drive and the output gain.
- **The filter is the track's.** h1's state-variable filter and its cutoff left the instrument. PRESS moves the track's
  cutoff instead, over INK's own 4.6 octaves (`h1_inst_t.cut_span`; TIDE keeps 7.3). The key tracking and the bloom
  after the note are now the presets' filter envelope and key tracking. The gate's reference carries the same cut.
- **ERHU's second filter stays.** The band-pass at 1,250 Hz is the snakeskin, the timbre, so it stays in the voice.
- **The stroke is the track's.** h1's file-scope `ink_last`, where a cold note's slide starts, is a word on the track
  (`trk_ctl_t.h1_last`, 60 at start and on an X1 change). Each note's request captures it into the voice and advances
  it to the note, in note order, so the render's plan stays read-only ([78](78-data-centric-render.md)). The word is
  stamped with the instrument it was written for, so a note between an X1 change and the next prepare cannot slide up
  from 0.
- **WHISTLE plays an octave up, THEREMIN slides 2.5 times slower, and GLITCH's pitch jumps** every 55 ms with the
  voice's own draws.
- INK's `exp2fx` joins the shared setup math, as the other flash instruments' do (−304 B).

The kernel gate compares **463 cases byte for byte** (INK's 53 and the unchanged 410). `dsp_hash` has 765 cases with 0
differing, and `synth_test` covers the stroke's order, two tracks, an X1 change and both cores.

## Presets

One preset an algorithm, in h1's order, none on X2 only. FLUTE, WHISTLE and THEREMIN are OPEN, as h1 bypassed its
filter for them; the other five use the track's filter with the bloom as its envelope. REED and FUZZ leave INK's
default PRESS so they stay apart from BRUSH.

| X2 | Factory preset | Nearest preset in the gate | Distance (dB) |
|---|---|---|---:|
| BRUSH | ink brush | ink glitch | 3.44 |
| REED | ink reed | ink brush | 4.02 |
| FLUTE | ink flute | ink fuzz | 6.08 |
| ERHU | ink erhu | ink reed | 4.90 |
| WHISTLE | ink whistle | box | 9.93 |
| THEREMIN | theremin | pure | 5.60 |
| FUZZ | ink fuzz | pip pulse | 3.59 |
| GLITCH | ink glitch | ink brush | 3.44 |

All eight pass the 3.0 dB line. The preset gate has no new failure (the same sixteen as its baseline). No listening
round: the owner's 2026-12-12 round had already marked all eight algorithms as keepers ([46](46-h1-engines.md) §10).

## Load on the unit

Unit 1, build `1DFA0235`, sixteen voices at 120 bpm, 60-second windows. No guard trips, no dropouts, all sixteen voices
held.

| Preset | Load | Peak |
|---|---:|---:|
| ink brush | 76 % | 80 |
| ink reed | 80 % | 84 |
| ink flute | 76 % | 79 |
| ink erhu | 80 % | 84 |
| ink whistle | 72 % | 75 |
| theremin | 69 % | 74 |
| ink fuzz | 74 % | 82 |
| ink glitch | 73 % | 77 |

REED and ERHU sit at the 80 % line, not over it. The plan's guesses for the dearest were GLITCH and ERHU; REED's two
band-limited edges a sample make it as dear as ERHU's second filter.

## The optimisation round

One session on unit 1, the four presets at 76 % or more, 10-second windows, one run each. `aud all` means in brackets.

| Preset | `1DFA0235`, as gated | `2D846056`, three exact levers | `E8238CF1`, the levers and `ink_render` in RAM |
|---|---|---|---|
| ink brush | 76 (4353) | 74 (4331) | 71 (4193) |
| ink reed | 80 (4669) | 81 (4680) | 79 (4589) |
| ink flute | 76 (4414) | 77 (4396) | 73 (4279) |
| ink erhu | 80 (4708) | 81 (4710) | 78 (4543) |

- **The three exact levers measured no win** and were taken back out. Each passed the whole gate and gave −116 B
  together:
  - `softclip` tested for not-a-number before the curve on every sample; its in-range test now came first, giving
    the same value for every input.
  - The loops took `H1_CTRL` as their bound (URCHIN's 32-frame contract).
  - `ink_block` worked out `kslide` only when SLIDE, the algorithm or the rate moved.

  Together they moved load by −0.4 to +0.2 points. Each sample is about 65 instructions and a hardware divide (the
  soft clip's), and they took out three or four of those instructions.
- **The render in RAM** bought 1.6 to 2.9 points for 3,816 B: 0.78 points a KB on ERHU, the dearest, and 0.43 on REED.
  It passes [70](70-ram-for-cpu.md)'s bar on ERHU. **The owner declined it**, as for URCHIN: most of a whole-render
  move is loops a preset never runs, and the baseline is at 80 % or under. The change is one line in
  `tools/size_fns.py` (`RAM_SETS["dsp/h1/ink.c"] = (["ink_render"], [])`).
- **Not tried:** the vibrato as a rotation and a pitch memo for `mtof` (once a block, and the vibrato moves the pitch
  every block); the DRY high-pass at DRY 0 (no preset has it); folding the noise's 2⁻³¹ into the breath (one multiply
  a sample, but not exact for DRY under about 2⁻⁴⁷); `softclip` and `noise_s` out of line (−1,052 B, a call a sample:
  unmeasured, not taken). The bench rows `k_h1_ink_brush` and `k_h1_ink_glitch` were not added.

## Linked flash

Native pi32v2 LLVM 23.1.7-2, `make build`, 597,948 B app slot.

| Build | Image (B) | RAM code (B) | Free SRAM (B) | Slot free (B) |
|---|---:|---:|---:|---:|
| Branch point, `4ABC1EF6` | 586,460 | 39,512 | 24,688 | 11,488 |
| INK with eight presets, `1DFA0235` | 591,904 | 39,512 | 24,616 | 6,044 |

INK costs +5,444 B of image and 72 B of SRAM: the track's and the voices' stroke words (`SYNTH_BYTES` 22,624 →
22,696 on the device). RAM code is unchanged; INK runs from the flash. The 8,192 B spare is kept. The isolated sizing
build had left 6,756 B; the slide handoff, the stamp and the presets took the difference.

ORBIT and HAUNT do not fit in 6,044 B beside each other if they cost what INK did. The flash map's change
(the N = 8 design) comes before them.
