<!-- SPDX-License-Identifier: MPL-2.0 -->
# Architecture

## The source tree

| Path | What it is |
|---|---|
| `app/app.c`, `app/app.h` | the application: one file that includes the pages, the input, the project and the engine, and its settings |
| `app/engine.c` | the audio engine: commands, the block's render, the second core's work, the overload guard |
| `app/seq/` | the sequencer: patterns, chords, timing |
| `app/dsp/` | the voices (`synth.c`), the engines, the kit (`drumline.c`), the effects (`efx.c`, `efx_ins.c`, `fx.c`) and the master (`fx.c`) |
| `app/project.c`, `app/container.h`, `app/lz.c` | saving and loading ([project format](project-format.md)) |
| `app/pages/`, `app/ui/`, `app/undo.c` | the screen, the buttons and knobs, undo |
| `app/host.c` | the simulator: the same firmware as a program on a computer, played by scripts in `tests/scenarios/` and `tools/demos/` |
| `app/fm1.toml` | the build's settings, each with its reason |
| `base/`, `base/bsp/` | the platform: fm1-base and felucca-bsp |
| `tools/` | the build's helpers, the presets and instruments, measuring and backup tools |

LOOM-8 is where the application comes from, so its names and "LOOM" are common in the code.

## A block of audio

The chip runs at 320 MHz with two cores. Audio is 44.1 kHz in blocks of 256 frames, 5.8 ms each, rendered two blocks ahead of the output
(`audio_ring`), so one slow block doesn't drop out if its neighbours are quicker. That costs 11.6 ms of latency.

`engine_render` makes a block:

1. **Commands and sequencer.** Changes from the main loop arrive through a queue. The sequencer splits the block at its events, so notes land
   on their sample. Each piece is a *stretch*.
2. **Plan.** Once a stretch, `synth_prepare` works out what each track's voices need: gains, filter settings, LFOs. It is fixed before a core
   renders from it. Values whose inputs did not change are kept.
3. **Render.** Both cores take voices from one queue. A voice writes only its own state and adds into its core's sums.
4. **Join.** The sums are integers (`fixq.h`), so the result is the same whichever core rendered a voice.
5. **Effects and master.** Tracks go through their inserts and sends; then FX 1, FX 2 and the master.

Control values move every 64 samples (`SY_CHUNK`), and a moving filter every 16. Both are independent of the block's cuts: a block rendered as 100 + 156 frames
equals one of 256.

The second core also runs the send effects, part of the master and, with Bluetooth audio on, its SBC encoder. A kit is shared between the
cores only in stretches of 128 frames or more.

## Voices and load

There are 16 synth voices for all tracks. A track takes at most 8 while others need them.

Beside the voices, the tail pool (`app/dsp/tail.h`) has 8 slots for released notes. There a note rings on, and its voice is free. A slot
isn't a voice: it holds only what is left of the note, 492 bytes, and one more slot takes about 530 with its places in the queue. It
follows the track's volume, pan, mute, bends, octave, release and low cut as a voice does, from the same plan of the track
(`tail_follow`). Three engines have a tail:

- **The hybrid** (piano, guitars, bass, harp, e-piano, cello, violin, trumpet and flute): at most 12 sines, for about half a voice's
  work, without a filter. A decaying note moves once its sines are at their last rate of decay, or earlier if the release will have it
  50 dB down before the next change of rate and no lock or MOD lane can move the damper, the release or the octave, and follows the decay and the damper too. A bowed or blown note takes its vibrato with it
  and follows the vibrato's two knobs, which makes its slot dearer. Its breath stops drifting.
- **vox**: one cycle of its settled sound, looped, for about half a voice's work, with the voice's own vibrato, drift and droop still
  moving and the track's low-pass after it. It follows all of vox's knobs but air, and the cutoff, the resonance and the filter's
  envelope. The cycle is made anew, at most every 12 ms (4 ms in a fast bend), when the note is bent or a knob of the vowel moves. A note with air (breath),
  or one so low that the cycle can't hold its third formant, stays in its voice.
- **pulse** (`app/dsp/pulse_tail.h`): the whole stack, as one ramp and its jumps, with its filter and envelopes, for
  about two thirds of a voice's work. While the cutoff is under about 5 kHz it runs at half the rate; a more open
  filter runs at the full rate and costs what a voice does, so there it only frees the voice. A note moves as it is
  let go, or once its filter envelope falls slowly enough. It follows the pulse's knobs, the filter (its type too),
  and the track's and the shared LFO. A release under 0.1 s stays in its voice. A high note under a nearly closed
  filter gets quieter: what a voice sounds there is mostly aliasing, which a slot does not have.

A note stays in its voice when the pool can't play it on: on a mono, legato or retrig track, with an Insert 1 effect that runs in each
voice, or with a mod envelope, a bend or a glide moving it; the hybrid's with a filter or an LFO; vox's with a filter other than a
low-pass, or an LFO; the pulse's with the ladder filter, the ring, the noise, or an LFO on a knob past its page's four. It also stays when
a lock or a MOD lane in any of the track's patterns can put one of these on, or move the hybrid's stretch or vox's air, so a song plays as
it is written (`tails_kept` in `app/engine.c`). One put on by hand, or with a sound you pick, fades the track's pooled tails out in 60 ms.

The cores share the slots as they share the voices: a slot is an item of the same queue, beside its track's voices, at its own measured
cost. Another engine joins the pool with its own state in the slot and its cases in `tail.h`: whether a note fits, take it over from the
voice, move with the track, and render (`tail.h` says how).

Two things keep a heavy song from dropping out:

- **At a note's start.** The engine predicts the block's load from the voices' measured cost. If the note would take it past 80 %, the quietest
  release tail ends early to make room.
- **The overload guard.** If blocks keep running over, it first ends the quietest tail, one a block. Then it closes
  the pool to new notes (the tails in it ring on) and turns off the tracks' second inserts and then the first, and
  only then limits the voices to 8. They come back a step at a time once the load has settled.

## The engines

| Number | Engine | What it is |
|---:|---|---|
| 0 | midi | no sound: the track plays another instrument |
| 1 | kit | the drums |
| 2 | hybrid | a short recorded attack that a synthesized tail carries on |
| 3 | pm | phase modulation |
| 4 | pulse | pulse and saw waves, stacked up to seven |
| 5 | lofi | early chips' waveforms, stepped and coarse |
| 6 | vox | a sung vowel, made with a source and filters |
| 7 | frames | wavetables; LOOM-8's jacquard, adapted |
| 8 | h1 | ten instruments ported from [h1](https://github.com/jakehandy/h1): tide, knot, pip, lava, turbo, koi, urchin, ink, haunt, orbit |

A project saves the number, so a number never changes meaning without a converter ([project format](project-format.md)). A voice of any
engine then goes through the same envelopes, filter, character and sends.

The factory presets, the hybrid's instruments and the wavetables are in flash outside the application, in the *resource region*
([flash map](flash-map.md)). An install writes them with the firmware. The presets are packed, each sound as what differs from its
engine's or h1 instrument's common one (`pack` in `tools/gen_presets.py`); `presets.c` copies one out when it is asked for.

## The effects

One list (`efx.h`) serves every place an effect can go: a track's two inserts, FX 1 and 2, and the master's slot. An effect is saved by number,
and new ones are added at the end. The delay and reverb lines share one pool of memory
in 2 KB blocks. An effect needs its blocks in a row; when enough are free but scattered, the effects in between are moved together at the start
of a block and play on unchanged (`pool_pack` in `efx.c`). So an effect is refused only when too few blocks are free in all. A send at rest on silence is skipped.

## The screen

The canvas is 240 × 40 pixels, to save RAM. A taller area is drawn once for each band of 40 rows, so **drawing must give the same picture each
time within a frame**: an animation advances once a frame, never in a draw call.

## Undo

Up to 16 steps, kept as the bytes that changed. The newest two are always kept; older ones go when the memory is full. A
step also holds the lanes its edit changed, each up to its last value, and undo and redo trade them with the project's.
While a step is open it holds every lane of its pattern, so the memory is sized for a pattern that has all 96, and an edit
of very many long lanes can fill it alone, older steps gone.
A recording is one step, however many tracks, patterns and scenes it reaches: each step, WEAVE step, length and lane it
writes, as it was before the first write. The audio interrupt puts the old value in a ring of 32 (`take_t`,
`seq/seq.h`) before it writes, and the main loop, which alone touches the history, takes it from there every frame and
before any step opens, closes or is undone. A step opened meanwhile (a knob, an edit) lies above it.
Mutes, picking a pattern, the tempo and settings, and saving or loading are not undoable, and loading a project clears the history.

## Audio over Bluetooth and USB

- **Bluetooth.** The audio clock really runs at 44,117.6 Hz, and a Bluetooth stream at 44,100. Sending every frame would fill the headphones'
  buffer until they skip, so the chip's own sample-rate converter sends 2,499 frames for every 2,500
  (`base/bt/br/bt_rate_hw.c`).
- **USB.** Ten channels to the computer: the master on 1 and 2, tracks 1 to 8 on 3 to 10, at 44.1 kHz. Or, with USB AUDIO at stereo, a plain
  two-channel input, the master alone at 44.1 or 48 kHz as the host asks: another device to the computer (`bcdDevice` and the serial number's last
  digit differ), so changing between them leaves USB for about a second. At 48 kHz the same converter makes 160 frames of every 147
  (`base/bsp/chip/uac_two.h`); at 44.1 it isn't used.
- **The converter** does one job at a time, and a running job can't be stopped. `fm1_srcs.c` starts and collects them, a stream each for Bluetooth and
  USB, and knows whose job is out. The other stream makes silence until that job is done, then drops it.
- Bluetooth and USB share one block of RAM, so only one runs at a time (AUDIO TO). The converter writes in that block for USB, so the block changes
  hands only once its last job is over.

## Clock and voltages

The bootloader sets them, and the application raises neither. At start it applies M-VAVE's power supply setup (`fm1_power_stock`: the 1.3 V supply
on its DC-DC converter, 3.2 V for the I/O, the radio's regulator on automatic). That is needed: without it, Bluetooth crashed at 320 MHz with both
cores running, within minutes on two units.
The [README](../README.md#running-at-360-mhz) says what to change for 360 MHz.
