<!-- SPDX-License-Identifier: MPL-2.0 -->
# 48 — the lp+bp filter, h1's eclipse and aurora presets, and the one sine

Record, 2026-11-25. **Built, gated, heard by the owner (§3) and measured on unit 1 (§4); not soaked.** Design
the lp+bp filter and the one sine, plan
its tasks. Part A on branch `one-sine` (merged into
`main` as `0b47e001`), Part B on branch `lpbp-filter` from it, merged as `b4b971e4` (`main`'s build `53671984`: the unit's `E9DB1A42` and
one comment). The install belongs to the workspace memo, not here.

## 1. What changed

| piece | what it is |
|---|---|
| the one sine (`47b0e278`) | `app/dsp/qsin.h`: the quick polynomial in one copy each of its two expressions — `qsin_x`/`qsin` (synth.c's fold, PM's `pm_sin_q`, h1's `tsin`) and `qsin_x4`/`qsin4` (drumline's `sin_t`, PM's `pm_sin_t`). No output change |
| the filter (`ef81222f`) | `FT_LPBP = 6`, appended after `FT_DYNAMIC`, named `lp+bp`: the lp12 stage's low-pass with its band-pass mixed in, `lp + (bp - lp) * 0.6` (h1's ECLIPSE). A type, not a knob (no parameter, no format bump); for every engine with a voice filter; not on the quick path. The Filter page draws it as lp12's curve, its header and label naming it; the screen reader says "low pass plus band pass" |
| the presets (`6952a753`) | two TIDE presets after `void`: `eclipse` (lp+bp) and `aurora` (lp12 and the track's wave LFO, a free-running sine on the cutoff: speed 32 = 0.316 Hz, amount 68 = ±0.55 octave), otherwise moon's `tide()` settings. Eighty-three factory presets, h1's fifteen |
| the round (`283bf0f2`) | `tools/h1_round.py tide-fit --algos NAME,NAME` |

AURORA's wandering cutoff needed nothing new: the wave LFO is it, one phase for the track where h1's is one per voice.
STORM's random walk is not wanted (record 47 §4: heard the same).

## 2. The gates

- Part A: `dsp_hash` 0 differ, 0 new; `tests/host/h1_match.sh` 144 cases byte for byte; `tests/host/h1_ref` untouched.
- Part B: `dsp_hash` **0 differ or are gone**, 48 new (`synth e 6 ct`: the six synth engines × the eight character
  types) and 2 new (the presets), saved. Its filter-pair rule now stops before lp+bp, so the existing `synth e 5 ct`
  cases keep lp24 as their partner. The two presets' partners are knot bell and glass, seven places back.
- `synth_test` `lpbp_is_the_mix`: lp+bp is lp12's and bp12's mix sample for sample (tolerance 1e-5, the amp and pan
  after the filter being linear), and is neither. The filter-type names now list seven; eclipse is on lp+bp, aurora
  carries the LFO.
- `tests/scenarios/filter_lpbp.xy`: PRESET on the Filter page walks to `lp+bp` (said, `par2.ftype 6`) and round to lp24;
  a note sounds; a kit's bus filter still toggles dynamic / lp24 only.
- The preset gate: new 0. Eclipse's nearest is sun at **4.06 dB**, aurora's moon at **3.90 dB** (TWIN 3.0; on moon's
  settings with X2 alone they were 2.5 and 1.9).
- `make test`, `make check` green at every commit.

## 3. The ear

`build/h1-tide-fit-eclipse-aurora/`: h1's TIDE against our preset, Different? then Keep.

| row | mark |
|---|---|
| eclipse | no difference: the lp+bp filter is h1's ECLIPSE to the ear |
| aurora | different, keep both: ours beside h1's (likely the LFO's one phase for the track) |
| the A = B control | no difference (held) |

Both presets stay.

## 4. The unit (unit 1, build `E9DB1A42`)

| | image | RAM code | SRAM free |
|---|---|---|---|
| `8D7B8336` (installed before) | 522,040 B | 36,156 B | 17,424 B |
| `29001A62` (`main`, the one sine) | 521,900 B | 35,992 B | 17,584 B |
| `E9DB1A42` (this branch) | 522,068 B | 36,576 B | 17,008 B |

lp+bp's two `sample_loop` instances are the +584 B of RAM code; the presets +88 B of image.

Sixteen voices at 120 bpm (`tools/measure_load.sh --only sixteen --engine16 h1 --sound16 NAME --tempos 120`), each
sixteen held, guard trips 0, dropouts 0, no crash recorded:

| preset | load | peak | 60 s | before (record 47's run, moon's knobs on X2) |
|---|---|---|---|---|
| eclipse | 74.5 % | 82 | 74 % (peak 80) | 72.5 % |
| aurora | 77.0 % | 85 | 77 % (peak 79) | 75.0 % |
| moon (the comparison) | 71.5 % | 78 | 72 % (peak 74) | 67–71 % |

Both new presets cost about two points over the same algorithm on lp12 held still: eclipse's filter is not on the quick
path (as bp12 is not), and aurora's moving cutoff keeps its voices off the settled path. Both stay under the 80 % line.

## 5. What waits

- A soak (30 min, power cycles), as for every build on the units.
- Not in this design: a mix knob, a per-voice LFO phase, the random walk; h1's X3/X4.
