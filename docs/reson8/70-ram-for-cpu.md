<!-- SPDX-License-Identifier: MPL-2.0 -->
# 70 — RAM for audio-path CPU: the bar and the ledger

**The standing rule since 2026-12-04 (owner)**, replacing [52](52-h1-ram-rule-2026-11-26.md)'s one point a KB. Older
records quote the old bar; they say what was decided then and are not rewritten. Add a row to the ledger below for every
move measured, kept or not.

## The rule

Code moves into RAM (`tools/size_fns.py` `RAM_SETS`, called across through `DSP_FAR`) when it buys **at least 0.5 points
of load per KB of RAM code**, measured on the unit. It covers **any audio-path loop**: engines, effects, master stages,
the sequencer's sounding parts. The ratio does the filtering. A cheap loop has little to buy and won't reach the bar, so
there is no list of who may ask.

Why 0.5. The old bar, one point a KB (2026-11-26, after TURBO's render bought one point for 6.9 KB), was set without data.
In the owner's words (2026-12-04), it "was set arbitrary". Across every move measured since, only two passed it. Most
land between 0.35 and 0.65. At 0.5 the moves that clearly earned their place pass (KNOT, F3c, the master chain, the
riser). The ones that bought little stay in the flash (TIDE's render, the reverb kernel, TURBO, the per-chunk set-up).

The limits around it stay as they were:

- **The 8 KB spare is not spent.** A move that would eat into it is refused whatever its ratio.
- **Measured on the unit, never on the host.** RAM build against flash build, the same song or case, one session.
  Report RAM code and free SRAM beside the load figures.
- **Small moves are noisy.** Under about 2 KB the gain sits inside the two points that code layout alone moves a
  build. One A/B run (never A/B/A); a gain inside that is called soft before it decides anything.
- **The size is the closure, not the function.** `ram_place` inlines a placed function's callees unless they are named
  in `RAM_FAR`, so measure the built size ([26](26-ram-code-voice-path.md) §4).
- **The owner's word overrides the ratio either way.** Record the call and the reason here.

## The ledger

Points a KB is the load saved over the RAM code added, both from the record named.

| When | What moved | RAM code | Saved (points) | Points a KB | Decision | Record |
|---|---|---:|---:|---:|---|---|
| 2026-11-17 | master chain alone (B1) | 4,828 B | 3.0 (sixteen voices, 62.5 to 59.5) | 0.62 | trial, before any bar | [26](26-ram-code-voice-path.md) §5 |
| 2026-11-17 | master chain + kit character (B) | 7,260 B | 4.6 | 0.63 | trial, before any bar | [26](26-ram-code-voice-path.md) §5 |
| 2026-11-17 | per-chunk set-up (A) | 8,536 B | 1.5 | 0.18 | trial, not kept | [26](26-ram-code-voice-path.md) §5 |
| 2026-11-26 | TURBO's render | 6,904 B | 1 | 0.15 | reverted | [51](51-h1-turbo-2026-11-26.md) |
| 2026-11-26 | TIDE's render | 7,120 B | 2.0 to 2.5 (aurora, moon) | 0.35 | to the flash | [52](52-h1-ram-rule-2026-11-26.md) |
| 2026-11-26 | KNOT's render | 2,844 B | 3 (pure 73 to 70 %) | 1.05 | kept | [52](52-h1-ram-rule-2026-11-26.md) |
| 2026-12-02 | the reverb kernel | 2,784 B | 0.95 (slot 8) | 0.35 | not kept | [66](66-kit-slots.md) |
| 2026-12-04 | master tape's hot loops | 1,004 B | 0.1 to 0.3 (harbor), 1.0 (dusk-dub) | 0.1 to 1.0 | dropped (owner) | [69](69-master-fx.md) §5a |
| 2026-12-04 | master filters, R | 948 B | 0.5 to 0.7 | 0.5 to 0.7 | dropped (owner, under the old bar) | [69](69-master-fx.md) §5b |
| 2026-12-04 | master filters' compressor-on pass 1 (F3c) | 716 B | 0.9 (over F3b) | 1.26 | kept | [69](69-master-fx.md) §5b |
| 2026-12-04 | the riser's render (`fx_riser`, at `-O2`) | 1,308 B | 0.69 (harbor with a riser throughout: +2.10 to +1.41) | 0.53 | kept (owner) | [SYNC](../upstream/SYNC.md) "Round 2026-12-04" |
| 2026-12-05 | the mod envelopes' overlay kept between chunks (O4, spike S2 over S1) | 1,344 B (SRAM, `synth_t`) | 0.44 a slot (sum of four slots 240.22 → 238.47) | 0.33 | not taken (soft: under ~2 KB) | [72](72-mod-envelopes.md) §2 |
| 2026-12-05 | a cheaper envelope step (O5) | — | — | — | not built | [72](72-mod-envelopes.md) §2 |
| 2026-12-07 | voice chunk quick path | 1,960 B | 0.58 (long_exp, release 96) | 0.31 | to the flash | FM1-HISTORY.md, C2 round |
| 2026-12-09 | KOI's render | 3,916 B | 2.6 (sixteen voices of koi rain, 92.9 to 90.2 %, `aud all`) | 0.68 | kept | [77](77-h1-koi.md) |
| 2026-12-09 | the master tape's per-sample path (`wow_run`, `char_tape_whole`, the piece's dry and mix) | 960 B | 0.9 (rainy_sunday whole: master 15.07 and 15.05 on two base runs, 14.16) | 0.95 | kept (soft: under 2 KB) | `tools/size_fns.py` |
| 2026-12-09 | an Insert 2 juno (`juno`, both pieces) | 1,532 B | about 0.2 (rainy_sunday whole, over the tape's move) | 0.13 | not kept | `tools/size_fns.py` |
| 2026-12-10 | SBC analysis filter, the DCT inlined (`sbc_ram`) | 1,792 B | bta 1.27 / 1.43 (long_exp / rainysunday, one run each, over the tail-only build 53EBFA15); means 0.49 / 0.51 | 0.71–0.80 (bta), 0.27 (means) | kept; soft (under 2 KB, one run) | [SYNC](../upstream/SYNC.md) "Since 2026-12-10" |
| 2026-12-10 | the master's last loop cloned on the compressor and on CLIP (`mst_core_loop`, four bodies, in the master chain's RAM) | 2,560 B | none seen: long_exp / rainysunday 74.04 / 73.59 → 74.13 / 73.83 over the same build without it (`main` itself 73.34 → 74.22 between two runs); both songs run the compressor (rainysunday CLIP too), and the clone's saving is the path with both off (203 → 133 instructions a sample executed), which no demo song takes | ~0 | not kept (owner) | `FM1-HISTORY.md`, spill-wins round |
| 2026-12-10 | KNOT's rotation loop split where its strike ends (`knot_render`, already RAM code) | 328 B | not measured: no song on unit 1 plays KNOT; bit-identical (`h1_match` 353 byte for byte), steady loop 75/23 → 71/22 instructions/stack operands, onset 98/28 → 95/25 | — | kept (owner, with the round's flash-only wins) | `FM1-HISTORY.md`, spill-wins round |
| 2026-12-11 | `synth_vstat_clear` (the profiler's per-voice row cleared at each block's start, in the audio interrupt: `engine_render`, in the flash, wrote it inline until the voice's own state moved it into `synth.c`, data-centric render step 6, Task 8c) | 28 B | not measured: one call a block, 16 passes of a word and a byte store | — | kept (placed beside the render's RAM code; too small to measure) | [78](78-data-centric-render.md) "Steps 5b and 6 on the host"; `tools/size_fns.py` |
| 2026-12-11 | `synth_render_on` out of the RAM (the drums group's render: on the device it is `synth_render_trk`, one call a track, its voices' loops `voice_render`'s, still in the RAM; the range form stays for the host's tools, data-centric render step 7, Task 14) | 412 B (39,924 → 39,512) | not measured on a unit this session: one call a track, its loops `voice_render`'s | — | moved to the flash (RAM code that buys nothing measurable goes) | [78](78-data-centric-render.md) "Step 7"; `tools/size_fns.py` |
| 2026-12-12 | the post's measurement in `synth_bus_out` (the data-centric render's step 7, bet 5, `dcr-7-bet5`: a clock read either side of `bus_post` and the running mean, the post's time a frame for the order's promotion; `synth_bus_out` is RAM code, so the measurement is where the post is) | 120 B (39,512 → 39,632) | session B: +0.29 / +0.09 (long_exp / rainysunday, the bet whole) | < 0 | not kept: the bet not merged | [78](78-data-centric-render.md) "Step 7" |
| 2026-12-12 | INK's render (`ink_render`, all eight loops) | 3,816 B | 1.6 to 2.9 (sixteen voices, 10 s, one run: erhu 80 to 78 %, `aud all` 4710 to 4543; reed 1.6) | 0.78 (erhu), 0.43 (reed) | declined (owner): most of it is loops a preset never runs, and the baseline is at 80 % or under | [80](80-h1-ink.md) |
| 2026-12-16 | the plate's kernel with half-float lines (`do_reverb` out of line, the landing's codec; landing 1 of 81) | 3,884 B | not built: ~1.2, an estimate (66's measured 0.35 a KB scaled to a plate ~30 % dearer), not measured | ~0.3 | not planned (under the bar on the estimate) | [82](82-plate-tail.md) |
| 2026-12-16 | the hybrid's loops two samples a pass (`hyb_seg`'s one-rate tail alone, the tail block's beating pairs and plain chains, the tail block inlined twice) and `hyb_seg4`'s constant `two` and stored gain; all bit-identical (`rainy-opt`, candidates 1-5; juno's candidate 6 is flash) | 996 B (39,360 → 40,356) | rainysunday, one whole-song run each: 84.53 → 84.26 (D1, 256 B) → 83.67 (D2) | 0.86 (D2), 1.05 (D1); soft, under 1 KB and one run | kept | `tools/size_fns.py` |
| 2026-12-18 | jet, the phaser's new style (`jet`, its two sample loops; landing 6 of 81's R, on `210edc7c`'s form) | 3,192 B | 0.50 (T4's Insert 2, jet over plain +2.56 → +2.06) and 1.51 (Master FX, sync 2 bars, +9.71 → +8.20); one A/B run | 0.16 (T4), 0.48 (Master FX) | not kept | [88](88-gate-and-jet.md) |
| 2026-12-18 | K2, the Bluetooth rate filter in Q15 (kernel and block loop in `.ram_text.sbc`; landing 7 of 81, `spike-bt-rate-ram`) | 1,084 B | 0.63 (harbor, one 160 s pass, `bta` 10.37 → 9.74) | 0.59 | superseded: the chip's converter took the job | [89](89-bt-true-rate.md) |
| 2026-12-23 | what every block of every song runs (`RAM_MORE`: `engine_render`'s trunk, `core2_job`, `render_pieces` and about 70 more) | 11,988 B | 4.02 to 8.65, median 6.70 (16 songs, the first minute, one run a build) | 0.34 to 0.74, median 0.57 | kept, on `main` | [95](95-fetch-stalls.md) §7 |
| 2026-12-23 | R2: the hot parts of `synth_prepare` and `seq_advance` | 4,000 B | 0.6 to 2.7 (four songs, one run a build, with the RAM code trimmed) | about 0.46 | kept, borrowed: back to the flash where the set-up stops running every block | [95](95-fetch-stalls.md) §7 |
| 2026-12-24 | the mix's and the output's small loops, four or eight samples a turn (LOOM `0bf82862`) | 440 B | 0.54 to 0.96 (four songs, one run a build) | 1.26 to 2.23 | kept | [SYNC](../upstream/SYNC.md) "Round 2026-12-24" |
| 2026-12-24 | round 3: the master's stages (676 B), the tracks' settled posts (516 B), the set-up's word compare and small helpers (972 B); the chorus, the PSX reverbs and the held-note fixes add none | 2,144 B (47,220 → 49,364) | 4.6 to 6.5 (six songs, one run a build, the round whole: the chorus and the PSX reverbs, in the flash, are in it) | about 2 to 3 | kept | [96](96-loop-splits.md) |
| 2026-12-24 | a poly note's start (`synth_note_on`, `find_voice`, `voice_take`, `voice_begin`) | 1,176 B | 0.3 (Long Exposure) and 0.5 (Harbor), each 2 s window's slowest block; the mean level (one run a build, the same code with and without) | 0.26 to 0.43 | kept under the bar while the SRAM has the room (11,024 B free): the first to go back | [96](96-loop-splits.md) |
| 2026-12-24 | the voices' filter, a function of its own since its passes run over the rest of a call (`flt_pass`; it was inlined in `voice_render`) | 1,152 B (47,956 → 49,108) | 0.1 to 0.4 (eight held notes of five presets, whole block, by the emulator), none seen in two songs; on the unit 0.2 to 0.7 (eight held notes of four presets, the engine's stage), none clear in two songs | about 0.2 to 0.6 | to the flash; the RAM code is 840 B less than before the change | [96](96-loop-splits.md) |

The earlier move, the voice path and the kit's render into RAM at the rated clock (2026-10-24: a song's mean 57 to 50 %,
its slowest block 88 to 76 %), came before any bar, and its size wasn't recorded beside the figure. It is the bulk of
today's RAM code ([59](59-sram-corners.md): `voice_render`, `hyb_seg`, the bus helpers).
