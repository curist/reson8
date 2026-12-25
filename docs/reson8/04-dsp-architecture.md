# Shared DSP and optimization architecture — Scout D

Provisional architecture guidance, not a framework implementation assignment. First complete the
separately reviewed subtractive extraction with retained workflow working, then revisit these
boundaries against measured needs of the lean codebase.

## Direction

Use plain C, bounded static allocation, block-level algorithm dispatch and a few inline DSP kernels. Retain specialized hot loops and represent patch data separately from runtime voice state. The current hybrid already follows much of this model: use it to constrain an adapter, rather than redesign it for symmetry. No runtime modular graph, per-sample virtual calls, generic connection buffers or arbitrary node scheduling are justified by current requirements.

A sound family is a curated musical label (piano, nylon pluck, glass, chip bass); an algorithm is a concrete bounded renderer (hybrid attack/additive, tuned-delay string, phase-oscillator voice); a primitive is an equation/state operation (two-pole step, linear interpolation, noise). Families can share an algorithm; hybrid combines several primitives. Family names must not become allocation or serialization identities.

## What the code already provides

| Component | Evidence | Recommendation |
|---|---|---|
| Float math | `base/include/fastmath.h:3–19`: float FPU only, no libm/FMA; measured accuracy contracts | Keep unchanged, including host `-ffp-contract=off`; do not unify with lower-accuracy oscillators by name alone |
| Damped recurrence | `app/dsp/hybrid.c:203–221,422–455` | Expose only after a second caller; preserve batched four-chain specialization and state convention |
| Noise | `hybrid.c:798`, `drumline.c:287,527`, `meng_dsp.h:28–36` | One tiny xorshift kernel may help maintainability; preserve seeds and signed/float mapping for PCM parity |
| Phase accumulation / anti-aliasing | `synth.c:295–314` PolyBLEP/phase wrap; `meng_dsp.h:22–26,55–66` fixed-point phase/pitch | Keep typed variants; test aliasing/overflow rather than force one numeric representation |
| Sample decoding | `sample.h:79–105`, `sample.c` | Keep IMA checkpoints/window cache for hybrid even if user bank omitted; separate bank management from decoder later |
| Envelopes | `synth.c:318–339`; hybrid has intrinsic three-stage partial envelopes | Share generic track envelope if retained; intrinsic envelopes remain specialized and must not be applied twice |
| Filters | `drumline.c:501–525` float SVF; `meng_dsp.h:68–85` fixed-point trapezoidal SVF | Audit topology, scaling and modulation before deduplication; same label does not imply equivalent response |
| Delay lines | `braids.h:14–27,43–60,68–75` tuned physical models, int16 lines | Reuse bounded storage/read helpers when two production algorithms need them; loop tuning/filter compensation specialized |
| Mix, pan, sends | `synth.c:2899–2904` key width + track pan; existing fx/output route | Keep track buses/effects outside algorithm; preserve per-key drum sends and stem tap placement |

## Minimal common boundary

```mermaid
flowchart TD
  P[LOOM workflow: UI MIDI sequencer locks] --> C[Command queue and timed control snapshots]
  C --> V[Voice lifecycle and resource admission]
  PATCH[Versioned preset: algorithm ID and performance mapping] --> C
  ASSET[Immutable calibrated assets] --> H
  V --> H[Specialized hybrid renderer]
  V --> S[Retained sample and drum paths]
  V --> E[Only promoted specialized algorithms]
  K[Small typed DSP kernels] --> H
  K --> S
  K --> E
  H --> MIX[Track gain pan buses and sends]
  S --> MIX
  E --> MIX
  MIX --> FX[Shared FX master and output ring]
  STORE[Native store, RESON-8 format v1] --> PATCH
  STORE --> P
```

This is an ownership map, not a runtime audio graph. Keep current static dispatch at first. The minimal
contract does not need a plugin registry, dynamic allocator, family interface, universal envelope, or
graph editor. Drumline can retain its own kit renderer while participating in the same track buses.

A compact algorithm descriptor is adequate: stable algorithm identity/version, voice-state size/alignment and pool class, maximum instance count, conservative steady/render-start cost hints, accepted parameter metadata, start, render and reset/stop entry points. Use switch/static function tables once per block or voice, with typed direct calls inside hot paths. The first adapter should contain only operations required by existing hybrid/sampler paths; cost hints can remain a separate scheduler table until demonstrated useful.

`start` receives note, velocity, resolved immutable patch and explicit retrigger information. `render` receives at most the chosen common block bound, pitch/control snapshot, key-held/release state, voice and per-core scratch, mono output, and timing phase. It returns alive/ended plus final valid-sample boundary when needed. Hybrid's `hyb_render_at(..., ph)` and final-sample handling (`synth.c:1480–1486`) demonstrate why phase and end semantics must be explicit. Never silently quantize note/p-lock events to the whole 64-sample chunk.

Do not require a generic sample-by-sample release callback: hybrid receives held plus damper state while synth uses envelopes. The contract can express note state without imposing common internal envelopes. A track-level all-notes-off/reset must deterministically free both current and pending slots. Patch lifetimes extend through all release tails, including engine/preset changes. Compile-time pools replace heap allocation. Per-core scratch cannot be shared concurrently; do not treat current dual-core scheduling as optional plumbing.

## Patch and parameter model

Keep stable musical control addresses in the performance/sequence layer, resolve them through algorithm-specific metadata at control rate. Each control needs range/default, continuous versus discrete behavior, interpolation domain, live-versus-next-note behavior and mapping version. Set identity, mode count and algorithm are discrete: never byte-interpolate them. Pitch ratios/decay times may prefer log-domain mapping; gain/pan need explicit ramps. Preserve existing 0..127 storage/P-lock timing initially; do not prematurely impose a new knob/page count. Existing nine-bit command-queue parameter ceiling and project lock indices are actual constraints (`synth.h:74–109`).

Separate immutable calibrated data (HYB1), editable patch bytes, precomputed control coefficients and private runtime state. Snapshot or double-buffer control state at a known boundary; do not pass mutable UI structs to worker cores. There is no migration to design for: RESON-8 inherits no saved data, so engine IDs and parameter meanings are named for the retained instrument at format v1 and permanent from then on.

## Optimization classification and gates

| Strategy | Classification | Evidence / gate |
|---|---|---|
| Reuse unchanged pitch/decay coefficient calculations | Potentially bit-identical | `hybrid.c:653–687`; compare full PCM hashes and event boundaries |
| Register/local cache windows; grouped reconstruction with same addition order | Bit-identical when proven | Current hybrid grouped 4x tests; build target and host parity, image deltas |
| Batch independent recurrences / compile-time hot loops | Equivalent math or bit-identical depending operation order | Current four-chain loop retains summation order; target latency benefit must be measured |
| Two-pole instead of complex rotation | Mathematically equivalent, numerically different | `hybrid.c:203–221`; long-note finite/level/spectral gates; not safe to claim bit-identical |
| Beating at cell control rate, linearly ramped | Perceptual approximation | Historical null 75.5 dB under note, <0.001 dB level change and listening pass in felt-cpu-next Trials; verify against exact reference |
| Level estimate/cull every fourth chunk | Musically acceptable scheduling/approximation | End may lag 64–192 output samples near −67 dBFS; still needs transient and denormal checks |
| Cull low-energy modes / cap strongest modes | Musical quality trade | Actual 12-mode cap, relative −40 dB cutoff; render/listen low-register late tails and inharmonic sounds separately |
| Half-rate tail with omitted high modes | Musical quality trade | Current 3400-Hz rule and at most two lost modes; family-specific, not global automatic policy |
| Skip silent voices / exact-neutral post stages | Bit-identical only if exact zero/pass-through | Preserve tails, pending steals, DC/filter state and FX sends; profile common chain first |
| Shared track coefficients | Exact only with identical inputs/state assumptions | Pitch/keytrack/velocity differ across voices; share static lookup or patch data, not stateful filters |
| LUT oscillator / saturation | Approximation | Spectrum, high-note aliasing, gain curves; table flash and cache compete with code |
| Fixed point conversion | New numeric implementation | Target cycles, overflow/limit cycle, tuning and long-tail comparison; no blanket efficiency assumption |
| Move hot code to SRAM | Placement trade | Existing pool/static data/RAM-code share a packed budget (`app/fm1.toml:35`); report linker and real block gain, preserve 8-KiB reserve |
| Adaptive mode count under load | Audible policy | Defer. Preset-fixed bounded quality tiers easier to reproduce; runtime changes risk timbre jumps and inconsistent replay |

Do not collapse mathematically equivalent, numerically equivalent and perceptually acceptable changes into a single “optimization” category. Grade exact transformations by hashes, numeric changes by null/levels/spectra, and timbral simplifications by curated blind audition and whole-song resource benefit.

## Cost of abstraction

For one damped mode, recurrence itself is two multiplies, one subtract and one summing add per internal-rate sample (analytic count, excludes memory/loop/control). A generic node call, input lookup, edge buffer write and reread could dominate that arithmetic. Four independent chains in registers are valuable precisely because the compiler sees the whole bank. A primitive inline helper can express the recurrence but should compile to the same code; an object per mode must earn its cost through assembly/target measurements. Broad static-inline headers also multiply code size: `hybrid.c:815–820` keeps exponential damper helper deliberately out of line to avoid RAM-code bloat. Use kernels for reusable equations, specialized loops for scheduling/memory locality.

## Resource policy

| Budget | Initial bound / method | Status |
|---|---|---|
| Output deadline | 256/44100 = 5.805 ms per block; at 320 MHz, about 1.858 million nominal cycles per core/block | Analytical conversion; two cores do not double the serial critical-path budget |
| Ring | Depth two; preserve present MIDI/output alignment and report minimum occupancy | Existing configuration, not permission to exceed sustained budget |
| Global/specialized voices | 16 global, six per track, four hybrid/cane slots; pending starts reserve capacity | Existing source policy; final supported polyphony needs measurement |
| Packed RAM | 475136 B gross, preserve at least 8192 B spare plus configured/verified stack limits | Platform gate; not all remaining bytes available to voice state |
| App flash | Historical slot 581564 B; verify selected baseline layout and measure linked image | Fixed slot evidence; final release margin set after minimal build |
| Resource/storage flash | Separate manifest of project objects, user/sample/calibration windows, resource regions and updater permissions | Unresolved layout; no allocation based on unshipped dual-region spec |
| Nominal CPU headroom | Provisional mean critical path <=75%, zero deadline failures in supported fixtures | Proposed target, subject to Phase 0 feasibility review |

Preserve existing steal order/fades for the initial extraction. For later heterogeneous allocation,
reserve both the global slot and algorithm-specific storage before committing a note. Prefer free,
released/quiet candidates using a deterministic priority/age policy; retain track ceilings and test
musical fairness. A transition must either own its pending state through the fade or reject/defer
predictably; it must never reinterpret live state as a different algorithm. Do not steal an unrelated
cheap voice if the missing resource is a heavy-pool slot it cannot free. Freeze a preset's complexity
at note start initially, so replay does not change timbre with incidental background load.

Keep existing global 16-voice, six-per-track and four-heavy-slot caps as initial reference behavior, not product promises (`synth.h:19–20,44`). In the clean fork, define explicit pools for hybrid and optional delay algorithms; count pending stolen notes as reserved (`synth.c:1676–1688`). Small compact oscillators should not consume a 3-KiB state slot unless memory budgeting justifies it. Start-cost and steady-cost estimates must be separate; admission must preserve musical priority and click-free fade, not hard-kill arbitrary quiet voices to hide underruns. Scheduler limits are guardrails; CPU/underrun gates must pass without routine load shedding.

Proposed budget method: map empty platform + sequencer/routing baseline, then hybrid-only system; record immutable payload, SRAM code, per-voice state, per-core scratch, stack reserve, delay/effect lines and flash resource regions separately. Measure target max/high-percentile whole-block costs with defined BT streaming and USB stem activity. Only then divide remaining guaranteed budget among algorithms/effects. Keep clock/voltage policy unchanged (320 MHz at bootloader rails). Never infer available CPU by summing isolated-kernel percentages.

## Reversible decisions and experiments

Ready: static C, block boundary adapter, immutable patch/runtime split, no graph, preserve hybrid. Delay until measurements: shared generic modal bank, fixed-point versus float for electronic kernel, more than four hybrid voices, separate heavy pools, removing common post stages, BT-audio/stem feature budget. Prototype each in host harness first; measure target cycles and musical fixtures before promotion. Cane's modal bell/drum (removed, kept as a reference for comparison) already overlapped with a new modal prototype; compare kernels/curated outcomes before creating another engine identity.
