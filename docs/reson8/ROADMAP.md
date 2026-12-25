# RESON-8 roadmap

Updated: 2026-12-20. This is the current status and next-work index. Detailed plans and discovery
reports support it; they are not evidence that a milestone has been implemented.

**Open work, item by item, with who holds the next move: [the to-do list](TODO.md).** Keep it current with this page.

## Where we are

**VOX** is engine 8. Fifteen factory sounds are in `tools/presets/vox.py`: the four of `7834fe02` and the
2026-12-21 expansion's eleven, including keys, bass, brass, mallet, lead, pads and a stab
([94](94-vox-spike-2026-12-20.md) §11). The two original choir/lead sounds still exceed the sixteen-voice load
limit; the expansion presets are host-checked only and need unit load checks ([94](94-vox-spike-2026-12-20.md) §10).

**Upstream round 2026-12-18 (LOOM v0.38) and its programme are complete; unit 1 runs them** (`36D671AA`; landings 1–5 of [90](90-loom-v038-programme.md) with it) (merge `c6d626af`, build `9A0F407D`; [SYNC](../upstream/SYNC.md), [90](90-loom-v038-programme.md)): kit FIRST NOTE, KIT audition with the AUDITION row, solo on HOME + a black key, player locks, a trick's chance, play direction, free play, the MIDI tracks' LFO, the PSX order, CC 19, the LFO's random shape; the flash gate's CPU1 bit and the USB host's fixes; and the parked size work started (−8,856 B kept, the outliner off the o2 units after the unit's A/B). The round found lush S, shimmer and the delay's WOBBLE and SMEAR never ported (built on `reverb-modes`), and an audit of every deferral the rest; [90](90-loom-v038-programme.md) orders them.

**Upstream round 2026-12-16 (LOOM v0.36–v0.37) is reviewed** ([SYNC](../upstream/SYNC.md)): its small ports are in
`main` (`548a81b7`), and seven landings follow in [81](81-loom-v037-programme.md)'s order — the plate's tail (in `main`, `213185fb`; unit 1 runs `B408F75D`: [82](82-plate-tail.md)), the drum filter
envelope (in `main`, `01087bc7`; unit 1 runs `C0832266`: [83](83-drum-filter-envelope.md)), the time signature ([84](84-time-signature.md)) and "-" no pattern ([85](85-no-pattern.md)), both in `main` (`652f3218`), Euclid (`92936e90`), the gate with the phaser's jet and deep (in `main`, merge `ad1c3590`; unit 1 runs `22179E37`: [88](88-gate-and-jet.md); jet and deep over the chorus's bar, shipped on the owner's word), Bluetooth at its true rate (in `main`, merge `f98ae8b8`, on the chip's converter, with copex; unit 1 runs `main`'s build: [89](89-bt-true-rate.md)).

**LOOM-8 v0.35 is partially ported** (2026-12-14). The [review](../upstream/SYNC.md) through `3a83d535`
landed in `e1ef0848` with MIDI clock selection, rolled chord fixes, labels and UI size savings.
The five sequencer plans remain open. They cover
additive paste, moving and nudging steps, rotation, the Feel and QUANT controls, and independent drum lengths.
The reviewed build left 3,740 B in the app slot. Timestamped MIDI input remains a separate [to-do](TODO.md).

**The flash map's N = 8 layout is in `main` and unit 1 runs it** (merge `800ecaea`; spec
the N = 8 design): the app area is `0x4000..0x9F000`
(155 sectors, slot 630,716 B; current image 621,524 B, 9,192 B free), the store pool `0x9F000..0xC9000`, run A
`0xC9000..0xDC000` (19 sectors) and run B `0xEA000..0xFC000` (18 sectors in `USR`), with `app_clear_end =
0xC9000` over a smaller installed head.

**[INK](80-h1-ink.md) is in `main`; unit 1 runs it** (build `1DFA0235`, 2026-12-12). It is h1's lead, with eight
presets; every one averages 80 % or under at sixteen voices on unit 1. The optimisation round's exact levers measured
no win, and the owner declined the render in RAM (2–3 points for 3.8 KB). **[URCHIN and shared setup math](79-h1-urchin.md)**
came before it: sharing setup math across the engines recovered 10,396 B of linked flash. ORBIT and HAUNT are next.

**Core balance and admission is in `main`** (2026-12-17, the spec):
the cores' split priced by measured cost, the lagged sends' job sliced off the first join, and note admission at an
80 % line with a priced start and a tail trim below the guard; the unit round met its bar (the workspace memo). The
render's pinned work after it was surveyed, probed twice and spiked on unit 1, then dropped (
the spec): the set-up's split did not pay as built, and
the drum hits' cache would spend RAM. Cheap maths across the codebase is under way ([to-do](TODO.md)): the per-sample
sines are phasors in `main` (the tape's wow, KOI's partials, the wavetable's ripple), with the drift reports beside the
byte gates; the sweep and its lint rule are in `main` too (both songs' means past ε on the unit; the owner accepted
the cases outside the budgets). The units' timelines say where load can still come from: core 0 ends
every stretch's voice work after core 1 (a median 1.5–2.8 % of the block), so a voice saving reaches the mean only
where it shortens core 0's path.

**The data-centric render: steps 1–5, 5b and 6 are in `main`** ([78](78-data-centric-render.md)). The refactor gives the render the boundary that balancing the two cores needs, so that balance work is correct by the render's shape and cheap to change (the right boundary over micro-benchmarks). Step 5's queue of voices took the cores' gap in the slowest blocks from 17.5 / 22.6 to 3.8 / 5.4 points, the means 1.2 / 1.4 lower; unit 1 has run it since 2026-12-10. Step 5b fixed two holes in the contract: the drums group's sum order on the device, and the second core's chained job lost to a race with the Bluetooth encode. Step 6 put the contract in the types. The voice path takes a `const` plan and owns by parameter: its voice's state through `v->own`, its core's through `co`, the sink's through a context its wrapper builds. A four-rule lint and a host audit of every write check it. All host-proved, every render bit-identical; build `3F3B473A`, image +472 B, RAM code −232 B, free SRAM +88 B over the branch. Step 7, the scheduler simplified, is in `main` (2026-12-12, measured on unit 1 in sessions A, B and C; [78](78-data-centric-render.md)): the order emits the turned queue and the claims' runs, a pair is cleared only where a track begins in it, the drums group's render is one call a track in the flash, the kits' post is fused on the steady block, and the shared kit's post runs on the second core — −0.47 / −0.85 then −0.66 / +0.19 on long_exp / rainysunday; the heaviest-post bet did not pay and is not merged. The refactor's steps are done; the shared track's join after the wait (~2.5 points in most windows) is the next lever, a design of its own.

**Landing 6, the MOD track, is done and in `main`; unit 1 runs it** (2026-12-05, [71](71-mod-track.md)): upstream's MOD
as at `0c03d2b`, adapted only at its listed seams (the spec's §3, S1-S39; SYNC's "Landing 6"), automation lanes through
the lock path at control rate. With the stress pattern harbor, whale and slot 3's song played on unit 1 with no
under-runs (the workspace memo, 2026-12-05). **Landing 6b, the mod envelopes, is done and in `main`; unit 1 runs it** (2026-12-05, [72](72-mod-envelopes.md)): upstream's two
mod envelopes a voice at `c45306c`, the spike's O1-O3 and an early-out for an envelope off, in `par[]`/`SETG` (a project
saved before 6b loads with them off) and `PRME`; idle +0.43 over `main` and no under-runs on the unit (the workspace memo,
2026-12-05); image +6,312 B, free SRAM −1,952 B, RAM code 0. **With 6b the programme is closed** — 2, 3, 4, 5, 6,
6b, 7 and 8, with variable patterns and a track's group, are all in `main`. **Next** is what the programme leaves: its
ready tidy-ups and the H1 ports ([URCHIN](79-h1-urchin.md) and [INK](80-h1-ink.md) merged; ORBIT and HAUNT next), and the owner's ear on what is waiting for it.

**Upstream's round 2026-12-09 is in `main`; unit 1 runs it** (build `6C82B538`, [SYNC](../upstream/SYNC.md) "Round 2026-12-09"): the MIDI sustain pedal, SEL + PLAY stopping every sound at once, USB audio kept up while the flash is written (200 us erase windows and page programs in suspended windows: on unit 1, 12 saves under a recording missed 168 packets before and 0 after), the backlight a build's choice and off here, the resource region read through `st_buf`, and `app_log`'s `usb in` line; upstream's card build skipped whole (owner). Image 581,288 → 582,424 B, free SRAM 33,560 → 33,080 B, `dsp_hash` 0 differ.

**Carry, Play's fifth voice mode, is in `main`; unit 1 runs it** (2026-12-09, the design): a held chord glides into the next when the old step's written length runs past the new one's step, no store change. The two songs written for it, slackwater ([73](73-chord-moves-song.md)) and Late Landing ([74](74-late-landing.md)), are slots 7 and 8 on unit 1, heard there.

**The hybrid's curated sets: an EP200, a harp and a steel-string** (2026-12-09, [record 75](75-hybrid-curation-2026-12-09.md), in `main`, build `FCE51A8E`; unit 1 runs it): three blind rounds chose them for the region's last ~20 KB from five candidates (the kalimba and the clarinet heard and left out), keyed, identities 7–9, six zones and a 70 ms attack each, with presets `ep200`, `harp` and `steel`. The region is now full (832 B free of its 27 sectors) and so are the hybrid's eight instrument slots. Porchlight's and funk strut's electric piano is the EP200 now.

**Upstream's round 2026-12-07 is in `main`** ([SYNC](../upstream/SYNC.md), "Round 2026-12-07"):
LOOM's SAVE AS PRESET row saying what a slot holds ("U3 BASS 2", "U4 (empty)"), ALGORITHM past the MOD track
coming back to the page it was reached from, HOME + PRESETS cueing a scene by SWITCH SCENES AT, and "T1 end" in place
of "pattern end"; fm1-base's screen backlight (vendored; no page sets a level yet, a to-do row) and the SD write's end
(inert here). Image +384 B, free SRAM unchanged (the interrupt stack 3,852 → 3,848 B), `dsp_hash` 0 differ; a project saved before loads and
plays as it did.

**Upstream LOOM's v0.25 synced whole** (branch `sync-2026-12-05b`, [SYNC](../upstream/SYNC.md)
"Round 2026-12-06"): the arp's gate as a knob (~1..100 %; an older arp's short / medium / long is read as a gate, no
converter), the arp's KEYS (each key its chord), a track's pump on every kit's kicks, the LFO past a module's four knobs
(the engine's second page and the low cut; the audio path in our shape, `dsp_hash` 0 differ), and fm1-base's SD wake
(inert here). Image +1,540 B, free SRAM +56 B. On unit 1: the LFO's route past four costs +0.4 to +1.8 points against the same LFO inside the four, guard 0 (a cache of the route is the to-do's); unit 1's projects hold no arp track to convert.

**Upstream LOOM's v0.24 synced** (2026-12-05, branch `sync-2026-12-05`, [SYNC](../upstream/SYNC.md) "Round 2026-12-05"):
REC's MODE auto and extend, the bar a track opens on, a kit's keys heard while playing, the fixes for a left track's arp
and a mono steal, the testers' hints, TEMPO on Setup, and ld.lld's folding (−4,472 B). Its variable patterns and a
track's group are landings of their own: the group is in `main` (2026-12-06, [SYNC](../upstream/SYNC.md); its unit round passed on unit 1), the patterns are in `main` (2026-12-06: patterns and MOD patterns to 256 steps on a pool of 80 pages, Steps 2, DELETE BAR; [SYNC](../upstream/SYNC.md) "Landing: variable patterns", [54](54-store-rules.md)'s sixth case), on unit 1 (2026-12-06, the workspace memo).

**Upstream LOOM's v0.22 synced ahead of the programme's next landings** (branch `sync-2026-12-03`,
[SYNC](../upstream/SYNC.md) "Round 2026-12-03"): diatonic keeps the notes as played with the conductor's SNAP, every
screen's words as upstream's where the page is shared, PM's knobs by upstream's names, and the manual rebuilt on
upstream's plain-language text with RESON-8's engines and pages. Landings 5, 6, 6b and 7 follow, as
[53](53-upstream-capability-programme.md) orders them.

Slot 3's regression is closed: the song had been saved one-core, and on two cores it plays clean. RESON-8 has no
one-core setting now. [The record](58-idle-cost-and-effects-runner.md#11-the-cause-slot-3-was-on-one-core-2026-12-01).

**Milestones 1, 2 and 3 are done, and format v1 — milestone 4's substance — with them: the lineup is subtracted, the
suite is green, one image carries the factory sounds, and a project or a preset is the tagged container. The sampler
is out (2026-11-17), so the instrument is now hybrid-first and thin, by the owner's decision. The hybrid's instruments are
in the region (guitar and an upright bass, 2026-11-17), PM and the pulse are landed engines 3 and 4 (2026-11-18), and
a new project opens as one of five curated bands, merged into `main` (`64fd617`, 2026-11-18,
[record](33-new-project-bands-2026-11-18.md)) — **waiting on the owner's ear**. The shared voice
path is merged (`6e34c32`, [record](35-shared-voice-path.md)); the pulse has grown into the pad engine, merged
(`6443af0`, [record](36-pulse-pad.md)). The hybrid's voice is **twelve partials wide, one cap for both families**
since 2026-11-19 (`0c3f7dd`, plan): 4,096 B of the voice pool back,
every render bit-identical — the state cut the parked tail-voices ladder was waiting on. That cut has landed and merged (`1b93f7c`, `--no-ff`,
2026-11-20: the voice's state 1,328 -> 944 B and its arena row 1,344 -> 960 B, free SRAM 21,552 -> 26,544 B, every
render bit-identical), and the unit's own load sent its chunk-rate recomputes back to stored floats; the parked tail
pool now has room for eight tails in RAM, with the CPU question closed by the owner (2026-11-20).**

**`frames`, engine 6, has landed (2026-11-23, branch `frames-engine`, build `911527BA`, image 518,240 B): the wavetable
family** — ported from our LOOM fork's jacquard (`fm1-loom` `rated-320`, `83f206e`) with upstream LOOM's picture
(`b164205`), its scan envelope and level machinery being our own work. All 29 of the fork's factory recipes (66 in
all), a picture that follows the sounding voice, and the Sub page's scan envelope; sixteen voices on unit 1 read
**48.0 %**, beside PM's 48.0 %, peak 57 %, no guard trip and no dropout. That reverses the engine assessment's "port none" as the owner's
**Frames-only exception** ([34](34-engine-port-assessment.md) §11): one family, because the tree made no scanned
wavetable and the scan motion is ours — not a route back to porting engines. Design
the landing's design, plan
its plan, record [the landing](43-frames-engine-landing-2026-11-23.md);
its per-engine cost comes from `synth_prof`'s part 1, the probe build's reply being over capacity ([the to-do](TODO.md)).

A sound-and-licence crop (2026-11-17, not a milestone) then removed the last GPL-3.0-only material — the CR-78
models, the Melodee working-memory union `meng.h`, and the recorded 909 hat (ER-99's sample, through 9W9) — and
LICENSING.md now says what the tree is: no GPL-3.0-only file, the work as a whole MPL-2.0. Record:
[the licence and sound record](19-licence-and-sound-record-2026-11-17.md).

Format v1 was built on branch `format-v1` and **merged into `main` on 2026-11-17** (`65d7fab`, `--no-ff`, so its
fourteen commits stay ancestors): [the record](23-format-v1-record-2026-11-17.md), [the acceptance on
unit 2](24-acceptance-format-v1-2026-11-17.md). Three follow-ups landed with it: the records saying it merged, `pages.c`'s
one build warning, and the two engine references `ac4c120` (felt's colour corner) had left stale, re-accepted
deliberately (`2a8e66a`).

**The sampler is out (2026-11-17, branch `sampler-out`)**: the recorded sample engine, its twelve factory rows, its
eighteen presets, its pages and its six kit keys are gone, and the resource region at `0xC1000` now carries the
band's 16-byte directory. The ADPCM codec stays for the hybrid's attack. **Not yet installed on a unit** — that run
needs the owner's go-ahead. Record: [the sampler out](27-sampler-out-2026-11-17.md).

The repository contains the synced LOOM application, fm1-base and felucca-bsp as tracked source, without
submodules. Baseline: tag `step0-baseline`, commit `a6eda5a`.

Milestone 3 was built on branch `milestone-3-packaging` and **merged into `main` on 2026-11-17** (24 commits from
`aca17fa` — the milestone's 13, the licence crop's and the emulator's 9, and the state record; the plan's task 0, the
storage identity `5a1fa71`, is part of the milestone). Native LLVM firmware builds and the application/platform suites
pass at its head. What is on `main` now, in numbers and in open items:
[the state page](20-state-2026-11-17.md); how work reaches `main` (branches per subject, merge never squash, so the
hashes the records cite stay ancestors) is decided there too.

**Milestone 3's hardware acceptance passed on unit 2 (0FD2) on 2026-11-17**: installed over SHRUB, log rails `0B 1B
now 0B 1B x0` / `clock sys 02` / PLL1 off, the sounds region verified by the app's own CRC check, a bootloader
`WIPE USER DATA` that left nothing of the projects and presets but kept the sounds, and a backup → restore that came
back byte-identical. Bootloader untouched. [The acceptance record](21-acceptance-2026-11-17.md). Soak is still
milestone 6's.

## What the tree is now

- **Nine engines, numbered as RESON-8's own** (2026-11-17, [the renumber](31-engine-renumber-2026-11-17.md); PM and
  the pulse 2026-11-18, [the landing](32-pm-pulse-landing-2026-11-17.md); lofi 2026-11-21, frames 2026-11-23, h1
  2026-11-25, vox 2026-12-20): `MIDI` 0, `kit` 1, `hybrid` 2 (LOOM's `felt`), `pm` 3, `pulse` 4, `lofi` 5, `vox` 6,
  `frames` 7, `h1` 8 (the order of 2026-12-24), no holes; a number that moves needs a converter. **132 factory presets** (`tools/gen_presets.py --json`, 2026-12-12) across
  [hybrid](75-hybrid-curation-2026-12-09.md) (9), PM (12), [pulse](36-pulse-pad.md) (11),
  [lofi](42-lofi-engine-landing-2026-11-21.md) (11), [frames](43-frames-engine-landing-2026-11-23.md) (29)
  and H1 (60, including [KOI](77-h1-koi.md), [URCHIN](79-h1-urchin.md) and [INK](80-h1-ink.md)). The sampler's
  eighteen went on 2026-11-17, on top of slice's eleven earlier.
- **The sounds are packaged, not uploaded.** The app's resource region is **two runs** in the N = 8 map: run A
  (`0xC9000`, **19 sectors**) holds the directory and the hybrid's first nine sets, and run B (`0xEA000`, **18 sectors** in
  `USR`) holds the frames wavetables, large glyphs, presets, shared guitar pick sounds and VOX glottal table.
  The hybrid's tenth set, the cello, is in run B too, which has **424 B left** (run A: 4,808 B).
  The [flash map](40-flash-map.md) lists the payload sizes for both runs.
- **The map** (app/app.h's comment): app area `0x4000..0x9F000` (155 sectors, slot 630,716 B; current image 621,524 B
  at build `1D034071`, 9,192 B free, in `main` and running on unit 1), the store pool `0x9F000` (42 sectors), resource run A
  `0xC9000` (19), run B `0xEA000` (18), calibration `0xDC000`, presets `0xDE000`, update staging `0xE0000..0xE5000`,
  radio `0xFC000`, `key_mac` `0xFF000`.
- **The kit** has 20 playable models, with 21 preserved model-number slots, and ten factory kits plus the default;
  the CR-78 models (21..33, with the 909's numbers) and `DM_SAMPLE` (10) are holes, so a key saved on either becomes
  the kick at its defaults. Denim's keys 0–4 and Velvet's key 4, the ones the sampler played, are the analytic
  models now (Denim's key 3 is its open hat, Velvet's key 4 its clap).
- **No GPL-3.0-only file, and no unlicensed one.** Each file says its licence (`MPL-2.0` for most,
  MIT/Apache-2.0/BSD/CC0/OFL for the third-party parts); the work as a whole is MPL-2.0, and
  `assets/cz1-factory/` (Casio's CZ-1 tones, no licence granted) left with the rest of the GPL-era material.
- **Reset:** a bootloader "WIPE USER DATA" clears projects and presets (`VM` = the pool, `BTIF` = the
  presets) and keeps the band's region, the panel calibration, the staging band, the radio settings and
  `key_mac`. That plan is re-derived from the built package in a test, not observed on hardware.
- **No legacy data, by identity:** `PROJ_MAGIC "RSN8"`, `APP_BACKUP_MAGIC "R8BK"`, and the container's version 2
  (`CT_VERSION`, 1 read and converted — the effects list, [54](54-store-rules.md)) replacing `PROJ_FORMAT`'s 21 and
  `PRESETS_FORMAT`; a version past 2 is refused, never read. A LOOM project, preset, kit or backup is refused or
  reported absent, never half-imported.
- **Measured at the head** (`9235098` on `sampler-out`, build `BD0EF340`; the record's own commit changes no code and
  rebuilds to the same sizes): image 450,792 B; free SRAM 19,704 B of 475,136 (RAM code 31,080 B, `.data+.bss`
  91,692 B, pool 332,656 B); package 619,796 B; the band's region 48 B at `0xC1000` (payload 16 B); `make test`
  126 `ok` + 1 skip (`emu`, no Emscripten); `make test-base` 88, as last recorded (`base/` untouched); `dsp_hash`
  198 cases and both render gates bit-identical. The browser emulator builds here (`build/emsdk`, 2026-11-17):
  `app/build/emu/app.wasm` 810,591 B, and its screen is shown at a whole number of device pixels.

Device helpers exist but have not been tested on hardware. The browser emulator builds here now (`make web`,
Emscripten in `build/emsdk`), so the UI and the sound can be checked before an install — but it is the host simulator
in wasm: live CPU/polyphony/deadline and soak validation remain outstanding.

## Decided: sound lineup and packaging (packaging amended 2026-11-16)

| Engine | LOOM calls it | In RESON-8 |
|---|---|---|
| hybrid | `felt` | **Keep**, unchanged, and still called *hybrid* in the UI |
| kit | `kit`, the drumline engine | **Keep** |
| MIDI | `midi` | **Keep** — a track type, not synthesis |
| sample | `sample` | **Removed** (cut first, a thin instrument): its engine, rows, eighteen presets and pages are gone, and the region it played from is the band's — [the sampler out](27-sampler-out-2026-11-17.md). It read "keep, user-facing for now" until the cut. **Number 6 is `frames` since 2026-11-23**, an appended engine: nothing of the sampler comes back with it |
| knit, rayon, jacquard, bellows, cane, voile, slice, trio | same | **Remove** — all eight are now holes, their numbers never reused. **jacquard's engine returns as `frames` (6, 2026-11-23)** under the Frames-only exception above: the family, not the name, its pages or its extra presets |

This settles what the first RESON-8 build keeps; it does not close the roster. New engines can still be
added later, as justified experiments (milestone 5) that earn their place within the CPU/flash/RAM
budget and the instrument's philosophy — not by filling a list.

**No legacy data.** RESON-8 is a firmware built from scratch: no LOOM projects, presets, user samples or
engine numbering survive into it, so there is no importer, no substitution policy and no compatibility
promise to honour. The frozen LOOM source is a subtraction reference, not a data-format ancestor. Old
LOOM store formats are **refused, not converted**, and since milestone 3 the current
LOOM formats are refused by identity as well.

Because of that, the retained engines can be renumbered and rewired freely while subtracting — the
`ENGINES_V2/V3/V4` migration tables, `EG_RETIRED` substitution and the preset import path all go with
the engines. RESON-8 defines its own engine numbers, `TP_*` indices and project format once, at version 1;
from then on they are permanent.

**One flash image carries everything.** There is no separate sample-import step and no "firmware
installed, bank empty, kits silent" state — the failure mode that made LOOM installs fragile. Backups
cover project and preset data only; a unit coming from LOOM must have its old sample bank backed up
first, because the install writes over it ([handoff](18-handoff-2026-11-16.md)).

New engines and features are not named after LOOM's weave vocabulary. The survivors keep their plain
names; the hybrid stays *hybrid* for now.

## Milestones

| Milestone | Status | Completion gate |
|---|---|---|
| 0. Establish the monorepo | **Done** | Synced references preserved; Make/LLVM setup, tests and ordinary-clone verification pass |
| 1. Define the minimum working instrument | **Done** | Lineup, packaging and legacy-data policy decided; per-engine dependency map produced from the source |
| 2. Subtract unwanted application synthesis | **Done** (2026-11-15) | Seven engines, LOOM's data machinery and the old formats went; hybrid/kit/MIDI plus the sample and slice engines kept working; tests and gates green — [record](14-subtraction-record.md) |
| 3. Own the flash map | **Done** (2026-11-16), merged into `main` and hardware-accepted on unit 2, 2026-11-17 | [Inventory](16-flash-map-inventory.md), design and plan executed as option A: one region at `0xC1000` (22 sectors), pool and calibration unmoved; storage identity, slice's and the bank's removal, the boot-record gate, the validator test and the install contract in place; `dsp_hash`/`synth_pcm`/`hybrid_render` bit-identical — [record](17-packaging-record.md), [handoff](18-handoff-2026-11-16.md). **Hardware acceptance passed** on unit 2 ([record](21-acceptance-2026-11-17.md)) |
| 4. Qualify the lean hybrid-first baseline | **In progress** (format v1 done and hardware-accepted, 2026-11-17; the sampler is out and installed, 2026-11-17; the hybrid's two instrument sets in the region, 2026-11-17; a new project's bands built on branch `bands`, awaiting the owner's ear) | Complete musical arrangements, curated initial kits/presets, persistence and target resource matrix pass |
| 5. Revisit DSP architecture and evaluate prototypes | **In progress**: engine spikes round 1 done (2026-11-17, [record](30-engine-spikes-round-1.md)); **PM and the pulse landed and promoted** (2026-11-18, [record](32-pm-pulse-landing-2026-11-17.md)); the pulse grown into the pad engine (merged `6443af0`, [record](36-pulse-pad.md)); the wavetable family landed as engine 6 `frames` (2026-11-23, [record](43-frames-engine-landing-2026-11-23.md), the owner's Frames-only exception to the assessment); round 2 (the modal bank) **dropped**: h1's KNOT and KOI take the bell, mallet and metal families it was for | Boundaries justified by lean code; each experiment earns promotion through musical quality and measured cost, and a promoted new engine must fit the budget and the instrument's philosophy |
| 6. Consolidate and qualify RESON-8 | Not started | Supported features, identity/update/backup path, repeated hardware stress/soak and release checks pass |
| 7. Upstream's capabilities, in our shape | **Programme closed (2026-12-06): landings 1, 1b, 2, 3, 4, 5, 6, 6b, 7 and 8, with variable patterns and a track's group, all in `main`** — what it leaves is its ready tidy-ups and the owner's ear, on [the to-do](TODO.md): [the programme](53-upstream-capability-programme.md) — capability, quality-of-life, fixes and optimisations, each its own landing, with **the pages themselves following upstream's design** so a UI divergence is a recorded choice rather than maintained code; sound engines explicitly out. The order leads with **the one effects list** (catalog, shared block pool, the slot runner's glides, two slots a track, the sends and the master, the character's types as rows, the FX I/II converter), so no landing is provisional work a later one deletes: **done 2026-11-29–30** ([56](56-effects-list.md)): thirteen effects, one pool of 66 blocks (135,168 B; a new project holds 45, 21 free), one slot page used five times, container 2 with the pick's namespace and the delay's TIME converted, image 577,936 B, free SRAM 8,480 B. Then the lock ramps (**in `main` 2026-12-01, on unit 1: ramps' `aud all` 46.91 → 32.18 %**, [61](61-lock-ramps.md)), the residual rows (**landing 4, done 2026-12-02**: tremolo, autowah, univibe, juno, rat and rumble, upstream's sound, a synth track's Insert 2 tail; [68](68-residual-catalog-rows.md)), Master FX/CLIP and the filters, MOD with the range's mod envelopes on one target table, the ergonomic band, and an optimisations track behind it. **The 2026-11-30 sync round is in `main`, its fixes installed on unit 1** (build `C2836003`, image 578,988 B, free SRAM 8,472 B, 280 above the gate; the pool untouched at 66 blocks) — the restore's question tells its three ways out and a pooled restore stages before the question, the diatonic follow snaps at degree 0, and CC 76 / 94 / 95 reach the LFO's speed and the two inserts' mixes. **It added two bands and settled three things** ([SYNC](../upstream/SYNC.md), "Round 2026-11-30"): **the USB audio band** (the computer's audio as an input to the instrument — heard through the FM-1's mix or taken by the app — with 24-bit both ways, the input on the computer's clock, an asynchronous output, two named devices and the rings lent by the app; the BSP half is vendored and off, the base's hooks and a page are the work), **the live mirror** (not this programme's: no app here mirrors its screen, and the 2026-11-29 round put it out of scope), **the panel clock** (`9272e82`, `4a2b9fa`) as a platform change waiting on a device check of which panel each unit has, **`usb_serial` as already ours**, and the mod envelopes' knob order and defaults (`c45306c`) as landing 6's. **The 2026-12-01 round** (LOOM `b1104344..6bcf91c`, 59 commits, mostly custom slices: n/a without a sampler) took two fixes, a held key's note always ending (`c3c3abc`) and the weave named above the knobs (`0d0644e`), and put the frames engine's wavetables into the resource region on the to-do (36,864 B of image; upstream's `f9b381b`); **that landed 2026-12-02 on branch `region-assets` with the builtin piano (the region 22 → 27 sectors, image 583,800 → 537,060 B, unit 1 runs it, kept; in `main`: [64](64-region-assets.md))** | An old save loads through the converters, each landing's load and pool bytes are measured on the unit, and the demos sound as they did or better by intent. Landing 2 ran on unit 1 on 2026-11-30 (four demos, no dropouts, harbor 64 % against Part A's 81 %; the owner's own song in slot 3 first dropped out about 1.4 times a second, which [58](58-idle-cost-and-effects-runner.md) §11 closed: the song had been saved one-core, and on two cores it plays clean); its character listening round is waived |

## Immediate next work

Open items only; what is done is in the milestones above, its records, and [the to-do list](TODO.md)'s *Done lately*.
The to-do carries each item's detail and gate. The landings' programme is closed — 1, 1b, 2, 3, 4, 5, 6, 6b, 7 and 8,
with variable patterns and a track's group, all in `main` — so what the programme leaves is small.

1. **Ready to start, no owner decision needed.** The ready fixes landed 2026-12-09 (a newer container's slot kept, the
   pooled restore's fallback erasing nothing ahead, `c1_stack.py` on the IR's flow, landing 5b's and 6's test gaps: the
   to-do's *Done lately*), and then the `XY_VPROF` reply's capacity, NEWER FORMAT and songkit's `--check` hearing the
   mix (`me_prepare`'s size trim was already in, `bf69ffb7`). Left: the engine-knob declaration's step 1 (the equality
   test); `31d79e0` once landing 2's slot struct is final; step 7's deferred minors ([78](78-data-centric-render.md)
   "Step 7 on the host"; the to-do).
2. **On the owner's word: the LFO past four's route cached.** On unit 1 the route past four cost +0.39 (harbor) to
   +1.84 (rubber_squelch) of `aud all` over the same LFO inside the four, `prep` half of it; keyed like `me_prepare`
   keys its targets, bit-identical (`dsp_hash`, `dsp-quick`, the same eight scores). The to-do's row.
3. **H1's next ports** ([46](46-h1-engines.md) §10). Eight instruments are in `main` with presets for each.
   [KOI](77-h1-koi.md), [URCHIN](79-h1-urchin.md) and [INK](80-h1-ink.md) followed TIDE, KNOT, PIP, LAVA and TURBO.
   **URCHIN and INK are done.** INK's full port left 6,044 B in the old app slot; the flash map's N = 8 change is in
   `main` and unit 1 runs it (app slot 630,716 B); ORBIT and HAUNT are next.
   **BONK and TILT are out** on cost. ORBIT and HAUNT come as a pair. Both are distinct from
   what RESON-8 has (a drone-phrase check with carry: nearest preset a median 7.35 and 9.34 dB away, none within the
   3.0 dB twin line), so both are built, and which ships, or both, is decided by which the owner likes better and
   which optimises better. Their presets are h1's own, after the owner's quick listen
   (yes, maybe or no; not a round, 2026-12-09): URCHIN 8 yes; ORBIT 7 yes, NEBULA maybe; HAUNT 7 yes, STATIC maybe;
   none no. Apply [the RAM placement rule](70-ram-for-cpu.md) to each render.
4. **The owner's ear.** A new project's bands — merged into `main` (`64fd617`), the listening round
   (the same phrase per band; [33](33-new-project-bands-2026-11-18.md)); landing 2's slot
   page and the sends' filter, never heard; the one clock's final listen (the design);
   lofi's presets without the open lp24 ([49](49-h1-pip-2026-11-26.md) §1.1); the stolen voice's attack (LOOM `fdd5480`). What the held work still asks for is also
   the owner's: *fewer zones* (the instrument sets design §2),
   what lives above the violin's C7, and the curated sets on unit 1, heard in porchlight and funk strut
   ([75](75-hybrid-curation-2026-12-09.md): the keyed sets' next, done; the record's rate range still waits for a set it blocks, the EP200 holding two codes at its
   byte).
5. **Waiting on the owner's decision.** The parameter-ids-per-engine question
   (the engine-knob design §3); PASTE SCENE
   with SWITCH SCENES AT on "T1 end"; the screen's brightness row (`backlight = true` back in the build); the
   effects pool that never moves a slot; the older hand-written demos, repaired or retired.
6. **Milestone 6, when the landings are done.** Consolidation and the release checks: the 30-minute soak with ten power
   cycles and a BLE MIDI keyboard, the update path's downgrade gate, product identity (`APP_NAME`, the package
   identity, the SysEx header).
7. **Candidates, not commitments.** The fresh spikes — a drawbar organ and a phase distortion voice
   ([34](34-engine-port-assessment.md) §6–7); presets from archetypes once the h1 ports finish
   ([60](60-presets-from-archetypes.md)); more textures for piano and guitar, velocity layers, a hybrid-attack drum and
   the piano's re-cut (designs exist; since the curated sets the region and the hybrid's slots are full, so each starts
   with a region and slot review, [75](75-hybrid-curation-2026-12-09.md) §7). Parked: the kit's 808/909 voices, heard and closed
   ([39](39-drum-808-voices-2026-11-21.md)); the tail-voice pool (its gates passed, taken up on the owner's word); the shared voice path's
   leftover, the held chunk's 1.4–2.3 ticks a voice-sample ([35](35-shared-voice-path.md)).

Deferred, each a reviewed change of its own: the update-path gate that refuses a downgrade package
(milestone 6), using the 27 sectors the old bank windows leave, and the store's save safety (v1's one recorded
data-loss window, which is upstream fm1-base's —
design, awaiting the owner's decision on changing
vendored `base/`).

## Decisions still open

* Output/connectivity cuts: A2DP, ten-channel USB stems, USB host MIDI, FX variants, and how many
  performance controls/macros the retained pages carry.
* Engine and parameter numbering is fixed permanently by format v1 (done); what is open is curation, not numbering.
* Pre-erase update compatibility: a downgrade to a LOOM package is still accepted (milestone 6 owns the
  update-path gate); the reset plan itself is decided — `VM` = the store pool, `BTIF` = the presets.
* Hardware-supported polyphony, note-start budgets, effects/routes cost and CPU headroom.
* Product identity (`APP_NAME`, the package identity, the SysEx header) and publication setup before an
  independent RESON-8 release; the backup namespace is decided (`R8BK`).
* Known defect, not ours and not yet scheduled: a `--no-ble` build does not compile (`log_dec` is behind
  `#if FM1B_BLE`, `base/device/main_fm1.c:1083` uses it unconditionally). Recorded in
  [the packaging record](17-packaging-record.md).

See [the decision register](07-open-decisions.md). Its initial source-investigation questions predate
the completed import; use the source manifest and verification report for resolved baseline facts.

## Working rules

Preserve the **minimum working system**, not the minimum file count. Base/BSP are supporting
infrastructure for one product; deep platform pruning is not a milestone. Share DSP when real callers
justify it, and keep specialized hot loops. Compare source reduction, firmware/RAM savings and runtime
efficiency separately. Host results do not establish hardware deadlines or sound quality by themselves.

Use `make help`, `make build`, `make test`, `make test-base` and `make check` as appropriate. Device
operations require their explicit task; the existence of a flash target does not mean setup installed it.

When a milestone changes, update this file's date/status, link its evidence and name the next concrete
work. Keep historical reports intact rather than rewriting old measurements as current results.
