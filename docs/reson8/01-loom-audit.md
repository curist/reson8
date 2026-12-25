# Scout A — LOOM retention and clean-fork audit

**Consolidation update:** the owner selected subtractive extraction from a fixed working LOOM copy.
Keep hybrid/audio, sequencer, MIDI, core UI, P-locks and save/load working throughout. The original
silent-skeleton suggestion has been removed; Phase 1 in `06-migration-plan.md` is authoritative. The
dependency findings remain applicable. The initial unmerged checkout later advanced externally to a
clean commit; see provenance in `00-north-star.md`.

**Lineup decided:** keep hybrid (LOOM's `felt`), `kit` and `midi`; keep `sample`
as an internal codec and bank reader only; remove knit, rayon, jacquard, bellows, cane, voile, slice and
trio; drop the user sample bank in favour of factory material packaged in the one install. The retention
rows below are the findings that decision was made against — read "keep hybrid first" and "initially
omit others" as that eight-engine set, and nothing is removed from the LOOM reference.

**Clean firmware (same decision):** RESON-8 inherits no LOOM projects, presets, user samples or engine
numbering, so the import-conversion, substitution and compatibility advice in these rows describes the
source, not work RESON-8 owes anyone.

Read-only inspection, 2026-11-15. Source: current working tree at HEAD `1aa6fd0817c66e9c86b7eb4f2b8d89978ed65288`; base pinned `679f2cc380f49191b63558b99b3dcddfc67b285b`. The index reports `UU app/pages.c` plus numerous staged modifications (FX, synth, seq, persistence, UI and v20 fixtures). No conflict markers were found in pages.c, but its index remains unmerged. This tree is not a reproducible committed baseline. Do not resolve it, switch branches, commit it, or interpret existing build artifacts as built from these sources during discovery.

## Recommended direction

A clean separate repository with an explicit source manifest is reasonable; a rewrite of the sequencer/platform is not. Preserve LOOM's reference repository/history and exact base/BSP pins. First obtain an owner-selected resolved reference commit; capture staged/working diffs separately if they contain wanted work. A branch alone does not preserve uncommitted or unmerged state. Carry source provenance and licenses into the new repository (app/fm1.toml describes GPL-3.0-only firmware plus MPL/MIT/Apache/BSD components; LICENSING.md is the dependency ledger). Build the minimal vertical slice from existing tested components, then remove dependencies only when its regression fixtures pass. This is a future plan, not authorization to create or trim anything now.

## Dependency map

```mermaid
flowchart TD
  HW[FM-1 AC791N board / bootloader] --> BSP[base/bsp chip + loader]
  BSP --> BASE[fm1-base plat.h / device / host]
  BASE --> APP[app/app.c unity integration]
  UI[pages.c + ui.c + midicc.c] --> PROJECT[project state / project.c + lz.c]
  UI --> QUEUE[engine.c command queue]
  PROJECT --> SEQ[seq/pattern + seq/seq]
  QUEUE --> SEQ
  SEQ --> SINK[seq_sink_t]
  SINK --> SYNTH[synth.c voice control + algorithms]
  SINK --> DRUM[drumline + sample dependencies]
  SYNTH --> MIX[engine.c mix + sends]
  DRUM --> MIX
  MIX --> FX[fx.c / master]
  FX --> BASE
  SAMPLE[sample.c + generated assets + samples.c upload] --> SYNTH
  SAMPLE --> DRUM
  PROJECT --> STORE[base storage / backup / raw sample windows]
```

`app/app.c:7-15` textually includes gfx_loom.c, engine.c, project.c, pages.c, ui.c, midicc.c, samples.c, plat_loom.c: this is a unity integration boundary, not independent modules that can all be copied selectively without their private declarations. DSP/sequencer are separately optimized translation units (`app/fm1.toml` o2 list). Keep the unity wrapper initially; trim engine tables/dispatch through deliberate compilation changes later. `ui.c:195-199` demonstrates static private forward declarations into midicc.c.

## Retention matrix

| Area | Class | Evidence and required boundary |
|---|---|---|
| Board, loader, hardware I/O, platform ABI | KEEP | base/include/plat.h is the host/device contract; app/app.h:85-99 implements callbacks; base/bsp owns chip/loader. Keep exact local forks/pins. Parent AGENTS.md requires bootloader-owned 320 MHz/rails and forbids app supply raises; preserve existing power exception in base. |
| Audio output, interrupt contract, output ring | KEEP | app/app.h:13-17 defines 256 frames (~5.805 ms at 44.1 kHz); app/app.c:98 app_render; app/fm1.toml audio_ring=2 adds two blocks (~11.61 ms) and ~4 KB RAM. This is buffering, not extra sustained compute budget. |
| Patterns, scenes, arrangement/song, sequencing | KEEP / ADAPT | pattern.h:13-26: 8 tracks, 8 patterns each, 64 steps, 4 notes/step, 32 scenes, 64 song slots, 96 lock lanes; seq.h:87-108 sink callbacks already separate event generation from audio. Preserve behavior and data fixtures; adapt dependency on synth parameter/engine enums. Sections correspond to scenes/song rather than a separate section abstraction. |
| Performance workflow: conductor, throws, tricks, players | KEEP | seq.h public methods and pattern.h components/groove data; pump ghost callback seq.h:102-106 means muted musical events still drive effects. Removing auxiliary tracks silently breaks arrangement behavior. |
| MIDI notes, transport and clock, recording | KEEP | engine.c:980-1015 dispatches note, CC/PC, clock/transport; 1071 drains platform MIDI. seq_key_midi prevents echo, seq_ext_clock handles 24ppqn (seq.h:335). Preserve channel assignment/master scene behavior and MIDI-only track (not a synthesis algorithm). |
| Voice allocator and control scheduler | ADAPT | synth.h:17-20 gives 16 global melodic voice slots and per-track ceiling 6; synth.c:1774-1800 admission estimates measured track cost; 1803-1830 allocator prioritizes track cap, free slots, release/age fallback, with 15 ms steal fade (line 39). Specialized cane/felt line slots and knit caps mean 16 is not homogeneous polyphony. Preserve tags, release, mono/legato/glide semantics; replace engine-specific cap assumptions only behind regression tests. |
| Dual-core scheduler / cost accounting | KEEP initially / ADAPT | engine.c:1618 render_sub, 1642 synth_order; synth.c:3416 sorts sounding voice costs. engine.c:1151-1196 schedules one-block-lag effects separately; 1564+ master scheduling overlaps jobs. This tightly tuned implementation is valuable; do not combine a synth rewrite with a scheduler rewrite. |
| Sound engine implementations | REPLACE incrementally in new repo | synth.c combines generic voice state/filter/mix with embedded algorithms; synth.c:199 o[16] generic state is not the whole per-voice allocation; caches at 205+, cfg/state 140-202 add significant RAM. engine.c also separately owns drumline tracks. Replacement dependencies include algorithm-specific UI labels/ranges, presets, factory generator, P-locks, cost model, line slots, host tests. Keep hybrid first; initially omit others from new build only after selected vertical slice works. No removal from LOOM. |
| Parameter model and locks | ADAPT | synth.h TP_* enum includes engine knobs, common envelope/filter/gain/player, drum per-key extensions and MIDI settings; synth.h:132 NTP_SOUND establishes saved sound prefix. pattern.h:145-149 lock uses uint16 parameter and byte values, LOCK_NONE=255. engine.c:101-105 ppar/epar overlay; 611-645 separate synth and drum/aux lock paths. Renumbering TP_* or engine IDs breaks LOOM's saved data — which RESON-8 does not inherit, so its own v1 numbering is free. Stable performance IDs can adapt existing lane mechanism; categorical parameters need discrete semantics, not generic smoothing. |
| Presets, project persistence | KEEP mechanisms / ADAPT schema boundary | project.c:72-98 explicit preset sizes/formats and ENGINES_V2/V3/V4 flags; 413+ project validation/substitution, 1066+ preset loading; app.h:33-78 pools 8 project slots and backup objects. Existing code already substitutes retired engines, which preserves structure but not sound. Import converter should be explicit, report substitutions/unmapped locks, preserve source backups. No binary compatibility promised for new identity. |
| Samples, slices and ADPCM codec | KEEP provisionally / ADAPT packaging | sample.h:2-23 documents mono IMA ADPCM, 32-frame caches/checkpoints, random-access extra decode costs and threading; synth.c:1064+, 1141+, 1264+ sample/slice render; caches are global for all 16 voices at synth.c:205 plus four loop-crossfade caches. Removing sampler UI does not prove sample codec/assets unused: hybrid and drums must be audited first. |
| User bank upload/protocol | OMIT the upload path; keep the rest | Decided by the owner (2026-11-15): no user bank, factory material packaged in the same install. `samples.c:52` also carries PROF/BENCH/SOUND diagnostics and audition, which stay. `sample.h:42-54`'s raw user flash map and `app.h:22-78`'s bank windows are what the packaged-region design replaces. |
| Two sends, shared FX, master | KEEP routing / ADAPT selectable lineup | fx.h:2-8 two sends + master EQ/compressor/limiter/groups. engine.c:1151-1158 lag compensated chorus/delay/plate, SPU extra predelay, lofi/phaser synchronous. fx.h:50-55 reserves 11200 int16 samples per delay side, 32768 reverb samples, 5760-byte slot state. Trim FX variants only after measuring linked size/CPU and migrating numeric mode IDs; FX choice affects tail lifetime and core scheduling. |
| Bluetooth MIDI/central and A2DP | INVESTIGATE separate choices | app/fm1.toml enables own BLE stack, central/pairing and A2DP with pooled ~13 KB queue; it is not one simple feature. Keep MIDI requirement distinct from optional A2DP SBC CPU/flash/RAM load. No evidence-based automatic removal yet. |
| Ten-channel USB audio and host mode | KEEP provisionally / budget decision | app/fm1.toml USB record 10 channels; engine.c:1090-1136 per-track taps and second-core scratch; removes RAM/processing if excluded but loses useful recording workflow. USB MIDI host is separately enabled. Choose based on target recording scope and measurement, not synthesis engine count. |
| Host simulator, dumps, regression scenarios, generators | KEEP relevant fixtures | tests/run_tests.sh:54-55 unit suites, 66-75 optional DSP and hybrid hashes, 86-108 host/scenario tests. Existing tests write build/, so none were executed in this read-only mission. Generated names/presets/words are UI/ABI dependencies, not removable residue. |

## Costs and hardware constraints

- Historical measurement, not newly verified build: docs/FLASH-BUDGET.md opening records hybrid build 581,512 B against 581,564 B app slot (52 B margin). File also finds no broad dead-code windfall: gc-sections already used, forcing shared fastmath inlining worsened flash, RAM/XIP far-call closure causes justified duplicate helpers. Do not promise savings from abstract deduplication.
- base/include/plat.h:20-32 describes SRAM executable code placement, packed layout, far-call limits and inability of RAM paths to freely call XIP routines. A shared helper may enlarge or slow instruction fetch paths rather than save them.
- base/bsp/docs/CPU.md:5-32 reports observed 64-bit multiply/16-bit-load interaction failures at 360 MHz; 320 MHz applicability is unresolved there. Fixed-point cannot be assumed free or safer than existing float. Require target disassembly and soak if introducing 64-bit multiply hot loops.
- Preserve static/pool linker budgeting, boot/core2 stack reserve and output ring until fresh map evidence exists. Source comments are not a measured current linker map.

## Extraction direction

Use the agreed subtractive approach in [the migration plan](06-migration-plan.md), after
[Step 0 monorepo setup](08-repository-foundation.md). Start from the fixed working LOOM source,
vendor the selected local platform/BSP revisions and remove unwanted synthesis subsystems in small
verified commits. Keep hybrid playback, sequencing, MIDI, core UI, P-locks and save/load operational.

Avoid copying all dependencies without a manifest or reconstructing the musical workflow around a
bare audio skeleton. Keep the original repositories and fixed references for inspection/recovery.
The source manifest and tests determine what can be removed; directory boundaries alone do not.

## Risks / unresolved questions

- Which resolved source commit should be the reference, and are the staged v20 FX/persistence changes intended for RESON-8? Existing artifacts may predate them.
- What minimum user-facing workflow is truly required at first playable release: conductor/throws/weave, USB stems, A2DP? These are product-scope decisions; their costs require target measurements. (User sample upload and the slice engine are decided out.)
- Resource-region spec vs current source must be settled before assigning flash budgets or choosing sample import strategy.
- Inspect full dependencies of generated headers and platform local patches in the destination; local .gitmodules absolute URLs are not portable distribution configuration.
- Project import preserves sequence only if notes/drum bit masks, engine maps, lock semantic IDs and source sample identities are mapped. Unknown sounds must be reported, never silently claimed equivalent.
- Current private unity dependencies make a directory-copy boundary misleading. Keep wrapper initially and split only when needed for ownership/testing.

Acceptance for a later extraction milestone: same deterministic sequencer/MIDI event traces for retained fixtures at 120/180 BPM; same hybrid reference output; no undefined imports/default engine IDs; bounded allocations and map-fit; target callback timing and underruns no worse under matched retained-feature settings. These are proposed gates, not results measured here.
