<!-- SPDX-License-Identifier: MPL-2.0 -->
# Performance

What has held up when making audio code cheaper on this chip. A point is 1 % of a block's time: 5.8 ms, 256 frames at 44.1 kHz.

## What is expensive

- **Running out of registers.** There are 16. A sample loop that keeps more values alive reloads the rest from the stack at every sample.
- **Code from flash.** The two cores share a 32 KB instruction cache, and a block runs more code than that. About two fifths of the render's
  cycles were spent waiting for code when it was measured. A taken branch costs about 7 cycles.
- **Work whose answer didn't change.** Most sounding notes are just held.
- **One bad block.** Look at the slowest block as well as the mean. Drums and note starts are small on average, and large in the block where they land.

## Where to split a sample loop

1. **Never inside a feedback path.** If a stage needs a later stage's previous sample, the two stay in one loop. A delay line longer than the piece is
   not such a path. This rule is about correctness; the rest are about speed.
2. **First by how often the inputs change.** What changes once a note, a knob move or a chunk doesn't belong in the sample loop.
3. **Where the fewest values cross.** Each one costs a store and a load a sample.
4. **When the values stop fitting.** Count coefficients, states, pointers, the counter and the temporaries. Past about 16, look for a cut.
5. **Otherwise don't.** Two stages that fit together are cheaper as one loop.

Then:

6. **Don't run a stage at rest:** a silent partial, a wobble of zero, a flat filter. Find it from its state where you can, so nothing has to
   remember to wake it.
7. **Work two or four samples a turn** where they still fit.
8. **Write each stage once.** Inlined copies compete for the cache.
9. **A glide may never arrive.** Near its target a float step can round to nothing. Count a glide that no longer moves as done.

Some results, in instructions a sample (stack reads and writes in brackets):

| Code | Before | After |
|---|---:|---:|
| Plate reverb | 597 (120) | 446 (25) |
| Delay with wobble and smear | 305 (50) | 195 (9) |
| Master, compressor and limiter working | 237 (50) | 164 (5) |

The plate and delay together took 6 of 27 points off one song's effects on the FM-1.

## Code in RAM

Code in RAM never waits for flash. `tools/size_fns.py` lists what goes there (`RAM_SETS`, `RAM_MORE`), and `DSP_FAR` calls it.

**A move has to save at least 0.3 points for each KB**, measured on an FM-1 with the same song, one build with it and one without. Under about
2 KB the gain is close to what code layout alone moves, so treat it as uncertain. What each move tried gave is beside the lists
in `size_fns.py`; some that stayed in the flash were judged by a higher bar.

The compiler inlines what a function calls, so go by the built size and not the function's own. The build prints the free RAM, and fails below
its reserve (`pool_spare`).

## The data cache as RAM

Six of the data cache's eight ways are RAM (`cache_ram_ways` in `app/fm1.toml`), 24 KB; the last two, 8 KB, cache what is
read from flash: samples, wavetables, letters, presets. The sequencer and the undo's buffer live there (`CR_*` in
`app/app.h`), and 5 KB is free. Only what the main loop and the first core's interrupts read may go there: nothing the second
core or a DMA reaches, nothing the flash driver reads or writes, no audio buffer. `tools/cache_ram_reach.py` checks most of
that on every build, but not the audio buffers.

On an FM-1 the load was the same with it as without, on Halation and on six tracks of recorded instruments, and 123 saves
during playback cut nothing. Seven ways cost LOOM-8 up to 3 points of load, so six is the most.

## The flash's read mode

A cache miss waits for the flash. RESON-8 reads it in quad I/O (`EBh`), which sends the address on four wires; the bootloader's mode (`6Bh`) sends it on
one. A miss at a scattered address costs about 80 cycles less, and one line after another costs the same. With one build switched between the two,
Halation's mean went from 55.5 to 53.9 %.

Each start compares 254 lines in both modes before any code runs in the new one, and goes back if one differs. After a crash or a watchdog reset
RESON-8 stays in `6Bh` until power-off, so a bad read can't become a crash at every start. The log says which mode is on (`flash read EBh`). A flash part that
hasn't been tried stays in `6Bh`. `tools/flash_quad_stress.py` tries one, with a test build (`FM1B_FLASH_QUAD_TEST=1 make build`).

## What didn't help

- Laying out hot functions next to each other in flash, or rendering voices of one engine back to back: no gain.
- Building the hot flash code for size: slower.
- `h1_pulse`'s edge samples in a function of their own, so that its quick arm reads nothing back from the stack: the same at
  middle notes, 1.1 to 1.4 points slower for eight high ones.
- Two ticks a turn in lush's loops: lush and shimmer the same, one reverb send dearer, for 1.5 KB of flash.
- Running the application's main loop less often: the slowest blocks stayed the same.
- Sharing the drums between the cores in short stretches: the second core is busy with voices there.

## How to measure

| Question | Tool |
|---|---|
| Did a sample change? | `tests/host/dsp_hash.sh`: `save` before the change, plain after it |
| Which loops spill? | `tools/loop_census.py`: the build's inner loops by stack use. It doesn't know which ones are hot |
| What does a song cost? | `tools/load_probe.py`, on an FM-1 |
| Is the USB input's stereo clean? | `tools/usb_tones.py`, on an FM-1: level, residue and lost frames at 48 and 44.1 kHz |
| What does a preset cost? | `tools/preset_prof.py`, on an FM-1 |
| Where does a block's time go? | `tools/perf_read.py`, on an FM-1 |

- **Only the FM-1 decides.** Instruction counts have missed in both directions, because they leave out the wait for code.
- **Layout moves the slowest block by about 2 points** between builds that do the same work. The mean is steadier.
- A cut that only reorders work gives the same bits. Compare old and new on random input, with the block cut at random lengths.

## Idle

Neither core sleeps: both spin when there is nothing to do. The chip has an `idle` instruction that stops a core until its next interrupt and
leaves the clock and voltages alone. RESON-8 doesn't use it, and what it would save on an FM-1 hasn't been measured.
