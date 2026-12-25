# Hybrid assessment — Scout B, 2026-11-15

## Recommendation

Keep the existing hybrid as the first production reference, preserving its signal and retrigger behavior. It already separates immutable calibrated instrument data, runtime state and render functions well enough to wrap. Do not turn it into a generic resonator graph. Its piano results and CPU work are real; guitar is a successful offline experiment, not a shipped firmware set. Within RESON-8 it is the one retained synthesis engine (with the kit and MIDI tracks) and it keeps the name *hybrid* rather than LOOM's `felt`.

## Evidence and actual signal flow

- `app/dsp/hybrid.h:15–31`: HYB1 parser capabilities: 32 zones, 24 stored partials, six beating components, 8192 attack samples per zone; calibration rate 22050 Hz and peak 30000 pinned.
- `app/dsp/hybrid.c:33–123`: bounds/CRC/stride/family/pinned-field validation; records over limits refused whole. Unknown append-only extensions skipped. Zone selection by note/velocity, otherwise nearest matching root (`:154–177`).
- `hybrid.c:462–598`: recorded attack reads a zone's mono IMA stream, pitch-scaled and velocity-colored by cascaded one-poles. Linear crossfade hands over to measured complex partial coefficients with frequency stretch, detuning, three decay stages and low-frequency beating. No waveguide or feedback-excited resonator participates in the normal path. It is sparse additive resynthesis with sampled attack.
- `hybrid.c:273–277`: partial frequency is harmonic number × fundamental × sqrt(1+B·stretch·n²) × measured cents correction, then pitch ratio. Envelope stage times and rates follow source/pitch clocks; changing this changes character.
- `hybrid.c:189–206`: actual render cap 12 strongest stored partials; quiet modes killed at −40 dB relative to loudest. Tail uses 22050 Hz or 11025 Hz, fixed once per voice when at most two modes exceed 3400 Hz (`:670–683`). This deliberately drops modes: a quality trade, not an exact optimization.
- `hybrid.c:203–221,343–460`: damped two-pole recurrence `y_next=2 Re(p)y-|p|² y_prev`, two multiplications per mode per tail sample. Plain modes summed four independent chains a pass to hide target float latency. Beating gains ramp across voice-relative 16/32-tail-sample cells and rotate once per cell. This preserves call-split behavior; it is not a fresh ramp per render call.
- `hybrid.c:600–648,771–772`: set up two modes per 64-output-sample chunk before crossfade, spreading simultaneous note-on cost. Do not collapse all setup back into note-on.
- `hybrid.c:651–787`: control updates cache unchanged pitch/decay inputs, retune only after half-cent motion/stretch change, update decay stages every chunk, estimate level/cull/denormal kill every fourth chunk, normalize beating phasors. Arbitrary coefficient interpolation is unsafe because state represents previous samples under old coefficients; code reconstructs complex state for retuning.
- `hybrid.c:789–820`: invalid/missing set fallback is eight milliseconds of noise, not a playable substitute instrument. Damper is note-dependent additional release attenuation.
- `hybrid.c:462–514,577–578`: repeated strike retains a ringing tail and fades previous attack over 64 output samples, with gains compensating the previous damper. Slot owner tags prevent reinterpretation of cane state.
- `hybrid.c:823–838`: 11025-Hz tail reconstructed with phase-specific six-tap interpolation, exact source sample at phase zero. 22050-Hz path uses its own read/clock handling. History exists to preserve odd-length split reads.

## Resource facts versus estimates

Current direct host test measured `sizeof(hyb_voice_t)=2048` bytes. Firmware reserves four shared cane slots ×3072 B =12288 B (`synth.h:44–48`, `braids.h:71–75`); felt and cane together therefore cap at four, even though global synth has 16 and per-track maximum six (`synth.h:19–20`). **With cane removed, the four slots are the hybrid's alone** — a capacity decision to make explicitly when that subtraction lands, by measuring whether the 3072 B slot still needs to hold a smaller `hyb_voice_t`. State size saving does not immediately recover pool RAM: allocation remains 3072 B. Static assertion only requires state fit slot (`hybrid.h`, near end of voice struct). Host pointer sizes differ from target; target layout must be confirmed by ELF, not inferred from host sizeof.

Generated builtin read during this mission (`build/gen/hybrid_set.h:3–9`) contains 1696 B HYB1 +7872 B ADPCM +492 B checkpoints =10060 B immutable payload, eight zones and 15744 source samples. Generator verifies original committed record/attack consistency (`tools/gen_hybrid.py:24–46`). `tools/hybrid/SOURCE.txt` preserves CC0 provenance. No runtime FFT, spectral analysis or calibration dependencies belong in firmware.

Historic integrated build figures in the design spec are commit-specific (e.g. 17020 B incremental hybrid integration, `docs/superpowers/specs/2026-11-12-hybrid-engine-design.md:504–520,563`) and contain earlier record-size figures. Do not mix those with today's payload or claim today's net flash cost. Measure section/symbol sizes after the fork is buildable. Latest committed CPU work added code to save CPU; image and SRAM margins require a new map.

Reported hardware results, not rerun: `docs/superpowers/plans/2026-11-13-felt-cpu.md:187–188` records build FA75B917 4.5 points of one core/held voice and busy+felt at 120/180 BPM with zero trips/drops/underruns/note-start steals; cleanup b63303c has another passing single run. Latest read unroll, level decimation and cell-grid changes have host/listening results but **no hardware remeasurement**, explicitly in `2026-11-13-felt-cpu-next.md` Trials rows 1–3. Installed/reference and current-source performance must remain distinct.

## Fresh read-only host baseline

No repository files generated or modified. Existing generated headers used. macOS `tests/host/instr_count.h:16–23` reads `proc_pid_rusage(...).ri_instructions`: these are measured retired **host** instructions, not static instruction estimates, target cycles or target CPU percentages. Code-layout and harness differences matter. The full current checkout has unrelated staged edits and `app/pages.c` unresolved, so these establish the isolated engine's source baseline only.

Commands run from repository root:

```sh
cc -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DPLAT_HOST -Iapp/dsp -Ibase/include -Ibuild/gen -Ibuild/host -Itests/host -o /tmp/reson8-hybrid-test tests/host/hybrid_test.c app/dsp/hybrid.c app/dsp/sample.c -lm
/tmp/reson8-hybrid-test
cc -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Werror -DPLAT_HOST -Iapp/dsp -Ibase/include -Ibuild/gen -Itests/host -o /tmp/reson8-hybrid-prof tests/host/hybrid_prof.c app/dsp/sample.c -lm
/tmp/reson8-hybrid-prof
```

All hybrid tests passed: parser fallbacks, Python-reference joins, velocity coloration, release/pedal, re-strikes, bend, dirty slot/engine-owner state, finite bounded extremes, ends by 36.6 s for every-third-key sweep, split-call bit identity, grouped interpolation and cost gates. This does not establish sustained hardware stability or whole-system compatibility.

Stock 16-sample calls, held 1–2 s retired host instructions/output sample: A0 126, C2 127, C3 128, C4 122, C5 124, C6 105. Starts 7210–7451 host instructions. Its 16-sample harness is not the normal 64-sample ahead-render operating point.

For representative 64-call baseline, copied `hybrid_prof.c` to `/tmp/reson8-hybrid-prof64.c` only, replaced its relative hybrid include with the absolute source path, `o[16]`→`o[64]`, `n +=16`→64, render length 16→64, compiled with identical flags and includes. Held 1–2 s: A0 81, C2 80, C3 77, C4 74, C5 85, C6 69; starts 7204–7444. C4 first 10 ms 162, 10–50 ms 120, crossfade 50–100 ms 117; transient costs remain higher than steady tail. These one-run results agree approximately with historical 64-call host values; no cross-platform CPU extrapolation warranted.

## Integration hazards and reusable boundary

`synth.c:1448–1487` converts flat E/X bytes to seven `hyb_par_t` fields, resolves stable set identity, obtains cane storage and per-voice sample cache, picks per-core workspace, renders with absolute subblock phase, preserves final samples then terminates the envelope. Width is outside hybrid synthesis in track/key pan (`synth.c:2899–2904`). `synth.c:1676–1705` reserves current and pending shared slots while steals fade. Removing cane implementation must preserve the allocation backing felt until replacement is verified.

Reusable now: float math with no-FMA contract, IMA cache/checkpoint decoder, deterministic noise, gain/mix utilities, recurrence equations as tiny inline kernels with explicit state convention. Keep specialized: mode-bank block loops/order, attack/tail join, calibration and partial-decay stages, beating cell grid, two-rate interpolation, retrigger tail ownership. A reusable equation does not require generic shared voice state.

HYB1 family currently accepts keys only; guitar passed offline recipe (`hybrid spec:412,441,543–547`) but has no builtin identity or guitar-specific runtime semantics proven. `hyb_bank_hook` is firmware-zero, not shipping expansion support (`hybrid.h` comment; `hybrid.c:138–151`). `hyb_exp` is one mutable descriptor: multiple independent expansion identities would need lifetime-safe immutable descriptors, rather than overwriting an object active voices point to.

## Risks, opportunities, unresolved experiments

- Low frequencies/very small sin(step) amplify complex-state reconstruction error through division (`hybrid.c:212–216`); high-rate coefficient changes deserve long-note numerical tests. Existing finite sweeps support current bounds, not arbitrary modal use.
- Last-stage zero decay parses (only negative refused at `:94–95`); malformed-but-valid sustained sets can live indefinitely. New asset tooling must enforce musical lifespan/budget policy independently of parser memory safety.
- Current decay knob is recomputed when changed but stage coefficients must be checked for effective live updating; `hyb_tune:684–687,746–747` does not visibly force `hyb_step` solely on a decay change. Treat current behavior as baseline; verify before assigning generic macro semantics.
- Do not globally switch float to fixed point: target has single-precision FPU, no FMA; 64-bit integer multiplications have target-specific cost (`meng_dsp.h:3–6`). Benchmark each kernel and numerical envelope.
- Optimizations still worth testing: simplify unused common post stages only when exactly pass-through, prevent redundant per-voice control work, recalculate fork-only memory layout, profile core imbalance and BT encoding separately. Never copy historical CPU/flash targets as available headroom.
- First acceptance: engine adapter renders exactly the old isolated PCM across all 18 render cases and split boundaries; same event/steal fixtures; unchanged HYB1; source-derived target map; 120/180 BPM hardware runs with defined BT and USB states. A separate clean repo is compatible with this boundary and avoids stripping the working reference.
