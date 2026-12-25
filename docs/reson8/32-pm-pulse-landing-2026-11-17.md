<!-- SPDX-License-Identifier: MPL-2.0 -->
# 32 — Landing PM and the pulse

**Status:** record, 2026-11-17 to 2026-11-18. Executes the landing design
by its plan, on branch `pm-pulse`, after
[the engine renumber](31-engine-renumber-2026-11-17.md). Round 1's two advancing spikes
([engine spikes, round 1](30-engine-spikes-round-1.md)) are engines now. **Promoted by the owner on 2026-11-18** and
merged into `main`. Device runs are in the workspace memo (`FM1-HISTORY.md`), not here.

## 1. The landing as built

| | PM | the pulse |
|---|---|---|
| number, name | `EG_PM = 3`, `pm` | `EG_PULSE = 4`, `pulse` |
| roster (`EG_ORDER_EACH`) | hybrid, kit, MIDI, **pm**, **pulse**; `NENGINE` 5 | |
| knobs | E1 `bright`, E2 `ratio` (a list: `0.5 1 2 3 3.5 4 5 7`, the byte its index, clamped to 7), E3 `edge`, E4 `fall`; X1 `floor`, X2 `keyscale`, X3/X4 `-` (0..0) | E1 `width`; E2..E4 `-`, **0..0** (reserved: no knob, lock, CC or scramble stores another value); no X page |
| new-track sound (`EG_DEF`) | `{48, 1, 0, 0}` | `{0, 0, 0, 0}` (a square) |
| glide (`E_GLIDE`) | none | none |
| state | `pm_t`, 60 B, in the voice's `VOICE_EXTRA` block | `pulse_t`, 28 B, the same |
| code | `app/dsp/pm.h` (header-only, in the flash) | `app/dsp/pulse.h` |

**One source for each shipped rung.** The engine's control and run code is in `pm.h` and `pulse.h`; the spike ladders
(`app/dsp/spike/`) build their rungs on the same state, control and loops, so the ladder and the engine cannot drift.
`spike_test` printed the same numbers before and after the move.

**Dispatch.** `eng_chunk` runs the control rate (`pm_ctl` with the ratio from `c->ex[1]`, then `pm_dc_choose`;
`pulse_ctl`), `meng_run` the samples, both through `osc_sync`: when a voice's block becomes the engine's (`meng_was`
differs) its state is zeroed, and a pending note is passed once. The hybrid's own `was != EG_HYBRID` test then restarts
the hybrid cleanly on a block PM or the pulse last wrote. Both new engines are "ahead" engines (one call a chunk).

**RAM code stays 31,072 B** (main: 31,080). On the device `AHEAD_ON(e)` is `eg_meng(e)` and `eng_run` calls
`meng_run` with no test — every voice engine is a new engine (`lineup_test` checks `eg_synth == eg_meng`), and a test
there was paid at both of `eng_run`'s inlined copies in `synth_render_on`. The host keeps the `AHEAD_EG` mask and checks
it equals `eg_meng`'s set.

**A tail keeps its engine's knobs.** A voice ringing in its release while its track changes engine (a preset of another
engine, the engine knob) no longer reads the track's new E and X bytes as its own (`voice_chunk`, `own`): a PM tail
under a turn to the hybrid renders exactly as without it, where it had read the hybrid's tone 64 as ratio 7.

**PM's DC blocker, only where needed** (§4). PM runs the 5 Hz blocker at ratios 0.5 and 1 and not from 2 up
(`pm_dc_choose`, `pm_run`): the rung `pm/int-dcsel`, after the owner's blind pair.

**Free-running oscillators.** Neither engine resets its phase on a note (no key sync): a voice reused for a new note
keeps its phase, its feedback sample and its blocker's state, as the frozen renders did. A mono retrigger passes the
note once and the phase runs on.

## 2. The presets, and the identity test

Twenty-two factory presets: the hybrid's three (`grand`, `nylon`, `bass`, indices 0..2 unchanged), **PM's thirteen**
(`e-piano` first — PM's new-project sound — `e-bass`, `bell`, `mallet`, `clav`, `organ`, `dusty keys`, `digital`,
`pm pluck`, `pm pad`, `pm lead`, `pm brass`, `flute`) and **the pulse's six** (`reed` first, `chip`, `pulse bass`,
`pulse lead`, `pulse brass`, `pulse pluck`), from `tools/presets/pm.py` and `pulse.py`. A preset name may hold an
inner hyphen now (`e-piano`, `e-bass`).

**`tests/host/engines_match.py`** (in `make test`) renders each of the nineteen against the spike hook playing its
frozen bytes (`pm/int-dcsel`, `pulse/naive`) over a fixed phrase — four registers, a chord, a mono overlap — and
requires the float32 outputs **equal bit for bit**: all nineteen are. It also fails a PM or pulse preset with no frozen
patch.

**`pulse pad` was cut**. The bake-off had played it through the spike hook on a hybrid track, and
`synth.c` scales an LFO on an engine knob by that knob's range in the track's engine (`lscale`): the hybrid's E1 is the
set, 0..2, so the PWM marked in round 1 was 2/127 of what its LFO amount 110 names — a width wobble of ±0.005 around
0.40, a steady pulse. No byte reproduces that depth on the pulse; the real PWM at 110 was rendered beside it and was not
a sound the owner would keep. **A proper pad is left to an engine suited to one** (§6).

**A new project's band now draws the new presets** (`project_random_sounds`, by role): the existing design applied to
the longer list. Four scenarios and the dump fixture follow it.

## 3. The gates and the sizes

| | `main` (`00f96ea`, `D66E6E41`) | `pm-pulse` head |
|---|---|---|
| `dsp_hash` | 200 cases | **315**: the 200 unchanged; 48 `synth 3`, 48 `synth 4`, 19 new presets |
| `synth_pcm`, `hybrid_render` | — | bit-identical |
| `make test` | 130 ok + 1 skip | **131 ok** + 1 skip (`emu`) |
| image | 451,176 B | **454,660 B** (+3,484) |
| RAM code | 31,080 B | **31,072 B** |
| `.data+.bss` | 91,780 B | 91,924 B |
| free SRAM | 19,616 B | **19,480 B** (−136: the per-engine RAM tables at five rows) |
| package | 632,084 B | 632,084 B |
| CPU1's deepest stack | 1,244 B | 1,244 B |

`dsp_hash`'s partner table keeps the hybrid's three pairs (the proof the piano is untouched); each new preset takes
`(k − 7) mod 23` by name (the list was twenty-three when the rule was set; pulse pad's line went with it, and no other
pair had it as a partner).

## 4. The DC blocker

Host (`spike_test`'s `pm_dc_table`, `pm/int-nodc`, bright 0.6, the worst over edge 0 / 0.5 / 1 × 55 / 110 / 440 Hz,
the mean in dB re RMS):

| ratio | 0.5 | 1 | 2 | 3 | 3.5 | 4 | 5 | 7 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| without the blocker | −37.1 | −39.6 | −146.1 | −119.5 | −108.0 | −146.6 | −88.1 | −88.0 |

With the blocker `pm/int` is −81.1 dB at worst. Device (`XY_BENCH`, `hw_bench.py --reps 64`, three runs): `pm int`
**7.53** device ticks a sample, `pm int-nodc` **6.54–6.55** — the blocker is **0.98 ticks, 13 %** of the kernel. The
spec's §6 rule fired (a set of ratios at ≤ −40 dB everywhere, and ≥ 0.3 ticks), so `pm/int-dcsel` went to the owner as
a blind pair: `e-piano` (ratio 1: both sides the same loop, a control) and `organ` (ratio 3) at C2, C4 and C6. **No
difference heard on any of the six, "either" on each** (2026-11-18): the engine's run is now the chunk-chosen pair, the
identity test's PM reference became `pm/int-dcsel`, and 58 PM lines of `dsp_hash` were re-saved (none of the hybrid's or
the pulse's).

## 5. The whole-system load (§9), on unit 2

The branch's normal build, every figure device ticks or load % of a block (the run itself: the workspace memo).
**No guard trips and no dropouts anywhere.**

| case | load | peak | voices |
|---|---:|---:|---:|
| idle | 14 % | 17 % | 0 |
| PM held (`e-piano`), 1 / 3 / 6 | 18 / 22 / 27 % | 30 % | 1 / 3 / 6 |
| the pulse held (`reed`), 1 / 3 / 6 | 16 / 18 / 21 % | 25 % | 1 / 3 / 6 |
| 16 PM voices, four whole-bar chords, 120 BPM, 60 s | 48 % | 53 % | 16 |
| 16 pulse voices, the same | 36 % | 42 % | 16 |
| the song (`tools/demos/engines_song.xy`: kit, grand, e-bass, organ, reed, chip), 60 s | `aud all` 42.96 % | slowest 69.8 % | ≤ 16 |
| the session song (slot 8), this branch / `main` | 52.74 / 52.23 % | 82.3 / 82.8 % | — |

**A whole voice, the voice path included** (the profiler's split over 20 s of the 16-voice holds, both cores): PM's
voices 61.5 % of a core, **20.9 device ticks a sample a voice**; the pulse's 35.5 %, **12.1**. For scale, the kernels
alone are 7.53 (6.55 without the blocker) and 1.23: the shared voice path is most of a voice's cost, as round 1 said.
The session song moved +0.5 points, inside the ~2 that code layout alone moves it. The spec's pass lines all held, and
no per-engine voice cap is proposed beyond the pool's 16.

## 6. The spec's calls and the owner's answers

- **Corrections made while building** (in the spec): no glide on either engine (a glide would have smoothed an LFO on
  E1); the baseline build `D66E6E41`, not `83569198`; the song reaches the unit as a restored backup.
- **The pulse its own engine (§5.1), the names `pm` / `pulse` (§5.2), E2 a list of eight (§5.3), the caps left as
  measured (§5.8), the pass lines and no voice cap (§7):** built as proposed; the owner promoted the branch on them.
- **All the frozen patches as presets (§5.7):** all but `pulse pad`, cut (§2).
- **The DC blocker (§6):** only at ratios 0.5 and 1 (§4).
- **Not built here, the owner's next:** a new project's band as a few curated sets (T1 a kit, the rest balanced by ear,
  repeats allowed), and RANDOMIZE PRESETS fully random over every preset with a random kit on T1 — a change of its own
  after this merge. A proper pad, from an engine suited to one (detune/unison or a filter's motion; neither engine has a
  second oscillator), for a later engine round beside the modal bank.

Deferred minors from the whole-branch review: `pm_retrigger` checks only the largest step (the identity test's mono
overlap covers the phase); `demod_hz` could also check the fundamental's strength; the host's `pm_caps` is a
per-file switch; `measure_load.sh` still lists the removed engines' cases; commit `c5efc25` alone fails `factory_test`
(fixed in `e5d9aa0`).
