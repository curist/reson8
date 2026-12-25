<!-- SPDX-License-Identifier: MPL-2.0 -->
# 34 — Engines: keep, enhance, replace or drop? An assessment against LOOM's (upstream and our fork) and Felucca's

**Status:** record, 2026-11-18. Analysis only: no firmware, preset, tool or flash change, nothing installed. It judges
RESON-8's five engines (MIDI 0, kit 1, hybrid 2, PM 3, pulse 4) against what LOOM keeps — upstream and in our fork (the two are kept apart below) — and — added by the owner during the work — against
[Felucca-Engines](https://github.com/hugelton/Felucca-Engines) (`d026007`, cloned at `../Felucca-Engines`). Every
figure below is either measured here (host renders, the reach test, a code-size probe) or cited to a record; anything
else is labelled a **hypothesis**. Nothing here was measured on a unit. **The owner's blind round was taken the same day (§8a)** and changed two
verdicts: PM is kept as it is, and trio's two residuals go into the pulse's growth.

**Upstream LOOM, or our fork.** *Upstream LOOM* is LOOM-8 0.8 as its author publishes it: `fm1-loom`'s `origin/main`,
`b06215d`, MPL-2.0. *Our LOOM fork* is the local `rated-320` branch of `fm1-loom`, `83f206e`, the tree unit 1 runs: upstream
ported in (last-ported marker `b06215d`, `fm1-loom/RATED-320.md`) plus our own additions. **Upstream LOOM's engines**
are knit, rayon, jacquard, bellows, cane, voile, sample, slice, kit and MIDI. **Only our fork has** trio, wheel and cz
(our ports of Melodee's GPL-3.0-only engines; wheel since removed, `7ff7045`; cz on `rated-320-cz`) and felt, the hybrid
RESON-8 took — and the fork-only documents cited here (`docs/superpowers/plans/2026-11-04-engine-cost-vbs.md`,
`docs/FLASH-BUDGET.md`). **Every render and source in this record came from our fork's tree**; for upstream LOOM's
engines it carries upstream's code as ported, whose sound-neutrality to upstream was not re-checked here.

Working files (git-ignored, `build/assess/`): both trees' preset renders (`all/`, 147 from our LOOM fork + 22 RESON-8), the
cross-engine matrix (`matrix.txt`, `dist.json`), the reach fits (`fits.jsonl`, `controls.jsonl`), the scripts
(`scripts/`), the size probe (`size/`), the blind round's page (`listen/`, §8), and the scratch copy of our LOOM fork the renders came from (`loom/`, rsync of
`83f206e`'s tree, unchanged).

## 1. What was asked, and three corrections to the brief

The brief: a verdict per engine (*keep / enhance / replace with a LOOM port / drop*), from blind sound at matched
loudness, dedup over accumulation, enhancement before replacement, residuals, measured budget, the platform rules and
the licence — in that order. Six hypotheses to falsify (§5). Three facts the brief had differently:

1. **trio is not upstream LOOM's at all: it is our fork's port of Melodee's GPL-3.0-only engine.** Upstream LOOM
   (`b06215d`) has no `trio.c`; our fork's `app/dsp/trio.c` and `trio.h` say `GPL-3.0-only`, © Kerem Kilic (Ellic
   Studio), portions © Leo Kuroshita, "LOOM-8's port (local fork, rated-320)" of "Melodee 1.6.1's `eng_trio.c`"; our
   fork's `LICENSING.md` lists trio with wheel, cz and their shared `meng_tab.c` / `meng_dsp.h` as its local GPL
   additions. Under the brief's rule 7 our fork's trio is out, like its cz and wheel.
2. **But trio and wheel are also published under MIT** — by Felucca's author, in Felucca-Engines (`src/eng_trio.c`,
   `src/eng_wheel.c`, "Felucca's own design", © 2026 Leo Kuroshita, MIT `LICENSE`). Comment-stripped code lines in
   common with our fork's GPL ports: **trio 224 of the fork's 292**, **wheel 144 of the fork's 220** (the fork's wheel
   taken from `6888800`, before `7ff7045` removed it). So the arithmetic exists under MIT from a named holder. Felucca-Engines also
   carries **PHASE** (phase distortion, MIT) — the MIT route to the family our fork's GPL cz serves. *Which copy came first,
   and whether the lines our fork's copies do not share are Melodee's (GPL) or Felucca's, is a provenance question the
   owner should settle with the authors before anything is taken from either* (§6, §10).
3. **"Replace with a LOOM port" conflicts with a settled owner decision.** The next-engines design §6a and §11.7
  : *"Reviving a LOOM engine is not a route"* — the engines of LOOM (upstream's, and our fork's
   additions alike) are render references; a candidate
   is a fresh, fixed-topology spike whose cost is measured. This record therefore reads "replace (port)" as **"replace
   with a fresh engine of the counterpart's topology, the LOOM source a reference"**, and says where a literal port would
   reverse §11.7 (the owner's call, not this record's). Felucca-Engines is a different case — an external MIT library,
   not a LOOM revival — but the same §6a reasoning (inherited cost, nothing optimised) applies to it unless the owner
   says otherwise.

## 2. Method

### 2a. Renders, and why the preset-vs-preset matrix cannot prove a superset

Both trees' factory presets were rendered by their own `tools/render_presets.sh` (the same phrase: the scripts differ
only in the new-project default sound, `sound_default(par[t], EG_HYBRID)` vs `EG_KNIT`; `fx.c`/`fx.h` byte-identical)
and compared with RESON-8's `tools/preset_distance.py` (24 log bands 60 Hz–16 kHz, time-averaged, normalised to the
loudest band, plus half the mean envelope difference, envelope normalised to its loudest frame — so loudness is matched
by construction). Our fork's sample and slice presets (upstream LOOM's engines) render silent on the host (no bank) and are left out.

**Calibration:** our LOOM fork's `felt grand` against RESON-8 `grand` is **1.74 dB**; the hybrid has nine commits in RESON-8 since
`step0-baseline`, so that is an upper bound on any host difference between the trees.

The full matrix (`build/assess/matrix.txt`) answers the brief's "how many of B's presets have an A preset within 3 dB":
**zero, for every pair of different engines**, and it cannot answer more. The reason is in the same table — *inside*
one engine the nearest other preset is a median **4.1 (trio) to 10.4 dB (rayon)** away, and `preset_check.py`'s TWIN
rule (≥ 3 dB) keeps factory presets apart on purpose. Presets are a sparse sample of what an engine can do; two engines
whose presets never meet can still reach each other's sounds.

| engine | presets | nearest same-engine preset, median / min (dB) |
|---|---:|---|
| knit | 22 | 6.08 / 4.58 |
| rayon | 18 | 10.41 / 6.42 |
| jacquard | 29 | 7.04 / 3.23 |
| bellows | 9 | 8.11 / 5.49 |
| cane | 13 | 8.32 / 4.24 |
| voile | 12 | 8.17 / 5.39 |
| trio | 14 | 4.05 / 2.28 |
| RESON-8 PM | 13 | 8.75 / 5.05 |
| RESON-8 pulse | 6 | 5.51 / 2.74 |

### 2b. The reach test (what "A can be programmed to reach B" means here)

For a target preset B: keep its whole track as it is — envelopes, LFO, character, sends, octave, the phrase — set
`TP_ENGINE` to A, and search A's engine knobs (E1..E4, X1..X4) **and the voice filter** (cutoff, resonance, type: a
player can set them on any synth track) to minimise the distance to B's render. The track parameter layout is the same
in both trees (`TP_ENGINE`…`TP_OCT`, indices 0..38), so a preset of our LOOM fork plays on RESON-8's host and back. Search:
the untuned start (a direct knob translation where one exists, else the knobs' middles), 40 random points, three
coordinate-descent passes, ~200–260 renders a target (`build/assess/scripts/fit.py`).

**Controls** (`controls.jsonl`) — what the numbers mean:

| control | distance reached |
|---|---:|
| trio onto its own `hoover`, from a random start | 3.61 |
| trio onto its own `ring bell` | 2.64 |
| knit onto cane's `temple bell` (negative) | 8.24 |
| knit onto cane's `bowed` (negative) | 7.41 |
| knit onto voile's `ooh choir` (negative) | 6.54 |
| PM onto voile's `ooh choir` (negative) | 9.68 |

So **the search's own floor is ~2.6–3.6 dB** (it does not find an engine's exact settings from a random start), and
families an engine cannot make stay **≥ 6.5 dB**. Below, "reached" means ≤ 3.6 dB — as close as the engine gets to its
own sound — and "not reached" ≥ 6.5. Between is unsettled and goes to the ear.

**What the metric cannot see** — and this is where most residuals live: 24 bands a third of an octave wide cannot
resolve **beating and detune** (two partials a few cents apart sit in one band), **inharmonic partial placement within
a band**, or **aliasing as a texture** (folded components spread thin over bands). The envelope term barely moves,
because the envelopes are the target's own. **A reach ≤ 3.6 dB is necessary for "A covers B", not sufficient**; the
ear (§8) decides the rest. A miss ≥ 6.5 dB is strong evidence of a real residual.

## 3. What was measured

### 3a. The reach fits (70 targets, `build/assess/fits.jsonl`; per-preset tables in `build/assess/summary.md`)

| A (programmed) reaching B's presets | ≤ 3.6 dB (reached) | 3.6–6.5 | ≥ 6.5 (not) | median | worst, and why |
|---|---:|---:|---:|---:|---|
| knit → trio (14) | 8 | 6 | 0 | 3.22 | `ring bell` 5.58 (ring mod, `ring3`); `rave stab` 4.82, `dub seventh` 4.15, `min stab` 3.78 (two intervals from one key: +3/+7, +3/+10) |
| PM → rayon (18) | 13 | 4 | 1 | 1.52 | `rayon` 7.66 and `mellow ep` 4.48 (the tine, 70 and 36); `hot snarl` 4.20 and `snarl stab` 3.89 (feedback 1.85 and 1.53 rad against PM's 0.45 ceiling); `clank` 3.87 (ratio √2, edge 0.64 rad, tine 80) |
| rayon → PM (13) | **13** | 0 | 0 | 0.68 | `pm pluck` 1.39 |
| knit → pulse (6) | **6** | 0 | 0 | 1.01 | `pulse pluck` 1.52; **untuned** (knit's wave set to the same width, one voice, no detune) already 0.46–2.68 |
| PM → pulse (6) | 5 | 1 | 0 | 3.27 | `chip` 3.62 — every fit sits at the search's own floor: inconclusive |
| pulse → PM (13) | 3 | 8 | **2** | 4.07 | `pm pad` 7.79, `bell` 6.65 (a pulse cannot make a sine pad or inharmonic partials) |

(The rayon presets' ratio bytes: none uses the detuned-1:1 half of E2 — the "detuned 1:1" residual is real on the knob,
absent from the factory set.) The knit fits onto the pulse used knit's **noise** at 24–36 on four of six presets: the
metric reads the naive pulse's aliasing as a thin broadband floor, and noise imitates that floor — which is the same
reason the metric cannot judge aliasing as character (§2b).

### 3b. Cost, as recorded (nothing measured on a unit here)

One core is 544.2 device ticks a sample (round 1). RESON-8's figures are whole voices from the landing's profiler
split (16-voice holds). The others are our LOOM fork's own six-voice "render" share, both cores, from the fork-only plan
`fm1-loom/docs/superpowers/plans/2026-11-04-engine-cost-vbs.md` (branch `rated-320-eng-vbs`, unit 1, 2026-11-04, **our
fork's voice path and JieLi's compiler** — LLVM became the fork's on 2026-11-10; upstream LOOM's own costs were not
consulted), **converted** to ticks a voice-sample as share × 544.2 / 6. The
conversion is arithmetic on a recorded number, not a measurement of these engines in RESON-8, and layout alone moves
such figures ~2 points.

| engine | ticks a voice-sample | source |
|---|---:|---|
| pulse | **12.1** (kernel 1.23) | [32](32-pm-pulse-landing-2026-11-17.md) §5 |
| PM | **20.9** (kernel 7.53) | same |
| jacquard | 21.3 (converted) | our LOOM fork, 2026-11-04 |
| knit, unison 3 / 5 | 21.8 / 25.5 (converted) | same |
| rayon | 24.1 (converted) | same (after the "ahead" step) |
| bellows | 26.3 (converted) | same |
| trio | 28.3 (converted) | same |
| wheel | 29.5 (converted) | same |
| cz | 29.7 (converted) | same |
| voile | 30.8 (converted) | same |

State and flash, from the sources: cane needs a 3,072 B line slot a voice (`CN_LEN` 1,536 int16, four slots: 12,288 B
of SRAM, which does not fit `VOICE_EXTRA`'s 1,280 B, and is 63 % of today's 19,480 B free SRAM before the 8 KiB
reserve); jacquard's tables are 36,864 B of flash (`WT[9][16][256]`) of ~127 KB free; cz's ~13 KB; voile, rayon, knit,
bellows, trio and wheel are small (`voice_t`'s own `o[16]`/`ex[23]`, or tens of bytes).

**Code-size probe** (pi32v2 LLVM 23.1.5-5, `-target pi32v2 -mcpu=r3 -ffreestanding -ffp-contract=off -Os`, the firmware's
flags; `build/assess/size/pmv.c`): rayon's tine added to PM's shipped `pm_run` (a 14:1 sine on an integer phase, added
while its level is above 1e-4) is **~118 B** of run code plus **18 B** for its per-chunk decay, and 12 B of state
(`pm_t` 60 → 72 B, inside `VOICE_EXTRA`). Its ticks were not measured: *hypothesis* — one more `pm_sin_t` a sample for the
~0.25 s a note's tine lasts, on a kernel whose two sines and feedback cost 7.53.

## 4. The knob-delta tables

### 4a. rayon (counterpart) → PM (ours)

| rayon axis | PM | gap | cost to add (as an appended, 0-is-today knob) | makes PM ⊇ rayon? |
|---|---|---|---|---|
| bright (index, ×velocity) | E1 bright, same law (`e1²·1.25` turns, 0.4+0.6·vel) | none | — | — |
| ratio: 16 ratios 0.5–8 incl. 2/3, 3/4, 5/4, 4/3, √2, 3/2, 7/4, 5/2, 8 | E2: 8 (0.5 1 2 3 3.5 4 5 7) | 9 ratios | **E2 list entries 8..16** appended (indices 0..7 unchanged); data ~100 B, run cost 0 (the caps already bound any ratio). *Measured need*: `clank` (√2) 3.87 | yes, for ratios |
| ratio: detuned 1:1, 0–30 cents (slow beating) | none | beating | the same list (e.g. 1:1 +3, +8, +15, +30 cents); run cost 0. *Need*: no factory preset uses it; the metric cannot see beating — the ear's | yes |
| edge: feedback to 2.04 rad, uncapped | E3: 0..0.45 rad, capped by aliasing | 0.45–2.04 rad (snarl, chaos) | **X3 or X4 "hot"**: scales the ceiling past 0.45; the aliasing caps then read it. Run cost 0. *Measured need*: `hot snarl` 4.20, `snarl stab` 3.89. PM's own header measured the price: −43.5 dB of alias at 0.44 rad, −24 dB at 0.66, chaotic past ~1 rad | yes, if the ear accepts the aliasing it brings |
| tine: a 14:1 partial, velocity-scaled, ~0.25 s | none | the e-piano's bark | **X3 "tine"** (or X4): ~136 B code + 12 B state; ticks a hypothesis (above). *Measured need*: `rayon` 7.66, `mellow ep` 4.48 | yes |
| fall / floor / keyscale | E4 / X1 / X2, same laws | none | — | — |
| no alias caps (rayon aliases at the top) | caps | rayon's top-of-range brightness | not wanted: round 1 chose the caps, and the owner marked the hottest corner "close", not lost | — |

**With the tine, the appended ratios and a hot-edge knob, PM has every rayon axis** and rayon has nothing left but
its aliasing. rayon already reaches all 13 PM presets (worst 1.39 dB): the two are one family. Rule 2 says keep one;
PM is the landed one, cheaper per voice (20.9 against rayon's converted 24.1, round 1's integer-phase gain), and owns
the number.

### 4b. knit (counterpart) → the pulse (ours)

| knit axis | the pulse | gap | cost to add | makes the pulse ⊇ knit? |
|---|---|---|---|---|
| wave: saw → square → 10 % pulse | E1: square → 5 % pulse | the saw half of the morph | an X knob "saw" (0 = today's pulse) — *unmeasured*; the naive saw aliases more than a naive pulse of the same pitch (a *hypothesis*; round 1 heard no difference naive vs band-limited for the pulse only) | needed |
| voices 1–7 (unison, JP-8000 offsets), detune, width (stereo spread) | none | **the pad and the supersaw — the family the landing cut `pulse pad` for** | E2 detune, E3 voices, E4 spread (all 0 = today). State: ~7 phases + gains, ~60–100 B (fits). Ticks: *hypothesis* ≈ n × the naive kernel (1.23) plus a stereo voice path; knit's own recorded cost rose 21.8 → 25.5 from unison 3 to 5. Knit needed a **voice cap** (6, 5 at unison 7): a 16-voice pool at unison 7 is 112 oscillators — measure before promising 16 | needed |
| drift (one voice: a slow wander ±12 cents) | none | | small, in the chunk | — |
| osc 2 ±24 st + level, osc 2 fine | none | intervals and two-oscillator beating | X page (the pulse has none: all four free) | — |
| sub (sine −1 oct), noise | none | | X page; the fits used noise on 4 of 6 | — |
| PolyBLEP band-limiting | naive (round 1: not told apart in 10 blind pairs) | none heard | — | — |
| — | **width down to 5 %** (knit stops at 10 %) | knit lacks it | — | the pulse's one residual vs knit |

**knit reaches every pulse preset** (worst 1.52 dB; 0.46–2.68 untuned), and round 1's ladder already showed the
owner cannot hear the band-limiting knit has and the pulse lacks. So the pulse is, in sound, **a corner of knit** — one
voice, no saw, no unison — plus widths 5–10 %. Read the other way, knit is the pulse grown to do pads, and that growth
is exactly the TODO's "proper pad (detune/unison)". The landing reserved E2..E4 as 0 so they could take it.

### 4c. trio (counterpart) → knit (or the grown pulse of 4b)

| trio axis | knit | gap | cost | superset? |
|---|---|---|---|---|
| 16 wave sets of 3 oscillators (tri, saw, pulse, pitched noise, saw&tri / pulse&saw bitwise AND) | saw/square/pulse, one wave for all | triangle, the AND waves, pitched noise | a wave list; small | — |
| osc 2 and osc 3 at **two independent intervals** ±24 st | unison centre + one osc 2 interval | a second interval: **chords from one key** (`min stab`, `rave stab`, `dub seventh` 3.78–4.82) | one more oscillator at an X-page interval; ticks ≈ one more kernel a voice (*hypothesis*) | closes the gap the fits measured |
| ring (XOR of osc 3's top bit) | none | ring | small run cost; `ring bell` 5.58 is the one trio preset not reached | only if added |
| hard sync (osc 2 to osc 1) | none | sync sweeps (`sync lead` reached 3.20, but the metric cannot see a sync sweep) | a restart and its BLEP, as trio does | only if added |
| detune 0–50 c | detune / unison | none | — | — |
| its own SVF incl. **notch** | voice SVF: lp24, ladder, lp12, hp12, bp12 | notch | a fifth SVF output in the voice path (it would serve every engine) | — |

knit reaches 8 of 14 trio presets at the search floor and **misses none by the negative-control margin**. trio's residuals
are a second interval, ring, sync, the triangle/AND waves and notch: none is a family the owner has asked for, and the
second interval is the only one the metric could show. Licence: our fork's trio is GPL (§1); Felucca's TRIO is MIT.

### 4d. bellows ↔ wheel (neither in either build today)

| | bellows (upstream LOOM, MPL) | wheel (our LOOM fork, GPL; Felucca WHEEL, MIT) |
|---|---|---|
| partials | 6 sine drawbars at 0.5, 1, 2, 3, 4, 6 × | 9 at 0.5, 1, 1.5, 2, 3, 4, 5, 6, 8 × (bellows' six are a subset) |
| registrations | 8 (transistor … church), pedal 16′ 1..8 | 16 + sub/body/top offsets ±8 |
| percussion, key click, drive | none | 2nd/3rd, soft/slow, single trigger; click; drive |
| rotor | depth 1..8 and rate 1..8, continuous | off / slow / fast with spin-up ramps, Doppler folded into partial gains |
| cost | 26.3 (converted) | 29.5 (converted) |

**wheel ⊇ bellows on partials, registrations and articulation**; bellows' only residual is a continuous rotor depth and
rate. At most one organ; if one, wheel's design — and from Felucca's MIT copy, not our fork's GPL one, provenance
permitting. RESON-8 already ships PM's `organ` (marked "ship it" in round 1 against nothing): whether a drawbar organ
earns an engine is the owner's ear on PM `organ` vs an organ preset, not this table's.

## 5. The hypotheses

1. **`trio ⊂ knit`** — **holds in part.** 8/14 reached, none beyond the negative margin; residuals exactly the brief's
   two intervals and ring (and sync, which the metric cannot see), plus the notch. *Not* a strict superset. Moot for the
   build — neither is in RESON-8 — except as the pad engine's design input (4b–4c).
2. **`rayon ⊂ PM`** — **holds once three things are added**: the tine (`rayon` 7.66, `mellow ep` 4.48), feedback past
   0.45 rad (`hot snarl` 4.20, `snarl stab` 3.89) and more ratios (`clank` 3.87, √2). The detuned 1:1 is a real axis
   no factory preset uses. Costed in 4a: ~136 B and 12 B for the tine; list data for the ratios; zero run code for the
   ratios and the hot edge. And the reverse is strict already: **rayon reaches all 13 PM presets** (≤ 1.39). The brief's
   hypothesis named two residuals; there are three (hot feedback).
3. **`pulse ⊂ knit` except aliasing and cost** — **holds, and (a) is not a residual by the owner's own test**: round 1
   could not tell `pulse/naive` from the band-limited rung in ten blind pairs, steady and moving, so aliasing as
   character is a measured property, not a heard family. Two real residuals remain: **widths 5–10 %** (knit stops at 10
   %; round 1 marked the 5 % pulse at C7 "ship it" — against nothing) and **cost**: the pulse's 12.1 ticks a voice is
   recorded; knit's one-voice cost is not (only unison 3, 21.8 converted). Thin residuals both — so the dedup does not
   go "drop the pulse", it goes "the pulse *becomes* knit's superset" (4b), keeping its number, presets and cheap floor.
4. **`bellows × wheel`, at most one, wheel GPL** — **half falsified**: wheel ⊇ bellows except a continuous rotor (4d),
   so "neither contains the other" is wrong; and wheel is GPL only in our fork's copy — Felucca publishes it under MIT.
5. **voile, cane, jacquard, cz have no counterpart** — **holds for vowels and physical models**: the negative controls put
   knit 6.54 and PM 9.68 from voile's `ooh choir`, knit 7.41 from cane's `bowed`, 8.24 from its `temple bell`, and the
   matrix finds nothing near (`pulse → PM bell` 6.65 too). **jacquard is weaker** than "no counterpart": knit has 5 of its
   29 presets within 5 dB and 14 within 7 (preset-level, not fitted) — its residual is scan-envelope motion, which a
   time-averaged spectrum cannot see; unsettled. **cz**: not rendered (separate branch, GPL, its Casio tones unlicensed);
   Felucca's MIT **PHASE** is the phase-distortion family's other source. All of them are additions, behind 1–4.
6. **PM and the pulse internally** — **a partial overlap, as stated, with numbers**: PM reaches the pulse's six at
   2.39–3.62 dB (all at the search's floor: inconclusive, the ear's), the pulse reaches 3 of PM's 13, and **misses
   `pm pad` (7.79) and `bell` (6.65)** — PM owns sine pads and inharmonic partials. The same-role presets are far apart
   as presets (lead 14.1, brass 19.0, bass 23.7, pluck 14.5 dB), which is patch difference, not engine reach. Neither is a
   superset; and once the pulse grows unison (4b), it and PM still divide cleanly: PM the sine/FM/bell side, the pulse
   the oscillator-and-filter side.

## 6. Felucca-Engines

Six engines, MIT, © Leo Kuroshita / Hügelton Instruments, plain C99 **fixed point**, written for a small MCU at 44.1 kHz;
an engine is 8 parameters, a 32-sample control block, `ph[3]` + `s[8]` of voice state (44 B; WHEEL keeps its own
per-part state); several carry their own filter. Its own suite passed here (owner-approved run, `../Felucca-Engines`,
`SANITIZE=0 sh tests/run.sh`): 122 renders equal `tests/golden.txt`; pitch, filter and pole checks hold at 48 and 96 kHz.
Nothing of it was rendered against RESON-8's phrase or timed on the device.

| engine | family | its axes | counterpart here | what it would be for RESON-8 |
|---|---|---|---|---|
| ANALOG | subtractive, 2 osc | wave (saw sqr tri sin PWM, SYNC, SUB), detune, mix, noise, its own SVF (LP/BP/HP) + drive + key-track | knit (no unison); the pulse | a reference for the pulse's growth (sync, sub, tri) — no unison, so not the pad by itself |
| LOFI | chip | chip mode (4/8/1-bit, stepped envelope), pls/tri/saw/noise/32×4-bit wave RAM, duty, crush, sweep, vibrato, arp, tone | the pulse (`chip`) | the chip family's superset on axes (*hypothesis*: not rendered) — an enhancement source for the pulse or a dedup risk, not a free addition |
| TRIO | 3-osc chip/subtractive | §4c | knit | as 4c: residuals thin |
| WHEEL | tonewheel organ | §4d | bellows, PM `organ` | the organ, if one is wanted |
| NOISE | noise / drum / fx | white→pink→brown, impulses, LFSR, metallic register, resonant SVF, drift, crush | **none** (the kit is sampled; no noise engine) | the only new family here besides PD — fx, risers, hats, the synth-drum family round 1 left |
| PHASE | phase distortion | 8 PD waves, alternate wave, detuned/ring second line, sub, sine wavefolder | our LOOM fork's cz (GPL; tones unlicensed) | the PD family under MIT |

What taking any of them would cost is unmeasured: the voice path here is float with its own SVF, envelopes and
character; Felucca's is fixed point with per-engine filters and its own envelope contract, so each is an adaptation
(our fork's trio is that adaptation, and recorded at 28.3 converted ticks a voice, twice the pulse). §6a's reasoning —
an inherited engine leaves nothing to optimise — applies; the MIT licence removes rule 7's objection, not rule 5's.

### 6b. Heard, 2026-11-21 — LOFI's and WHEEL's five, blind

Ten pairs, one gesture each: `tools/fe_render` plays their patch through their own engine, `tools/render_par` plays
our named nearest on the same events, both dry and centred at 44.1 kHz, one loudness a pair (sounding-frame RMS,
peaks at -1 dBFS), A/B in a random order, one A = B control a page. Pages and keys: `build/felucca/`; the round is
the design.

Both controls were marked **no difference, either**: no false differences in two rows (a control's "either" is
the harness answering, not a place for anyone's sound). **Nine of the ten real pairs
were heard as different.**

| the gesture | theirs | ours | rather play |
|---|---|---|---|
| a chip lead line | LOFI PULSE LD | pulse lead | either |
| a bass riff | LOFI WAVE BASS | pulse bass | **theirs** |
| an 8th-note arpeggio | LOFI ARP 8BIT | chip | either |
| a soft lead, long notes | LOFI WAVE LEAD | pulse lead | **ours** |
| one note, stepped decay | LOFI STEP LEAD | chip | either |
| a held four-note chord | WHEEL FULL ORGAN | PM organ | either |
| staccato comp chords | WHEEL JAZZ PERC | PM organ | **ours** |
| a chord walk | WHEEL GOSPEL | PM organ | **ours** |
| a lyrical line | WHEEL SOFT FLUTE | hybrid flute | either |
| the chord at its loudest | WHEEL ROCK DRIVE | PM organ | either |

**How "either" is to be read**: in these rounds "either" is not indifference and not "no
preference recorded" — it means **both sounds could have their place**. (The page's preference question is now
**Keep — none, A, B or both**, asked only after a difference is heard, so this "either" no longer exists as a mark;
these seven were taken under the older one.) The owner said so after this round's marks
were read as though "either" were a tie. So the six "either" rows are evidence *for* keeping both sides, not a
verdict against theirs, and no count of wins should be made from them.

Read that way: **nine of ten pairs were heard as different and six were marked "both have a place"**, which argues
neither for replacing one of ours with one of theirs nor against taking theirs beside ours. The two outright calls
are small and pointed: LOFI's `WAVE BASS` (their CHIP 1 = 4 bits at **half rate**, a triangle) was preferred to
our pulse bass, and PM `organ` was preferred to
WHEEL's two percussion registrations. One caveat on the last: their patches' **FX sends** (GOSPEL's chorus, ROCK
DRIVE's distortion) are host effects the round does not render, so their side was the drier one — that a driver is
part of the sound is not heard here.

**Re-marked the same day, on the page's new marks** (Different?, then **Keep none/A/B/both**): the LOFI page came
back `00 yes both, 01 yes both, 02 no -, 03 yes both, 04 yes both, 05 yes both` — every pair heard as different and
**every one kept on both sides**, the control clean. The owner's verdict with it: **drop WHEEL; LOFI stays.**

**A third page the same evening, pre-spike, sharpened which of its sounds.** `build/chip-quick/` put five LOFI patches
and two more of our chip presets in the same gestures — `00 yes B, 01 yes B, 02 yes both, 03 yes both, 04 no -,
05 yes B, 06 yes B, 07 yes both`, i.e. LOFI's side kept outright in three rows and on both sides in three, our side
alone in one:

| row | ours | theirs | kept |
|---|---|---|---|
| `WAVE BASS` | `chip` | LOFI 4-bit half-rate triangle | **theirs** |
| `WAVE BASS` | `pulse bass` | the same | **theirs** |
| `PULSE LD` | PM `digital` | LOFI 4-bit pulse | **theirs** |
| `WAVE LEAD` | `chip` | LOFI wave RAM | **ours** |
| `PULSE LD` | `chip` | LOFI 4-bit pulse | both |
| `ARP 8BIT` | `chip` | LOFI 8-bit pulse | both |
| `STEP LEAD` | `chip` | LOFI stepped envelope | both |

**The spike's rounds, the same evening** (record [41](41-chip-section-spike-2026-11-21.md)): their engine against
**our float transcription of their whole path** (`faithful`) and against **our section on the pulse** (`section`),
five patches each. Four of five were not told apart on either page; the fifth is `STEP LEAD` on both, where their
stepped envelope won — the one thing neither candidate takes. So the character survives either way; what separates the
two is features and shape, not fidelity, and the cost is known on the unit (5.03 ticks a sample for the float path,
7.24 for the section, against a whole pulse voice's 12.1).

Read: what wins is **the decimator and the quantiser** (half rate, four bits) — not the wave RAM, whose lead our
`chip` beat, and not the stepped envelope, which was a "both" and is the one motion the chip section deliberately
leaves out. So the sound is wanted, in a shape the spike can aim at; *which engine or section delivers it* is
still the spike's question, and no row here is a comparison through our voice path (§6b's limits stand).

So the Felucca question is answered, and it was answered by the row that could not be heard properly before: WHEEL's
registrations (JAZZ PERC, GOSPEL) lost to PM `organ` even without their FX, and with the round's caveat on their side
the owner still dropped it. LOFI's five sounds all have a place beside ours, which is not yet a decision about form:
nothing of LOFI is in our voice path and the "keep both" is a judgement of the sounds, not of a port.

What it does not settle (design §5): no search was run, so "ours" is our named nearest patch and not our best fit;
nothing was measured on a unit; and their in-engine vibrato, arpeggio and rotor stay on while ours are set in the
events.

**Afterword, 2026-11-21: the form question is closed, and LOFI is in the firmware.** It ships as **engine 5 `lofi`**
— the chip kernel the spike measured, promoted into `app/dsp/lofi.h`, their one-pole TONE with it, their five patches
as presets, and their `STEP` as their own model (the staircase owns the amplitude; our ADSR is a gate) — and
`pulse · chip` retired with it ([record 42](42-lofi-engine-landing-2026-11-21.md)). What this section read as the
reason still is: the decimator and the quantiser win, and both are that kernel now. The numbers — the kernel's ticks
against the spike's rungs, the voice-level cases, the STEP round — are record 42's, not this record's; nothing else of
theirs is in the tree.

## 7. Verdicts

"Port" below means what §1.3 says: a fresh engine of that topology, the source a render reference — a literal port
reverses §11.7 and is the owner's call. Confidence is in the verdict, not in a sound no one has heard.

| engine | verdict | evidence | confidence | licence / budget consequence |
|---|---|---|---|---|
| **MIDI** (0) | **keep** | a track type, no synthesis; nothing to compare | high | none |
| **kit** (1) | **keep** | not assessed against a drum synth; the synth-drum family is open (Felucca NOISE, a modal bank) | high (keep); the family is open | none |
| **hybrid** (2) | **keep** | round 1: the grand and nylon beat PM on all four rows; no other engine comes within 7.45 dB of `grand` in the matrix (knit `clav`), 8.83 (cane) | high | none |
| **PM** (3) | **keep as is** (was *enhance*, before §8a). The tine, the hot edge and the extra ratios stay costed in §4a, unbuilt, until a sound asks for them | rayon ⊇ PM (13/13 ≤ 1.39 dB; **row 09: no difference heard**); PM misses five rayon presets on exactly those three axes — and on all four rows that test them (13, 08, 06, 12) the owner **heard a difference and chose "either"** | medium-high | none spent |
| **pulse** (4) | **keep, and grow it into the subtractive / pad engine**: E2 detune, E3 voices (unison), E4 spread; an X page with **a second (and third) oscillator at its own interval** and **ring**, which the owner preferred in trio (rows 14, 07), then the saw half of the morph, sub, noise; band-limiting as a ladder rung, not assumed either way | knit reaches all six pulse presets (≤ 1.52); row 10: knit's fit of the `reed` **not told apart**; rows 03 and 05 split — the naive pulse preferred on the lead, knit on the chip; the pad the landing cut needs knit's unison | medium | MPL, own code; state ~100 B (fits); a voice cap may be needed (knit's was 6); keeps engine 4, its six presets, and the bands' projects |
| knit (upstream LOOM) | **do not port**; its axes go into the pulse (row above) | knit ⊇ pulse except 5–10 % widths; two engines on one family is rule 2's defect | medium | NuSaw (MIT) is the unison's reference if wanted |
| rayon (upstream LOOM) | **drop** (do not port) | one family with PM, both ways (§4a); PM is cheaper and landed | high on the metric, medium overall (the tine and hot edge must be heard on PM) | none |
| trio (our LOOM fork, GPL; Felucca, MIT) | **drop** as an engine; **its two preferred residuals — chords from one key and ring — become the grown pulse's knobs** | knit reaches 8/14 at the metric's floor, but the owner **preferred trio** on `min stab` (two intervals, row 14) and `ring bell` (row 07); `hoover` and `sync lead` heard different, "either" | medium | our fork's copy GPL: out; the knobs are written fresh. Felucca's MIT — provenance first, if it is ever used as a reference |
| bellows (upstream LOOM) | **do not port**; if an organ is wanted, a wheel-design engine | wheel ⊇ bellows except a continuous rotor (§4d); PM `organ` exists | medium | — |
| wheel (our LOOM fork, GPL, removed `7ff7045`; Felucca WHEEL, MIT) | **hold** — an addition only if the owner wants an organ beyond PM's | no counterpart but PM `organ` (not fitted); converted cost 29.5 | low | MIT via Felucca, provenance permitting |
| cane (upstream LOOM, Braids MIT) | **do not port**; its bell/mallet/drum go to round 2's modal bank, its pluck/bow stay the hybrid's or a later waveguide's | not reached (knit 8.24 bell, 7.41 bowed); 3,072 B a voice does not fit `VOICE_EXTRA` | high (do not port), the family open | 12,288 B of SRAM for four voices: refused by budget, not licence |
| voile (upstream LOOM, Braids MIT) | **the strongest addition**, as a fresh formant spike (a round of its own, voile as render reference) | no engine comes near a vowel (knit 6.54, PM 9.68); round 1 named vocal the family no spike won | medium | MIT if Braids' code is used; converted 30.8 ticks — 2.5× the pulse; the spike must find its floor |
| jacquard (upstream LOOM) | **hold** — an addition, behind voile | its motion is what the metric cannot see; 36,864 B of flash (29 % of the free slot) | low | MPL |
| cz (our LOOM fork, branch `rated-320-cz`, GPL) | **drop**; the PD family, if wanted, from Felucca's MIT PHASE or fresh | GPL, and its tones (Casio's) carry no licence; not rendered | high (cz), low (the family) | GPL: out unless the owner reverses 2026-11-17 |
| Felucca ANALOG / LOFI / TRIO | **reference only** — inputs to the pulse's growth (sync, sub, triangle, chip modes) | they overlap the pulse and knit (§6) | low (not rendered) | MIT |
| Felucca NOISE | **hold, worth a spike** — the one new family besides vocal and PD | nothing in the build makes noise as a voice | low | MIT |
| Felucca PHASE | **hold** — the PD family's MIT source | not rendered | low | MIT |

## 8. The owner's blind round (~30 minutes)

Built and ready, not heard: **`build/assess/listen/index.html`** (`scripts/make_listen.py`), **17 rows**, A and B in a
random order (`key.json` — not to be opened first), one gain a pair matching the sounding frames' RMS, peaks under
−1 dBFS. Each row is a target preset against the other engine's best fit (§3a), on the common phrase (three notes and a
held chord, at the preset's own octave). Two questions a row: *a difference?* and *which would you rather play?* (the
artificial axis set aside, as round 1's owner note asked). About 90 s a row.

| row | pair | answers |
|---|---|---|
| 13 | rayon `mellow ep` vs PM fitted (4.48) | is the tine the e-piano? (H2) |
| 08 | rayon `rayon` vs PM (7.66) | the tine at 70 (H2) |
| 06 | rayon `hot snarl` vs PM (4.20) | is feedback past 0.45 rad a family? (H2) |
| 12 | rayon `clank` vs PM (3.87) | √2 + edge + tine (H2) |
| 02 | rayon `glass bell` vs PM (2.52) | control: reached — should be "no" or "either" |
| 09 | PM `e-piano` vs rayon fitted (0.87) | the other way: is rayon ⊇ PM by ear? |
| 10 | pulse `reed` vs knit fitted (0.41) | the owner's favourite, band-limited or not (H3) |
| 05 | pulse `chip` vs knit (1.28) | aliasing as character, on the chip (H3) |
| 03 | pulse `pulse lead` vs knit (1.01) | (H3) |
| 14 | trio `min stab` vs knit (3.78) | two intervals from one key (H1) |
| 07 | trio `ring bell` vs knit (5.58) | ring: expected "yes, trio" (H1) |
| 15 | trio `hoover` vs knit (2.06) | a reached one (H1) |
| 01 | trio `sync lead` vs knit (3.20) | hard sync — the metric's blind spot (H1) |
| 11 | pulse `pulse bass` vs PM fitted (3.04) | H6 |
| 00 | PM `e-bass` vs the pulse fitted (2.48) | H6 |
| 04, 16 | the same render twice | how often "a difference" is marked where there is none |

**What it cannot answer:** the narrow pulse below 10 % (knit cannot play it, so there is no pair; a row of the pulse
at width 0.05 vs 0.10 at C6 would ask whether that residual is real), and anything about PM *with* a tine or a hot edge,
which does not exist yet. A second, short round belongs to each enhancement's change (§9), at C2, C4 and C6, as round
1's ladder did.

## 8a. The owner's marks (2026-11-18)

Seventeen rows, decoded against `key.json` (marks in `build/assess/listen/marks.json`). **Both A = B controls: no
difference** — no false alarms, so a "yes" below is a heard difference. A caveat on reading "yes": each pair differs by
the whole fit (none of the fits is exact), not only by the axis the row is about; **"rather" is what decides**.

| row | pair | difference | rather play |
|---|---|---|---|
| 04, 16 | the same render twice (controls) | no, no | either |
| 13 | rayon `mellow ep` vs PM fitted (the tine) | yes | either |
| 08 | rayon `rayon` vs PM (the tine at 70) | yes | either |
| 06 | rayon `hot snarl` vs PM (feedback past 0.45 rad) | yes | either |
| 12 | rayon `clank` vs PM (√2, edge, tine) | yes | either |
| 02 | rayon `glass bell` vs PM (reached, 2.52) | yes | either |
| 09 | PM `e-piano` vs rayon fitted | **no** | either |
| 10 | pulse `reed` vs knit fitted (0.41) | **no** | either |
| 03 | pulse `pulse lead` vs knit fitted | yes | **the pulse** |
| 05 | pulse `chip` vs knit fitted | yes | **knit** |
| 14 | trio `min stab` vs knit (two intervals) | yes | **trio** |
| 07 | trio `ring bell` vs knit (ring) | yes | **trio** |
| 15 | trio `hoover` vs knit | yes | either |
| 01 | trio `sync lead` vs knit (sync) | yes | either |
| 11 | pulse `pulse bass` vs PM fitted | yes | either |
| 00 | PM `e-bass` vs the pulse fitted | yes | either |

What it settles, by the value rules:

- **H2, rayon ⊂ PM: PM needs nothing from rayon now.** The tine, the hot edge and the √2 ratio are audible (four
  rows, all "yes") and **not preferred** (all "either"): residuals the ear finds but does not want are not, under rule 4,
  "real to the owner". rayon ⊇ PM held by ear too (row 09). Steps 2–4 of §9 are withdrawn; the costs in §4a stay on
  record for the day a sound asks for them.
- **H3, the pulse ⊂ knit: holds, and the aliasing question is split, not closed.** The owner's favourite, the `reed`,
  could not be told from a band-limited knit (row 10). On the lead the naive pulse was preferred, on the chip knit was —
  but the knit fits there used a saw and noise, not only band-limiting, so neither row isolates aliasing. The pulse's
  growth keeps naive vs band-limited as a ladder pair, judged per register as round 1 did.
- **H1, trio ⊂ knit: does not hold where it matters.** Two of trio's residuals were **preferred** — the second interval
  (`min stab`) and ring (`ring bell`). Those are families real to the owner (rule 4), and both are small, nameable
  axes (rule 3): they go into the pulse's growth as knobs, not into a trio engine.
- **H6, PM and the pulse: a partial overlap, confirmed.** Different on both rows, "either" on both: neither engine
  replaces the other on bass, and the round found no reason to merge them.

## 9. Recommended order — one reviewable change each

0. **The owner's round (§8)** — done, 2026-11-18 (§8a). It withdrew steps 2–4.
1. **The shared voice path** — already commissioned and next ([TODO](TODO.md)): it is most of every voice's cost (PM
   20.9 against a 7.53 kernel, the pulse 12.1 against 1.23), so every number below moves after it. Measure the
   engines' 16-voice holds before and after, as its plan says.
2. ~~**PM's ratios** (E2 list entries appended; data only). `dsp_hash` unchanged for indices 0..7; the caps' aliasing
   test (`spike_test`) extended to the new ratios; one blind pair (`clank`-like √2 bell at C4/C6).~~ *withdrawn: heard, not preferred (§8a)*
3. ~~**PM's tine** (X3). Device: `XY_BENCH` kernel ticks with the tine sounding and not (three runs, `hw_bench.py --reps
   64`); 16 PM voices with tines struck on every note (load, peak, dropouts); `dsp_hash` with the knob at 0 equal. Blind:
   `e-piano` with and without, C2/C4/C6.~~ *withdrawn: heard, not preferred (§8a)*
4. ~~**PM's hot edge** (X4). Device cost ~0 by construction (check it); the decision is the ear's on the aliasing it buys —
   a ladder pair against the 0.45 ceiling.~~ *withdrawn: heard, not preferred (§8a)*
5. **The pulse's growth: a design first** (the pad, with trio's second interval and ring from §8a). The ladder: unison at 1/3/5/7 voices, naive vs band-limited saw
   (the naive saw is the open question), ±spread. Device: kernel ticks per voice count, **16 voices at unison 7**
   (load, peak, slowest block, dropouts) and whether a per-engine cap is needed and how it steals; the session song
   within layout noise. A blind pad against knit's `dusty pad` / `ensemble` renders (our LOOM fork's, labelled), and against PM `pm pad`.
6. **Round 2, the modal bank** (already next in the TODO) — takes cane's bell/mallet/drum; cane itself stays out.
7. **A vocal round** — a fresh formant spike, voile as the reference; the first addition after the dedups.
8. Only on the owner's word: an organ (wheel's design), PD, NOISE — after the provenance question (§10.2).

Before believing any of it on a unit: the kernel's device ticks (three `XY_BENCH` runs), the whole voice from the
profiler split, 16 voices held and as chords (load, peak), the session song's `aud all` mean against `main` (≈2 points
of layout noise), **zero dropouts and no guard trips**, and the cap's behaviour where one exists. Host instructions and
these host renders establish nothing about the device.

## 10. What is still open — what this record could not settle

1. **The ear has judged the pairs, not the changes.** §8a heard fits against targets; nothing in §7 has been built
   and heard.  The metric (§2b) cannot see beating, inharmonic
   placement within a band, sync or aliasing as texture; it found the tine, the hot edge and the second interval, and
   is silent on the rest.
2. **Provenance of trio and wheel.** Our LOOM fork's copies say GPL-3.0-only, © Kerem Kilic with portions © Leo Kuroshita; Felucca-Engines
   says MIT, © Leo Kuroshita, "Felucca's own design", and shares most lines with them (224/292, 144/220). Which came
   first, and whether the lines not shared are Melodee's, is a question for the authors. Until it is answered, take
   nothing from either copy. Felucca-Engines' other four engines are single-source MIT.
3. **The rule against reviving LOOM engines** (§11.7) stands; this record proposes no port. If the owner wants
   "replace (port)" literally, that is a reversal to make explicitly.
4. **Unmeasured costs:** knit at one voice; the tine's ticks; unison on the naive pulse; voile, wheel, PHASE or NOISE in
   RESON-8's voice path at all. The figures from our LOOM fork are converted, from another voice path and compiler.
5. **The narrow pulse (5–10 %)** — the pulse's one residual against knit — has no comparison to judge it by.
6. **jacquard's scan motion** and **cz/PHASE** were not fitted; their places in §7 are by axis and budget, not by
   measurement.
7. **The search is not exhaustive**: its floor is 2.6–3.6 dB on an engine's own presets. A better optimiser would lower
   every "reached" figure; it would not raise a miss.

## 11. Decided by the owner (2026-11-18), and what stays open

- **Enhance existing engines; port none.** The rule of 2026-11-17 stands. PM is kept as it is; **the pulse grows into
  the pad engine** (§7, §9 step 5); **presets may be tuned** by ear — which ones is not chosen.
- **Open to fresh spikes**, not committed: a **vocal/formant** voice, a **drawbar organ**, a **phase-distortion**
  voice — each written fresh, the LOOM and Felucca engines as render references only.
- **Left open on purpose**, for a later decision: everything in §10, kept current in [the to-do list](TODO.md)'s
  decisions.

