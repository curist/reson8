<!-- SPDX-License-Identifier: MPL-2.0 -->
# 46 — h1's engines: are they different, can ours make them, and how they would come in

**Status:** record, 2026-11-25. Analysis and two listening steps; no firmware, preset, tool or flash change, nothing
installed. It asks whether [h1](https://github.com/jakehandy/h1) (handy-1, Jake Handy's FM-1 firmware, MIT, `../h1` at
`c7734d9`, 0.3.2) has sounds RESON-8 lacks, whether RESON-8's engines can already make them, and how the ones worth
taking would fit. **Decided by the owner the same day (§8):** one new engine, `h1`, carrying h1's instruments. The
working files are git-ignored under `build/xset-20261125T050204Z/` (renders, `xset.json`, `reach-h1/reach.jsonl`, the
scripts under `scripts/`) and `build/h1-round/` (the blind page and its key).

**[34](34-engine-port-assessment.md) §11's "port none" does not apply here**: that rule came from
LOOM's, Felucca's and Melodee's context. h1's engines may be ported where that is the cleaner architecture; they are
still judged by distinctness, by ear, and by cost.

## 1. What h1 is

One portable C99 core (`core/`, single-precision float, no libc, no malloc) under three ports: the device on fm1-base
(`app/`), a host script runner (`port/host/`) and WebAssembly for the browser simulator (`port/rfm1/`). Sixteen
instruments, each an `InstDef` — a name, four knob names, eight algorithms (LAVA nine), and `block` (once per 32
frames), `note`, `render` (one voice), an optional `post` (the instrument's mix) and `draw`, sound and picture in the
same file. Eight voices in all, shared by every instrument; one effects chain (tone, echo, space, a limiter); the second
core takes every other voice, which `render` allows because it writes only its own voice and buffer.

| Instrument | Sound | Instrument | Sound |
|---|---|---|---|
| COZY | lo-fi keys: FM tines and reeds, felted bars, a record's wow and dust | TWANG | Karplus-Strong strings fed recorded plucks (`core/str.h`) |
| ORBIT | space synths: filtered pulses, pitched noise, risers | LAVA | a wavefolder before a filter: bass |
| KOI | a four-mode struck bar with a noise strike and a beating twin | KNOT | four additive partials, stretched and cross-modulated |
| HAUNT | drifting sines, noise band-passed at the pitch, two formants | INK | a gliding lead with vibrato and breath |
| TIDE | detuned saws, a slow filter, a sub, swells | BARD | recordings: lute, harp, gurdy, shawm, organ over a drone |
| PIP | chiptune: pulse, stepped triangle, wave RAM, noise | TURBO | eighties polysynth, FM keys, slap, brass, tape-warped |
| BONK | a synthesised twelve-drum kit | TILT | electronic kits, 8-bit first |
| URCHIN | two modulators crossfading under one carrier, eight wirings | PLUNK | recorded hits (ADPCM) |

The recordings (BARD, TWANG, PLUNK) are CC0 (`docs/SAMPLES.md` there): 162,048 B of µ-law and 25,692 B of ADPCM.

## 2. Another session's findings, checked

An earlier session measured h1's cost and distinctness. Checked here:

- **Reproduced:** h1's 129 settings at 45 / **152** / 308 host instructions a voice-sample (min / median / max, one
  voice, FX excluded); RESON-8's engines alone 13.7 / 29.6 / 51.7 / 75.7 / 114.8 (pulse, lofi, PM, frames, hybrid held:
  `tests/host/eng_bench.sh`, rerun); h1's CPU guard at 88 % (`core/synth.c:202`), its PERF readout on CC 119, its image
  526,284 B; the host port's `_POSIX_C_SOURCE 199309L` breaking `snprintf` on macOS (`port/host/main.c:15`).
- **The device factor ×0.13 ticks a host instruction** holds for arithmetic (`build/hw_bench.json`: 0.11–0.17), not for
  memory-bound code (a copy is ~1.0), so BARD's sample reads and TWANG's delay lines would be dearer than it says.
- **Corrections.** (1) A ported engine pays RESON-8's voice path too, ~60–70 instructions over the engine alone, so
  h1's median would land near 220 and BARD near 370, unless h1's in-engine filter stands in for ours. (2) RESON-8 plays
  sixteen voices, h1 eight; scaled on the device's own figures (frames, a 154 path, 48 % for sixteen; the hybrid, 158–185,
  58 %), h1's median would sit near 68 % and BARD beyond 100 %, so a dear instrument needs a voice cap. (3) Its
  distinctness table set h1's renders (one phrase for all) beside RESON-8's role renders (a phrase per preset) and never
  measured h1 *against* RESON-8 — §3 does. (4) BARD, TWANG and PLUNK do not fit: 188 KB of recordings against ~68 KB free
  in the image plus 5 unclaimed sectors ([40](40-flash-map.md)), and 64 KB of string lines
  (`ks_line[8][2][1024]` floats) against ~27 KB of free SRAM.

## 3. Head to head: the same phrase, both sides dry

RESON-8's 68 presets through `tools/preset_scripts.c`'s dry phrase (C4 E4 G4 at velocity 100, 260 ms on, 40 off, then
C4 E4 G4 B4 held 1,300 ms, 1,000 ms of tail; the full voice path, no sends; basses an octave down), rendered fresh
(`tools/render_presets.sh --roles`). h1's 129 algorithms through the same notes, velocity and timing over MIDI, at their
default knobs and envelopes, ECHO and SPACE off, TONE flat, each instrument's `post` in (`scripts/h1dry.c`). Mono, 16-bit,
44.1 kHz. The distance is `tools/preset_distance.py`'s, the one RESON-8's twin rule (3.0 dB) uses.

**A fairness fix.** h1's limiter was holding a dozen chords at −4.2 dBFS; RESON-8's dry path has none. h1 rendered again
with every instrument at volume 50 (−12 dB) keeps it out (top peak −11.4 dBFS). Nearest distances moved by a median 0.00
dB, at most 1.87 (URCHIN BASS). The figures below are that second render.

| h1 group | sounds | nearest RESON-8 preset: median | closest |
|---|---:|---:|---:|
| KOI, KNOT | 16 | 13.17 | 7.92 |
| HAUNT | 8 | 16.35 | 14.30 |
| TIDE, TURBO, ORBIT, LAVA, INK | 41 | 10.00 | 4.95 |
| URCHIN, COZY | 16 | 10.93 | 5.64 |
| PIP | 8 | 5.70 | 4.46 |
| BONK, TILT (no kit among the 68) | 16 | 13.28 | 7.65 |
| BARD, TWANG, PLUNK | 24 | 11.31 | 6.56 |

**No h1 sound twins a RESON-8 preset;** the nearest is PIP LEAP against lofi `sq 50`, 4.46 dB; 12 of 129 are under 6.5.
The method checks out: inside RESON-8 the same run gives its usual figures (nearest median 5.54, six twins), and the
render lengths differ by 448 frames. What stays uneven: the octave (RESON-8 drops its basses, h1 leaves the register to
the instrument), and the metric's blind spots — beating, detune, inharmonic partials inside a band, aliasing as a texture
([34](34-engine-port-assessment.md) §2b) — which all make sounds look *closer*, so the distances are a lower bound.

**What it cannot say.** It compares one setting with one setting. Split, RESON-8's neighbours share an envelope habit (the
envelope half of their nearest distance a median 0.42 dB) that h1's defaults do not (2.55), and h1's default knobs can sit
far from our nearest family: TIDE MOON's filter is nearly shut by default, 16 dB from our saw pads on the spectrum, while
TURBO CRUISE is 2.8 from `supersaw` on it. Far from our presets is not the same as out of our engines' reach.

## 4. The reach fit, and why it decides nothing

`build/assess/scripts/fit.py`'s method ([34](34-engine-port-assessment.md) §2b), rebuilt for dry targets
(`scripts/fitsrv.c`: `dry()` as a server, the octave searched instead of dropped; matches `preset_scripts`' render to an
LSB, distance 0.0004; `scripts/reach.py`): per target and engine (pulse, PM, lofi, frames), starts at every factory preset
of the engine and every octave, 30 random points, then three passes of coordinate descent over E1..E4, X1..X4, the amp
ADSR, cutoff, resonance, filter envelope amount, filter type, filter decay and the octave; ~400–640 renders each.

| Controls | Expected | Reached |
|---|---|---|
| a preset refit onto its own engine, itself excluded as a start (supersaw, pulse bass, e-piano, bell, sq 50, wave bass, vowel pad, growl) | near | 0.26–2.40, pulse bass 5.00 |
| the hybrid's grand, nylon, trumpet, violin onto each of the four | far | **2.47** (grand by pulse) … 7.14 |

**The fit imitates what it cannot make.** With the envelope and the filter free, an engine matches the metric's two
summaries — a time-averaged spectrum and a loudness curve — without the sound: pulse "reaches" the grand at 2.47 dB.
A time-resolved distance (a 48-band log spectrogram, frame by frame, `scripts/m2.py`) does not separate them either:
refits of our own presets score up to 5.44, the violin imitated by pulse 2.98. And on h1 the fit came close nearly
everywhere, including where nothing of ours is expected to reach (per-instrument medians: KOI 3.31, KNOT 3.02, HAUNT
3.97; TIDE 2.65, TURBO 2.46, PIP 1.64, LAVA 2.66, ORBIT 3.27, URCHIN 3.03, COZY 3.58). The numbers choose only the
challenger: for each h1 sound, the closest imitation our engines produced.

## 5. The blind round (`build/h1-round/`)

Sixteen rows on `tools/pad_ladder.html`: for each instrument whose fate was open (TIDE, TURBO, ORBIT, LAVA, URCHIN, COZY,
PIP — KOI, KNOT and HAUNT were already agreed), the two sounds whose imitation came nearest, h1 against that imitation,
one loudness, A and B shuffled; two A = B controls. Questions: different? then keep (none, A, B, both). The rule, stated
before the marks: an instrument whose h1 side is heard as different from its closest imitations and kept (A, B or both
naming it) is beyond our engines.

The owner's marks: `00 yes B, 01 yes both, 02 yes both, 03 yes both, 04 no -, 05 yes B, 06 no -, 07 no -, 08 yes both,
09 yes A, 10 yes both, 11 yes both, 12 yes both, 13 yes both, 14 yes both, 15 yes A`. **Both controls clean** (04, 07).

| Instrument | Rows (h1 against the imitation) | Different | Kept | Verdict |
|---|---|---|---|---|
| TIDE | comet (frames 1.99), fog (pulse 1.91) | yes, yes | both, both | beyond ours |
| TURBO | brass (lofi 1.69), cruise (PM 2.03) | yes, yes | both, both | beyond ours |
| PIP | pulse (PM 1.33), triad (pulse 1.43) | yes, yes | both, both | beyond ours |
| LAVA | growl (pulse 1.92), hoover (PM 2.34) | yes, yes | **h1**, both | beyond ours |
| ORBIT | hole (pulse 1.80), drift (frames 2.40) | yes, yes | ours, both | split |
| URCHIN | brass (frames 2.82), chaos (PM 2.05) | **no**, yes | —, both | split |
| COZY | reed (pulse 1.87), tape (frames 1.77) | yes, yes | ours, ours | ours suffice |

Thirteen of fourteen pairs were told apart, even against the closest imitations found. Twelve imitations were kept
(rows 00–03, 05, 08, 10–15): new sounds for pulse, PM, lofi and frames, data only, their parameters in
`reach-h1/reach.jsonl`.

## 6. Cost

h1's sound code is small: 88–171 lines an instrument (the part between `---- sound` and `---- picture`). Its cost on the
host, a voice-sample, the median of its algorithms (the other session's table, §2): PIP **56**, URCHIN 115, TIDE 127,
TURBO 142, KOI 153, LAVA 154, KNOT 165, ORBIT 174, HAUNT 185 — above RESON-8's pulse and lofi paths (83, 91) and in
frames' and the hybrid's range (154, 158) except PIP. Before any device figure: plus our voice path, and sixteen voices
(§2). Nothing here was measured on a unit.

## 7. How h1's code would come in

**Per-track state.** h1 has one of each instrument; RESON-8's eight tracks may play the same engine with different
settings. An instrument's per-block settings (`K`, `N`, `V`…) are rewritten by `block()`, which h1's LAYERS mode already
calls again per part with `Blk.step` 0, so an adapter can call it per track. What persists across blocks cannot be
shared:

- **Filters on the instrument's mix:** KOI `sink_l/r` (SINK), COZY `lp_l/r`, `pop_*`, `hiss_lp`, `radio_s`, PIP
  `cr_acc/l/r` (CRUNCH), TWANG `dc_y`, BARD `drone_f`, `drone_s`, `drone_lv` (a drone of the instrument's, not a note's).
- **Memory across notes:** INK `ink_last` (where a slide starts), BONK and TILT `hat_gen` (the closed hat choking the
  open one).
- **Free-running clocks:** `wow_ph`, `trem_ph`, `wob_ph`, `pwm_ph`, `spin_ph`, `hum_ph`… — shared phases, mostly
  harmless.

The fix is mechanical: each file's sound-side statics into one struct, one copy a track. Picture-only state (`sounding`,
`ink_pitch`) goes with the pictures.

**One engine or several.** An engine per family (*A*) was cleaner at two engines (a modal one and an air one, named
`hang` and `howl` for a while); once §5 put TIDE, TURBO, PIP and LAVA beyond our engines too, it became six to ten
permanent engine numbers, each with its own pages, knob names, glide row and presets. One engine (*B*) costs one number
and one integration, keeps h1's instrument files close to upstream for its later releases, and needs two mechanisms that
RESON-8 already has the shape of:

- **Knob names that follow the instrument:** `tp_info_par` already names a kit key's knobs from its model
  (`dknob_of`); the `h1` engine's E1..E4 would take the instrument's four names, ranges and defaults the same way. Two call
  sites still name knobs by engine alone (`app/pages.c:1774`, `app/host.c:961`); the other 35 use `tp_info_par`.
- **Browsing:** PRESET steps "the next sound of the track's own engine" (`app/ui.c:583`); under `h1` it would step within
  the current instrument, so a track walks eight sounds, not eighty.

**A correction.** Earlier in the session INK was set aside as needing portamento. RESON-8 has it: `TP_PORTA`, the
sound's glide on the Play page (`app/dsp/synth.c:916`, 1200). INK's slide maps there; INK is open, not blocked.

## 8. Decided by the owner (2026-11-25)

- **Plan B: one new engine, `h1`.** X1 the instrument, X2 its algorithm, E1..E4 the instrument's four knobs, named per
  instrument; **changing X1 resets E1..E4 to the new instrument's defaults** (as a preset load does). X3, X4 spare. h1's
  envelope, LFO and volume become the track's own ADSR, LFO and mixer.
- **In:** KOI, KNOT, HAUNT (agreed before the round), TIDE, TURBO, PIP, LAVA (§5).
- **Open:** ORBIT and URCHIN (a second round on their other six sounds each, under 20 rows); COZY's struck sounds
  (FELT, VIBES, TOY: the round heard only REED and TAPE, where our imitations were kept); INK (§7's correction); BONK and
  TILT against drumline, not yet compared.
- **Out:** COZY's REED and TAPE as h1 code (the imitations come in as presets instead); BARD, TWANG and PLUNK (flash and
  SRAM, §2).
- **The twelve kept imitations** come in as presets on pulse, PM, lofi and frames.

## 9. Next

1. The ORBIT and URCHIN round, the same harness (`scripts/xround.py`).
2. The `h1` engine's design: the adapter (`block`/`note`/`render`/`post` on RESON-8's voice and chunk, 64 frames against
   h1's 32), the per-track state, the knob table and its reset, PRESET within an instrument, h1's licence notice kept with
   its files, acceptance byte-equal to h1's own host renders before any ear, then the cost on the unit (sixteen voices,
   the guard) before a voice cap is chosen.
3. The kept imitations as factory presets, through the TWIN gate.

## 10. The last three, decided (2026-12-12)

The open list §8 left — INK, BONK, TILT — closed on the owner's ear and on cost. Two measurements carry it: h1's own
cost, taken on one harness with the six ported instruments beside them, and one listening round for INK.

**Cost** (`tools/h1_cost.py`: h1's own code from `tests/host/h1_ref`, the unported files out of the pin, host
instructions a voice-sample, `render` alone, best of three; the instrument's whole engine is 5–7 above it, its envelope
and mix):

| h1 instrument | median | over its algorithms | | h1 instrument | median |
|---|---:|---|---|---|---:|
| PIP *(ported)* | 34 | 17–61 | | LAVA *(ported)* | 129 |
| URCHIN *(in, plan ready)* | 90 | 81–117 | | KNOT *(ported)* | 140 |
| **INK** | **97** | 82–110 | | ORBIT *(in, no plan)* | 151 |
| TIDE *(ported)* | 104 | 93–122 | | HAUNT *(in, no plan)* | 161 |
| TURBO *(ported)* | 122 | 106–154 | | **BONK** | **199** (190–225) |
| KOI *(ported)* | 128 | 128–130 | | **TILT** | **253** (148–255) |

The scale is this harness's, not §6's table's: it reads ~1.2× under that one on the instruments both measured (PIP the
outlier at 1.65), so the ranking and the ratios travel and the absolute does not. **INK is the third cheapest of the
twelve**, after PIP and URCHIN, and the cheapest of the leads — a third less than TURBO, 40 % under HAUNT. Its per-voice
filter is the part our architecture does not pay (§5, as TIDE's): it is `svf_set`/`SVF_TICK` on five of its eight
algorithms, so a port lands in the 80s. **BONK and TILT are the two dearest h1 instruments of all** — 1.4× and 1.8×
KNOT — and a kit spends that on up to twelve voices at once: by §2's conversion (engine plus our ~65-instruction voice
path, ~0.31 % of a block a host instruction at sixteen voices) BONK sits near 90 % of a block and TILT over 100 %,
against KOI's measured 83 % and the 80 % acceptance line. Their per-drum spread: BONK's rim 306 and kick 188, clap 95
and shaker 89; TILT ~250 for every drum but 8BIT's 148.

**The round** (`tools/h1_round.py ink`, page `build/h1-ink/`, eight rows and one A = B control): INK's eight algorithms
as h1 plays them against the nearest sound RESON-8 ships today, the challenger picked by `tools/preset_distance.py`'s
measure — pip pulse (brush, reed, glitch), koi rain (flute), bell (erhu), box (whistle), pm pad (theremin), wide pad
(fuzz) — at distances 5.2 to 10.6 dB, every one past the 3.0 dB twin line. **The owner's marks: all eight rows
"different" and "both" kept; the control "no difference"** (row 03, brush twice). So every algorithm's h1 side is a
keeper our presets are not, and the nearest presets are keepers too (they are already factory sounds — nothing to add).
Under §5's rule INK is beyond our engines: a port, not a preset job.

**No fit round**: the marks answer what the §4 fit would have been for — whether our engines could
make INK — and the cost answers the rest. Nothing is rebuilt from the lost `build/xset-20261125T050204Z/`.

**Decided:** INK in, ported after URCHIN (the plan); BONK and TILT out on
cost, the decision made on the numbers above without a round. §8's open list is closed with them; ORBIT and HAUNT stay
open under the 2026-12-09 decision, and the flash map (§ the to-do's row) is due before both of them.
