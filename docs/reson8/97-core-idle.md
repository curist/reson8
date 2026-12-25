# Halting the cores when idle: what the chip and the SDK offer

A survey, 2026-12-24: the SDK's libraries read by disassembly, JieLi's documents, `fm1_open`, public hardware tests. Nothing was built
and nothing measured on a unit. It is about the battery: no saving of audio load is expected.

## What is there

- **Neither core halts today.** Core 0's main loop (`base/device/main_fm1.c`) and core 1's mailbox poll (`fm1_cpu1_main`) both spin.
- **`idle`** (encoding `01 00`) stops one core until one of its own enabled interrupts. Clock and supply stay as they are, so it is inside
  the rated-clock rule. It works on an FM-1: public tests (`pi32v2-isa`) and M-VAVE's `fm1_open`, on core 0. With interrupts masked it
  never wakes. `wfe`, `sevl` and `sevg` do nothing useful here.
- **The SDK uses `idle` alone**, interrupts on, on both cores. Its deeper sleep wants every audio driver stopped and about 26 ms free, and
  changes a supply: not for us.
- **No wake-up is lost there because the work is done in the interrupt.** Testing for work and then halting has a race. On core 0 the
  10 kHz timer bounds it to 0.1 ms; on core 1 nothing does, and a job not taken in 8 ms restarts the FM-1.
- **Waking core 1**: a soft interrupt through ILAT_SET (`0x1EEF1A0`), as the SDK does (vectors 124 and 126). Whether one reaches
  core 1 on an FM-1 is not shown.
- **A hardware hold** of the other core: bit 2 of its `CON` asks, bit 4 answers, bit 3 lets go (`vm_sfc.c`). Whether it saves power is unknown.

## What it may be worth

JieLi's figures for a bare AC791N board at 320 MHz, 1.26 / 1.40 / 3.2 V, at 5 V: 16.5 mA with both cores idle, 53.4 with both full. That
puts a ceiling of about 32 mA on a stopped unit and 18 in a song. No current of an FM-1 is known.

## In what order

1. **Measure first**, with a USB power meter, the screen fixed: core 1 polling, at `idle`, held. If they do not differ, stop.
2. **Core 0**: `idle` at the end of a main-loop pass that did nothing, never with the timer masked or in a flash window.
3. **Core 1**, only if 1 shows a gain: between blocks alone, spinning within one, so no hand-over in a block gets slower.

Stop at any of: a watchdog restart, a drop, a slower slowest block, USB or Bluetooth lost, a tone at the block rate (172 Hz).

## Also found

- **Nothing in the SDK would make the render faster**: no cache locking or prefetch, and no block split over both cores.
- **`IPMASK`** (`0x1EEF1A8`) can keep priority-7 interrupts running while flash is written, if all they reach is in RAM. It may cure the
  LEDs' flicker during a save.
- **Quad I/O flash reads** ([95](95-fetch-stalls.md)) are the SDK's default read mode.
- **The chip's SBC block** has a driver for speech (mSBC) alone; the SDK's music encoder is software.
