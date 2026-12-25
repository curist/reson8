<!-- SPDX-License-Identifier: MPL-2.0 -->
# 36 — The pulse grown into the pad engine

**Status:** record, 2026-11-18. Design: `docs/superpowers/specs/2026-11-18-pulse-pad-design.md` (and its §11
amendment); plan: `docs/superpowers/plans/2026-11-18-pulse-pad.md`. Branch `pulse-pad`, merged into `main` (`6443af0`). Device figures are
unit 2's (0FD2); from §3's second table on, **BT audio (A2DP) connected** (owner), so they compare with each other and
not with [35](35-shared-voice-path.md) or earlier records. The runs themselves are in the workspace memo.

## 1. What the engine is now

Engine 4 keeps its number, its six presets (bit-identical to round 1's frozen patches, `engines_match`) and its sound
with every new knob at 0 (`dsp_hash` 0 differ at each step). Eight knobs:

| knob | name | what it does |
|---|---|---|
| E1 | width | unchanged: a square at 0, 0.05 at 127 |
| E2 | detune | the stack's spread of pitches, ±50 cents at 127, quadratic in the knob |
| E3 | voices | 1..7 oscillators in the stack, scaled by 1/√n |
| E4 | spread | each voice's place in the stereo image by its slot (left, right, half left, half right × E4) — a pan, the voice stays mono (§11: the owner heard no difference from a stereo voice) |
| X1 | osc 2 | off, −24..+24 semitones |
| X2 | osc 3 | the same, then noise |
| X3 | ring | osc 2 times osc 1, crossfaded in |
| X4 | saw | every oscillator from the pulse to a naive rising saw |

**Memory, against `main`** (`7EB27E73`, the same toolchain): image 456,032 → 458,944 B (+2,912), RAM code 32,180 →
27,820 B (−4,360: the stereo voice path, built for E4 and then removed, `4d6f92c`), `.data+.bss` +8 B, free SRAM
18,392 → 22,744 B.

## 2. The steps, in order

Tasks 1–5 built the knobs (`209dd0a` unison, `c931d20` the stereo spread, `f3bbf51` the X page, `caf1c96` the saw and
noise), each with its host tests and `dsp_hash` identity. Task 4's device verdict failed the fullest pad (§3), and the
owner's remedies came in this order: the oscillators two to a pass (`475deba`, bit-identical), a blind round on width
that turned E4 into a pan and removed the stereo voice (`09d1656`, `4d6f92c`), the saw and the ring cheaper (`936757c`;
the saw's rounding moved by −135 dB, heard as identical in a null-test round, the ring bit-identical), then a voice cap
(`cd95991`, `7531d3a`).

**The cap.** Each pulse voice carries a cost estimated from its knobs (`pulse_voice_cost`: 150 for one oscillator, +11
an added oscillator, the saw 0.65 an oscillator, the ring 2.8, noise 1.3, in tenths of a device tick a sample), and a
pulse note that would take the sounding pulse voices past `PULSE_BUDGET` (4910) takes a pulse voice instead of a free
one: the quietest in release, else the track's oldest, else the oldest; a voice fading for a pending note counts as
that note, and when every one is fading for one, the oldest pending note gives way. The fullest pad plays fifteen,
everything lighter (unison 7, a supersaw, all four presets below) sixteen. The re-strike case was found on the unit, not
by the first host test (§3).

## 3. Measured

**Bench and sixteen, A2DP off** (Tasks 1–5; one run each): a pulse voice at unison 7 ~26.6 ticks a voice-sample in
`sixteen` (reed's ~12); the fullest pad (unison 7, spread, osc 2 +7, osc 3 +12, ring, saw 64, lp24 moving, a send) as
a stereo voice failed `sixteen` — slowest block 107–115 %, three guard trips, sixteen not held, ~57 ticks a voice.

**The fullest pad, A2DP on, `sixteen` at 120 BPM, 30 s** (one run each; reed is each build's baseline):

| build | voices | load | slowest block | trips / drops | ticks a voice |
|---|---:|---:|---:|---|---:|
| mono, before the cheaper saw (`09d1656`) | 16 | 81 % | 89.7 % | 0 / 0 | ~45 |
| the cheaper saw (`936757c`) | 16 | 72 % | 80.7 % | 0 / 0 | ~39 |
| the cap, first (`cd95991`) | 16 (15 on the first strike) | 72 % | 82.8 % | 0 / 0 | — |
| the cap (`7531d3a`) | **15** | 72 % | **80.6 %** | 0 / 0 | — |

`reed`'s sixteen on the same builds: load 35–36 %, slowest block 44.3–46.0 %. The cap's fit predicted ~77 %; one voice
fewer moved the slowest block ~2 points, within what layout alone moves. **The owner accepted 80.6 % at fifteen
voices, budget 4910** (spec, `748c1ee`); a budget of 4550 (fourteen) was offered and declined.

**The songs, `aud all` mean over 60 s** (`load_probe.py`; this branch with its presets against `main`, the same unit,
one run each; guard trips 0 and dropouts 0 in every run):

| song | `main` | `pulse-pad` | |
|---|---:|---:|---:|
| engines (slot 2) | 43.52 % (slowest 73.8) | 43.99 % (74.6) | +0.5 |
| session (slot 8) | 54.52 % (90.0) | 54.42 % (88.5) | −0.1 |

Within the ~2 points layout moves: the plan's pass line held. No song uses the new presets; they measure that the
engine's growth costs the existing sounds nothing.

## 4. The owner's rounds

**The ladder** (Task 6, `tools/pad_ladder.sh`, 19 rows; both A = B controls marked "no difference"):

- **The saw:** naive against band-limited at C2, C4 and C6, one voice and seven — **no difference in all six**, so the
  naive saw ships and the band-limited rung stays a host switch (`render_par --saw-blep`).
- **Unison:** 1 against 3, 3 against 5, 5 against 7 (detune 20, and 5 against 7 at 80) — **no difference heard**;
  detune 20 against 80 heard, **80 preferred**; spread 0 against 100 on a held chord, no FX — no difference.
- **The pad** (5 voices, detune 40, spread 100, saw 64, on each reference's script): against our LOOM fork's knit
  `dusty pad` heard, either; against knit `ensemble` heard, **ensemble preferred**; against PM's `pm pad` heard, **the
  pulse preferred**.
- **Chords and ring:** a stab (osc 2 +3, osc 3 +7) against trio's `min stab` heard, either; a ring (osc 2 +7, ring
  127) against trio's `ring bell` heard, either — trio's two residuals the engine assessment's owner preferred are
  reached.

**The presets' round** (seven rows, one control, clean): `wide pad` against `pwm pad` (the same pad, width swept by
the LFO, no saw) — no difference, so `pwm pad` was cut; `wide pad` against knit `ensemble` — either; `pwm pad` against
`ensemble` — ensemble; `pulse stab` preferred to trio's `min stab`; `metal ring` against trio's `ring bell` — either;
`supersaw` preferred to `reed`.

## 5. The presets

Four, appended after the pulse's six (`405be06`), `reed` still first; they join RANDOMIZE PRESETS by role, and
`tools/bands.py` is unchanged. Few voices, wide detune — the voice count was not heard, and it is the cost — so none of
them meets the cap:

| preset | role | the engine's knobs | the rest |
|---|---|---|---|
| `wide pad` | pad | width 20, detune 80, 3 voices, saw 64 | slow attack, lp24 85, reverb send 40, volume 127 |
| `supersaw` | lead | detune 80, 3 voices, saw 127 | lp24 100, sends 20 / 20 |
| `pulse stab` | stab | width 20, detune 30, 2 voices, osc 2 +3, osc 3 +7 | short, lp24 75 with its envelope, volume 90 |
| `metal ring` | bell | osc 2 +7, ring 127 | a long decay, lp12 110, reverb send 40, volume 90 |

Volumes were set after the rounds (their pairs are level-matched); the four sit inside the pulse's level spread (dry
RMS −2.9 to −0.4 dB against the engine's mean). `dsp_hash`: 333 cases, 0 differ, 4 new. `engines_match` names them as
the pad engine's own (no round-1 frozen patch can render the X page) and still requires them present.

## 6. Open

- **The merge into `main`**: the owner's word.
- **Spread** was not heard on a held chord without FX; whether it earns its knob in a mix (with the chorus send, which
  is a project's FX choice, not a preset's) is untested. The presets leave it at 0.
- **The cap's budget** is fitted on two runs; the fullest pad sits 1.6 points over the 79 % line, accepted. Other
  heavy patches (unison 7 with osc 2 and saw, cost 297) keep sixteen under 4910 and were not measured at sixteen.
- **Width 5–10 %** against knit (34's one pulse residual) was not asked.
- Not soaked; the presets were heard on the host's renders, not on the unit.
