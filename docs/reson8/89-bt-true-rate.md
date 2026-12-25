<!-- SPDX-License-Identifier: MPL-2.0 -->
# 89 · Bluetooth audio at its true rate, on the chip's converter, with copex

2026-12-18 · branch `bt-rate-hw` (with `copex-qm` merged in), merged to `main` as `f98ae8b8` · landing 7 of
[81](81-loom-v037-programme.md) · designs 12-16 (the
reason, the carry, the count) and 12-18 (the converter) ·
plans 12-16, 12-18 ·
[Source and adaptations](../upstream/SYNC.md)

**The FM-1's I2S clock is 24 MHz / 544 = 44,117.647 Hz, while the A2DP stream is configured at 44,100 Hz.** Sending
every rendered frame gave the headphones 17.6 frames a second too many; their buffer filled and they skipped. Upstream
fm1-base `fe97483` sends 2499 of every 2500 frames through a 12-tap software filter. Here the device does the same with
the AC791N's own sample-rate converter (`JL_SRC`), which costs the CPU only the copies around it; the host keeps
upstream's filter, so its tests run unchanged. The math coprocessor (`copex`) lands with it, behind `qmath.h`, and pays
for the copies: the owner took both together (2026-12-18).

## The choice

The software filters cost core 1 far more than the 12-16 design's 1.5–2 points (harbor, one 160 s pass each, unit 1,
FM1-HISTORY 2026-12-18):

| Harbor | `bta` | over F0 |
|---|---:|---:|
| F0, no converter (`5EF882C9`) | 5.47 | — |
| K1, upstream's filter, flash (`31E0C19B`) | 11.07 | +5.60 |
| K2, the same taps in Q15, flash (`9AB1DA94`, branch `spike-bt-rate-q15`) | 10.37 | +4.90 |
| K2 in RAM code (`EC00EAB7`, branch `spike-bt-rate-ram`) | 9.74 | +4.27 |

The owner's stop line was +3. `JL_SRC` measured on the unit: the count exact (24,990 of 25,000), level within 0.1 dB,
residue −54.6 to −46.3 dB, under upstream's bar below 18 kHz (the 12-18 design, "What was measured"). Blind on the A2+
(X/Y, long_exp and rainysunday) the owner heard no difference from K2 and chose the converter: "we are tight on cpu
budget, as long as the difference is inaudible to me, we shall take it". Upstream's residue bar is not this landing's
bar. The K2 branches stay unmerged.

## What landed

- **The converter's driver** (`base/bsp/chip/fm1_src.h`, a local BSP header; SYNC.md): one job at a time on
  `JL_SRC` (0x14300), two channels at 2500 → 2499, the stream's phase, filter offset and 48-halfword history carried
  between jobs. The register use is read from the AC79 SDK's `cpu.a` `src.c.o` (LLVM bitcode, Apache-2.0). `CON0` is
  written in one store with the same bits as the SDK's three ORs.
- **The queue, one block behind** (`base/bt/br/bt_rate_hw.c`, host-tested by `base/tests/bt/bt_rate_hw_test.c` with a
  fake converter, 14 cases). Each call ends the job started by the previous one, starts this block's job with its
  output into the queue's free tail, and hands back up to `n` frames. The converter can emit one frame more than a
  call's input, so the tail keeps room past `n`. A job not done by the next call is waited for, at most 200 us
  (`BRH_WAIT_US`); past that it is left running and counted, each later call looks once and returns silence, and once
  it is done its frames are dropped and the stream reset. A reset or a drop is a flag, carried out once no job runs.
  A running job is never stopped: `CON0 = 0` does not halt it, and it writes its history far past the 48 halfwords
  (unit 1, 2026-12-20, [92](92-src-far-writes.md)). The first block of a stream goes out as silence. Buffers
  are in NOINIT's spare room (`BT_SPARE`): the unit's first run showed the converter's DMA reaches it.
- **The block** (`base/bt/br/bt_rate_block.c`): `bt_rate_block(pcm, n)` keeps its contract (`m <= n` frames, in
  place). The device drives `JL_SRC`; the host includes upstream's `bt_rate.c` (K1), vendored with its test.
- **The handoff** (`base/bt/br/bt_handoff.h`): the 12-16 design's carry (`BH_RATE`, `BH_CARRY`, `one`/`blk`) and the
  drop hook `BH_RATE_DROP`. A dropped block resets the converter on its next call, and a take abandons a block dropped
  during its rate step or encode.
- **Latency** (`base/bt/br/bt_sbc.h`): `BT_RATE_LAG` is 256 + 24 + 1 frames on the device (a block, half the
  converter's history, the extra frame): an estimate, not measured. The host keeps 6.
- **The count** (`base/device/main_fm1.c`): `aud enc0` reads `fb/drop/one/blk/waits/left/timeouts`, each since the
  last line. Core 0's four (`bh_put`'s) are snapshotted and cleared under `irq_save`; the converter's three, added to
  on either core, are never cleared and are printed as differences. `blk` counts blocks that sent a unit, `one` those
  that sent exactly one. Healthy: `one` within 1 of `blk / 1250`, the last three 0.
- **copex** (`base/bsp/chip/fm1_fpu.h`, `app/dsp/qmath.h`, branch `copex-qm` `c6ec0f88`): `fm1_cx_sincospi` (op 16),
  `fm1_cx_exp` (22) and `fm1_cx_ln` (23) as inline asm, in the SDK's forms. On the device only (`__PI32V2__`),
  `qm_exp2_r`, `qm_exp2`, `qm_exp2_fine`, `qm_exp`, `qm_log2`, `qm_tanh`, `qm_sin_turns`, `qm_cos_turns` and
  `qm_res_cos` take copex inside the ranges measured on the unit (e^x for 0 < |x| <= 8, ln x over 0.01..1000 but 1,
  sine and cosine after the turns' reduction) and the old form outside them, so 2^0 = 1 and log2 1 = 0 stay exact.
  `qm_sincos_turns` and `qm_sin_res_cos` give a pair from one copex; 16 sites use them. The host keeps its forms, so
  `dsp_hash` is unchanged and the device's values differ from the host's at these calls. Hardware profiler, ticks a
  sample (`spike-copex-bench`, copy 1.00): sin+cos 5.34 → 2.03, sin 2.41 → 1.95, tanh 3.54 → 2.25, exp 2.27 → 1.80,
  log2 2.34 → 1.88, exp2 2.04 → 1.95. **Since 2026-12-24** the ranges are copex's own (e^x to 31.99, ln x over
  2^-64..2^63, sine and cosine to 64 turns; read on a unit), the old forms and the turns' reduction are gone from the
  device, and 2^0 and log2 1 are exact by copex itself ([SYNC](../upstream/SYNC.md) "Round 2026-12-24").

## On unit 1

HC is `bt-rate-hw` `db319704` (build `1665FFD8`: this landing and copex on `main` `79310e10`), F0 is `main` `79310e10`
(build `7AE4190C`). One 60 s `load_probe --song` run a song, streaming to the A2+, `unit_guard` on; summaries in the
main checkout's `build/bt-hw/r2-*`. Four songs on HC and the heaviest and lightest of them on F0 (the owner cut the
round there):

| Song | `aud all` F0 → HC | `bta` F0 → HC | slowest block F0 / HC | HC `aud enc0` | `blk / 1250` |
|---|---|---|---|---|---:|
| long_exp_lush | — → 69.17 | — → 6.35 | — / — | 0/0/10/13308/0/0/0 | 10.6 |
| long_exp | 73.50 → 73.36 (−0.14) | 5.47 → 6.34 (+0.87) | 112.8 / 111.2 | 0/0/10/12261/0/0/0 | 9.8 |
| shallows | — → 58.05 | — → 6.51 | — / — | 0/0/10/12284/0/0/0 | 9.8 |
| tirta | 52.27 → 51.21 (−1.06) | 5.28 → 6.14 (+0.86) | 74.1 / 73.7 | 0/0/10/12264/0/0/0 | 9.8 |

Every run: no crash, rails and clock rated, power `fix 0`, instruments OK, guard 0, drops 0, ring under 0, the store
unchanged. The plan's accept rules hold: `drop` 0, `one` within 1 of `blk / 1250`, waits, frames left and give-ups 0,
`bta` about 1 point over F0 (+0.87), `aud all` no higher than F0's. Each song played through the A2+ during its run;
the owner counted those runs as the play-through.

**copex's open checks** (throwaway `spike-copex-check` `28D6EBE5`, SysEx `LX`, stopped and again while a song
played; host side `build/bt-hw/cx/` in the main checkout):

- **Hidden state:** none seen. The same input gave the same bits after other copex ops and under the audio
  interrupts' own: 0 of 20,480 differ, and the playing pass gave the stopped pass's values.
- **Pitch near DC:** `qm_res_cos` and `qm_sin_res_cos` set a resonator's angle exactly as the host form does at 20,
  30 and 100 Hz (−1.44, −1.44, +0.10 cents, all three forms alike): a float's rounding of `cos w` near 1 bounds it,
  not the sine. At 1 kHz −0.003 cents against the host's +0.002.
- **The sine near 0** has an absolute, not relative, error of about 1e-8 to 3e-8 at the few points read here, to 2.3e-7 over
  the denser reading of 2026-12-24 (relative 5e-6 at 1e-3 turns,
  8e-3 at 2.4e-7 turns). sin 0 = 9.3e-10 and sin of a half turn −9.3e-10, not 0; cos of a quarter turn is
  −1.7e-8 (about −155 dB at hard pan), not 0.
- **Oddness:** s(t) + s(−t) is not 0 for 673 of 3,999 points, at most 1.4e-7.

## Budgets

Against `main` `79310e10` (build `7AE4190C`, the image of landing 6's C2):

| Figure | F0 | HC |
|---|---:|---:|
| Image | 626,324 B | 627,664 B (+1,340) |
| Slot free (630,716 B) | 4,392 B | 3,052 B |
| RAM code | 39,664 B | 39,552 B (−112) |
| Free SRAM | 11,864 B | 13,256 B (+1,392: `ba_hand` to `.spare`) |
| CPU1 stack | 1,988 of 2,560 B | 2,016 of 2,560 B |
| `dsp_hash` | 1,038 cases | 1,038 cases, 0 differ |

`make test` 409, `make check` clean on `db319704`; `make test-base` 126 on `cbbb0860` (the merges since changed no
base file by hand).

## Not done

- **Measured latency:** `BT_RATE_LAG` is an estimate; the converter's history may count 12 frames, not 24, and the
  queue's mean is about 0.
- **USB recording** (`uac_tap`) follows the FM-1’s clock. The optional software filter is off. Sharing `JL_SRC` was
  [dropped for SRAM cost](93-usb-audio-src.md).
- **Review minors, closed after the merge** (branch `bt-review-minors`): `fm1_src.h` issues `csync` before the
  start bit and `ssync` at a job's end, then reads the lengths before `CON0` (the SDK's `src_resample_cbuf` order);
  `aud enc0`'s converter counts are read as differences, so core 1's adds are not lost; a block that sent no unit
  counts in neither `one` nor `blk`, and `bh_take`'s comment says `k` is 0..2; the test fake stops at its room, and a
  frames-left case checks `brh_left` (16 frames left, counted and dropped, nothing duplicated). `fm1_src_stop` is gone
  since: a running job is never stopped ([92](92-src-far-writes.md)).
- **The K2 trial in RAM** is a [70](70-ram-for-cpu.md) row: 0.59 points a KB, superseded by the converter.
