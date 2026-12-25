<!-- SPDX-License-Identifier: MPL-2.0 -->
# 77 · h1's KOI

2026-12-09 · branch `h1-koi` at `eacff880` (build `AAB0FCD2`), merged into `main` 2026-12-09 · implementation
plan

## What shipped

KOI is X1 position 5 of the h1 engine: struck and plucked bodies of four partials each, PAN, TONGUE, KALIMBA, MARIMBA,
DROPS, GAMELAN, BOWL and RAIN, with knobs MALLET, RIPPLE, LINGER and SINK (defaults 64 38 64 10). The kernel is
`app/dsp/h1/koi.c`, the sound half of h1 `c7734d9` `core/inst_koi.c` (MIT, Jake Handy, `app/dsp/h1/LICENSE`). The
picture is not ported.

**SINK's water runs inside each voice.** In h1, SINK is `koi_post`: two one-pole low-passes in series on the
instrument's summed output, with the cutoff set by SINK. Here the same cascade runs per voice, on that voice's own SINK,
with its state in the voice (`s[11]`, `s[12]`). The filter is linear, so voices filtered apart and then summed equal h1's
filtered sum, as long as each voice's state starts from zero when its note starts cold. Its share of the sum was zero
before the note. `koi_note` zeroes the state on a cold note, and a warm retrigger keeps it. The water sits before our
amp envelope, where h1's sits after its own. At SINK's cutoffs (660 Hz and up), that difference touches only the
first millisecond of an attack.

The owner chose per voice over a hook on the track's bus (2026-12-09), for these reasons:
- Each voice's water follows its own SINK, the value its bend reads (locks, LFO, glide).
- A KOI note still ringing after X1 moves keeps its water, and other instruments' notes get none.
- It keeps h1's 32-frame cadence; the bus runs 256 frames.
- It needs no new hook in `h1_inst_t`, no track state, no reset rules and no two-core questions.
- The kernel gate covers SINK on every KOI row.

The cost is one cascade per voice instead of one per track (measured below). The design's §4 and §5 now say that a
linear post runs inside the voice (`docs/superpowers/specs/2026-11-25-h1-engine-design.md`).

**The recipe.** `koi_render` does h1's set-up, then runs h1's loop with its state in locals (the design's §7.4). The
optimization round below reshaped it into one pass per partial over the block, which adds into `out[]` in h1's order.
DROPS leaves out the fourth partial's term: its level is 0 on every DROPS note, and its phase still moves on. The gate
showed no signed-zero difference, so the term stays out.

**The gate fix: a voice's gate is its key** (`5747a081`). h1 voices hold `gate` at 1 and clear it at `voice_off`. Ours
set it at the note's block and never cleared it, so RAIN, the one kernel that reads it, went on striking after the
release. `h1_run` now sets `gate = v->held` before each later block, and RAIN stops at the release. No other ported
kernel reads `gate`, and the 297 cases from before and every DSP hash stayed the same.

**The gate learned `off@`.** `cases.h` parses `off@F` (`H1C_OFF`), and both drivers clear the gate at frame F. The
voice-path test plays a note-off there. `koi_a7_off` (RAIN, 16,384 frames, the off at 4,096) is one of the seven FULL
cases.

## The gates

- `tests/host/h1_match.sh`: **349 cases byte for byte** against h1's own code. KOI adds 52 cases to the 297 from
  before, 7 of them FULL. Three long cases run 16,384 frames each: RAIN twice, BOWL once.
- `tests/host/dsp_hash.sh`: **729 cases, 0 differ or are gone**. The eight presets added eight cases, and every
  optimization step since has kept all 729 the same.
- `synth_test` passes all its tests. The new ones are:
  - `h1_koi_rain_gate`: two drops while the note is held, the first at 0.239 s; after the release the gate is 0 and
    no drop falls for 2 s.
  - `h1_koi_voicepath`: the seven FULL cases byte for byte through the voice path.
  - `h1_koi_cold_water`: a cold note after SINK 0 and after SINK 127 renders the same.
  - `h1_koi_fresh`: a voice taken from TURBO renders as a fresh one.
  - `h1_two_cores`: sixteen voices with KOI's PAN and RAIN among them.

  Mutation checks: with the gate line removed, or the cold zeroing removed, the tests fail.
- `make test`: 299 tests, all passed. `make check` is green.

## Presets

There are eight presets, one per algorithm, all at h1's defaults (octave 0, volume 100). None is X2-only. The factory
count goes from 108 to 116. The envelope is KNOT's, and the sends are echo 28 and space
58. The filter is OPEN, because SINK is the instrument's own darkening. The nearest preset in the preset gate
(TWIN wants 3.0 dB):

| preset | X2 | role | nearest | dB |
|---|---|---|---|---:|
| `handpan` | PAN | bell | `pure` (KNOT) | 5.17 |
| `tongue drum` | TONGUE | bell | `pure` (KNOT) | 5.04 |
| `kalimba` | KALIMBA | pluck | `octave keys` (frames) | 5.65 |
| `marimba` | MARIMBA | pluck | `kalimba` | 7.08 |
| `koi drops` | DROPS | fx | `bass` (hybrid) | 12.28 |
| `gamelan` | GAMELAN | bell | `glass` (h1) | 5.59 |
| `koi bowl` | BOWL | pad | `aurora` (TIDE) | 7.00 |
| `koi rain` | RAIN | fx | `pulse stab` (pulse) | 5.80 |

`preset_gate`: 0 new failures. The bench gained `h1 koi pan` and `h1 koi bowl` (`22b110d9`), alongside TURBO's two.

## Listening

The fit round (`koi-fit`) set h1's KOI as h1 plays it, with its post on the mix after its envelope, against each of
ours: eight rows and one A = B control. Both sides played at the same pitch and were level-matched. **The owner
marked all nine rows "no difference"** (2026-12-09), the control included. All eight presets are kept as they are.

Two faults in the phrase tool were fixed before the round (`b5876887`):
- **A note-off now closes the gate.** Before the fix, h1's RAIN through `h1_phrase` kept striking after the phrase's
  last note-off: six strikes after it in the round's phrase, none after the fix.
- **`post` now gets its own right channel**, a copy of the mono sum. The plan expected this fault to have made SINK
  darker, a four-pole instead of a two-pole. It never bit: `koi_post`, like PIP's CRUNCH, reads `l[i]` and `r[i]`
  before writing either, so one buffer serving as both channels still gave exactly one cascade. PAN at SINK 127, and
  PIP's `noise`, rendered byte for byte the same before and after. The fix stays because it is the correct way to call
  a post, whatever order a kernel reads and writes in.

## Unit 1

Sixteen voices at 120 bpm through `tools/measure_load.sh --only sixteen --engine16 h1`, with Bluetooth audio off.
Setup's AUDIO TO was set to the FM-1, since `--bt-audio` is now that setting. Figures are the log's `aud all` mean in
us of a 5,805 us block (256 frames), with the share in percent. All runs had 16 voices, 0 guard trips and 0 dropouts.

**The baseline**, build `7F9AACF9` (`22b110d9`, the render in the flash), 60 s windows:

| preset | load (Debug page) | peak | `aud all` mean / max | % |
|---|---:|---:|---|---:|
| `handpan` | 93 % | 106 % | 5385 / 6279 | 92.8 |
| `tongue drum` | 93 % | 106 % | 5385 / 6296 | 92.8 |
| `kalimba` | 93 % | 107 % | 5386 / 6321 | 92.8 |
| `marimba` | 93 % | 107 % | 5386 / 6298 | 92.8 |
| `koi drops` | 89 % | 101 % | 5155 / 6028 | 88.8 |
| `gamelan` | 93 % | 107 % | 5385 / 6311 | 92.8 |
| `koi bowl` | 93 % | 107 % | 5385 / 6318 | 92.8 |
| `koi rain` | 93 % | 107 % | 5391 / 6304 | 92.9 |

Seven algorithms share the same loop and cost the same. DROPS's dropped term is worth 4 points. `koi drops`' first
60 s window gave no Debug-page reading; its one retry read 89 %, with `aud all` 5156.

**The water's share.** `koi rain` (the heaviest) was measured again on a scratch build with the cascade cut (`D8FDFD04`,
never committed), in the same session: 5391 → 5194 us, **3.4 points**, about 0.2 a voice. `handpan` gave the same
(3.3). Per-voice SINK costs that much over a cascade on the bus.

**The render in RAM, by record 70's rule**, A/B/A on `koi rain` in one session: 92.9 → 90.2 → 92.8 % (`7F9AACF9`, then
`koi_render` in `RAM_SETS`, then `7F9AACF9` again). That is +3,916 B of RAM code, with free SRAM 27,224 B, above the 8 KB
spare. At **0.68 points a KB** it clears the rule's 0.5, so it is **kept** under the rule, without a separate owner call
([70](70-ram-for-cpu.md)'s ledger).

**The optimization round** (take every bit-identical win, even under 80 %). Every step passed
h1_match's 349, dsp_hash's 729 with 0 differ, and `synth_test` before it was committed. Each build was measured on all
eight presets, because the algorithms take different paths, with 15 s windows. The steps are cumulative:

- **C0** (`bd788084`): the render in RAM, as above.
- **C1** (`d3d8f21d`): once the attack is done, there is no attack step and the sample is `x * trim`.
- **C4a** (`09a369d0`): one pass per partial, summed in h1's order. Register pressure was the loop's main cost: 29
  live values in 16 registers.
- **C2** (`1c27d0ff`): the water pass without `* amp` outside RAIN.
- **C3** (`3d147ef1`): partials 2 and 3 skip their pass when their level is exactly 0.
- **C4b** (`82745d2d`): the sine folds its phase with one compare. Checked against `tsin` for every float in [0, 1).
- **C4c** (`d48ed357`): the set-up that only the knobs move is worked out when they move, not every block.

| build | `handpan` | `tongue drum` | `kalimba` | `marimba` | `koi drops` | `gamelan` | `koi bowl` | `koi rain` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| base `7F9AACF9` (60 s) | 5385 | 5385 | 5386 | 5386 | 5155 | 5385 | 5385 | 5391 |
| C0 `7B6E7DAC` | 5237 | 5237 | 5238 | 5236 | 5005 | 5237 | 5237 | 5239 |
| C1 `2F79C008` | 5142 | 5143 | 5142 | 5141 | 4926 | 5141 | 5142 | 5144 |
| C4a `C0D9B2E3` | 5057 | 5057 | 5057 | 5058 | 4861 | 5057 | 5058 | 5059 |
| C2 `518B7ADA` | 5011 | 5010 | 5010 | 5010 | 4814 | 5010 | 5013 | 5058 |
| C3 `5A2C9E8C` | 5080 | 5068 | 5068 | 5068 | 4855 | 5067 | 5069 | 5031 |
| C4b `A82B4C6A` | 4888 | 4888 | 4887 | 4892 | 4701 | 4887 | 4888 | 4870 |
| C4c `09B15A81` | 4872 | 4876 | 4874 | 4874 | 4707 | 4874 | 4874 | 4861 |
| **C4c without C3 `AAB0FCD2`** | **4832** | **4832** | **4831** | **4832** | **4668** | **4831** | **4832** | **4858** |

Retried windows agreed with the first to within 5 us.

**C3 was taken back out** (`eacff880`). It measured 56 to 69 us slower than C2 on the six, 41 on DROPS, and 27 us
faster on RAIN. Against C4c, the build without it was faster on every preset: 40 to 44 us on the six, 39 on
DROPS, and 3 on RAIN. The pass it skips is cheap compared with the test and the code it adds.

**Final, `AAB0FCD2`:** 92.8 → **83.2 %** on the six at 4831–4832 us, `koi rain` 83.7 %, `koi drops` 88.8 → **80.4 %**.
Every preset is still over the 80 % line. **The owner accepted that** (2026-12-09). The owner passed on the levers that
change the sound unless a calculation shows them inaudible:
- the water on the bus, which saves at most the 3.4 points above and gives up per-voice SINK;
- KNOT's rotations in place of the sines.

## Size

| build | image | RAM code | SRAM free |
|---|---:|---:|---:|
| `main` at the branch point (`46691e40`, Task 1's Step 0) | 583,872 B | 33,304 B | 31,128 B |
| the presets, the render in flash (`22b110d9`, `7F9AACF9`) | 589,388 B | 33,304 B | 31,128 B |
| final (`eacff880`, `AAB0FCD2`) | 587,712 B | 36,536 B | 27,896 B |
| change, final against the branch point | **+3,840 B** | **+3,232 B** | **−3,232 B** |

The render in RAM shrank through the round: +3,916 B when it was measured for the ledger, +3,232 B at the end. Free
SRAM stays 19.7 KB above the 8 KB spare. The store format did not change.
