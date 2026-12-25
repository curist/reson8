<!-- SPDX-License-Identifier: MPL-2.0 -->
# 96 · Where to split a sample loop

**2026-12-24 · Working rules.** The FM-1's processor has 16 registers. A loop that needs more values than that reloads the rest from
the stack for every sample, and a loop cut into more passes than it needs pays for the extra stores, loads and jumps. These rules say
where to cut. They come from the engine and effects rounds of 2026-12-24; the instruction counts below are static, and what the unit
showed is in §4.

## 1 · Where to cut

1. **Never inside a feedback path.** If a stage needs a later stage's output for the previous sample, the two stay in one loop. A
   delay line longer than the piece is not such a path: its reads are all of earlier pieces. This rule is about correctness; the
   others are about speed.
2. **First by how often the work's inputs change.** What changes once a note, a knob move or a chunk does not belong in the sample
   loop, nor in a set-up that runs every chunk (`h1_inst.h`'s `moved`; the
   decide/render design).
3. **Where the fewest values cross.** One value a sample passes from a voice's filter to its character. Each value that crosses costs
   a store and a load a sample.
4. **When the values stop fitting.** Count everything the loop keeps alive: coefficients, states, pointers, the counter and the
   temporaries. Past about 16, look for a cut.
5. **Otherwise do not cut.** Two stages that fit together are cheaper as one loop.

## 2 · After a cut

6. **Do not run a stage at rest**: a partial that is silent, a wobble of zero, a flat filter.
7. **Work two or four samples a turn where they still fit.** A taken branch costs about 7 cycles ([95](95-fetch-stalls.md) §3).
   If the longer body starts to reload, go back.
8. **Write each stage once.** The four combs of the plate are one loop called four times. Inlined copies compete for the same
   32 KB instruction cache.

## 3 · How to check

9. **Count the reloads.** `tools/loop_census.py` lists the build's innermost loops by their stack operands. It does not know which
   loops are hot, and its counts are of the code, not of what a sample executes.
10. **Compare the bits.** A cut that only reorders the work gives the same samples: `tests/host/dsp_hash.sh`, and old against new on
    random input with the calls cut at random lengths.
11. **The unit decides.** Instruction counts leave out the waits for code from flash, which are about two fifths of the render
    ([95](95-fetch-stalls.md)), and they have missed in both directions (§4).

## 4 · Evidence

Instructions a sample, static:

| Code | Before | After | What was done |
|---|---:|---:|---|
| The plate | 597 (120 stack) | 446 (25) | a stage at a time, one comb loop, one allpass loop |
| The delay, wobble and smear | 305 (50) | 195 (9) | a stage at a time |
| The plain delay | 165 (37) | 105 (5) | the same path, the extras' stages not run |
| A voice with tape (lp24) | 80.7 | 70.2 | three passes kept, tape two samples a turn, steady outputs four |
| A voice with no character, lp24, steady | 52 (8), 58 with the jumps | 41.5 (0.5), 46 | the filter two samples a turn, the outputs four |
| the same, its gains moving (a note's start) | 57 (12), 63 | 49 (0.5), 58 | the filter two a turn; the outputs one, as two reload |
| The master, Rainy Sunday's settings | 244 (50) | 140 (4) | a stage at a time, two samples a turn; the limiter at rest only passes its line |
| The master, Long Exposure's, limiting | 237 (50) | 164 (5) | the same; the limiter's line, then its gain |
| The master, a new project's (Harbor) | 166 (50) | 69 (4) | the same, no band of the EQ and no pump to run |

- The master's three rows are counts of what a sample executes, the device's code run by an interpreter over a test signal; the
  others are counts of the code.
- **A stage's path can be decided ahead of its samples.** The compressor's reduction moves one way between two readings of its curve,
  so eight steps are eight multiplies and adds, with one test after them that none crossed its target.
- **A glide may never arrive.** Near 1 and over, `glide1`'s step rounds to nothing some 1e-5 short of the target, so a loop that waits
  for the target glides for ever. The master's stages count a glide that no longer moves as at rest.
- **A stage at rest can be found, not marked.** On silence the master looks at its own state each stretch, in two halves around Master
  FX's slot, and skips a half whose state would not move (`mst_front_rests`, `mst_back_rests`). Nothing is told to wake it, so nothing
  can forget to. It asks only after a stretch that reached the limiter as silence: with sound that is one load and two compares a stretch.
- **Merging is not always wrong.** One loop for the voice with tape took 82.8 instructions a sample against the old three passes' 80.7,
  14 of them reloads, but had fewer jumps: with 6 more for each taken branch, 88.8 against 98.7. The three passes made shorter beat
  both, at 80.7 ([95](95-fetch-stalls.md), branch `voice-fuse`).
- **A stage that needs a copy for each of another's kinds is a stage to cut out.** The outputs were compiled into ten loops, one for
  each filter type and state of the gains. As a pass of their own they are two, `voice_render` went from 7,356 to 4,510 B (4,836
  with the filters' two turns), and its filter and output loops reload nothing but a counter.
- **A note's start is code, not arithmetic.** A voice's first chunk ran 588 instructions over 87 cache lines, 115 in the cold case, and
  in the emulator's model of the cache the cold case is 1,300 cycles of work and 21,000 of waiting (1.2 points of a block). What it made was the same for every voice
  of the track, so the plan makes it (`voice_plan_t`) and the start copies it: 263 instructions over 36 lines (`chunk_plan`). No unit
  figure yet.
- **Counts can overstate.** The hybrid's attack loop went from about 97 to 37 instructions a sample, and the engine's share of the load
  fell by 3 to 6 % for that change on the unit.
- **A function shared by engines shares its registers.** With `pm` moved out of the common render function, two of `lofi`'s loops grew
  by up to 12 instructions until `lofi` had its own.
- **And understate.** The effects' estimate from the counts was at most 3.2 points on Long Exposure; the unit showed 6.0.

On unit 1, one run a build, against the same base (`49727FA4`), in points of a block:

| Change | Song | Its own share | Mean load | Slowest block |
|---|---|---:|---:|---:|
| The plate and the delay (`c34d745a`, before two rare rounding fixes) | Long Exposure | effects 26.7 -> 20.6 | 65.6 -> 61.3 | 108.4 -> 103.9 |
| the same | afterswim | effects 21.4 -> 18.9 | 55.3 -> 53.2 | 97.3 -> 92.7 |
| The voice with tape (`edc92371`, with `h1-knobs`) | Long Exposure | `pm` 29.6 -> 28.6 | 65.6 -> 64.7 | 108.4 -> 109.2 |

The effects lost most of their stack traffic (120 -> 25 and 50 -> 9 a sample), which may be why they gained more than their
instruction counts said; that was not measured on its own. Layout alone moves a slowest block by about 2 points.

All of the round together (`F58EA19D`: these, KOI's silent partials, the h1 knobs made when they move, a held voice's short chunk),
against the same base:

| Song | Mean load | Slowest block | Mean of each 2 s window's slowest |
|---|---:|---:|---:|
| Long Exposure | 65.6 -> 59.4 | 108.4 -> 105.4 | 89.4 -> 83.0 |
| afterswim | 55.3 -> 51.9 | 97.3 -> 89.8 | 77.3 -> 73.4 |
| Harbor | 47.5 -> 44.9 | 91.9 -> 88.8 | 75.0 -> 72.6 |

A held voice's short chunk (rules 2 and 6) took the voices' shared set-up from 3.0 to 1.1 points on Harbor, 3.2 to 1.3 on afterswim
and 5.0 to 4.1 on Long Exposure. Long Exposure's stolen voices went from 45 to 3.

The second round (`FC3CE779`: the master's stages, the tracks' posts, the chorus and the PSX reverbs by these rules, and the set-up
a block repeats), against `main` before it, one run a build:

| Song | Mean load | Slowest block | Mean of each 2 s window's slowest |
|---|---:|---:|---:|
| Long Exposure | 59.4 -> 54.6 | 105.4 -> 96.9 | 83.0 -> 78.7 |
| Funk Strut | 50.9 -> 45.3 | 88.7 -> 87.2 | 79.1 -> 75.6 |
| Rainy Sunday | 53.6 -> 47.9 | 83.3 -> 80.1 | 74.0 -> 69.6 |
| Harbor | 44.9 -> 40.3 | 88.8 -> 82.8 | 72.6 -> 67.1 |
| afterswim | 51.9 -> 47.0 | 89.8 -> 84.1 | 73.4 -> 69.1 |
| Tirta | 36.0 -> 29.5 | 54.7 -> 49.6 | 50.3 -> 44.1 |

By stage: the master 2.4 to 3.2 points (Funk Strut's 3.1 with a chorus on it), the set-up, the sequencer and the output 1.7 to 2.1
together, the effects 1.6 in Tirta (the PSX hall). The tracks' posts are not timed apart; the two cores' voice totals, which hold them,
fell by up to 3.4. **Judge a stage by the slowest block too, not by its mean**: the drums average 1 point and take 28.7 of Funk Strut's
slowest block, a note's start 0.2 and up to 8.

The third round (`CEA5D700`: the drums' x models and Sophie a stage at a time, a poly note's start on one short path, the master
at rest on silence), against the second's build, one run a build:

| Song | Mean load | Slowest block | Mean of each 2 s window's slowest |
|---|---:|---:|---:|
| Long Exposure | 54.6 -> 52.7 | 96.9 -> 93.2 | 78.7 -> 74.9 |
| Funk Strut | 45.3 -> 44.6 | 87.2 -> 83.5 | 75.6 -> 72.1 |
| Harbor | 40.3 -> 39.7 | 82.8 -> 78.9 | 67.1 -> 63.8 |
| afterswim | 46.5 -> 45.9 | 85.0 -> 82.5 | 68.7 -> 66.5 |
| stopped, afterswim open | 19.9 -> 15.7 | | |

Funk Strut's slowest block still holds 26.0 points of drums (28.7 before): the second core takes the kit only in stretches of 128
frames or more (`KIT_SHARE_N`), so a block the sequencer cuts short has the whole kit on the first core in each piece.

The fourth round (`E96C7BF4`: every voice's filter and outputs in passes, a voice's start from its track's plan, a lock's own parts of
the set-up, h1's saws and pulses a pass each, the hybrid's tail, vox's run), against the third's build (`E0FE9002`), one run a build,
each song whole:

| Song | Mean load | Slowest block | Mean of each 2 s window's slowest | Windows over 100 % | Voices stolen |
|---|---:|---:|---:|---:|---:|
| Halation | 63.0 -> 59.5 | 112.4 -> 108.3 | 87.7 -> 84.4 | 34 -> 17 of 68 | 43 -> 0 |
| Overdrive | 57.8 -> 54.7 | 108.4 -> 101.9 | 82.2 -> 78.8 | 14 -> 4 of 48 | 28 -> 0 |
| Redline | 55.3 -> 51.6 | 108.8 -> 95.4 | 80.1 -> 74.1 | 1 -> 0 of 48 | 19 -> 5 |
| Bastion | 47.7 -> 42.4 | 100.7 -> 88.8 | 73.2 -> 65.1 | 1 -> 0 of 56 | 269 -> 3 |

The gain is in the voices: 2.7 to 5.4 points off each core's voice total. The branches were not run apart. The set-up's mean did not
move (4.4 to 5.0 points in three songs, 3.5 in Bastion, before and after); in the slowest blocks it fell by 1.5 to 2.8 in three songs
and not in Overdrive, whose slowest block is another one now. Halation is still over: its effects take 25 points of its slowest block.

Sharing the kit in shorter stretches was tried and dropped (branch `kit-share`): the second core is busy with voices there, both cores
end such a stretch within about a point of each other, and a perfect split would save 0.5 to 0.7.

The fifth round (`round6`: lush and its kin a stage at a time and a settled send's wet straight into its return, an LFO's chunk from its
track's plan, frames a stage at a time, a lane's own parts of the set-up), against the fourth's build (`E96C7BF4`), one run a build, each
song whole; the frames song is Bastion's notes on growl, octave pad (two tracks), throat stab (two), sitar and radio:

| Song | Mean load | Slowest block | Mean of each 2 s window's slowest | Windows over 100 % |
|---|---:|---:|---:|---:|
| Halation (its base run twice) | 59.5 -> 57.5 | 108.3, 109.8 -> 105.5 | 84.4 -> 82.2 | 17, 23 -> 9 of 68 |
| the frames song | 41.1 -> 39.2 | 89.1 -> 84.9 | 65.3 -> 62.6 | 0 -> 0 of 56 |
| Overdrive | 54.7 -> 53.1 | 101.9 -> 101.1 | 78.8 -> 77.0 | 4 -> 1 of 48 |

By stage: the sends 18.8 to 15.6, 16.1 to 13.8 and 19.0 to 15.9 points (lush, instructions a sample 316 to 220, stack reads and writes 65 to
6.5, by the emulator); the voices' shared set-up 6.7 to 6.2, 4.5 to 3.9 and 4.4 to 4.3; frames 19.0 to 18.8 in its song, and 1.0 to 4.1
fewer for eight held notes of six presets. The dearest voice of four presets with an LFO fell by 0.6 to 1.1 points; of three without one, two rose
by 0.7 to 1.5, so layout is part of both. The set-up a lane sets off is in no mean. Jet and deep in stages were tried and dropped: 3 to 6 %
fewer instructions, dearer by the emulator's count of branches and flash lines.

Halation is still over 100 % in 9 windows: the effects take 22 points of its slowest block, and pulse 8.8 of its mean, the one of its three
main engines without a round of its own.

The sixth round (`round7`: the pulse's passes as functions of their own with their levels made at the control rate, lofi a stage at a time and in
whole numbers), against the fifth's build (`26291F79`), one run a build, each song whole; the lofi song is Bastion's notes on sq 50, stair wob
(two tracks), arp 8bit (two), pulse ld and saw lead:

| Song | Mean load | Slowest block | Mean of each 2 s window's slowest | Windows over 100 % | The engine's mean |
|---|---:|---:|---:|---:|---:|
| Halation | 57.1 -> 56.0 | 106.2 -> 102.5 | 81.3 -> 80.0 | 9 -> 6 of 69 | pulse 8.7 -> 6.9 |
| the lofi song | 33.7 -> 32.5 | 73.2 -> 70.8 | 53.6 -> 51.7 | 0 -> 0 of 56 | lofi 15.9 -> 13.0 |

Eight held notes, the engine's stage (the shared filter and outputs in it), points: rave chord 26.0 to 19.6, supersaw 21.6 to 17.2, string box
25.5 to 23.4, glow chord 23.2 to 21.5, pulse lead 12.9 to 11.9; stair wob 23.0 to 18.2, arp 8bit 21.1 to 16.3, pulse ld 20.9 to 16.4, soft keys 18.1
to 14.0. Neither engine was mostly spill. The pulse multiplied by its gain again for every sample, and at X4 127 still ran a pulse whose levels
are 0; lofi tested its hold and its frame clock and floored floats at every sample. Glow chord's dearest single voice rose, 6.2 to 7.2; it and
string box have an LFO, whose code comes from the flash (not established as the cause).

The shared voice path, two changes by the emulator's count (it counts instructions, branches and flash fetches, not the FPU's delays); the unit's
figures are the seventh round's, at the end. An engine's run is a function of its own, the hybrid's too, so `meng_run` no longer saves 12 registers for every engine (about 49 to
27 cycles a call: a cleaner shape, 0.02 points at eight voices). And the pass per sub-block was the dear part, not the filter's loop: of 8.7
points for eight held notes of an open lp24, 4.4 are the filter's loop, 1.6 the outputs' and 2.7 the set-up at every 16 samples. Where the filter
envelope rests or does not reach the cutoff, the low cut, the filter and the character now run once over the rest of the call, and a voice at rest
takes its outputs once too. Points of a block, both cores for the songs:

| | Shared voice path | Whole block |
|---|---:|---:|
| pulse ld, eight held (lp24) | 8.7 -> 7.3 | 12.8 -> 12.4 |
| soft keys, eight held (lp12) | 6.6 -> 5.7 | 13.4 -> 13.2 |
| grand, eight held (no filter) | 3.8 -> 2.6 | 13.8 -> 13.4 |
| Halation, its fifth scene | 13.6 -> 11.8 | 47.0 -> 45.6 |
| the lofi song, its fifth scene | 9.4 -> 8.5 | 26.3 -> 25.8 |

A run of the outputs over several sub-blocks for a decaying or releasing voice (about 700 B of RAM code) saved nothing a voice and was dropped.

**Not done: a lighter filter in place of an lp24 that stands wide open.** At cutoff 127 no coefficient is 0 or 1, so nothing exact collapses, and an
open lp24 costs what a working one does. An lp12 at 127 in its place differs in level by -85 dBFS or less below 16 kHz on saws and pulses, the rest is
phase; it would save about 0.7 points in Halation (no filter at all: about 2, and a larger difference), by the emulator's count. A cut that moves
would need the other filter run ahead for a sub-block, a crossfade and some hysteresis, or it clicks. Left out: the sound stays the same bits.

**A held note only its track's LFO moves** makes in place the one thing that moves (`chunk_lone`), and an engine's chunk is told what moved, so a pulse
makes its steps without its levels and a wavetable voice its rate or its place alone. A held chunk, cycles by the emulator: glow chord 2,621 to 1,620,
vowel pad 3,436 to 2,437, octave pad 4,227 to 2,932, string box 4,591 to 3,944. Eight voices without an LFO pay up to 0.13 points a block.

The seventh round (`round8`: the two pieces above), against the sixth's build (`D6277299`, Halation run twice on it), one run a build, each song whole:

| Song | Mean load | Slowest block | Mean of each 2 s window's slowest | Windows over 100 % |
|---|---:|---:|---:|---:|
| Halation | 56.0, 56.0 -> 54.9 | 102.5, 103.5 -> 103.2 | 80.0, 80.3 -> 80.2 | 6, 6 -> 8 of 69 |
| the lofi song | 32.5 -> 32.3 | 70.8 -> 70.0 | 51.7 -> 51.6 | 0 -> 0 of 56 |

Eight held notes, the engine's stage, points: string box 23.4 to 21.5, pulse ld 16.4 to 14.5, rave chord 19.6 to 17.8, soft keys 14.0 to 12.3, glow
chord 21.5 to 20.5. The dearest voice of glow chord 7.2 to 6.5 and of string box 6.7 to 6.4: still over 6 points, the whole cause not found. The
slowest blocks did not move: Halation's has notes starting, drums, the sequencer and the effects at once, and a held note's chunk is little of it.

With the filter's loop (`flt_pass`) in RAM, 1,152 B of code: Halation 55.0 mean, 105.5 slowest, 79.2, 6 windows; the lofi song 32.2, 70.2, 51.2. Eight
held notes 0.2 to 0.7 points less (glow chord 19.8, rave chord 17.5, soft keys 12.0, pulse ld 14.3). It stays in the flash.

**A stopped project** (`idle-load`). With WOBBLE on, a delay that had sounded never slept again: its sway kept it awake on an empty line, 4 to 5 points
of the second core by the emulator, and the first core waited for it. It now moves only the sway on (`dl_hollow`, found from the line's count of its quiet,
the filters and the glides; SMEAR's allpasses have a count of their own, `sapq`). `fx_test`'s wobble cases compare output and state with a delay that
never rests. Beside it: a send's silence is found four samples a turn and its filter at rest is not run on it; a silent return is metered and not added;
the sinks are not settled when nothing went in (the host checks that they are 0); a silent mix goes out as zeros (`out_silent`).

By the emulator, the first core's block with halation or afterswim open and stopped after playing: 9.2 and 9.1 to 3.7 and 3.5 %; never played, and harbor either
way, 5.2 to 5.4 to 3.5 to 3.8 (the unit reads about 1.9 times the emulator there). Playing, the first core's block is the same within 0.2; the effects' job reads
0.5 more, all of it fetches: `main` with 1 KB of code that never runs put before it reads 0.3 more. The Bluetooth handoff's copies go a frame a word
(`bt_frames.h`), silent or not; the emulator has no radio, so that is not measured.

On unit 1, one run a build, Bluetooth on, `497BC4D0` to the branch: afterswim opened and not played 10.2 to 7.9 % of a block, 30 s after a play 15.3 to 8.0
(`fxj` 8.5 to 2.4, `wait` 7.0 to 1.7, `mix` 0.8 to 0.1, `out` 0.8 to 0.4, `bta` 1.8 to 1.4; the second core's voices 2.2 in both, not explained). Halation whole:
mean 54.9 and 55.3 to 55.4, slowest block 105.0 and 103.4 to 105.6, `fxj` 15.7 to 16.0, `prep` 4.4 to 4.7; no dropouts, no voices cut, no Bluetooth underrun.

Left as it is: a phaser's stages may stand at a denormal for good, so a phaser on a send may never rest; clearing them moves samples (1e-45), four
fingerprints. The hand-over between the cores with nothing awake is itself cheap.

**The app's main loop, surveyed: no round.** Core 0's loop evicts audio code from the shared cache, so its cost to a block was asked. By the
emulator, core 0's mean with Halation and afterswim playing:

| The main loop | Halation | afterswim |
|---|---:|---:|
| as it is | 45.3 | 31.1 |
| one pass a 16 ms frame | 44.8 | 30.0 |
| one pass in 33 ms | 44.0 | 29.2 |
| none | 42.9 | 28.3 |

The slowest blocks are no lower in any of them, buttons and knobs could wait up to 16 ms longer for a paced loop, and Bluetooth and USB polling were not in the
emulator, so it stays as it is. On the unit: the SEL list drawn whole 20.5 ms on average, mostly the LCD; the app's longest lock 19 us; the longest sector
erase 44 ms; a key's sound does not wait for a drawn frame. A project's load and save were not timed.
