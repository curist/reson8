# RESON-8 discovery dossier

2026-11-15. Status: recommendations for review; no implementation authorized by this dossier.

Maximize musical expressiveness per unit of computational cost. Sound quality, complete arrangements,
predictable real-time behavior and immediately playable presets take precedence over engine count or edit depth.

## Scope and provenance

The owner prefers a focused fork in a **separate folder/repository**, preserving LOOM as reference.
The discovery investigation made no changes inside LOOM. This dossier now lives under
`docs/reson8/` in the new repository scaffold. Repository creation and documentation copying were
subsequently authorized. The owner later confirmed upstream sync complete; imported source revisions are recorded in
`../upstream/source-manifest.json`. The discovery measurements below remain historical. No firmware format, dependency or engine has been changed.

Inspected source: `$WORKSPACE/fm1-loom`, HEAD
`1aa6fd0817c66e9c86b7eb4f2b8d89978ed65288`; base gitlink
`679f2cc380f49191b63558b99b3dcddfc67b285b`. At the start of discovery, the working tree had staged edits and an unmerged
`app/pages.c`. References describe inspected working files unless explicitly historical. Neither this
tree nor the installed firmware is automatically a reproducible reference build. Ancestor workspace
instructions in `$WORKSPACE/AGENTS.md` govern clock, platform provenance and builds.

Evidence labels: **source fact**, **historical measurement**, **current host measurement**, **analytical
estimate**, **proposed acceptance target**. Host instructions are not pi32v2 cycles. No new hardware
measurements, flashing or device probes were performed. Generated headers used by host checks already
existed and must be regenerated from pinned source in Phase 0.

## Recommended direction

Use a clean, provenance-preserving extraction rather than a from-scratch firmware rewrite. Keep the
eight-track sequencing/performance semantics and the platform/audio infrastructure. Start with hybrid,
the kit and MIDI; sample decoding stays as internal plumbing, since
the hybrid's attack and the kit's sample model read it, but the user bank and sample management are
gone. Keep unsupported engines in the LOOM reference, outside the initial RESON-8 build.
Preserve the existing data model during extraction, but the persistence format is RESON-8's own from
version 1: clean firmware, no legacy data to import.

The clean fork is a product scope decision, **not evidence of a CPU saving**. Linker garbage collection
already removes unreferenced sections (`docs/FLASH-BUDGET.md`). Measure what removal actually saves.
Broad engine deletion before UI, parameter and persistence boundaries are understood would cost reliability.

## Terms

### Owner refinement incorporated after the scouts

Use a **subtractive rebuild of a minimum working system** in the separate repository: start from a
fixed working LOOM snapshot, subtract by subsystem, and keep hybrid playback, sequencing, MIDI, core
UI, locks and save/load functional. Do not rebuild these around a silent audio skeleton. Extraction
is a separately reviewed implementation milestone; revisit provisional DSP architecture afterward.

Track source-code reduction, linked firmware/static-memory reduction and runtime/deadline efficiency
separately. They are distinct outcomes; unlinked file deletion does not save CPU.

The checkout advanced externally during discovery to clean HEAD
`81794cd9318f9b4dcb8b5313d797de49458c5a27`. This mission issued no source/index/branch mutations.
Findings remain tied to the inspected snapshot. Phase 0 must review the intervening delta; the initial
unmerged state is historical, not the final checkout status.

* **Sound family:** keys, plucked strings, bass, bell, pad, drum or other musician-facing category.
* **Algorithm:** hybrid attack/tail, bounded modal bank, PM pair or delay loop.
* **Primitive:** oscillator recurrence, delay read, envelope, noise, filter or mixer.

Many families may share one algorithm. Hybrid may use several primitives. Families do not allocate
voices and do not require separate engine classes. An acoustic and an electronic preset may share code.

## Read order

Latest setup decision: the new repository includes fm1-base and felucca-bsp as tracked source, not
submodules. `08-repository-foundation.md` defines this Step 0 and supersedes earlier references to
submodule setup in the new fork. Original component SHAs remain provenance, not Git dependencies.

1. `01-loom-audit.md`: retention and hidden dependencies.
2. `02-hybrid-assessment.md`: preserve the actual instrument.
3. The next engines: the engine design (2026-11-17); it
   replaced the synthesis research once at this place in the list, which is removed.
4. `04-dsp-architecture.md`: common boundaries and specialized kernels.
5. `05-performance-strategy.md`: evidence and repeatable gates.
6. `06-migration-plan.md`: separate-repository extraction milestones.
7. `07-open-decisions.md`: decisions and missing evidence.
8. `08-repository-foundation.md`: single-repository setup and upstream porting.
