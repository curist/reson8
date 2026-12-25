# RESON-8 planning index

> These are working notes, kept as written. They cite documents under `docs/superpowers/`, a workspace memo and commits
> from the private repository RESON-8 was developed in; none of those are published here.

**Start here: [roadmap — where we are and what comes next](ROADMAP.md).**

## Current agreement

Build a single repository containing the application, fm1-base and felucca-bsp as tracked source.
First preserve a working source reference, then subtract unwanted synthesis subsystems in small
verified changes. Keep hybrid playback, sequencing, MIDI, core UI, locks and save/load operational.

The sound lineup is settled: **hybrid, kit and MIDI** stay, and knit, rayon, jacquard, bellows, cane, voile,
slice, trio **and `sample`** are removed. The sampler went on 2026-11-17 (its engine, rows, eighteen presets,
pages and kit keys out; the ADPCM codec kept, because the hybrid's attack plays through it):
[the record](27-sampler-out-2026-11-17.md). One flash image carries firmware and all factory material: the user
sample bank and its separate import step are gone, and so are the sampler's twelve packaged rows — the region now
carries the band's own directory. See [the roadmap's lineup decision](ROADMAP.md#decided-sound-lineup-and-packaging-packaging-amended-2026-11-16).
New naming is not drawn from LOOM's weave vocabulary; the hybrid keeps its name for now.

**Clean firmware:** no LOOM projects, presets, user samples or engine numbering carry over, so there is
no importer, no substitution policy and no compatibility promise. Engine numbers, `TP_*` indices and the
project format are RESON-8's to define once, at version 1, and permanent from then on.

The owner confirmed upstream sync complete. Import revisions are recorded in
`../upstream/source-manifest.json`; Step 0 setup and verification are complete (`step0-baseline`).
The discovery reports below remain historical evidence, not current resource measurements.

Build policy: **LLVM compiler/linker, existing SDK packaging inputs, Make entry points and tools/ helpers**.
See [build policy and the packaging dependency audit](09-build-policy.md).

Platform scope: [preserve base/BSP as supporting infrastructure](10-platform-scope.md); no deep
platform pruning milestone. [Unified flash layout](11-flash-layout.md) is a targeted design topic,
separate from source import and requiring migration/recovery review — its current map, vocabulary and
anchors are [40 — the flash map](40-flash-map.md).

Step 0 results: [import/build/test verification](12-step0-verification.md).
Subtraction results: [engine subtraction record](14-subtraction-record.md) — what went, what it cost, what the
suite now guarantees.

## Reference material, not the lineup

Only `docs/reson8/` states RESON-8's decisions. Everything else under `docs/` arrived with the imported
LOOM source — `MANUAL.md`, `FLASH-BUDGET.md`, `ux-review.md`, `feedback-*`, `test-plan-*`,
`bt-320-investigation/`, `superpowers/plans|specs` — and describes the firmware being subtracted from.
It names removed engines (knit, rayon, jacquard, bellows, cane, voile, slice, trio, and `sample` since
2026-11-17) as if they were product features, and it documents the user sample bank and the twelve factory
samples, the LOOM engine numbering and its preset formats; none of that is RESON-8. Keep those files intact —
their measurements and histories are evidence — and do not quote them as current feature or cost claims.

## Actionable plans

| Document | Purpose |
|---|---|
| [Repository foundation](08-repository-foundation.md) | Step 0: monorepo import, setup and provenance gates |
| [Migration plan](06-migration-plan.md) | Subtraction milestones for the decided lineup, verification and rollback |
| [Open decisions](07-open-decisions.md) | Remaining scope and measurement questions |
| Engine subtraction plan | The four deletion commits that implement the lineup, task by task |
| [North star](00-north-star.md) | Priorities, terms and discovery provenance |
| [The flash map](40-flash-map.md) | The 256 sectors, who owns each, the three senses of "region", and why the spare is not one run |

## Engine measurements

[URCHIN and the flash budget for H1](79-h1-urchin.md) records the linked sizes, host checks and remaining device work.
[INK, the lead](80-h1-ink.md) records the port, its presets, its unit load and the optimisation round.

## Upstream LOOM v0.37 landings ([the programme](81-loom-v037-programme.md))

[The time signature](84-time-signature.md) records landing 3: the bar a project counts, the look-ahead that follows it,
the exact undo, the limits and the budgets (built on `loom-meter`, not yet on a unit).
["-", no pattern](85-no-pattern.md) records landing 4: a track that a scene stops, the one gate every pattern edit goes
through, its lint and the scene-reader table (built on `loom-meter`, not yet on a unit).
[Euclid](86-euclid.md) records landing 5: SEQ's third page (PULSES, LENGTH, OFFSET, VELOCITY), the sequencer's hits,
ROTATE, the edits that meet the lane, and the trial that passed its A/B gates on unit 1 (in `main`, merge `92936e90`).
[Swappable RAM code](87-swappable-ram-code.md) opens a programme: RAM code paid for only by the projects that use it
(a survey of today's RAM code and AUDIO TO's lent block, the options, the first spike's brief and the landings it
would leave; nothing built).
[The gate, and the phaser's jet and deep](88-gate-and-jet.md) records landing 6: the song's place at every stretch
for both cores and the look-ahead, the gate, jet and deep as residual rows, a send's two extra bytes, the unit's
figures and the owner's decisions, jet in RAM code (not kept) and the same-sound round (in `main`, merge `ad1c3590`).
[Bluetooth audio at its true rate](89-bt-true-rate.md) records landing 7: 2499 of 2500 frames by the chip's own
converter (the software filters measured and set aside), the math coprocessor behind `qmath.h`, the unit's figures and
copex's checks (in `main`, merge `f98ae8b8`).
[A tenor sax for the hybrid](91-sax-grain-spike-2026-12-19.md) records the grain-tail spike: thirteen blind rounds from
"a saxophone does not fit" to a sax the owner accepts on six zones, what lost and why, and
the grain tail's design (nothing built; the sax dropped 2026-12-23).
[A wordless voice](94-vox-spike-2026-12-20.md) records the VOX spike: three cores under one expressive layer, two blind
rounds, source-filter chosen and breath made optional, and
VOX's design (nothing built).
[Instruction-fetch stalls](95-fetch-stalls.md) records the stall counters' measurement (about 40 % of the render's cycles
wait on flash code) and tracks eight levers to cut it.
[Where to split a sample loop](96-loop-splits.md) has the rules for cutting audio code into passes that fit the registers.
[Halting the cores when idle](97-core-idle.md) surveys what the chip and JieLi's SDK offer for the battery, and what to measure first.

## Discovery evidence and provisional design

| Document | Purpose |
|---|---|
| [LOOM audit](01-loom-audit.md) | Dependency map and retention risks |
| [Hybrid assessment](02-hybrid-assessment.md) | Actual synthesis design, coupling and host checks |
| The next engines | The engine design (2026-11-17); replaces the removed synthesis research |
| [DSP architecture](04-dsp-architecture.md) | Provisional boundaries to revisit after subtraction |
| [Performance strategy](05-performance-strategy.md) | Baselines, target tests and compatibility hazards |

The audit began against LOOM `1aa6fd0` plus then-pending changes; the source advanced during discovery.
Its file/line references, resource values and host measurements are evidence from that investigation,
not a pin of the source to be imported. Refresh material differences after the sync. Historical hardware
figures, new host measurements, analytical estimates and proposed targets are distinguished in the reports.

The current agreement above supersedes earlier silent-skeleton/selective-reconstruction suggestions.
The detailed DSP proposal guides investigation; it does not authorize new synthesis implementation.
