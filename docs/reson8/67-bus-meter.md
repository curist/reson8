<!-- SPDX-License-Identifier: MPL-2.0 -->
# 67 — The track meter on the bus, not in every voice's loop

**Status: kept, in `main` (the merge `6e51f29f` of branch `worktree-bus-meter`, from `0fc89335`): `637fff0e` the change,
`38d943df` the measuring tools' GLO pages and their lint.** A follow-up of
[the shared voice path](35-shared-voice-path.md): a per-voice cost in its per-sample loop that the track bus
(`04279c35`, the effects list) made unnecessary. No sound change.

## 1. What moved

Until this change the level meter was kept per voice, per sample: a `fabs` and a compare in every specialisation of
`sample_loop` and in `out_mono`, scaled by the voice's gains at the end of a sub-block, and gathered once a block by
`synth_prepare` as the track's **loudest voice** times the bus level. It feeds the display only
(`synth_peak` → `app/engine.c` `trk_peak`).

Every sounding voice already renders through its track's bus (`synth_render_on`'s groups), so the peak is now taken
once per **track**-sample in `synth_bus_out`'s level loop, which already computes the post-fader pair: `trk_t.bus_pk`
keeps the loudest `|L|` or `|R|` since the last prepare, and `synth_prepare` publishes and clears it. `voice_t.peak`
is gone.

What the meter shows changes on purpose: the track's own output after its inserts and fader (a chord's sum), where it
was the loudest voice before the inserts. The audio does not change.

Reduces **runtime** (the voice loop) and **RAM code**.

## 2. Gates

| what | result |
|---|---|
| `make test` | all pass (the `emu` skip, no `emcc`), `dsp-hash` unchanged |
| `bus_test` | a new check: the meter after a block is exactly the track's summed L/R peak against the fall; **failed before the change**, passes after |
| `make lint` | passes; `lint_glo_pages` now reads GLO's real order (§5) |
| image | 538,200 → **537,688 B** (−512) |
| RAM code | 30,600 → **30,076 B** (−524) |
| free SRAM | 42,400 → **42,912 B** (+512) |
| pi32v2 code | `voice_render` (every `sample_loop` variant inlined) 3,184 → 2,989 instructions; `synth_bus_out` 254 → 267; `synth_prepare` 1,681 → 1,658 |

## 3. The bench: the loop alone, one binary

`app/dsp/bench.c`'s `k_loop` mirrors the new loop; its `+meter` rows keep the old one, so one `XY_BENCH` build
(`851140B3`) measures both on the unit and layout cannot take sides. Unit 1, `tools/hw_bench.py`, ticks a sample,
two passes:

| row | without | +meter | saved, pass 1 / 2 |
|---|---:|---:|---|
| loop24 | 16.42 / 16.34 | 16.80 / 16.73 | 0.38 / 0.39 |
| loop24 settled | 12.05 / 11.98 | 12.37 / 12.43 | 0.32 / 0.45 |
| loop12 | 13.79 / 13.79 | 14.10 / 14.11 | 0.31 / 0.32 |
| loop12 settled | 9.36 / 9.43 | 9.74 / 9.80 | 0.38 / 0.37 |

**0.31–0.45 ticks a voice-sample.** The host's instruction counts (`tests/host/hw_bench.sh`) do not see it: the
arm64 build folds the meter without changing its count, so they are not evidence here either way.

## 4. The device: A/B on unit 1

A = `main`'s `A8E19B15`, B = `68638273` (`38d943df`). `tools/measure_load.sh --only sixteen
--tempos 120`: four tracks of four held voices, sixteen voices, the preset per engine its default (`reed`,
`e-piano`); Bluetooth audio on as the unit was set (AUDIO TO BT), the same for both sides. Three runs a side and
engine; `aud all` is each core's mean over the 60 s window.

| case | A load | B load | `aud all` core 0 / 1, A | B | B − A |
|---|---:|---:|---|---|---|
| pulse ×16 | 46.0 / 46.0 / 46.0 | 45.0 / 45.5 / 45.0 | 2685, 2685, 2682 / 2565, 2564, 2561 | 2636, 2633, 2633 / 2516, 2514, 2514 | **−52 / −50 (−1.9 %)** |
| pm ×16 | 61.0 / 61.0 / 61.0 | 60.5 / 60.0 / 60.0 | 3548, 3549, 3550 / 3428, 3429, 3430 | 3501, 3502, 3504 / 3382, 3382, 3384 | **−47 / −47 (−1.3 %)** |

The runs of a side agree within 4 units; the difference is 47–52, on both cores. The Status load fell a point in
both cases. The slowest blocks moved −1.6 (pulse) and −0.9 (pm), inside what layout alone moves them (~2 points), so
they are not counted. No guard trip, dropout or crash in any run.

The whole-load gain is a little larger than sixteen voices × the bench's ~0.35 ticks (~1 % of one core over the two)
would give; the shipping loop may pay more for the meter than the bench's copy, or part of it is layout — this
binary pair cannot split the two.

## 5. The measuring tools' GLO pages, and the lint that missed them

The first A run stopped with `measure_load: no GLO page Debug` from Setup (page 8 of 9). FX I and FX II joined GLO
with the effects list (2026-11-29) through `app/pages.c`'s `GLP`, so GLO turns Mix, FX I, FX II, Master EQ, Master
color, Master out, LFO, Setup, Debug; `tools/measure_load.sh` and `tools/demos/device_load.py` still listed the old
seven. `tools/lint_glo_pages.py` existed for exactly this (the Tempo page's removal, 2026-11-25) but read the order
from `PAGE_NAME` from "Mix" on — the enum's order, not GLO's — so it passed both stale lists. It now reads `GLP`, its
`P_*` entries named through the page enum, and fails on the old lists (checked against the parent's copies).

## 6. Left as it was

The same look at the voice path found three other candidates, each a sound change: a per-track filter (declined by
the owner, 2026-12-02: the per-note filter envelope is the instrument's), a 32-sample sub-block (declined, the same
day: only this change was taken) and a bypass of a fully open filter (not pursued: it changes `dsp_hash`, and how
many presets sit there was never counted). [35](35-shared-voice-path.md)'s held chunk and sub-block set-up stay the
roadmap's leftover.
