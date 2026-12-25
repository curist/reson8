# Decision register

Recommendations are not implemented. Owner review precedes implementation. Evidence links are in
the numbered assessments; source references describe the inspected dirty snapshot.

## Decided by the owner

| Decision | Choice | Consequence |
|---|---|---|
| Sound lineup | Keep **hybrid** (LOOM's `felt`), **kit** and **MIDI**; keep `sample` user-facing for milestone 3 (internal-only would delete 18 of the 19 surviving presets, so it is milestone 4's call); remove knit, rayon, jacquard, bellows, cane, voile, slice and trio | Settles the starting roster, not a closed one: milestone 1 maps the dependencies of those eight removals, milestone 2 subtracts them, and later engines return as budget/philosophy-bound experiments (`ROADMAP.md`) |
| Legacy data | **None.** Clean firmware from scratch: no LOOM projects, presets, user samples or engine numbering carry over; no importer and no substitution policy | The `ENGINES_V2/V3/V4` tables, `EG_RETIRED` substitution and preset import path are deleted with the engines; engine numbers and `TP_*` indices are defined once as RESON-8 v1 and permanent thereafter |
| Engine identity | RESON-8's own numbering from v1; engine numbers are pinned explicitly and removals leave holes | No neighbour shifts when an engine goes; a hole is invalid everywhere (`eg_valid`), never played as knit |
| Old store formats | **Refused**, not converted: the LOOM format-version loaders (`migrate_old`, the octave/arp/delay translations) and their fixtures (`migrate.xy`, `migrate17.xy`, `store_v10..v20.bin`, `presets_v7/v8/v10.bkp`) are removed | Current-format bounds, CRC, truncation and torn-write checks stay; an old save is reported unreadable rather than half-imported |
| Sample packaging | No user bank and no upload/import step; the 12 factory samples (88,608 B) are **one** resource region at `0xC1000`, 22 sectors, written by the update loader from the same package | Removes LOOM's partial-install failure mode; `samples.c` keeps diagnostics/audition, loses BEGIN/WRITE/READ/ERASE; backups cover project/preset data only. The region serves the `sample` engine and the kit's sample model only — the hybrid's attack is its compiled `hybrid_set.h`, so its output cannot depend on it. Slice and its four breaks go with it |
| Storage identity | `PROJ_MAGIC "RSN8"` (the container's magic), `APP_BACKUP_MAGIC "R8BK"`; format v1 landed on 2026-11-17: `PROJ_FORMAT` is the container's `version 1`, the presets object has `RSPR`, `PRESETS_FORMAT` is gone (implemented) | No LOOM project, preset, kit or backup is read: a foreign magic reads as an empty slot *before* the pattern stream is loaded, and stored kits survive a preset save only from this format. The price is a one-time reset of the FM-1's own settings and of RESON-8 development projects; the v1 field set and the presets object's own marker are phase 2B's |
| Factory-reset plan | The packer advertises `VM` = the store pool (`0x97000`, 42 sectors) and `BTIF` = the presets (`0xDE000`, 2 sectors) | A "WIPE USER DATA" clears projects and presets and keeps the sounds region, the panel calibration, the staging band, the radio settings and `key_mac`; it used to erase `0x93000..0xEA000`, the bank and the calibration included |
| Install contract | The loader stays lenient (a resource failure never fails an update); `make flash` (RESON-8's own path, `tools/device.py`) confirms the region afterwards and exits non-zero when it is missing | Installers we do not own keep the loader's behaviour and the unit shows "sounds missing: reinstall"; the stricter exit is our command's, not the platform's. `make flash` backs up with `R8BK` and retries with the running firmware's `LM8B` before installing |
| Naming | Plain names; the hybrid keeps its name for now; no new names from LOOM's weave vocabulary | Display names live only in `EG_NAME` (`synth.c:70`), so a later rename is a string change |
| Project/preset format v1 | **B: a tagged container** (after **A′ was tried and blocked**). The container: object 0 carries magic + `u16 version 1` + `u16 count` + arena length/CRC + `u32 hdr_crc` + a table of `{u32 tag, u32 off, u32 len, u32 crc}`; sections `SETG` (settings head + packed tracks, inline), `PATT` (`patterns_t`, in the LZ'd arena of objects 1..6), `PRES`/`KITS` (inline in the presets object, which gets its own magic `RSPR`). **Object 0 is written last** — the commit point — so a torn save keeps the previous project and the existing previous-copy search still recovers it. Bodies are frozen; **additions are new sections**, so a new per-track parameter array or a per-step array goes in the arena (23,004 B packed, a fixture project uses 1,717) without a bump ever again. `APP_BACKUP_VERSION` 1 → 2, and a pre-v1 backup is refused loudly rather than restoring payloads that read as absent. **Implemented 2026-11-17 on `format-v1`, seven commits** — [the record](23-format-v1-record-2026-11-17.md) has the format as built, the measurements and the deviations from the plan. **A′** (keep the frame, append a tagged tail to object 0) was chosen first for its ~150-line cost, then blocked by both gates: `settings_pack` rebuilds object 0 from RAM so every save drops the tail (measured 674 → 645 B on a plain load), keeping it needs a 512 B staging buffer or a store re-read, the presets object's three length-equality sites and two fixed-length writes would discard all presets and then zero the kits, `dump_check` refuses the grace word it relied on, `MEMORY FULL` is not a message that exists, the 512 B cap fits neither the presets object's 468 B spare nor object 0 at capacity — and it cannot host the growth that matters (`trk_t.par[]`, `patterns_t`), which is most of LOOM's 21 bumps. **A** (bump per field) and **C** (field-level stream) are rejected as before | Design: format v1 |
| Licence | **MPL-2.0** for the work as a whole, file by file as each header says: the CR-78 models, the Melodee working-memory union (`meng.h`) and the recorded 909 hat are gone, so no GPL-3.0-only material remains (replace the hat's bytes rather than delete its row, and drop `meng.h` rather than relicense it) | The factory row `hat` keeps its place, rate and name, so no index, preset or `dsp_hash` line moved; `assets/cz1-factory/` (Casio's CZ-1 tones, no licence granted) went with them, so nothing unlicensed is left; see [the licence and sound record](19-licence-and-sound-record-2026-11-17.md) |
| Felucca's LOFI, form (spike [41](41-chip-section-spike-2026-11-21.md)) | **`lofi` as engine 5**, on the shared chip kernel — **landed 2026-11-21** ([record 42](42-lofi-engine-landing-2026-11-21.md)); **`pulse · chip` retired** and its five sounds are `lofi` presets (owner's preference; the spike agreed — the float path was the cheapest of the two at 5.03 ticks a sample and carries their tone) | The spike's two rounds could not tell either candidate from their engine on four of five patches, so fidelity chose nothing; features and shape did. A mode on the pulse left three of eight knobs dead (no unison/detune/spread). **`STEP` landed as their own model** — the one row the ear gave to theirs: the staircase owns the amplitude and our ADSR is a gate only (`cfg_t.amp_gate`), and the STEP round heard no row as different. The kernel's p1 ticks came in **+0.72 over the plan's ±0.4 line and the owner took the cost**; why it is over is not established (record 42 §4) |
| Felucca-Engines, after hearing | **LOFI stays, WHEEL is dropped**. The LOFI page came back `yes both` on all five pairs and a clean control; WHEEL's two percussion registrations had already lost to PM `organ` in the round, and the owner dropped it rather than hear it again with its FX | Two pages of blind pairs, their engine against our named nearest, one gesture a pair ([record 34](34-engine-port-assessment.md) §6b, the design, pages under `build/felucca/`). LOFI's form was the spike's question and is settled — engine 5, the row above; the only thing of theirs in the tree is the wave RAM table, transcribed with its licence line |
| Engines after the assessment | **Enhance existing engines; port none**. PM kept as is; the pulse grows into the pad engine (unison, a second interval, ring); presets may be tuned. Fresh spikes for a vocal voice, an organ and phase distortion are welcome, not committed | The 2026-11-17 rule against reviving LOOM engines stands; upstream LOOM's and our fork's engines, and Felucca-Engines, are render references. Open questions: [the to-do list](TODO.md); evidence: [the assessment](34-engine-port-assessment.md) |

## Ready to make

Latest owner direction: vendor fm1-base and felucca-bsp into the new repository with no submodules.
Keep `base/` and `base/bsp/` paths initially; preserve original source revisions/history and port ledger.
See `08-repository-foundation.md`. Establish this working monorepo before subtracting engines. Plain
upstream cherry-picks need path translation; prefer reviewed ports over automatic cross-repo merges.

| Decision | Recommendation / alternative rejected | Evidence and consequence |
|---|---|---|
| Repository strategy | Separate focused repo, selectively extract from frozen LOOM; keep LOOM history/reference | Owner direction; unity coupling and dirty index mean blind deletion or a branch alone is insufficient (`01`) |
| Preserve musical workflow | Keep sequencing, tracks/patterns/scenes/song, MIDI/clock, P-lock semantics, queue, routing | Existing sink/event boundary is usable; rewriting these does not improve synthesis cost (`01`) |
| Initial sound reference | Hybrid unchanged behind current adapter — now the only retained synthesis engine | Actual measured additive tail/sample attack already optimized and tested; kit covers percussion, and cane's pluck/bow roles have no retained replacement, by decision (`02`) |
| Common boundary | Block/control lifecycle, explicit state/workspace/resource caps, specialized hot loops | Existing timing/ownership more valuable than a generic signal graph (`04`) |
| Primitive sharing | Small kernels and coefficient helpers with explicit numeric/state contracts | Duplicating a few helpers can be required for RAM/XIP closure; do not deduplicate by appearance (`04`, FLASH-BUDGET) |
| Algorithm ownership | Keep hybrid mode/join/retrigger and loop-network internals specialized | Different state, control and stability contracts; one oscillator algebra is not one instrument (`02–04`) |
| Voice policy | Retain current fixed slots/caps initially; adapt toward measured resource classes | Four hybrid/cane slots coexist with 16 global slots; heterogeneous voices aren't interchangeable (`01–02`) |
| Params/presets | Stable semantic performance IDs plus versioned algorithm payload, bounded mapping | Existing TP indices are serialized and used by locks/MIDI; no arbitrary knob reinterpretation (`01`, `04–05`) |
| Persistence | RESON-8's own format from v1; no LOOM bridge and no importer | Raw layouts, marker-specific IDs and sample references were LOOM's problem, not a compatibility contract we inherit (`05`); keep torn-save and previous-copy recovery |
| Scheduling | Keep ring2, dual-core ownership and existing output paths initially | Deadline protection and queue alignment are tuned; ring is not sustained CPU headroom (`05`) |
| First new synthesis test | Fixed two-operator PM against the removed rayon, which survives only as a LOOM-reference render for offline comparison; modal and delay candidates follow only if justified | Complements hybrid more directly; existing algorithms are comparison baselines (`03`) |
| Resource enforcement | Link/map/stack reserve gates plus measured runtime admission and start limits | Source caps and average CPU alone cannot prove real-time safety (`05`) |

These answer the twelve architectural questions. The lineup is decided (above), so this table is about
how it is built, not what to build: no engine is removed from the LOOM reference, and the eight removals
are omitted from the RESON-8 build after dependency validation, with corresponding UI/assets removed there
only after regression gates. Runtime graph, global fixed-point conversion and arbitrary polyphony expansion
are rejected as initial work, not forbidden future experiments. What remains of the lineup work is its
dependency mapping — not the legacy-data policy, which no longer exists.

## Requires repository investigation or scope review

| Question | Experiment / decision needed | Blocked milestone |
|---|---|---|
| Which LOOM state is authoritative? | Owner selects wanted resolved commit; archive staged/unmerged state and compare installed/reference sources | Phase 0 |
| What is the minimum playable feature manifest? | Review A2DP versus MIDI BT, ten-channel USB stems, host MIDI, retained performance features and FX modes independently (sample/slice and user upload are decided: gone as user-facing features) | Phase 1/2B |
| Flash placement, capacities and erase policy? | **Closed (2026-11-16, milestone 3).** The map is built as designed: one factory-sounds region at `0xC1000` (22 sectors), the pool, calibration, presets and staging unmoved, the bank's windows free; the packaged region's write, the reset plan and the boot-record gate are covered by host tests. See [the record](17-packaging-record.md) and [the handoff](18-handoff-2026-11-16.md) — hardware acceptance is the outstanding part, not the decision | — |
| Degree of legacy compatibility? | **Closed: none.** Clean firmware, no existing projects or presets; the LOOM reference is source evidence only | — |
| New storage schema immediately or later? | **Closed: immediately, and done (2026-11-17).** RESON-8's own format v1, defined once; nothing to bridge; a later field is a new section, never a bump | [The record](23-format-v1-record-2026-11-17.md) |
| How many macros/pages? | Prototype mappings using current P-lock/CC/UI constraints and representative patches; never make raw algorithm coefficients universal macros | Control UI beyond hybrid parity |
| Guitar readiness? | Trace offline source/set generation, validate HYB1 family semantics, asset license, note/release/retrigger behavior and listening results | Guitar promotion only |
| Hybrid live decay semantics? | Test whether changing decay alone updates stage coefficients as intended; preserve current output pending deliberate fix | Performance-control contract |
| Portable platform provenance? | Audit absolute local submodule URLs/build path inference, exact BSP pin and license/generated-resource ledger | New repo reproducibility |

## Requires hardware benchmarks

| Question | Experiment and decision rule |
|---|---|
| Real sustained/start cost after latest hybrid optimizations? | Paired reference/candidate 120/180 runs, first-PLAY and chord bursts; host instructions cannot settle this |
| Final polyphony and admission weights? | Algorithm/preset/pitch × voice/start rate × FX/routes matrix; report specialized slot and global steals separately |
| Exact CPU budget? | Proposed critical-path mean <=75% is provisional; calibrate with worst transient/ring recovery and musical target, then enforce |
| Flash and RAM headroom? | Fresh full linked map including packed code/data/pool, resources/updater, stack high-water; retain >=8192 B spare and set release flash margin from measured minimal build |
| Shared versus specialized kernel placement? | Compare linked flash, RAMtext, spills and target timing; keep duplicate helpers when closure/cache needs it |
| Float versus fixed for any kernel? | Compare bounded numerics, target disassembly and soak; account for documented 64-bit-multiply/load hazard; no blanket choice |
| Reduced modes/sample rates or dynamic complexity? | Matched-loudness listening/spectral tests plus target savings; prefer preset-fixed complexity until adaptive transitions proven inaudible |
| Are new PM/modal/delay voices worthwhile? | Compare existing rayon/cane/sample sounds on musical breadth, quality and full arrangement cost; promote only successful experiments |
| Ring latency reduction or better core split? | Only after baseline fits; measure event/USB/MIDI alignment, contention and underruns, not isolated render speed |

## Optional later experiments

Coupled resonator networks; larger wavetable palette; adaptive mode budgets; additional hybrid identities
with immutable lifetime-safe descriptors; further code/RAM placement tuning; lower-latency ring. Granular
is deprioritized. None receives a committed implementation task or shipped-engine promise.

## Review requested

The owner supports subtractive extraction of a minimum working system. Select the fixed reference
state and finalize retained feature scope, then separately review the concrete extraction milestone.
Keep hybrid, sequencing/MIDI/UI/locks/save-load working throughout subsystem removal. Revisit this
provisional architecture against the lean baseline before implementing new DSP. Engine counts, macro
counts and final polyphony remain reversible until measured.
