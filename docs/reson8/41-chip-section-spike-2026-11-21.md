<!-- SPDX-License-Identifier: MPL-2.0 -->
# A chip section on the pulse — the spike, its numbers, and what the ear said

Record, 2026-11-21. Spike closed. Design: the chip section's design;
plan: its plan. Branch `chip-section`; nothing is installed on a
unit by this record beyond the bench image it describes, which was restored.

## 1. What was asked

After [34](34-engine-port-assessment.md) §6b decided LOFI stays and WHEEL is dropped, the question was **form**: LOFI's
chip family as a mode on the pulse (its quantiser, sample-and-hold decimator, crush and wave sources, without its
envelope contract, arpeggio, sweep, vibrato or one-pole), or as something of its own. The spike measured three
candidates and put them in front of the owner's ear.

## 2. What was built

| piece | what it is |
|---|---|
| `app/dsp/spike/chip.h` | the section as a kernel (`chip_step`, `chip_wave`, `chip_hold`/`chip_period`, `chip_mean`, the 16x16 nibble wave RAM) and the rungs `chip/lofi`, `chip/pad-4`, `chip/pad-1` |
| `app/dsp/spike/lofi_float.h` | `lofi/float`: their whole signal path — wave, quantise, hold, crush **and their one-pole TONE** — written in float on the same kernel |
| `app/dsp/spike/lofi_as_is.h` | `lofi/as-is`: their `eng_lofi.c` included by path, int32, unmodified — **a yardstick, never a candidate** (it cannot reach a firmware image anyway) |
| `tests/host/chip_test.sh` | the kernel's checks, each quirk of the reference pinned (the half-rate mode's own +1, 1-bit's mid-tread DC, the crush's floor, the noise's wrap rule) — 41 at the spike; the landing promoted it into `app/dsp/lofi.h` and, on 2026-11-21, dropped the `1bit` depth, so its 1-bit checks went with it (record 42's addendum) |
| `tests/host/eng_bench.c` | `--spike NAME`: a rung benched alone in the harness's engine-alone columns |
| `app/dsp/bench.c` | the same five kernel rows for the device (`XY_BENCH`) |
| `tools/chip_ladder.py` | two pages, five patches each, one A = B control each: **`faithful`** (their engine vs `lofi/float`) and **`section`** (their engine vs `chip/lofi`) |

## 3. The numbers

**Host, instructions a voice-sample** (`eng_bench`, one command, stable to ±0.2; the naive pulse *as a rung* is 4.2 —
the engine column's 6.6 is a different code shape and is not read against it):

| rung | period 1 (the pages' setting) | coarse hold (period 8) |
|---|---:|---:|
| `chip/lofi` | 41.6 | 15.4 |
| `lofi/float` | **35.4** | **15.3** |
| `lofi/as-is` | 46.9 | 32.9 |

**Unit 1** (`FM-1_1000`, `XY_BENCH` image `D713A9BD`, `hw_bench.py --reps 64`, three runs agreeing to 0.07; one core is
544 ticks a sample):

| kernel | ticks a sample | % of one core |
|---|---:|---:|
| `chip/lofi` period 1 | 7.17–7.24 | 1.32 |
| `chip/lofi` period 8 | 2.27–2.29 | 0.42 |
| `lofi/float` period 1 | **5.03** | 0.92 |
| `lofi/float` period 8 | 2.07 | 0.38 |
| `chip/pad-4` (shipped pad + quantiser) | 9.83–9.84 | 1.81 |

Read: **the float transcription of their path is 30 % cheaper on our CPU than their int32 code would be** (5.03 vs the
section's 7.24 at period 1; and 46.9 host instructions for as-is). The owner's hypothesis was right, and the margin is
smaller on the unit than on x86. A whole pulse voice is 12.1 ticks, so **a chip voice lands near 16–18 ticks, about 3 %
of a core** — an extrapolation from kernel to voice, not a 16-voice measurement.

Caveats: these are kernel ticks, not whole voices; `lofi/as-is` has no device row (their source cannot reach a firmware
build) so 46.9 / 32.9 are host numbers only; as-is also carries their `VOICE_FS` (0.7324) in its output, so it is
compared for cost, not for level.

## 4. What the ear said

Two pages, five patches each, their engine against each candidate, one A = B control a page
(`build/chip/{faithful,section}`; marks at `build/chip/marks.txt`). Marks are **Different?** then **Keep**:

- **`faithful`** — `00 no -, 01 no -, 02 no -, 03 no -, 04 yes A, 05 no -`
- **`section`** — `00 no -, 01 yes A, 02 no -, 03 no -, 04 no -, 05 no -`

Both controls clean. **Four of five patches were not told apart on either page**, and the fifth is the same one on both:
`STEP LEAD` (row `yes A`, keep theirs) — the stepped envelope that neither candidate takes, which is why the row is
labelled "their CHIP 4 is not in ours, so 4 bits stands in". Their one-pole was carried on the `faithful` page and
neutralised (TONE 127) on the `section` page, and it changed nothing: the quantiser, the decimator and the wave
sources are the identity, exactly as the `chip-quick` marks had said.

**So the ear does not choose between the two forms** — both reproduce the reference on the patches that are not a
deliberate omission. What separates them is features and shape, not fidelity.

## 5. Recommendation

**`lofi` as engine 5**, on the shared `chip.h` kernel — the owner's preference, and the numbers agree: it is the
cheapest of the two (5.03 vs 7.24 ticks) and it carries their tone.

- **`pulse · chip` retires** and its five sounds become `lofi` presets: a second chip-family voice is the defect knit and
  rayon were removed for. The pulse keeps its E page, its pad and its unison.
- The shared kernel is the reuse: **one kernel, two front panels.** `chip.h`'s kernel becomes `lofi`'s quantiser,
  decimator and wave RAM; the spike's rungs (`chip/lofi`, `chip/pad-*`, `lofi/float`, `lofi/as-is`) stay on `main` as
  host/`XY_BENCH`-only scaffolding until the landing reuses the kernel, and are deleted then — they are the reference
  the landing is written against, and `tests/host/chip_test.sh` guards the maths they share.
- **The section as a pulse mode is not taken.** As a mode it left three of eight knobs dead (no unison/detune/spread),
  and its fidelity advantage over the float path was nil.
- **`STEP` is in the landing**: it is the single row where their engine was preferred, and
  landing `lofi` without it would knowingly drop the one sound the ear chose. The interplay with our amp envelope is
  the landing's first design question, and it has two candidate mappings:
  1. **the engine owns the amplitude in STEP mode** — its staircase multiplies the wave, and the voice's ADSR is held at
     full while the key is down and used only as the gate (which is what theirs does: their ADSR is kept at 1.0 and the
     voice is cut when the release has fallen to 1 %). Needs the engine to see `gate`/`stage`;
  2. **the staircase rides on top of our ADSR** — simpler, no new information for the engine, but then a preset's
     release shapes the staircase, which is not their sound.
  The spike did not test either; the landing must hear 1 against their engine (`fe_render`) on `STEP LEAD` before it
  ships, since that row is the whole reason STEP is in.

## 6. What is not settled here

- The sixteen-voice case and the session song's `aud all` mean — the spike measured kernels, and the voice-level figure
  in §3 is an extrapolation.
- Their FX sends (chorus, delay, reverb) are not rendered by any page, as in the LOFI/WHEEL round.
- The landing's knob page: eight knobs of their own (width/duty, chip, wave/table, crush, tone, and STEP's own decay
  once §5's mapping is chosen) — no store-format change needed, since a new engine number brings its own page.
- §5's STEP mapping (1 vs 2), which needs a round of its own against their engine.
- Two known smalls left in the code, both recorded in the plan's ledger: the pad rungs derived E3 through a knob float
  (exact for a byte, but a smell the landing must not copy), and the device bench zeroes the pad rung's block by BSS
  only (a second run in one boot starts from the previous run's phases; the three runs agreed anyway).
