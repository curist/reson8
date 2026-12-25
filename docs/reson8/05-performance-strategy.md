# Performance, testing and migration strategy

Scout E; read-only inspection, 2026-11-15. No test execution, build, device connection, installation or codebase modification. All numbers labelled historical below come from repository records, not a new benchmark. Current checkout has staged changes and an unresolved `app/pages.c` merge; neither HEAD alone nor the dirty working tree is yet a reproducible release baseline.

## Established constraints and measurement units

- Preserve rated-320 policy: 320 MHz and bootloader-owned rails; never obtain headroom by raising clock/voltage (`../AGENTS.md`, local fork policy; `RATED-320.md`).
- Audio runs at 44.1 kHz; current render blocks are 256 frames, about 5.805 ms. Two cores are enabled. Current ring depth 2 adds about 11.6 ms output latency and about 4 KB RAM (`app/fm1.toml:19`, `:26`, `:41`). Audio render, output DMA and radio deadlines must be assessed separately.
- Hardware profiler counts a 24 MHz timer, not 320 MHz CPU cycles. One sample is approximately 544.218 timer ticks (`tools/hw_bench.py:3-12`, `:25`); label exported values ticks/sample. Converting to CPU cycles is analytical (multiply timer ticks by 320/24), not a direct instruction/cycle measurement.
- A render block exceeding 100% is not automatically an underrun: ring depth absorbs isolated spikes. Conversely a good average does not prove output deadlines. Ring code retains output when empty, repeating a previous half; reports underruns and prematurely flushed MIDI queues (`base/device/audio_ring.c:3-24`, `:41-44`). This affects clock alignment as well as sound.
- App guard is a protective fallback, not capacity: with no ring it trips on three >92% blocks or >85% moving average; with ring it uses >100% at zero spare and sustained demand (`app/engine.c:171-198`). Must report trips alongside underruns and note admission steals.
- Existing global synth pool 16, max 6/track (`app/dsp/synth.h:19-20`); hybrids additionally occupy shared cane slots. Dynamic note admission estimates a track cost and uses 0.6 load share for two cores, 92% direct or 100% ring thresholds (`app/dsp/synth.c:1774-1803`). These constants are policy/history, not guarantees for different algorithms.

## Existing tooling worth preserving

| Tool/evidence | Measures | Limits / retention |
| --- | --- | --- |
| `tests/run_tests.sh:3-8,54,101-115` | DSP/sequencer/store/undo units; full simulator scenarios, layout audit, USB taps, browser/package/update checks | Writes build directories and generates assets; not run during discovery. Keep behavior tests for retained workflows; prune engine-only cases only after an explicit retained-feature manifest. |
| `tests/host/hybrid_test.sh:3-16` | Set parser, corrupt/unknown records, zone lookup, Python twin/reference windows, join, damper, retrigger/bend | Host unit correctness; cannot establish target cache/CPU behavior. |
| `tests/host/dsp_hash.sh:3-29` | Exact per-case hashes; missing/changed case fails | Reference is optional local build artifact. Archive references with source/compiler/fixture identity; do not treat a skipped hash check as pass. |
| `tests/run_tests.sh:72-75` and `tests/host/hybrid_render.sh` | Hybrid rendering and saved hashes | Separate reference and candidate executables required for equivalent/approximate changes. |
| `tests/host/eng_bench.*`, `hw_bench.*`, `split_bench.*` | Host instructions, host nanoseconds, isolated engine/kernel/split work | Host instruction counts are relative evidence, not FM-1 cycles. `app/host.c:344-364` executes cpu2 synchronously; no actual parallel cache/race/deadline validation. |
| `app/engine.c:22-39,2079-2110`, `tools/perf_read.py:62-109` | Aggregate stages, slowest block, per-voice/core cost, start flags, timeline and surrounding trace | Preserve aggregate plus worst-block instrumentation; reset/read windows explicitly and record diagnostic overhead. |
| `tools/hw_bench.py:3-12,68-88`, `app/dsp/bench.c` | Target kernel min/median/max; warm vs expanded flash code/RAM path | Fastest of 64 suppresses interrupt noise: useful lower-bound kernel cost, not worst-case callback latency. Writes build/hw_bench.json. |
| `base/tools/build.py:106-149,1224-1282` | App slot and packed SRAM reserve, section sizes; optional static stack analysis | Maintain 8192 B reserve; check explicit stack_check configuration rather than assume enabled. Retain map/ELF/disassembly and measured stack high-water. |

Existing relevant simulator fixtures include `guard.xy`, `guard_ring.xy`, `loadmodel.xy`, `firstnote.xy`, `ticks.xy`, `tempo.xy`, `xlocks.xy`, `recknob.xy`, `midicc.xy`, `midisteprec.xy`, `projects.xy`, `backup.xy`, `slots8.xy`, `migrate*.xy`, `engines_v[2-4].xy`, `samples.xy`, `slice.xy`, `upload.xy`, `usbtracks.xy`.

## Historical baseline: useful evidence, not current capacity

`docs/superpowers/plans/2026-11-13-felt-cpu.md:182-188` records repeated changes in baseline composition and compiler/code layout. On `FA75B917` the accepted reduced-mode tail recorded 4.5 percentage points per held hybrid voice (four voices = 18% render; not full app). Busy + felt recorded 120 BPM load 80%, peak 89%; 180 BPM 76%, peak 88%, zero trips/dropouts/underruns/note-start steals. Cleanup build `429C614D` recorded 65/83 and 78/89, zero same counters; **one run per tempo**. Both should be retained as provenance, not extrapolated into a RESON-8 voice promise. Earlier trials showed note-start costs ~11–15% of a core per voice and serious stealing while average load appeared acceptable (`:170-176`).

Historical compiler comparison `docs/LLVM-2315.md:40-49`: native LLVM app 558660 B vs JieLi 572420 B; SRAM free 11352 B vs 10288 B, 475136 B budget, cpu2 deepest stack 2092 B vs 2128 B. Historical hybrid app nearly filled slot: 581512/581564 B (`docs/FLASH-BUDGET.md:4-5`); optimization got 579220 B (`:35`). These are different source snapshots, not additive savings. New repo must build its own authoritative map. Existing large idle/routing/UI/BT costs mean engine savings alone do not predict full-system headroom.

Workspace rules explicitly warn a single build's dropouts vary (1 and 8 on same song), and code layout alone changes slowest block by ~2 percentage points (`../AGENTS.md`, Measuring audio load). Repeat comparisons and use `aud all` means plus deadline counters; do not crown sub-point wins.

## Reproducible baseline package

Before implementation in separate repo, select an explicitly resolved reference commit; do not resolve this checkout's conflict in the planning mission. Preserve LOOM branch/tag or clone and archive any wanted dirty state separately; a branch records commits, not uncommitted staged/conflicted files. Record parent/base/BSP SHA, submodule status, SDK/toolchain checksums, generator inputs, build flags, device ID/clock/rails, firmware package hashes, resource images and project/sample fixtures. Native pi32v2 LLVM is existing default (`Makefile:11-22,43-55`, `build.sh`); new folder must fix Makefile workspace path inference, local submodule paths and toolchain lookup rather than copy build artifacts. No new dependency is needed for this plan.

For every fixture report: fixture/source hash, reference/candidate build IDs and source SHAs, preset/resource version and hash, seed, tempo, block size and partition, core count, output routes, active MIDI/BT/USB state, note starts and releases, algorithm instance/mode counts, effects, measurement duration, counters before/after, per-core/stage mean and max, worst timeline, ring occupancy, normal voice-limit steals versus load-admission steals. Build IDs alone insufficient: workspace records that bt changes are omitted from build_id hashing.

## Retain 120/180 scenarios, add transient coverage

1. Preserve legacy busy composition exactly as the control. `tools/measure_load.sh:881-922`: dense T1 kit, T3 four-note eighths, T4 sixteenths, T5 beat triads, T6 offbeat triads, conductor C/Am/F/G. `--heavy` adds T7 knit unison-7 triads, `--felt` adds T2 four-note grand chords on half bars. Default tempos 120,180; 5 s settling, 60 s window, slowest/profile/ring read (`:924-958`). Tool resets unsaved project unless `--prepared --only busy` (`:10-12`); adaptation must preserve fixture identity and avoid UI-list-name drift. Its `--heavy` (knit) and `--felt` options name engines RESON-8 does not keep: run them against the LOOM reference build only, and give RESON-8's own fixtures their own names once the lineup is subtracted.
2. Run old control without felt, hybrid control, then proposed RESON-8 arrangement with matched musical roles. The decided lineup (hybrid, kit, MIDI) makes these separate labelled fixtures, not a silently changed historical baseline; the removed engines stay available as reference renders only.
3. Proposed sustained test: 30 minutes low/mid/high held voices + releases, then full 8-track arrangements, 120 and 180 BPM, effects tails; alternate reference/candidate three paired runs minimum, five when result near variance. Hardware run only after approved implementation phase and normal backup/install workflow.
4. Proposed transient fixture: cold boot first PLAY; simultaneous 8-track chord/drum starts; worst low notes and maximum modes; overlapping releases/retrigger/voice stealing; dense P-lock changes at same boundary; engine/preset/resource changes; section and pattern transitions; MIDI bursts/clock changes; USB host/10-channel capture, Bluetooth MIDI central/peripheral, optional BT audio separately and combined. Capture first five seconds too: current busy profiler clears settling window, hiding startup peaks even though guard counters include them.
5. Separate effects costs: bypass, each active effect solo, max feedback/long tail, both sends/returns with automation, output limiter/routing and USB/BT each toggled. Test tail after voices silent; bypass must not misclassify live tail as silence.
6. Numerical fixture: all notes/velocity/parameter extrema for ten-minute tones and release tails; pitch bends, rapid controls, denormal-scale decay, repeated retriggers; finite output, bounded energy, monotone/expected decay, no stuck voices, deterministic reset. Vary render partition (1, 7, 32, 64, 127, 256 samples) and identical MIDI timestamps; one/two-core sums and events preserve defined behavior. Host tests establish mathematical behavior; target soak confirms precision/cache/concurrency.

## Proposed acceptance gates (policies, not measured facts)

- Every retained sequencer/MIDI/P-lock/persistence/sample workflow passes its scenario with assertions, not merely process exit. No deleted engine case is hidden as pass; record unsupported old sounds explicitly.
- Exact refactors: sample hashes identical with same arithmetic/flags and partition tests; changed float evaluation order must be classified separately, despite mathematical equivalence. Approximations: record level/peak/difference and STFT window metrics, tail excluding silence; initially use prior hybrid goal spectra >=40 dB under note as a comparator (`felt-cpu.md:26`), not universal perceptual proof. Curated blind listening across bass/mid/treble and arrangements decides acceptable character changes.
- Nominal arrangement at 120 and 180: zero new crashes, guard trips, dropouts, ring underruns, MIDI early queue flushes and **load-admission** steals in every paired run; ordinary steals only at deliberately tested voice cap, documented. Output latency stable. Zero errors needed even if earlier script permits 5 drops before aborting.
- Provisional new instrument target mean critical path <=75%, preserving ~25% for MIDI/parameter/note-start variability; verify a feasible budget in Phase 0 rather than promise it. Worst ring deadline passes at every tested schedule; report maximum and >100% runs rather than invent percentile precision from sparse snapshots. Retain ring2 initially; don't silently increase latency for CPU headroom.
- Packed SRAM spare >=8192 B, link slot fit, no stack guard violations, static stack analysis resolves all reachable indirect/recursive paths or lists bounded exceptions; measured stacks remain inside configured limits under combined stress. Set permanent flash headroom after minimal build, not from obsolete 52-byte historical residue.
- Polyphony is a matrix (algorithm,preset,pitch/start rate,effects/routes), never a single engine count. Admit only configurations measured within nominal budget; distinguish sustained voice weight from start burst weight. No claim of 16 hybrid voices without target measurements.
- Sound quality decision includes attack/join/release, top-octave aliasing, bass tuning and dense arrangements, not just sine accuracy.

## Persistence and separate-repository migration

Current persistence is **not a stable binary ABI**. `app/project.c:5-12` stores raw validated settings and LZ-compressed patterns across six objects with CRC and previous-copy fallback. Struct-size assertions and positional TP indices are serialization decisions (`:60-80`); formats 10..21 accepted (`:51`, `app/app.h:134`). Presets format 11 (`app/project.c:81`), separate engine revision markers V2/V3/V4 (`:88-99`), backup magic LM8B/version1 (`app/app.h:77-78`) are independent version dimensions. Track engine ID12 formerly Wheel becomes felt only with correct marker; unknown revisions rejected (`app/project.c:423-446`). Existing replacement policies already substitute presets for removed engines; this loses timbre semantics and must be reported, not described as compatibility.

Recommendation: RESON-8 is a clean firmware, so it defines its own format once, as version 1, and engine
and `TP_*` numbering are permanent from that point. There is no legacy reader, importer or substitution
report (no existing projects or presets): LOOM's six-object LZ layout, engine revision
markers and `LM8B` backups are evidence of what not to inherit, not a contract. What does carry over is
the musical data model (tracks/patterns/sections, notes, automation, locks) and the recovery behaviour —
CRC plus previous-copy fallback, a rejected save reported rather than silently reset — because those are
properties of the data, not of LOOM. Sample slots/loops/rates/resource hashes still need a manifest, and
it names packaged material only: RESON-8 ships no user bank. The untouched sources still implement the old
216 KB user-bank map (`app/fm1.toml:51-52`, `app/app.h:60-61`), so the packaged-region direction is
decided but not landed: do not assume it exists until the subtraction and flash milestones implement it.

Format tests: version-1 fixtures for roundtrip, CRC/truncation, unknown future revision, missing packaged
resources, maximum-size song/automation, unchanged source bytes; torn-save and previous-copy recovery.
Save/reload tests must verify actual event/lock values. LOOM's `engines_v*.xy`, `migrate*.xy`, store
fixtures and backup scenarios stay as reference artefacts, not as an oracle RESON-8 must satisfy.

## Decisions needing evidence

- Exact minimal feature manifest, output routes and sample bank policy: repository audit + user review; don't drop USB/MIDI clock alignment with ring.
- Sustainable hybrid and heterogeneous polyphony, per-core admission/start budgets, mode count, RAM-vs-flash code placement: target benchmarks.
- Ring2 retention initially ready; smaller latency experiment only after margins measured.
- New-format version separation ready; legacy import is decided out (clean firmware, no existing data).
- Clean separate folder/repo approach is practical, but select resolved reference and preserve local history/licences/attribution; no branch/new repo created during discovery.
