<!-- SPDX-License-Identifier: MPL-2.0 -->
# 30 — Engine spikes, round 1: PM and a minimal pulse

**Status:** record, 2026-11-17. Round 1 of
the next engines design (track A), executed by
the engine spikes plan. **Both spikes advance to the second
design**: PM on `pm/int`, the pulse on `pulse/naive`. Nothing ships from this record — no engine number, preset or
firmware behaviour changed (§3) — and nothing of LOOM's was copied in (§4): LOOM's rayon and knit were rendered as
references only.

## 1. What was built

A host-only hook (`synth_spike`, `PLAT_HOST`) lets any spike replace every `EG_HYBRID` voice and play through the real
voice path — envelopes, SVF, character, pan — so a spike is heard as it would ship. Its state is the first 64 B of the
voice's own `VOICE_EXTRA` block, zeroed when the block becomes a spike's. With the hook unset, `dsp_hash` (200 cases),
`synth_pcm` and `hybrid_render` are bit-identical and the image is unchanged (452,872 B, RAM code 31,080 B).
`tools/render_par.sh` renders a sound's dry voice for the pages. The spikes are written fresh, header-only, in
`app/dsp/spike/`; the `XY_BENCH=1` build times them (`app/dsp/bench.c`).

**PM** (`pm.h`, 64 B of state): a modulator with one sample of its own feedback phase-modulates a carrier. E1 the index
(`e1² · 1.25` turns, scaled by velocity), E2 one of eight ratios (0.5, 1, 2, 3, 3.5, 4, 5, 7), E3 the feedback (its whole
travel is the 0.45 rad the modulator stays clean with), E4 the index's fall, X1 its floor, X2 a keyscale above C3. Alias
caps at the control rate keep the highest sideband a sideband below Nyquist, counting the feedback's harmonics as
further modulators; a 5 Hz DC blocker on every rung (ratio 0.5 puts a sideband at 0 Hz: −13.9 dB of mean without it).

| rung | phase | sine | feedback | index |
|---|---|---|---|---|
| `pm/ref` | float turns | `fm_sin_turns` (with `floorf`) | yes | stepped a chunk |
| `pm/int` | `uint32_t`, wraps for free | `sin_t`'s polynomial | yes | stepped |
| `pm/int-q` | as `pm/int` | `sin_q`'s form of the same curve | yes | stepped |
| `pm/int-nofb` | as `pm/int` | as `pm/int` | **none** | stepped |
| `pm/int-ramp` | as `pm/int` | as `pm/int` | yes | ramped a sample |

**The pulse** (`pulse.h`, 28 B): E1 the width, 0.5 down to 0.05, the mean (`2w − 1`) taken off analytically; the voice's
SVF and filter envelope are its subtractive part. `pulse/ref` (float, two PolyBLEP residuals a sample), `pulse/int`
(integer phase, the residual only within a step of an edge), `pulse/naive` (no band-limiting).

## 2. The test numbers (`tests/host/spike_test.sh`, in `make test`)

- **PM aliasing** (`pm/int`, a Hann window, ±4 bins a line): the worst of nine cases at bright 1 is **−46.0 dB** with the
  caps; without them −42.5 dB (523 Hz, ratio 2) and **−1.6 dB** (1,046.5 Hz, ratio 7), so the measurement sees aliasing.
  The price is on the knob: the caps take the index to **0** at C7 ratio 3.5, C8 ratio 1 and C6 ratio 7 with the knobs
  at their hottest — a carrier sine — and to 0.87 of E1's 1.25 turns at 523 Hz ratio 2.
- **PM DC**, with the blocker: −81.1 dB re RMS at worst. **Rung agreement**: `pm/ref` vs `pm/int` −52.7 dB RMS, vs
  `pm/int-q` −52.7 dB; `pm/int-ramp` equals `pm/int` while the index is held.
- **PM bounds**: finite at 8.18–4,186 Hz at the hottest knobs, peak 1.29 (the blocker's swing at 8 Hz); a ten-minute note
  holds its pitch to 0.00 cent on `pm/ref` and `pm/int`, its peak flat.
- **Pulse aliasing**: a square at 3,520 Hz −26.8 / −26.8 / **−11.7 dB** (ref / int / naive); width 0.05 at 2,093 Hz
  −17.9 / −17.9 / −6.6 dB; a 16-step sweep 220–3,520 Hz, mean −33.5 / −33.5 / −17.8 dB, the top step −29.6 / −29.6 /
  −12.1 dB. `pulse/ref` vs `pulse/int` −57.8 dB RMS. DC at or under −40 dB at every width, no blocker.

## 3. The cost

Device ticks are an `XY_BENCH=1 FM1B_POOL_SPARE=0` build on an FM-1, `tools/hw_bench.py --reps 64`, three runs (the run
itself is in the workspace memo). 544.2 ticks a sample is one core at 44.1 kHz. **Kernel only**: the voice path is extra,
and whole-system load is §9's promotion gate. Host instructions are this Mac's, not device cycles.

| kernel | ticks/sample | % of a core | 16 voices | host instr | run code B |
|---|---:|---:|---:|---:|---:|
| `pm ref` | 13.62 | 2.50 % | 40.0 % | 86.1 | 436 |
| `pm int` | 7.52 | 1.38 % | 22.1 % | 52.8 | 250 |
| `pm int-q` | 7.52 | 1.38 % | 22.1 % | 52.8 | 250 |
| `pm int-nofb` | 6.62 | 1.22 % | 19.5 % | 47.8 | 224 |
| `pm int-ramp` | 9.79 | 1.80 % | 28.8 % | 60.9 | 298 |
| `pm/int` from RAM | 9.41 | 1.73 % | 27.7 % | 51.8 | 368 (RAM) |
| `pulse ref` | 4.63 | 0.85 % | 13.6 % | 33.3 | 220 |
| `pulse int` | 3.07 | 0.56 % | 9.0 % | 13.4 | 214 |
| `pulse naive` | 1.23 | 0.23 % | 3.6 % | 2.6 | 50 |

Shared: PM's control `pm_chunk_ctl` 1,172 B (every exp and log; none in a run loop). For scale, the same runs: `svf24`
4.55 ticks, `hyb 24` (a hybrid voice's 24-partial tail) 47.30.

What the ladder's costs say:
- **Integer phase is PM's whole gain** (13.62 → 7.52, 45 %). Which cheap sine moves nothing (7.52 both ways).
- **Feedback is 12 %** on this core (0.90 ticks); the host's wall-clock had said 4x, which was the host's core.
- **RAM placement is worse** for a kernel this small: `pm/int`'s loop is 9.41 ticks from RAM against 7.52 from flash, and
  costs scarce RAM code. Leave such kernels in flash.
- **Host counts can mislead**: `pulse/int`'s fell from 18.5 to 13.4 instructions in review and its ticks did not move
  (3.03 → 3.07) — the steady loop is the cost, not the edge samples.
- **The oscillator is not the voice's cost.** A PM voice's kernel is under two of the voice path's own `svf24`, and a
  pulse's is a quarter of one. Whole-system load will be mostly the shared voice path; that is the lever for the next
  optimisation work, not the oscillators.

## 4. The owner's marks

Twenty patches were frozen first, by ear, over two preview rounds (`pm`: epiano, pluck, ebass, bell, pad, lead, brass,
flute, mallet, clav, organ, digital, dusty; `pulse`: bass, lead, pad, chip, brass, pluck, reed). Then a blind page of 48
rows (pairs in a random order at matched loudness: a difference, which is artificial, which to play; single rows: ship
it?), and a second, 7-pair ladder round for the pulse's floor. The owner's note on round 1: *"many of the tests, whether
it's artificial just doesn't matter"* — so the artificial axis is set aside below.

**Against the hybrid's sets** (same events, both sides):

| row | difference | rather play |
|---|---|---|
| PM e-piano vs the grand, C4 / the phrase | yes / yes | the grand / the grand |
| PM pluck vs the nylon, E4 / the phrase | yes / yes | the nylon / the nylon |
| PM bass vs the upright, the phrase | yes | **PM bass** |
| pulse bass vs the upright, the phrase | yes | either |

**Nothing to beat — ship it?** Yes: PM pad, bell, mallet, clav, organ, digital, dusty; pulse pad, chip, reed; the
narrowest pulse (width 0.05, C7); both glides (C2 to C7). **Close**: PM at its hottest (bright, edge, ratio 7 at C8 —
the caps leave a carrier sine), pulse pluck, PM flute (against LOOM's sampled flute, labelled).

**Candidate against candidate** (PM vs pulse): brass, bass, lead, pad — a difference heard on each, **either** on each.

**Against LOOM** (LOOM's phrase): PM e-piano vs rayon's mellow ep, either; **PM bass preferred** over rayon's dx bass;
**knit's finger bass preferred** over the pulse bass; pulse lead vs knit's soft lead, either.

**The ladder** (§9's floor), three registers a pair, the family's own patch:

| pair | heard? | |
|---|---|---|
| `pm/ref` → `pm/int` (e-piano, C2 C4 C6) | no, no, no | `pm/int` passes |
| `pm/int` ↔ `pm/int-q` (bell) | no, no, no | the same curve, the same cost |
| `pm/int` → `pm/int-nofb` (brass) | **yes, yes, yes**; either | refused by the owner (§5) |
| `pm/int` ↔ `pm/int-ramp` (pluck) | no, no, no | the ramp costs more: stepped |
| `pulse/ref` → `pulse/int` (lead, C3 C5 C7) | no, no, no | `pulse/int` passes |
| `pulse/int` → `pulse/naive` (chip, C3 C5 C7) | no, no, no | |
| the same, moving: chip gliding up and down C5–C7, vibrato at C6 and C7, a fast arp at the top; the PWM pad at C6; the reed with vibrato | **no, on all seven** | `pulse/naive` passes |

## 5. The decisions

| spike | verdict | the rung that would ship | the next-cheaper rung |
|---|---|---|---|
| **PM** | **advance** to the second design | `pm/int`: integer phase, `sin_t`, feedback, the index stepped a chunk, in flash — 7.52 ticks | `pm/int-nofb` (6.62): heard on every row, not disliked, and **refused**: it removes E3, which four frozen patches (brass, lead, clav, digital) are made of, for 0.90 ticks a voice |
| **the pulse** | **advance** to the second design | `pulse/naive` — 1.23 ticks | none cheaper: naive is the floor. `pulse/int` (3.07) was not told from it in ten blind pairs, steady and moving, though it measures 13–17 dB less aliasing; the ear, not the analyser, is §9's judge |

Both advance because each owns families the other does not show — PM the bell, mallet, clav, organ and the electric
bass the owner preferred to both the upright and rayon's; the pulse the chip, the reed (the owner's favourite new
sound) and the PWM pad — while they tie on pad, lead, brass and bass. **Whether the pulse is an engine number of its own
or a mode of PM's engine is the second design's question.**

**By family** (the design's §2a):
- **Hybrid acoustic**: the hybrid keeps it. PM's e-piano and pluck lost to the grand and the nylon on all four rows.
  The PM bass beat the upright, but it is an electric bass beside an upright, not a replacement for it.
- **Exciter–resonator**: PM's bell and mallet ship. The modal bank, round 2, is still the candidate for the family
  hybrid's harmonic law cannot fit.
- **Chip / digital**: the pulse (chip, narrow, pluck at "close") and PM's digital both ship.
- **Lo-fi / character**: PM's e-piano through the tape stage ("dusty") ships and was the one single row not marked artificial —
  the design's expectation holds: presets plus the shared character stage, not an engine.
- **Families no spike won**: **vocal / formant** and **drum synth** were not attempted (neither spike can make a vowel;
  the kit stays sampled). Flute and the hottest PM corner are "close", not won.

## 6. What the second design still needs before anything lands

- **§7's landing**: engine numbers (holes are never reused), dispatch, `synth_voice_cost`, the state in `VOICE_EXTRA`,
  the knobs' pages, presets from the frozen patches, `dsp_hash` cases and the partner move — and the pulse-as-mode
  question above.
- **§9's whole-system device load**: a song's load on the unit with these engines in it; a kernel's ticks cannot show it.
- From this round: the caps' collapse at the top of the range (an index of 0 at C7–C8 with the hottest knobs, marked
  "close"); the DC blocker's cost on every PM rung; and the shared voice path as the next optimisation lever, since it
  outweighs either oscillator.

Working files (git-ignored): `build/spike-listen/` (the patches, the pages, their keys and the owner's answers),
`build/spike-cost/table.md`, `build/loom-ref/rayon/`, `build/loom-ref/knit/`.
