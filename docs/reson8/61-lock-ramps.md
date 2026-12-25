<!-- SPDX-License-Identifier: MPL-2.0 -->
# 61 — Landing 3: the lock ramps once a block

**Status: done, 2026-12-01; merged into `main` (the merge of `lock-ramps`, `--no-ff`) on the owner's go, and unit 1 runs the change (`C12851D9`) for keeps.** Design: the spec (the port
of upstream LOOM `072cca2`). This record holds the baseline, the audit of ramp targets (§1), the score (§2) and what its renders decided (§2.1), the
branch taken (§3), the host's load (§4), the unit's (§5) and the spec's done-when, line by line (§6).

## Baseline

Branch `lock-ramps` from `main` at `28bbc6a5` (AUDIO TO merged). `make build` and `make test` pass there: image
583,664 B, SRAM 451,576 B of 489,984 with **38,408 B free** (8,192 kept spare), `make test` "all tests passed". The
firmware sources equal what unit 1 runs: `git diff 49972416 28bbc6a5 -- app base tools Makefile` is empty, and the
package is the same size (677,652 B) as the kept `landing-FF1C485A.fwsc`, differing in 22 bytes. The build's printed id
is `C68911FD`, not `FF1C485A` (the id hashes the sources and the generated files; why this tree's differs from the
one the unit was installed from is not known: the sources are equal by the diff above). So Task 9 needs no parent
install on the evidence of the source diff, not of the id.

## 1. The audit of ramp targets

What happens between two values of a locked parameter, read from the code at `28bbc6a5`. A lane's value reaches
the engine through `s_lock` (`app/engine.c:953`) at each stretch the sequencer makes; the engine renders each
stretch (`render_sub`) with what it holds. Terms (spec §1): **glides** over a time of its own; **ramps a chunk**
(re-read each chunk, ramped across it); **steps** (takes the new value where it is read and holds it); **choice**.
**Judged** is whether the timing criterion (-40 dB) decides for the class (glides, ramps a chunk, read once a block);
stepping and choice classes report the figure only.

A synth track reads a lock through `P()`/`pf()` (`synth.c:443`) and the lock table (`synth_lock`, `:1495`): any
parameter below `TP_DRUM0`, and Insert 2's ten. The values are read once a stretch (`synth_prepare`: the bus, the LFO)
or once a chunk (`voice_chunk`: knobs, filter, gains), the lock itself constant across a stretch. A kit and the aux
tracks read `epar` (`engine.c:965-973`).

Representative = the parameter the score ramps for the class.

### Synth tracks (1–8, an engine other than MIDI or the kit)

| # | Class | Parameters | Handling | Judged | Representative | Where |
|---|---|---|---|---|---|---|
| S1 | filter cutoff and key tracking | `TP_CUT`, `TP_KTRK` | glides: `cut_oct` through `glide_to` each chunk (`BRIGHT_SLEW`, ~10 ms); key tracking is inside the same term | yes | `TP_CUT` | `synth.c:2624-2631` (`glide_to` `:2629`), `:70-80` |
| S2 | filter resonance | `TP_RES` | glides: `glide_to` each chunk (not on a fresh voice) | yes | `TP_RES` | `synth.c:2634-2642` |
| S3 | filter envelope amount | `TP_FENV` | steps: recomputed each chunk, no glide | no | `TP_FENV` | `synth.c:2633` |
| S4 | volume and pan | `TP_VOLUME`, `TP_PAN` | glides: the gains' per-sub-block smoothing (`gl_step`, 0.35 of the way each 16 samples) | yes | `TP_VOLUME` (and `TP_PAN`) | `synth.c:2658-2680`, `:2879-2880` |
| S5 | track level | `TP_LEVEL` | ramps the call: `bus_lev` linearly from `bus_lev_cur` across the `synth_bus_out` call (a stretch, up to a block) | yes | `TP_LEVEL` | `synth.c:2047-2049`, `:3444-3445`, `:3468` |
| S6 | sends | `TP_SEND1`, `TP_SEND2` | steps: `bus_s1/2` held across the stretch, no smoothing (a send's zipper "is buried in the effect") | no | `TP_SEND1` | `synth.c:2050-2053`, `:3458-3461` |
| S7 | amp and filter envelope times and levels | `TP_A..TP_R`, `TP_FA..TP_FR` | steps: coefficients recomputed each chunk when the knob moved; the amp level's own change is then smoothed over a sub-block (`amp_step`), the sustain level included | no | `TP_S` (the level; the times act only in their stage) | `synth.c:2607-2619`, `:2857` |
| S8 | engine knobs, felt (hybrid) | `TP_E1..E4` | steps: `E_GLIDE` 0, the knobs reach the engine raw each chunk | no | `TP_E1` | `synth.c:68-70`, `:2594-2606` |
| S9 | engine knobs, pm | `TP_E1..E4` | steps: `E_GLIDE` 0 ("as the spike played it, unsmoothed") | no | `TP_E1` | `synth.c:71`, `:2594-2606` |
| S10 | engine knobs, pulse | `TP_E1..E4` | steps: `E_GLIDE` 0 | no | `TP_E1` | `synth.c:72`, `:2594-2606` |
| S11 | engine knobs, lofi | `TP_E4` | glides (`E_GLIDE` 0x8, the tone's one-pole) | yes | `TP_E4` | `synth.c:73-74` |
| S12 | engine knobs, lofi | `TP_E1..E3` | choice/steps: the four positions and three choices jump | no | `TP_E1` | `synth.c:73-74` |
| S13 | engine knobs, frames | `TP_E2..E4` (scan, bend, ripple) | glides (`E_GLIDE` 0xE) | yes | `TP_E3` | `synth.c:75-76` |
| S14 | engine knob, frames | `TP_E1` (the table) | choice | no | `TP_E1` | `synth.c:75-76` |
| S15 | engine knobs, h1 | `TP_E1..E4` | glides (`E_GLIDE` 0xF); `TP_X1`, the instrument, is a choice (S17) | yes | `TP_E1` | `synth.c:77` |
| S16 | second-page knobs | `TP_X1..X4` | steps: read raw each chunk into `ex[]` (the new engines) or `wt_sub` (frames); felt's `X3` is the key's pan, through S4's smoothing; `E_GLIDE` covers E only | no | the score picks one continuous X knob per engine (Task 3) | `synth.c:2756-2783`, `:2669-2670` |
| S17 | choices | `TP_ENGINE`, `TP_FTYPE`, `TP_CTYPE`, `TP_I2EF`, `TP_I2MODE`, h1's `TP_X1` | choice: another engine, filter type, effect | no | none (a ramp walks the choices) | `synth.c:2646`, `:2073`, `:2101`, `:1812` |
| S18 | at a note, or octave | `TP_VMODE`, `TP_PORTA`, `TP_OCT` | `VMODE` and `PORTA` are read at a note on (`:1305`, `:1063`, `:1355`): a ramp's value is the one in force at the next note; `OCT` is added to the pitch each chunk (`:2704`): a step of 1,200 cents | no | `TP_OCT` (the others none) | `synth.c:1063`, `:1305`, `:1355`, `:2704` |
| S19 | the voice LFO | `TP_LSPEED`, `TP_LAMT`, `TP_LDEST`, `TP_LX`, `TP_LX2`, `TP_LTYPE` | steps: read once a stretch in `synth_prepare`; the phase increment and the amount change at once (the output is the wave times the amount, so an amount step is as big as the wave's value there); the type, destination and shapes are choices | no | `TP_LAMT` | `synth.c:1927-2035`, `:1949` |
| S20 | Insert 1 (the character) and Insert 2, on the bus | `TP_CAMT`, `TP_CTONE`, `TP_CMIX`; `TP_I2K1..K3`, `TP_I2MIX`, `TP_I2X1..X4` | told to the slot once a stretch (`efx_slot_set`, `efx_slot_extras`); the slot glides the mix, the character's amount and tone, and the delay's time (`EFX_GLIDE_N` 441 frames, ~10 ms); the other knobs go to the kernels each 32-frame piece as their own step. A voice-run type (ring, tape) reads amount and tone each chunk in `char_prep` (`:2254-2280`), not audited for smoothing | yes (the glided ones) | `TP_CMIX` (glides); `TP_I2K1` is the stepping case | `synth.c:2073-2102`, `efx.c:308`, `:346-349`, `:772` |
| S21 | not read by the synth | `TP_PLAYER..TP_AP4`, `TP_BRAIN`, `TP_CHAN`, `TP_BEND`, `TP_FXMODE` | the lock table holds them; no `P()` in `synth.c` reads them (the sequencer and the player read the project's own) | no | none | grep of `synth.c` |
| S22 | the mod envelopes (landing 6b) | `TP_ME(e, ME_A..ME_LOOP)`, both envelopes (TARGET is a choice) | read once a block, by `me_prepare` (cached on `me_in`, remade only when the engine or a value changed, read through the locks), into the track's coefficients; `me_chunk` then steps the envelope every chunk, so a ramp's value is seen at the next block's prepare and the envelope's output moves the target as a lock would. Not rendered for smoothing: the output's own slope is the envelope's | no | none | `synth.c` `me_prepare`, `me_chunk` ([72](72-mod-envelopes.md)) |

### A kit track (1–8, `eng_drum`)

| # | Class | Parameters | Handling | Judged | Representative | Where |
|---|---|---|---|---|---|---|
| K1 | the kit's level and pan | `TP_LEVEL`, `TP_PAN` | glides: `drum_post` sets a per-sample one-pole glide (`GLIDE_A`, ~10 ms) on the stretch's sum | yes | `TP_LEVEL` (and `TP_PAN`) | `engine.c:677-695`, `:1861-1880` |
| K2 | the kit's bus filter | `TP_CUT` (low cut), `TP_RES` (compressor), `TP_FENV` (drive), `TP_KTRK` (high cut) | steps: `dl_filter_update` on each lock put sets the coefficients in `drumline_filter` at once; the filter's states keep running (a coefficient step, not a state reset); the compressor's gain is ramped across a sub-block | no | `TP_CUT` | `engine.c:756-775`, `:970-971`; `drumline.c:1727-1758`, `:1762-1815` |
| K3 | the kit's filter type | `TP_FTYPE` | choice | no | none | `engine.c:756-775` |
| K4 | a key's volume and pan | `DP_VOLUME`, `DP_PAN` (`TP_DRUM(k, ·)`) | ramps a chunk: `control()` re-reads each chunk, the gain ramped across it | yes | `DP_PAN` | `drumline.c:1707-1724` (`CR` `:45`, call `:1836-1840`) |
| K5 | a key's sends | `DP_SEND1`, `DP_SEND2` | steps: `gs1/gs2` set at the chunk, no ramp | no | `DP_SEND1` | `drumline.c:1722-1723` |
| K6 | a key's own filter and drive | `DP_CUT`, `DP_RES`, `DP_FENV`, `DP_DRIVE` | steps: `key_post` re-reads the byte each sub-block (32 samples) and recomputes, no smoothing | no | `DP_CUT` | `drumline.c:1644-1700`, call `:1859` |
| K7 | a key's per-hit values | `DP_MODEL`, `DP_K1..K4`, `DP_RANDOM`, `DP_MODE`, `DP_ATTACK`, `DP_HOLD`, `DP_DECAY`, `DP_LAG`; the kit's `TP_A..TP_R`; the keys' knobs 5–8 | read at a hit (`start`): a ramp's value is the one in force at the next hit; `DP_MODEL` and `DP_MODE` are choices | no | `DP_K1` | `drumline.c:821-892`, `:1085` |
| K8 | the kit's character | `TP_CTYPE`, `TP_CAMT`, `TP_CTONE`, `TP_CMIX` | `char_bus` on the kit's sum, the same stage as S20's Insert 1 (the stretch's one call at rest); not separately audited for smoothing | no | none (S20's `TP_CMIX` stands in) | `engine.c:341-440` |
| K9 | the kit's own sends | `TP_SEND1`, `TP_SEND2` | no reader: `drum_post` sends by the level's glide, the key's `DP_SEND*` set the rest (`synth.h:116`: "a kit has no track sends"). An existing gap, named, not fixed | no | none | grep of `engine.c`, `drumline.c` |

### BRAIN and PUNCH

| # | Class | Parameters | Handling | Judged | Representative | Where |
|---|---|---|---|---|---|---|
| B1 | BRAIN: kits only, once a block (and at a hit for pitch) | `TP_LAMT`, `TP_LDEST`, `TP_LX`, `TP_LX2`, `TP_P1` (the kits read these; `TP_LTYPE` and `TP_LSPEED` are the LFO oscillator's, which reads the project's `par`, `synth.c:1639`, so a lock on them reaches no one) | the lock goes into `epar[AUX_BRAIN]` only (`s_lock`'s kit/aux branch). `glfo_kits` (called at the head of `engine_render`) reads it once a block and writes the modulated key values (`DP_CUT`, `DP_RES`, `DP_PAN`, `DP_VOLUME`, `DP_SEND1/2`, the character's amount) into the kits' `epar`; for the pitch destination `glfo_kit_semis` reads it at each hit. The synth's shared LFO reads the project's `par` (`synth.c:1639`, `:1676`, `:1865`, `:2554`), so a BRAIN lock never reaches a melodic track | yes (read once a block) | `TP_LAMT` on a kit the LFO is routed to | `engine.c:965-973`, `:2201-2246`, `:2266` |
| P1 | PUNCH: no reader | all | `epar[AUX_PUNCH]` is written and nothing reads it (grep of `app/`: no `epar[AUX_PUNCH]` read; `TP_E1` latch is read from `proj`). An existing gap, named, not fixed | no | none (not rendered) | `engine.c:965-973` |

### A MIDI track

| # | Class | Parameters | Handling | Judged | Representative | Where |
|---|---|---|---|---|---|---|
| M1 | a MIDI track's knobs | `TP_E1..E4`, `TP_X1..X4` | `s_lock` sends `midi_knob_cc` on each put: a CC once a chunk today, once a block (5.8 ms) after the change, upstream's shape (`072cca2:app/engine.c:652`). Not rendered: the WAV cannot see it | no | none | `engine.c:961-962` |

### What the audit changes in the spec's expectations

- **Sends do not glide.** A synth track's sends (S6) and a kit key's sends (K5) step; the spec's list of gliding
  targets (its "Where our tree differs") does not name them, upstream's evidence did (a synth's send).
- **Key tracking glides.** The spec expected `TP_KTRK` to step with the filter envelope (`synth.c:2631`); it is
  summed into the cutoff term that `glide_to` smooths (S1). `TP_FENV` is the one that steps.
- **Track inserts are reached.** The spec says no pattern lane reaches an effect slot (landing 2's glides are not
  involved); a synth track's Insert 1 and 2 knobs (S20) are lockable and do pass through the slot's glides.
- **Kit filter: coefficients step**, not a recomputation the filter smooths (K2); a kit key's own filter (K6) reads its
  bytes each 32-sample sub-block with no smoothing.
- **BRAIN is already once a block** (B1): the LFO is read at the head of `engine_render`, so a ramp's per-stretch
  values were never seen faster than a block by it.

## 2. The score: one paragraph a class

`tools/demos/ramps.py` writes `tools/demos/ramps.xy` (and `build/ramps/ramps.json`, the map `tools/ramp_compare.py`
reads): 32 paragraphs of two bars at 120 BPM (the host's scene limit), each with a held note (a kit: two FM-model
hits, or one for a key's own ramp) and a pattern `.pattern(1, 50, 0, 100)` locking one parameter at step 1 and
step 9 (10 and 110, or the class's own pair); the ramp is the paragraph's first second. Every other track rests.
The voices play at velocity, volume and level 127 with the filter open (C5, or C7 for pm's bright), so that the 8 kHz
band the click test reads sits 24 dB or more above the 16-bit WAV's noise (about -101 dB); the quietest judged row is
-77 dB. Rendered with `tools/demos/render.sh ramps`, compared with
`tools/ramp_compare.py PARENT.wav CHANGE.wav --map build/ramps/ramps.json`, which also reports a row **at the floor**
(parent 8 kHz band above -91 dB), **static** (the parent's own sound moves under 3 dB across the window) and
**silent**, and fails a judged row for any of them. The score's tracks: a kit (T1), felt (T2), pm (T3), pulse (T4,
an LFO on its cutoff), lofi (T5), frames (T6, a chorus in Insert 2), h1 (T7), a second kit (T8, a hat's own values)
and BRAIN (T9) with a rising-ramp LFO (type 3: -1 at the start) on the kit's volume. **B1 is the first paragraph**
(§2.1).

- **S1** filter cutoff: felt, `cut` 20 to 120, judged. **S2** resonance: pulse with the cutoff at 95, `res` 0 to 127,
  judged (the peak sweeps the harmonics; the parent moves about 10 dB). **S3** filter envelope amount: pulse, `fenv`,
  not judged (steps).
- **S4** volume: felt, `volume`, judged (the gains' smoothing; pan is the same smoothing and is not a paragraph of its
  own). **S5** track level: felt, `level`, judged (ramps the call). **S6** sends: felt, `send1`, not judged (steps).
- **S7** envelope: felt, the sustain level `s` 40 to 127, not judged (steps; the times act only in their stage).
- **S8** felt: `e2` (tone; `e1` is the set, a choice). **S9** pm: `e1` (bright) on a C4 with the index held (`e4` 0: the preset's own fall would drown the ramp) and
  the keyscale off (`x2` 0), not judged. **S10** pulse: `e1` (width), not judged.
- **S11** lofi: `e4` (tone), judged. **S12** lofi chip: `e1` 0 to 1 (choice), not judged.
- **S13** frames: `e3` (bend), judged. **S14** frames table: `e1` 0 to 1 (choice), not judged.
- **S15** h1: `e1` (glow), judged.
- **S16** the second page, each engine's one continuous knob: **S16a** pulse `x4` (saw), **S16b** pm `x2` (keyscale),
  **S16c** lofi `x1` (crush); not judged (read raw each chunk).
- **S17** a choice: pulse, `ftype` 2 to 3 (LP12 to HP12 at a cutoff of 95), not judged. **S18** the octave: felt, `oct`
  2 to 3, not judged (added to the pitch each chunk: a step of 1,200 cents). A choice's window runs half a second past
  the ramp, since the new value lands where the ramp ends (S12, S14, S17, S18, K3).
- **S19** the voice LFO: pulse with a wave LFO on its cutoff, `lamt` 64 to 127, not judged (steps).
- **S20** Insert 1: frames with a drive in Insert 1, `cmix`, judged (the slot glides it, `efx.c:308`). **S20b** Insert
  2: the same track, a chorus at mix 90, `i2k1`, not judged (the kernel takes the other knobs as their own step).
- **K1** the kit's level: `level`, judged. **K2** its bus filter: the dynamic filter on, `ktrk` (the high cut) 127 to 40, not judged (the hat has energy
  there; the low cut would only move the kick: the four values are one coefficient step). **K3** its
  filter type: `ftype` 4 to 5 (into dynamic), not judged. **K8** its character: a drive in the kit's Insert 1, `cmix`,
  not judged.
- **K4** a key's pan, **K5** a key's send, **K6** a key's own filter (`d3.cut` 60 to 127, the key's filter on), **K7**
  a key's hit value (`d3.k1`): on the hat alone (a second kit, T8), so that the ramped key is the only sound; K4 is
  judged, the rest not.
- **B1** BRAIN: the conductor's `lamt` 64 to 127 on a kit routed to the LFO (`lx` 1, destination the kit's volume, not
  pitch), judged (read once a block); the kit plays its plain pattern.

Left out: **S21**, **K9** and **P1** (nothing reads them) and **M1** (a MIDI track: no render shows its CCs); S18's
VMODE and PORTA are read at a note, and the class's own representative is `oct`. The levels of the parent's render:
RMS about -23 dBFS, peak -14 dBFS. A kit row is measured hit against the same hit, per channel (the first two hits of the window against the last two),
so a pan counts and a hit is never compared with a gap. A not-judged row whose parent sound moves under 3 dB across the
window is printed NO EVIDENCE and counted in the summary line: its class is not decided by this render. On the final score no row reads
static; the figures of the ramps are in the tool's table (kit rows: K1 27, K4 6, B1 10 dB).

### 2.1 What the renders decided

**The kit rows sound the FM model.** The first renders put the kit's hat and kick through ramp_compare and the kit rows
failed timing by 20 to 37 dB. A drum voice draws noise from its own generator (`drumline.c`: `noise(&v->rng)`, the next
hit's random knobs `knob()`, its oscillators' phases `v->mp[i] = v->rng * ...`), and where a voice ends (`render_voice`'s
end test, once a call) depends on the call lengths, so a hit's samples depend on where the stretches were cut: 66 of 144 hits
entered with another generator state in the two builds, before any lock could matter. The kit rows therefore sound the one
drum model with no noise in it, the FM model (`DM_FM`, `drumline.c:1048`, `:1582`), with `random` 0. This is an engine
property of the kits that this landing exposes and does not change.

**The onsets move within `SEQ_NEAR`, by design.** Logging every drum and note-on frame in both builds over the whole score
(167 events, 23 notes and 144 hits, the same events in the same order): 159 at the same frame, 8 hits later in the port by 1, 1,
2, 3, 5, 5, 6 and 7 samples, none earlier. The sequencer fires an event up to `SEQ_NEAR` (8) samples early when a stretch ends
that close to it (`seq.c:39-46`); against the sixteenth's grid the parent fires 15 events early (up to 7) and the port 7
(up to 7), none late and none more than 7 early, since the port has fewer stretch ends. `ramp_compare.py` therefore takes a kit
row's timing hit by hit, each hit's span with the change shifted by the lag within +-8 samples that makes the difference least
(the click figure is not aligned). Before this, K4's hit at 0.5 s read -14.9 dB and, 2 samples later, -47.0.

**The shared LFO runs by the stretch cuts (an engine property, not changed here).** `glfo_prepare` (`synth.c:1637-1665`)
advances one chunk of phase per chunk boundary a stretch crosses and `s->nck = nck ? nck : 1` (`synth.c:1870`) makes a
stretch that crosses none advance a whole chunk, so the LFO runs fast when stretches are cut short. After 22,400 blocks it had
counted 90,319 chunks in the parent and 89,587 in the port against 89,600 ideal (4 a block): about 0.8 % fast in the parent
(1.4 % in the ramp windows), the port 13 under. The two builds' phases were 0.31 cycle apart two minutes in, so B1, played
late in the score, compared two LFO phases. B1 is the first paragraph now (the LFO has not drifted yet) and its LFO is a rising
ramp (type 3), since a sine is at zero at the start and the amount ramp then moves nothing. The port is the nearer to the true
rate. **Fixed 2026-12-06**: `glfo_prepare` steps once a boundary crossed, none for a stretch that crosses none ([TODO](TODO.md) *Done lately*).

**The designed lag (on the level classes; B1 the controller's placement under it).** A lock value is put once a block, so the target holds a block's
worth of lag: the change's value is the ramp delayed by 256 samples where the parent's was delayed by 64 (a chunk's), a net
192 samples. On a steep taper that lag is not under -40 dB. The owner ruled (2026-12-01) that the level classes' timing is judged against this lag model, +3 dB, as the designed
behaviour of the landing: S5 needs it, S4 passes -40 dB without it. B1 was placed under the ruling by the controller, being
the same mechanism. With `--lag-model` (and only then: the allowances are landing 3's, chunk
to once a block, and a later comparison of two once-a-block builds, MOD's lanes in landing 6, must be held to -40 dB, which is
what ramp_compare does without the flag) it passes a judged row's timing at its `lag_model_db` + 3 dB, the figure from a model written in its docstring:
`10 log10( sum (G(v(t - 192)) - G(v(t)))^2 / sum G(v(t))^2 )` over the window, G the gain law of the ramp's value v (10 to 110
over one second, 44.1 kHz, 20 ms trimmed): **S5** (track level, `tp_level_gain` = (v/100)^3) **-36.9 dB** (measured -34.4, 2.5 dB over its model: that gap is unexplained);
S4 (volume) passes -40 dB without an allowance (-40.3), so its row carries none; its mechanism differs in detail (its gains follow a held staircase through `gl_step`, so its lag is about half the hold plus a sub-millisecond glide, not 256 minus 64). The measured figures sit inside the limit; the model's own steps
are shown by `diag` runs: with the parent's stretch cuts kept and the put once a block S5 reads -36.8, the smooth floor of the
difference follows the ramp's slope with no bursts at block boundaries. **B1 is placed under the same ruling by the controller, which the owner may reverse for it** (that would mean Task 6b for BRAIN's kit reads, `glfo_kits` taking the put at the chunk; it is named in the hand-over at the merge): the BRAIN amount
is read at the head of `engine_render` (`engine.c:2266`), before the k = 0 put (`:2312`, `:2318`), so the change reads each step
0 or 1 block after the parent (0.63 block on average, 3.7 ms; the amount itself ramps the same 128 values in both builds). The
key's volume law (`drumline.c:1696-1703`: 76 to 127 is 0 to +20 dB, below 76 -30 to 0 dB) at 100 + LFO x amount, integer
rounded as `epar` is, with the amount 0.63 block late gives **-30.5 dB** (a whole block -28.4); measured -28.8.

Landing 3's table is reproduced with

    uv run --with numpy --with scipy python tools/ramp_compare.py PARENT.wav CHANGE.wav --map build/ramps/ramps.json --lag-model

(32 of 32 rows pass, no row reads NO EVIDENCE). **Without `--lag-model` S5 (-34.4 against -40) and B1 (-28.8 against -40)
fail timing**; S4 passes either way (-40.3).

**What the evidence is.** Every rendered row is the gentlest case, a shape-100 ramp across 8 steps at 120 BPM (about 170 puts). A
ramp's moving part is its length x shape / 100: at a low shape, or across one step at a fast tempo, it can be under a block, and
then it gets one put or none before the next step, degrading toward a plain lock's step (what a shape-0 lock already does); the
parent made four puts a block there. Short ramps are outside the renders, and nothing new can happen in them beyond that step.

## 3. The renders and the branch taken

Parent: the branch's `app/seq` before the port (the branch's parent is `28bbc6a5`; `c8ab8114` is another session's doc commit that landed on the branch; the host's stretch counter is in); change: the port. The branch of spec
§3 taken is the **exact port**: `locks_tick` puts only at k = 0, `chunk_cap` is out of `seq_t` and `seq_until_event`'s cap is
gone; no class fails click, so the fallback (stepping targets keeping the chunk) was not needed. Timing: every gliding or
ramps-a-chunk row passes -40 dB except S4, S5 and B1, which pass their `lag_model_db` + 3 dB with `--lag-model` (§2.1: the owner's ruling on the level classes; B1 placed under it by the controller).
`tools/ramp_compare.py parent.wav change.wav --map build/ramps/ramps.json --lag-model`, 32 of 32 rows pass, no row NO EVIDENCE (the limit column is each judged row's timing limit):

| class | what | judged | click dB | timing dB | limit dB | result |
|---|---|---|---|---|---|---|
| B1 | BRAIN LFO amount | yes | 0.00 | -28.8 | -27.5 | pass |
| S1 | filter cutoff | yes | 0.00 | -76.7 | -40.0 | pass |
| S2 | filter resonance | yes | -0.01 | -57.3 | -40.0 | pass |
| S3 | filter envelope amount | no | -0.00 | -50.3 |  | ok (reported) |
| S4 | volume | yes | 0.00 | -40.3 | -40.0 | pass |
| S5 | track level | yes | -0.07 | -34.4 | -33.9 | pass |
| S6 | send 1 | no | -0.00 | -53.5 |  | ok (reported) |
| S7 | sustain level | no | -0.01 | -46.9 |  | ok (reported) |
| S8 | felt tone | no | 0.00 | -inf |  | ok (reported) |
| S9 | pm bright | no | -0.00 | -33.3 |  | ok (reported) |
| S10 | pulse width | no | -0.00 | -28.2 |  | ok (reported) |
| S11 | lofi tone | yes | 0.00 | -52.2 | -40.0 | pass |
| S12 | lofi chip | no | 0.00 | -52.3 |  | ok (reported) |
| S13 | frames ripple | yes | -0.01 | -48.9 | -40.0 | pass |
| S14 | frames table | no | 0.00 | -64.5 |  | ok (reported) |
| S15 | h1 glow | yes | -0.00 | -52.4 | -40.0 | pass |
| S16a | pulse saw | no | 0.18 | -37.8 |  | ok (reported) |
| S16b | pm keyscale | no | 0.16 | -42.8 |  | ok (reported) |
| S16c | lofi crush | no | -0.22 | -15.5 |  | ok (reported) |
| S17 | filter type | no | -0.00 | -28.2 |  | ok (reported) |
| S18 | octave | no | -0.10 | 1.8 |  | ok (reported) |
| S19 | LFO amount | no | 0.00 | -42.3 |  | ok (reported) |
| S20 | insert 1 mix | yes | 0.02 | -54.2 | -40.0 | pass |
| S20b | insert 2 knob | no | -0.01 | -50.1 |  | ok (reported) |
| K1 | kit level | yes | -0.06 | -44.5 | -40.0 | pass |
| K2 | kit bus filter | no | 0.15 | -29.9 |  | ok (reported) |
| K3 | kit filter type | no | 0.00 | -23.7 |  | ok (reported) |
| K4 | key pan | yes | 0.00 | -46.4 | -40.0 | pass |
| K5 | key send 1 | no | -0.00 | -50.5 |  | ok (reported) |
| K6 | key filter | no | 0.00 | -41.9 |  | ok (reported) |
| K7 | key model knob | no | 0.00 | -inf |  | ok (reported) |
| K8 | kit character mix | no | 0.18 | -8.5 |  | ok (reported) |

## 4. The load on the host's model

The host's model (`LOOM_WORK=1 LOOM_LOAD=0`, `work` after the first `tap PLAY` and before the last wait: the played score),
**not the unit's**: the host's instruction counts scaled by `k` 0.226 ticks an instruction, never a claim about the FM-1.
Stretches a block, and the mean and worst of the modelled load (%), parent against change:

| score | stretches a block, parent | change | mean %, parent | change | worst %, parent | change |
|---|---|---|---|---|---|---|
| ramps | 4.04 | 1.05 | 22.3 | 16.8 | 32.7 | 27.4 |
| rubber_squelch | 1.09 | 1.09 | 35.4 | 35.3 | 67.0 | 67.0 |
| paper_lantern | 1.14 | 1.14 | 41.1 | 41.1 | 74.2 | 74.2 |
| slow_tide | 1.10 | 1.10 | 44.2 | 44.2 | 70.2 | 70.2 |
| arcade | 1.09 | 1.09 | 42.7 | 42.6 | 71.0 | 70.9 |
| glass_tide | 1.03 | 1.03 | 46.4 | 46.4 | 67.3 | 67.2 |
| dust | 1.06 | 1.06 | 42.7 | 42.7 | 72.9 | 72.9 |
| whale | 1.02 | 1.02 | 45.9 | 45.8 | 73.0 | 73.0 |

`ramps` falls from 4.04 stretches a block to 1.05 and its mean from 22.3 % to 16.8 %; the seven songs' stretches are the same
and no mean or worst is higher. (The seqbench makes the k = 0 call every 256 frames now, so its totals include those calls.)

Flash and SRAM (`make build`, native LLVM): image 583,612 B (the baseline's 583,664 B: **52 B less**), free SRAM 38,408 B
(**unchanged**), build id `C12851D9`, main stack 7,300 B of 12,288, interrupt stack
3,844 B of 5,120. `dsp_hash` is not evidence for this landing (it never calls `seq_advance`).

**The MIDI CC rate (M1).** A MIDI track's knob ramp sent a CC a chunk (every 1.45 ms) and now sends one a block (5.8 ms): upstream's
shape (`072cca2:app/engine.c:652`); a render cannot show it, and `lookahead_test.sh` checks that the look-ahead's path and the
live one send the same CCs at the same times (149 a run).

**The gaps named, not fixed.** BRAIN's `TP_LTYPE` and `TP_LSPEED` locks reach no one (the LFO oscillator reads the project's
`par`, `synth.c:1639`; B1's row); PUNCH has no reader of `epar[AUX_PUNCH]` (P1). **One more, an engine property:** the shared LFO's
rate follows the stretch cuts (§2.1, the to-do).

## 5. The unit

Unit 1, 2026-12-01; **it stays on the change (`C12851D9`) for keeps** (the owner's go with the merge). The run itself (the
install by `make flash`, the backup byte-identical before and after, the boot log, the way back) and that decision are in the
workspace memo's 2026-12-01 entry (`../FM1-HISTORY.md`). Parent: the installed
`FF1C485A` (its sources are `28bbc6a5`, the branch point; a fresh build of them reads `C68911FD`, the installed package's id is
`FF1C485A`: §Baseline). Change: `C12851D9` (`ebc42206`), by `make flash`; the store unchanged by the flash. Boot on the change: no
crash recorded, `rails boot 0B 1B now 0B 1B x0`, `power boot FB 44 A5 C0 fix 0`, `clock boot sys 02`, instruments OK, `ring 2 min 1
under 0` after the runs. Bluetooth audio streaming (AUDIO TO on BT) in both builds.

`tools/load_probe.py`, two runs each (60 s of audio; the ramp score as its song, 127 s, played from the Song page rather than
Arrange's looping pattern); slot 8 the ramp score (`song_to_unit`; a near-empty "NEW" before), slot 3 the owner's song (played, not
written), 4 harbor, 5 mirrorball, 6 dust, 7 whale. `all` is the mean of `aud all`, `worst` its worst, `subs` the stretches a block,
`prep` the prepare's share:

| slot | parent all / worst / subs / prep | change all / worst / subs / prep | guard, drops |
|---|---|---|---|
| 8 ramps (song) | 46.91 / 69.7 / 4.01 / 16.98 | 32.18 / 50.9 / 1.05 / 8.41 | 0, 0 |
| 3 rubber+sq | 29.71 / 53.6 / 1.08 / 7.84 | 29.63 / 54.0 / 1.08 / 7.88 | 0, 0 |
| 4 harbor | 59.07 / 95.8 / 1.06 / 9.42 | 59.14 / 95.1 / 1.06 / 9.44 | 0, 0 |
| 5 mirrorball | 44.28 / 81.9 / 1.07 / 8.62 | 44.27 / 82.7 / 1.07 / 8.64 | 0, 0 |
| 6 dust | 50.51 / 77.5 / 1.06 / 8.76 | 50.54 / 77.5 / 1.06 / 8.79 | 0, 0 |
| 7 whale | 53.65 / 75.1 / 1.02 / 8.87 | 53.66 / 75.3 / 1.02 / 8.90 | 0, 0 |

(Means: the two runs' mean, each run within 0.02 of the other; worst: the larger of the two.) With ramps running the unit's
`aud all` falls from 46.91 to 32.18 % and the stretches a block from 4.01 to 1.05 (the host's model said 22.3 to 16.8 % and 4.04 to
1.05: the stretches agree, the load's fall is larger on the unit). The songs without ramps move -0.08 to +0.07 points with their
stretches unchanged: code layout (image -52 B), not the change's work. The unit's own measurement is the claim; the host's is a
sanity check.

## 6. Done when (spec §6), line by line

- **The renders of §2 pass for every class the final code puts once a block.** Yes: 32 of 32 with `--lag-model`; without it S5 and
  B1 fail timing by the designed lag (§2.1, §3).
- **On unit 1, `aud all` means with ramps running are the same or lower; stretches a block fall; `ring ... under` stays 0; the demos
  and the owner's songs play clean.** Yes (§5): 46.91 to 32.18 % on the ramp score, 4.01 to 1.05 stretches a block, `ring 2 min 1
  under 0`, guard 0 and drops 0 in every run; slot 3 (the owner's song) and the four demos within 0.08 points.
- **`make test`, `make check` and `make build` pass; flash and SRAM stated.** Yes (§4: image -52 B, free SRAM unchanged).
- **The record holds** the audit table (§1), the renders' figures (§3), the host and unit loads (§4, §5), the §3 branch taken (the exact
  port, §3), the MIDI CC rate and the BRAIN and PUNCH gaps (§4). **The programme's line** on landing 3 is a done line and its "every
  ramp target glides" claim corrected ([53](53-upstream-capability-programme.md)); **`SYNC.md`** records `072cca2` as ported (source SHA,
  path mapping, adaptations: no `RT_MOD`, the look-ahead, `seqbench`; no fallback taken); the to-do and roadmap move.
- **The review gate passes on the branch before merge.** The final review (2026-12-01): no Critical or Important issue; ready to merge
  on Task 9's unit run and this record, with B1's placement named to the owner at the merge. The owner gave the merge its go (2026-12-01).

