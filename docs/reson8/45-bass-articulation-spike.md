<!-- SPDX-License-Identifier: MPL-2.0 -->
# 45 — The bass articulation spike: three rounds

**Status:** record, 2026-11-24, the explore phase's three rounds; nothing here touched firmware or a unit. The question
came from outside feedback on expressive bass: four sounds (Velvet, Fretless, Rubber, Squelch) carried by shared
articulation — legato, glide, accent — rather than by new engines. Deep (a sub-bass patch) is out.
The spike's script and pages are git-ignored under `build/bass-spike/` (`make.py`, `round1/` .. `round3/`).

## 1. What already exists

| Articulation | In RESON-8 today |
|---|---|
| Glide | the glide trick on a step (10–80 % of the step) and the sound's glide (`TP_PORTA`) |
| Legato | voice mode legato: a note while one is held moves the pitch without restarting the envelopes |
| Tie / slide | legato + a step long enough to reach the next; the glide trick on the step slid into |
| Slide into a note | the bend trick's shapes (spring-in, bump-up, fade-up …) |
| Delayed vibrato, swell | the wobble LFO's fade; the filter envelope's attack |
| Accent | velocity: the amp (0.25 + 0.75 v²) and the filter envelope's reach (0.5 + 0.5 v, `synth.c` `fenv_oct`) |

No factory bass used any of it: all eight had glide 0, and none was legato.

## 2. The tie, tested

Two host tests, both passing:

- `tests/host/seq_test.c` `t_tie`: a step 1¼ long sends the next step's note-on before its own note-off; at exactly
  one step the note-off goes first (no tie); a repeated pitch ties the same way (each step has its own tag).
- `tests/host/synth_test.c` `pm_tie`: in legato, the tied line reaches the engine's note start once and holds 0.87
  (another pitch) and 0.88 (the same pitch) of its level through the first note's late note-off; the control, a
  note-off with nothing after it, releases to 0.00.

So a 303-style slide is already writable: three settings, no new trick.

## 3. The renderer

`tools/render_seq.c` (`tools/render_seq.sh`) plays a written line — `step:note:vel:len[:glide=N|bend=N]` — through
the real sequencer into the real voice path, so step lengths, tricks and velocities reach the voice as the firmware
computes them. It leaves out the engine's look-ahead queue and applies a bend at once rather than once per audio
slice. A bass preset sounds two octaves below the written note (`TP_OCT` −2 by role), so the lines are written
around C3–C4.

## 4. Round 1: seven rows and a control

Four lines (acid 120 bpm, rubber 100, fingers 85, singing 80), two passes each. The drafts are factory presets with
bytes changed (`make.py` `DRAFT`): Rubber and Squelch on `pulse bass`, Velvet and Fretless on `bass` (the upright
set), and a second Fretless on `e-bass` (PM). The page asked whether A and B differ, then which to keep.

| Row | Heard | Kept |
|---|---|---|
| Control (rubber = rubber) | no difference | — |
| Rubber vs `pulse bass` | different | both |
| Squelch vs `growl` | different | both |
| Velvet vs `bass` | different | `bass` |
| Fretless (upright set) vs `e-bass` | different | `e-bass` |
| Fretless on the upright set vs on PM | different | PM |
| Squelch, accented vs flat | **no difference** | — |
| Fretless, legato vs mono | different | both |

## 5. What it settles

- **Rubber and Squelch earn their place** beside the pulse and frames basses: kept alongside, not instead.
- **Velvet is the factory `bass`**: the draft (darker, longer, mono) lost to it, so no new preset.
- **Fretless belongs on PM, not the upright set**: the upright-set draft lost to both PM sides. Still open: PM's
  fretless against `e-bass` itself (they were not paired).
- **Accent as velocity doesn't bite.** The ear heard no difference. Measured per step on Squelch: accented steps are
  ~30 % louder but only 6–7 % brighter, for the first ~10 ms, and then the same. Level matching removes most of
  what is left. This is the case for a per-engine accent (resonance, drive, envelope decay on the filtered
  engines; excitation on the physical ones).
- **The tie is audible** (legato and mono differ) but neither won: both have a place, so it stays the sound's
  choice, not a rule.

## 6. Round 2: Fretless on PM, and an accent that moves the filter

**The accent rung** (host only: `synth_host_accent` in `synth.c` under `PLAT_HOST`, `render_seq --accent 64`; parked on branch `bass-accent-probe`, never merged).
Velocity is measured against 100, so a line at 100 is today's sound, and the difference also moves the filter
envelope's reach (×(1 + 3a)), the resonance (+0.4a), the filter decay (shorter with an accent, ×(1 − 0.6a)) and
the character stage's amount (+60a), where a = (v − 100/127) at 64. Two faults were fixed before the page was built.
The deeper envelope drove Squelch's ladder to its top and squealed (+30 dB above 12 kHz), so the extra reach is
capped at a ~12 kHz peak. A resonance boost of 0.8 burst where an accented step ties into the next, so it is 0.4.
After both, Squelch's band above 12 kHz is −61 dB against −63 today. At each note's start, accented steps are 5–16 %
brighter than the flat line and soft steps 15–30 % darker (velocity today: ±7 %). On Squelch the cap holds the
accents near today's brightness, so most of the contrast comes from the soft notes getting darker.

| Row | Heard | Kept |
|---|---|---|
| Control (fretless pm = fretless pm) | no difference | — |
| Fretless on PM vs `e-bass` | different | **fretless on PM** |
| Fretless on PM, legato vs mono | different | both |
| Squelch with the rung, accented vs flat | **no difference** | — |
| Rubber with the rung, accented vs flat | **no difference** | — |
| Squelch as written, the rung vs today | **no difference** | — |
| Rubber as written, the rung vs today | **no difference** | — |

## 7. Round 3: Fretless against e-bass again, and a click

The sound gate called `fretless` and `e-bass` twins (distance 2.39, the rule wants 3.0) on its detached notes, where
round 2's ear had kept `fretless`. Round 3 played the pair three ways (`make.py 3`; `fretless` the factory recipe,
bit-identical to the draft):

| Row | Heard | Kept |
|---|---|---|
| Control (fretless = fretless) | no difference | — |
| Detached notes, none reaching the next | no difference | — |
| The fingerstyle line, mostly with gaps | no difference | — |
| The singing line, with ties | different | fretless — `e-bass` "has many blips/clicks" |

So `fretless` is `e-bass` played legato: the same sound wherever no note reaches the next, and what round 2 heard was
`e-bass`'s **clicks** on the ties, not a character of its own. A user gets it by setting `e-bass`'s Play mode to
legato. **Dropped**; the gate was right.

The clicks are the mono retrigger. `e-bass` is mono, so a note arriving while one is held restarts it (`synth.c`
`synth_note_on`, the `VM_MONO` branch): the amp envelope's attack restarts from the level it holds, the filter
envelope's too, and PM's index snaps from where it had fallen back to the knob's (`pm_note`'s `fresh`). Each is a
step; on the singing line they land on every tie (steps 2, 3, 8, 12, 14 of each pass). Neutralise all three (attack
0, decay 0, sustain 127, the filter envelope at 64, fall 0, one velocity) and mono renders **bit-identical** to
legato, with no click; leave any one and they stay. The fix is its own work:
the plan.

**The fix, measured** (branch `mono-retrig`, 2026-11-24): a restart's amp and filter attacks rise no faster than a 4 ms
floor (0.0907 a sub-block; 0.21 and 0.36 before), and PM's index ramps across the chunk instead of snapping. The
survey's score (the second difference's energy in the 6 ms after each tie over the 50 ms before, mono over legato,
`build/retrig/survey.py`) is **not** a click measure: it is not monotonic in the floor (4/20/50 ms: 2.29/4.03/1.54 on
`pulse bass`) and stays above 1 for any re-attack, since a mono re-attack brightens by design. It reads, before and
after: `e-bass` 51.5 → 15.2, `pulse bass` 2.5 → 2.3, `pm lead` 2.5 → 2.1, `fold punch` 7.5 → 7.5 (frames' scan
restart is ramped across one chunk, 1.45 ms, and is left to the ear), `grand` 30.8 (the hybrid's re-strike, its own
attack). Whether the click is gone is the owner's round to say.

**The owner's rounds** (`build/retrig/make.py`, git-ignored). Round 1, before against after: `e-bass`'s clicks were gone,
the floors 2, 4 and 8 ms could not be told apart (4 ms stays), and `fold punch` sounded the same before and after (its
scan restart needs nothing). But `pulse bass` still snapped on its ties, and the snap was not the amp: the **filter
envelope** re-attacked at full depth on every tie, a re-pluck in the middle of a held line. With the filter envelope's
amount at 64 a mono tie rendered as legato does. Round 2 tried four answers on a tie: A, as now; B, the filter carries
on and only the amp re-attacks; C and D, the filter re-opening over 20 and 50 ms:

| Row | Heard | Kept |
|---|---|---|
| Control (A = A) | no difference | — |
| `pulse bass` singing, A vs B | different | **B** |
| `pulse bass` singing, B vs legato | no difference | — |
| `pulse bass` singing, D vs legato | different | legato |
| `pulse bass` singing, A vs D | different | A |
| `pulse bass` singing, A vs C; acid, A vs B, C, D | no difference | — |
| `e-bass` singing, A vs B | no difference | — |

So **a tie leaves the filter envelope where it is** (`synth_note_on`: the filter re-attacks only when the note had
been let go). A mono note after a release still re-plucks it, as a new note does; prototype B, which skipped it there too,
would have taken the pluck off detached mono notes still in their release. `synth_test` `retrig_flt` holds both cases.
`dsp_hash`: `e-bass`, `growl`, `pulse bass` moved.

## 8. What the three rounds settle

- **Two new bass sounds**: `rubber` and `squelch`, both on the pulse engine, each kept beside its nearest factory
  preset. Velvet is the factory `bass` as it is; Fretless is `e-bass` in legato.
- **No new mechanic or engine change.** The articulation the feedback asked for exists — legato, glide, bend, the tie
  — and the two presets are the first factory sounds written to use it.
- **Legato is a sound's choice, not a rule**: heard as different from mono and both kept, on both engines.
- **Accent is not built.** Five rows across two rounds heard no difference: velocity today, and a mapping that moves
  the filter, resonance, decay and drive, as strong as it could go before the ladder squealed. The feedback's P0
  "accent semantics" is dropped from this work.
- **No `slide` trick for the sound's sake**: the three settings it would replace already sound the same. Whether it
  earns a place as a shortcut is a question of writing on the unit.
- **Found on the way**: a mono retrigger clicked when notes overlapped; fixed on branch `mono-retrig` (§7): a
  restart's amp attack takes at least 4 ms, PM's index ramps, and a tie keeps the filter envelope.
