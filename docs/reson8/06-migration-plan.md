# Clean-fork implementation plan

Review plan only. No repository creation, trimming, branch changes, engine work or firmware installation
was performed during discovery. The repository scaffold/docs now exist; source import and commit
pinning await sync completion. Follow `00-north-star.md` for the inspected snapshot and `05-performance-strategy.md`
for benchmark definitions. Each milestone must produce a buildable checkpoint before the next one.

## Phase 0 — Resolve provenance and establish the reference

**Step 0 repository foundation:** once reference inputs are fixed, set up the separate monorepo with
fm1-base and felucca-bsp as ordinary tracked source, preserving their current directory layout and
local modifications. No submodules in the resulting build checkout. Complete the conversion/build
gates in `08-repository-foundation.md` before subsystem subtraction. This is structural setup only;
do not combine it with dependency upgrades, engine trimming or DSP changes.

**Objective:** make the reference reproducible without sacrificing work in the current LOOM checkout.

**Scope/dependencies:** wait for the owner to confirm the ongoing upstream sync is finished, then
select its resolved source commits. The unmerged index observed during discovery was historical;
if wanted uncommitted state exists at import time, a branch alone will not preserve it. Preserve LOOM history on a reference branch/clone,
and separately retain wanted staged/uncommitted state before any later resolution. Pin base/BSP, SDK,
native LLVM release and generator sources. Capture current resource images, project/preset/sample
fixtures and license ledger. Confirm that the resource-region plan has or has not landed.

**Deliverables:** immutable source/build manifest; clean reference build; archived map/ELF/size report,
PCM/event fixtures and 120/180 BPM load records; explicit minimal feature manifest distinguishing MIDI,
USB stems, A2DP, FX variants and performance workflow (user upload and sample/slice are decided out).
No synthetic claim of full old-engine compatibility.

**Verification/acceptance:** regenerate assets from pinned inputs, pass relevant existing full reference
tests, repeat hardware control runs with exact routes/clock/build recorded. Explain reproducibility
differences instead of trusting old build IDs. Confirm stored backups decode with their matching tools.
Maintain 8192-byte SRAM reserve. Record baseline flash headroom and stack limits, then set enforceable
new-build budgets. Benchmarking requires the normal later hardware backup/install process.

**Risks/rollback:** dirty work or stale assets omitted; branch-only archival insufficient. Keep source
repository untouched until its desired state is safely recorded. If no reliable baseline exists, stop
extraction and establish it; do not compare against an unknown binary.

## Phase 1 — Subtractive extraction of a minimum working system

**Objective:** a focused repo that remains buildable, bootable, audible and testable. This is a
separately reviewed extraction milestone, before new DSP architecture implementation.

**Scope/dependencies:** Phase 0 manifest. Create the separate folder/repository only in the implementation
phase. Start from the frozen working LOOM copy, not an empty app. Carry source attribution and exact local platform pins. Repair path assumptions in Makefile,
toolchain discovery and submodule URLs; do not download replacement SDKs. Preserve bootloader-owned
320 MHz/rails, output ring, command queue, sink event contract and instrumentation. Keep the unity wrapper
where private static dependencies require it. Retain sequencing, core UI/navigation, MIDI, P-locks,
project save/load, mixer/audio scheduling, the hybrid, the kit and MIDI tracks throughout subtraction. There
is no saved data to honour, so engine numbers and `TP_*` indices can be renumbered and rewritten freely;
their final values are fixed when RESON-8's own format v1 is defined. Remove one unwanted engine's active selection, preset
references, dispatch and generator/assets as a coherent change, then validate: the removals are knit, rayon,
jacquard, bellows, cane, voile, slice and trio. There is no data contract to keep: RESON-8 has no legacy
projects or presets, so their `ENGINES_V2/V3/V4` tables, `EG_RETIRED` substitution and preset import path
go with them, and the enum is the retained engines only. `sample` stays as an internal codec (hybrid's attack, kit's sample model) and loses
its user-facing engine entry; the user sample bank and its upload path go, with factory sets, kits and breaks
packaged as resource regions written by the same install. Keep backing pools and diagnostics; defer
dependencies that cannot yet be separated safely.

**Deliverables:** playable hybrid/kit/MIDI baseline with retained workflow and save-load; event/audio fixtures;
subtraction ledger and remaining-source manifest; a single install carrying firmware and packaged factory
material with no separate sample-import step; distinct app identity/backup namespace verified
before installation. Report source reduction, linked flash/static RAM delta and measured runtime delta
independently. Unsupported source engines/locks are explicit, never silently reinterpreted.

**Verification/acceptance:** compare deterministic notes, times, locks, scene/song transitions, transport,
clock and player behavior against LOOM. Exercise 120/180 fixtures, external clock and live recording.
Hybrid stays audible; save/reload preserves retained events/locks/settings. Audio and retained routes
pass baseline gates; host and target build fit after each removal. Engine-only editing pages may go,
but retained workflow remains functional. No new synthesis abstraction is needed for this milestone.

**Risks/rollback:** unity coupling or default presets reintroduce removed engines. Retain required glue
temporarily, report it in manifest and roll back extraction checkpoint if event equivalence fails.
Do not respond by rewriting the sequencer. Revert failed subsystem subtractions to the preceding
working checkpoint; use the frozen reference to recover dependencies selectively.

### Platform boundary and flash-layout design

Preserve base/BSP as supporting infrastructure; deep platform pruning is not a milestone. Adapt
setup/build and make targeted changes for the instrument. The owner explicitly requests a unified
flash-layout review: `11-flash-layout.md` describes the constraints/options and a dedicated design
milestone. Import with the proven map first; review the new allocation and transition/recovery plan
before changing layout or finalizing resource packaging. No bootloader rewrite is implied.

## Phase 2A — Unchanged hybrid through the retained voice adapter

**Objective:** qualify the retained hybrid as the first production sound reference.

**Scope/dependencies:** Phase 1. Audit retained hybrid parser, asset generator/data, IMA sample/cache path, per-core
work buffers, existing voice lifecycle and necessary gain/mix functions. Keep 16 global and four
specialized backing slots initially; do not expand polyphony or repack storage at the same time.
Preserve 64/16-sample timing, staged setup, retrigger, final-sample handling, pitch control and key pan.

**Deliverables:** calibrated piano with the existing controls, a source-derived resource report and
instrument test suite. Guitar remains an asset/prototype question. Define the smallest engine call
boundary around this working adapter; avoid changing the calibrated kernel to satisfy a new interface.

**Verification/acceptance:** matching PCM/reference hashes for exact extraction, partition invariance,
release/damper, sustain/retrigger, mono/legato/bend and existing slot-steal traces. All isolated hybrid
checks pass with freshly generated headers. On target, compare sustained and simultaneous-start load
under matched retained features; no new guard trips/underruns/admission steals in supported fixtures.

**Risks/rollback:** removing cane accidentally removes felt backing memory; missing samples fall back
to short noise rather than a playable instrument. Keep original adapter and reference assets available;
revert the adapter commit on mismatch.

## Phase 2B — Small complete arrangement and persistence boundary

Working project save/load and core UI are Phase 1 invariants. This phase qualifies the complete
arrangement and settles RESON-8's own storage; it must not defer those core features until after
synthesis work. There is no LOOM data to bridge: this is a clean firmware, so the format is defined
once, as RESON-8 version 1. Keep torn-save and previous-copy recovery.

**Objective:** a useful groovebox before pursuing more synthesis techniques.

**Scope/dependencies:** Phase 2A; reviewed sample/storage scope. Add the kit path (the ten analytic
models and the bank-backed sample model), two-send routing and selected shared FX/master, with no user
sample import. Reuse algorithms; author a small contrasting kit set and factory presets with predictable
levels and voice costs (no LOOM preset import: they have no descendant here).
Keep MIDI-only tracks and musical performance features. Save and load through RESON-8's own version-1
format; the renderer owns it, and there is no legacy decoder or importer.

**Deliverables:** representative eight-track song; hybrid keys role, drums, a packaged break or sampled
one-shot on a kit key, MIDI track; stable performance controls and automation mapping; a documented
version-1 format with its field set and permanent engine/parameter numbering. Storage keeps its
corruption recovery.

**Verification/acceptance:** nominal 120/180 arrangements and first-PLAY transient tests pass; effects
tails, muted pump events, packaged sample reverse/loop timing, MIDI transport, recordings and output taps
remain correct. Save/reload preserves events/controls; corrupt/torn saves recover and a rejected save is
reported, not silently reset. Verify link/map and stack reserve with all retained routes enabled.

**Risks/rollback:** drumline has independent voice/filter/sample dependencies; storage identity alone
does not prevent flash-window collisions. Do not install until the full layout and resource updater are
verified. Roll back to the hybrid-only checkpoint; keep LOOM installed/reference backup available.

## Phase 3 — Gated algorithm experiments

**Objective:** select complementary sounds with evidence, not fill a proposed engine list.

**Scope/dependencies:** complete arrangement baseline and budget. First compare a fixed two-operator PM
prototype/extraction with the removed rayon, rendered for comparison only, and a simple chip/noise baseline.
Next, only if useful, evaluate a bounded modal bank and a single tuned delay loop against the hybrid's
sampled attack and the kit's percussion.
The next engines (2026-11-17) supersedes this phase's ranking
and its extraction route: every candidate is a fresh spike, LOOM's engines are rendered against, never revived. Each
experiment is separate and disposable.

**Deliverables per experiment:** reference/candidate renders, curated musically contrasting patches,
actual note/start/voice/mode cost matrix, linked flash/RAM delta, stability and alias/pitch findings;
written promote/reject/defer decision. No production tasks assume any experiment ships.

**Verification/acceptance:** distinctive useful sounds in an arrangement; acceptable matched-loudness
listening; numerical/partition tests; target budget with effects/routes; no new dependencies required.
Predictable maximum topology and preset/control costs. Decide the minimum valuable curated set at
review rather than inventing a preset quota now.

**Risks/rollback:** acoustic overlap with hybrid, aliasing needing expensive oversampling, delay RAM
or mode setup making starts costly. Reject or keep offline; delete no proven production counterpart
until the replacement passes. Experimental branches are not the release lineup.

## Phase 4 — Consolidate and reclaim resources

**Objective:** simplify based on measured usage and costs.

**Scope/dependencies:** promoted candidates and stable arrangements. Remove omitted algorithms/assets
from the RESON-8 build/source manifest, preserving LOOM reference. Share only demonstrably common kernels,
coefficient preparation and tables. Separate old engine-specific preset/UI/generator dependencies.
Profile the highest real cost before changing arithmetic, placement, mode counts or slot layout.

**Deliverables:** lean dependency map, curated patches/kits, documented parameter IDs/versions and
resource classes, before/after linked map and target profiles. Explicit admission weights for sustained
voices and simultaneous starts. Remove redundant FX variants only if product scope and savings support it.

**Verification/acceptance:** exact optimizations preserve hashes under matching flags; approximate
ones pass agreed spectral/listening gates; complete arrangement still passes. No generic graph or
per-sample virtual dispatch introduced. Budget enforcement rejects unsafe configurations deterministically.

**Risks/rollback:** helper deduplication worsens RAM/XIP closure; largest-state unions retain old memory
cost; fixed point incurs target hazards. One optimization per comparison, revert when benefits fail
to exceed measurement variation or character changes are unacceptable.

## Phase 5 — System release qualification

**Objective:** verify the instrument as a whole and finish retained workflow.

**Scope/dependencies:** stabilized lineup, version-1 format, factory presets, feature manifest. Restore/verify
every retained editing/performance path, including MIDI/clock, P-locks, patterns/scenes/song, project
slots, packaged resources, output routes, shared FX and update/backup behavior. Test optional A2DP and
USB configurations independently and combined where supported.

**Deliverables:** acceptance matrix, archived benchmark pack, reproducible release build, supported-features
and polyphony matrix. No universal polyphony promise, and no legacy compatibility report — there is no
legacy data.

**Verification/acceptance:** repeated nominal and transient hardware tests; 30-minute music/long-note
soak and power-cycle/storage recovery; zero deadline/guard failures in supported arrangements,
stack and reserve gates satisfied. Event/PCM differences classified and reviewed. Verify new identity
and complete flash-window map before installation, with recoverable LOOM backups.

**Risks/rollback:** host cannot validate multicore cache, radio, hardware timing or power-cycle recovery.
Retain previous build/store backups and tested restore path; reduce supported configuration if it fails,
instead of silently adding latency or reducing quality.

## Smallest next engineering action

After design review, establish the **resolved, reproducible reference manifest** and feature scope.
Then approve and execute the separate-repo subtraction milestone, retaining hybrid playback,
sequencing/MIDI/UI/locks/save-load at every checkpoint. Revisit the architecture plan against that lean
baseline before implementing shared DSP or new algorithms.
