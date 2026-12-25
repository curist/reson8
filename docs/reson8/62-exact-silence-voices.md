<!-- SPDX-License-Identifier: MPL-2.0 -->
# 62 — Exact-silence voices (LOOM `12f3c78`, the voice part)

**Status: measured, 2026-12-01, on branch `exact-silence` (from `main` at `9d2179b2`).** The host's count for
upstream's quiet path, made over `dsp_hash`, every demo score that runs and the owner's song. It also repairs the
host's check of the settled loop, which had been dead since `04279c35`. Design:
spec; plan:
plan. The programme's row: [53](53-upstream-capability-programme.md)
§"Optimisations from the same range".

## What upstream did

`12f3c78` (`charlesvestal/fm1-loom`, 2026-11-26) adds `v_quiet` to `voice_samples`. Right after the engine's run, a
sub-block whose engine gave `k` exact zeros, into a voice whose filter states (and low-cut states) are all 0, with no
character stage, skips the filter, the outputs, the sends and the meter. It only steps the four ramps (`amp_cur`,
`steal_gain`, `glc`, `grc`), then `continue`s. It is bit-exact: zeros into zero states give ±0, and ±0 added to a bus
summed from +0 leaves it as it was. Upstream's gain came from lace, whose held notes ring out to silence long before
their envelope ends: 40 % of lace's sub-blocks on the user's project were quiet, and its host model fell 64.4 → 62.5 %.
The other half of the commit is lace's own kernel; lace is not an engine here.

## Where our tree differs

- A voice here is mono, with no low cut: the condition is four filter states and one channel (`f[0..3]`, `xl`).
- The character test is `CT_OFF`.
- `continue` would skip our felt voice's end (`end_at`, after `ahead`'s whole-call run). A port here is one more
  branch of `voice_samples`' `if` chain, so the bookkeeping after it still runs.
- A voice that is not sounding is already skipped whole (`v_sounding`). So the quiet path could only catch a
  *sounding* voice whose engine has fallen exactly silent while its filter's states are 0: a note's start (states
  zeroed by `voice_take`), a filter that has rung down to `fm_flush`'s 0, or any voice with the filter "off"
  (`FT_DYNAMIC`, a bypass: its states stay +0 for the whole note).
- Our engines end or sustain. felt ends its own voice under −67 dBFS (`HYB_END`). lofi's one-shot STEP ends its voice
  the same way. pm, pulse, frames and h1 are oscillators held by our ADSR. No engine here keeps a voice alive after
  its sound has died, as lace does.

## The host check, dead since `04279c35` and repaired

`SYNTH_QUICK_CHECK` (record [35](35-shared-voice-path.md)'s method) runs the full loop on copies after every settled
sub-block and aborts on any difference. Since `04279c35` (the track bus), `synth_bus_voice` passes the bus pair as both
the outputs and the sends. `vs_check` gave its full loop separate copies of the sends, so it computed something the real
loop does not. On `main` at `9d2179b2` it aborted in `dsp_hash`'s case after `synth 2 0 7` (`synth 2 1 0`): "voice 3
(engine 2): the settled loop differs from the full one". No run had built it with the define since then, so nothing
noticed.

The fix (`f94ede4f`): when the caller's sends are its outputs, `vs_check`'s full loop gets its own output copies as
its sends too, and compares those. Over `dsp_hash`: **1,779,070 settled sub-blocks, all checked**, 603 cases, 0
differ. It now runs in `make test` as `dsp-quick` (3.4 s on this Mac, under the minute that would have sent it to
`make check`).

## Method

- **The count** (`b202b135`, host-only under `SYNTH_COUNT`, kept): for every sub-block `voice_samples` runs, by
  engine, `sc_sub`. Of those with `ctype == CT_OFF`, `sc_quiet` counts the ones where `f[0..3]` are 0 and the
  engine's `k` samples are exactly 0: upstream's condition in our shape. `synth_count_flush` prints it on the
  engine's existing line (`…; <Q> of <N> sub-blocks quiet`).
- **`dsp_hash`** built with `-DSYNTH_COUNT` (603 cases, 0 differ).
- **The simulator** built with `-DSYNTH_COUNT` through a `CC` wrapper (`build/quiet/`, not committed), with
  `LOOM_LOAD=0`. **Every `tools/demos/*.xy` that runs** (exits 0), except `engines_song`: ten scores ran, the nine
  the design counted plus `ramps` (landing 3's score, newer than the design). Fifteen stop at a line this firmware cannot
  take: ambient, garage, hiphop, house, house_909, house_acid, hyperpop, jungle, pop, rain_window,
  rain_window_restore, stress, stress_acid, weave_demo, weave_live.
- **The owner's song**: slot 3 of the newest unit backup, `build/backups/20261201T124936.021236Z/projects.bin`, written
  as the simulator's store (`loom_dump.store_file`; only read, nothing goes to the unit), then `storeload`,
  `projload 3`, `scene 2`, `tap PLAY`, 60 s.

The counts are exact: the host renders the device's samples (`-ffp-contract=off`).

## The count

Engines: 2 felt, 3 pm, 4 pulse, 5 lofi, 6 frames, 7 h1. "Song" is the whole run's share: quiet sub-blocks over every
voice sub-block of every engine, since every voice sub-block would pay the test.

| run | engine: quiet / sub-blocks (share) | song |
|---|---|---:|
| the owner's song (slot 3, scene 2, 60 s) | felt 294 / 196,965 (0.149 %); pulse 0 / 993,599 | **0.025 %** |
| `rubber_squelch` | felt 294 / 231,262 (0.127 %); pulse 0 / 1,665,741 | 0.015 % |
| `harbor` | pm 13 / 77,973 (0.017 %); pulse 0 / 604,126; h1 0 / 2,106,586 | 0.0005 % |
| `arcade` | h1 7 / 1,640,216 | 0.0004 % |
| `paper_lantern` | felt 0 / 272,310; pm 7 / 1,585,335; pulse 0 / 842,946 | 0.0003 % |
| `mirrorball` | felt 3 / 312,493; pm 0 / 651,741; pulse 0 / 720,680; h1 0 / 31,351 | 0.0002 % |
| `slow_tide` | felt 0 / 49,568; pm 2 / 2,252,300; pulse 0 / 243,543; frames 0 / 247,754 | 0.0001 % |
| `glass_tide`, `dust`, `whale` | h1 0 / 4,038,461, 0 / 2,334,586, 0 / 3,389,809 | 0 |
| `ramps` | every engine 0 (247,183 sub-blocks in all) | 0 |
| `dsp_hash` (603 cases; reported, does not decide) | felt 52 / 114,972; pm 0 / 576,312; pulse 287 / 1,072,900; lofi 12 / 253,920; frames 0 / 331,176; h1 83 / 421,600 | 0.016 % |

The nine scores and `dsp_hash` give the design's numbers exactly: the voice path did not move between `58d6be9c` and
`9d2179b2`. Slot 3 also gives the design's 294 felt sub-blocks, from a newer backup.

## The felt trace, per song

A temporary, uncommitted print of every quiet felt sub-block: the envelope's stage and level, the sub-block's place
`i`, its length `k`, and the sample where the voice ended in that call (`hy_end`, -1 if none).

- **slot 3** (294): **257** have the envelope off (`ENV_OFF`, level 0), each within three sub-blocks (48 samples) after
  `hy_end`: the last sub-blocks of the call in which a felt voice ended. **37** have the envelope in its attack at level
  0, in the call's first sub-block (`i` 0) which is a part sub-block (`k` 1–6), with no ending in the call (`hy_end`
  -1). A second trace showed them all on `ahead`'s whole-call path, with no steal pending. They are a note's first
  samples: the attack has begun from 0, the filter states were zeroed when the voice was taken, and felt's output
  has not yet left exact zero. They are not endings.
- **`rubber_squelch`** (294): **279** off at level 0 within 48 samples after `hy_end`; **15** of the same attack-start
  kind as slot 3's 37.
- **`mirrorball`** (3): all off, after an ending.

This corrects the design's reading on both counts. The design saw slot 3 all off. On this run (a newer backup), 37 are
note starts. It read `rubber_squelch`'s 15 as endings that `ahead`'s restored envelope still showed as on. The trace
shows `hy_end` -1 on every one of them, so they are note starts too. Neither changes the count or the decision.
`dsp_hash`'s small counts were not traced: at these shares they cannot matter.

## The decision: measured, not taken

**The bar (spec §2):** take the port only if quiet sub-blocks are at least 2 % of a song's voice sub-blocks, in some
played score or the owner's song. The divisor is the whole song's voice sub-blocks, because every voice sub-block pays
the test. The highest share is **0.025 %** (slot 3), eighty times under the bar. Per engine, the highest is felt's
0.149 % on slot 3. **Not taken.** Nothing in the device's image changes: the count and the check are host-only.

**Break-even, an estimate, not a measurement.** A quiet sub-block would save the loop: 7.7–13.9 ticks a sample on the
unit (record 35's `XY_BENCH`, `loop12 quiet` to `loop24`), so about 120–220 ticks for 16 samples. Every other
sub-block pays the test. With a filter, `f[0]` is almost always nonzero and the test exits at once: a load, a
compare and a branch, about one tick. With the filter off, the scan of `xl` runs too and usually stops at its first
sample. So break-even is near a 0.5–1 % quiet share, a little higher on songs whose voices run with the filter off.
At 0–0.025 % a port would cost every voice a test with nothing to show for it, and no unit run could resolve the
difference. So no unit run was made, and no hardware claim is made.

**Look again when** an engine arrives whose held notes ring out to exact silence before their envelope ends. That would
be a struck, plucked or modal instrument ported through the h1 route, or a tail pool whose tails run on their own
voices. With the filter off, such an engine qualifies as soon as it is silent. Behind a filter, it qualifies only once
the filter has rung down. That landing runs this count on its own score: build with `-DSYNTH_COUNT` (`dsp_hash`, or
the simulator through a `CC` wrapper) and sum the `sub-blocks quiet` lines. The port itself is specified in the
spec's §4 and the plan's Tasks 4–7: `v_quiet` as the chain's first branch, no `continue`, `vs_check` taught every
filter type, and a planted fault to prove the check.

## What the branch changes

- `app/dsp/synth.c`: `vs_check`'s sends alias its outputs as the bus's do (`SYNTH_QUICK_CHECK` only); the quiet count
  in `SYNTH_COUNT` (host only).
- `tests/run_tests.sh`: `dsp-quick`, `dsp_hash` with `-DSYNTH_QUICK_CHECK`.
- The device's image is unchanged: both changes are compiled only with a host define.
