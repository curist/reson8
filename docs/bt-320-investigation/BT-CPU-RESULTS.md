# Bluetooth CPU measurements at 320 MHz

2026-11-03. Initial on-device measurements on unit FM-1 0FD2, using the
standalone template/own-stack POC, **not LOOM**. SYS source 02, PLL1 off,
original rails `0B 1B` boot = now. No clock or supply change was made.

## Main finding

BLE MIDI has little cost in the audio-critical path in these tests. A2DP
streaming is materially more expensive: the standalone audio path rose
from **1.67% to 9.69%** of one core's wall time, about **8.02 percentage
points**. The audio feed stage (PCM conversion + SBC encoding + packet
assembly/queueing) accounts for about **7.4%** during streaming. Classic
radio C-handler time adds about **0.33%** outside the audio path.

With both A2DP and MIDI active, the audio path remained about **9.74–9.75%**
under MIDI clock or 200 CC messages/sec. Completed sample windows reported
zero local DMA/audio underruns. This is a short POC, not a LOOM song/soak
test or a guarantee of lossless wireless audio.

The historical 15–16% idle LOOM reading (2026-11-01) is separate. It is an
audio-render deadline fraction, not total system CPU utilization, and has
not been remeasured on today's evolving custom fork. Do not simply present
15% + 8% as a measured LOOM Bluetooth result: cache pressure, CPU1 overlap,
the actual song, UI and MIDI application handling all need a LOOM A/B.

## Method and metric definitions

- Same instrumented binary for all cases, Bluetooth compiled in throughout.
  The logical radio-off baseline means BLE disabled and A2DP off at runtime;
  it is not a separate compiled-out-radio image or an RF power measurement.
- The same USB MIDI C4 note, velocity 16, was held for each window and
  released afterward. This is a quiet, simple sine-render workload. Settled
  for two seconds before each capture. MIDI clock/CC messages do not change
  the template's voice, but CC messages update its display.
- TIMER4 (24 MHz) records exclusive domains: render, audio feed/SBC, input/
  USB tick, BLE IRQ, BR/EDR IRQ, radio polling, UI, other. Nested higher-priority
  interrupts are charged to their own domain, not counted twice.
- **Audio path** = exclusive render + audio feed/SBC time. Excludes nested
  timer ISR time and radio ISR time. The platform's usual audio meter includes
  elapsed timer preemption inside render, and rounded to about 2% without
  A2DP vs 11% with it. LOOM's internal `PR_ALL` profiler ends before the
  platform's Bluetooth encoder and therefore misses that encoder cost.
- IRQ figures time the C handlers, not the complete assembly save/restore
  envelope. Instrumentation adds cost and can alter cache layout; no
  uninstrumented A/B calibration of the observer was performed.
- The main loop continuously polls; there is no ordinary OS idle percentage.
  OTHER is **not idle/free CPU**, and radio_poll share is **not compulsory
  audio-deadline overhead**. Both consume whatever foreground time is
  available. Their rate changes when UI or audio work occupies the core.
- The template uses core 0 only. LOOM's CPU1 job scheduling and waits are
  absent. All application rendering continues during the BT measurements.
- A2DP: Audioengine A2+, 44.1 kHz SBC, joint stereo, 16 blocks × 8 subbands,
  encoder bitpool capped at 46 (`BA_BITPOOL`), after negotiation allowed 2..53.
  MIDI peripheral connection: macOS Audio MIDI Setup; traffic sent through
  `FM-1 0FD2 Bluetooth`. 48 clock messages/sec represents 120 BPM at 24 PPQN;
  CC tests send CC74 with changing values at 200 messages/sec.

## Results

Percentages are fractions of elapsed wall time on core 0. SBC is included
in Audio path; do not add those two columns. BLE/BR IRQ columns are outside
the audio path. Pool/flash figures from the size study do not predict these.

| Case | Seconds | Audio path % | Feed/SBC % | BLE IRQ % | BR IRQ % | Poll % | UI % | Peak render us | Local xruns |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| BLE disabled, A2DP off | 20 | 1.670 | 0.064 | 0 | 0 | 14.204 | 0.126 | 116 | 0 |
| BLE advertising | 20 | 1.670 | 0.064 | 0.010 | 0 | 14.222 | 0.127 | 117 | 0 |
| MIDI connected, idle | 20 | 1.688 | 0.066 | 0.116 | 0 | 18.413 | 0.130 | 121 | 0 |
| MIDI clock, 48/sec | 20 | 1.710 | 0.066 | 0.151 | 0 | 18.405 | 0.139 | 119 | 0 |
| MIDI CC, 200/sec | 20.03 | 1.703 | 0.066 | 0.224 | 0 | 0.123 | 88.206 | 124 | 0 |
| Audio enabled, disconnected; MIDI idle | 10 | 1.688 | 0.066 | 0.119 | 0 | 19.609 | 0.130 | 116 | 0 |
| A2DP streaming, MIDI disabled | 20 | 9.690 | 7.404 | 0 | 0.326 | 17.533 | 0.127 | 658 | 0 |
| A2DP + MIDI connected idle | 20 | 9.666 | 7.374 | 0.044 | 0.319 | 18.007 | 0.139 | 659 | 0 |
| A2DP + MIDI CC 200/sec | 20 | 9.749 | 7.434 | 0.173 | 0.365 | 9.374 | 38.557 | 704 | 0 |
| A2DP + MIDI clock 48/sec | 20 | 9.744 | 7.424 | 0.089 | 0.327 | 17.932 | 0.152 | 685 | 0 |

Nominal audio deadline is about 5805 us per 256 frames. Peak render figures
are observed elapsed render-block durations (including nested tick time).
They are not maxima established by a long stress test.

### The template UI is a separate major cost

The per-message “last MIDI” display makes changing CC traffic expensive in
the foreground. With MIDI-only CC200, UI occupied 88.2% of wall time and UI
frame rate fell to about 35.8/sec, while the audio path stayed near 1.70%.
With A2DP+CC200 it was 38.6%, under the slower BLE connection scheduling
used alongside audio. Clock messages are explicitly excluded from that
display and UI time stayed near 0.14–0.15%.

This is real template UI work, **not evidence that BLE protocol processing
requires 88% CPU**. Nor does it prove LOOM has the same display behavior.
The render/IRQ/background separation matters: a single unqualified “BT CPU
percentage” would conceal this distinction.

Radio polling ran roughly 34k iterations/sec in the first baseline. Its
14.2% share persisted even with BLE disabled, because this binary still
polls the compiled radio adapter. Under MIDI CC200 the UI left only about
180 polling calls/sec, and the recorded polling share shrank to 0.12%.
Do not treat that reduction as BT becoming cheaper under load, or add the
raw poll share to LOOM's audio meter. A future bounded/event-driven poll
schedule could reduce foreground work, but was not implemented here.

## Failures / reliability limits

- An initial 30-second A2DP+clock profiling run timed out waiting for a USB
  counter reply. It is excluded from the results table. A subsequent probe
  still showed streaming, no crash record, unchanged clock/rails, and all
  1440 clock messages counted. Cause of the control-reply failure is unknown.
- The host reader then gained up to three query attempts. The successful
  20-second repeat needed **zero retries**. Do not erase the earlier failure
  from the record or call this a completed stability validation.
- Intermediate radio log: `i8971` equals the prior 11 setup MIDI messages +
  4000 CC + 960 clock + 4000 CC test messages; the reported input ring lost
  count was zero. Radio CRC failures were also present (e.g. 5176 beside
  28928 good receptions at one probe). Zero local xruns does not imply zero
  RF errors/retries or an undisturbed MIDI clock.
- Traffic generation measured Mac→FM-1 receive work. TX-heavy/duplex MIDI,
  controller-central scans, other codecs/devices, both FM-1 units, heavy
  songs, power cycles and battery operation remain to be profiled.

## Implementation / artifacts

The profiling-only changes are confined to `bt-320-poc`'s worktree. They are
not a production fm1-base feature patch. Exclusive accumulator and nested/
timer-wrap/interrupt-state host test: `device/cpu_profile.h` and
`investigation/cpu_profile_test.c`. Hooks wrap audio/timer/BLE/BR IRQ bodies,
radio polling, audio feed and template UI. Private query framing is
`F0 7D 50 46 01 F7`; replies contain 22 u32 values encoded in 7-bit groups.
It reads counters and resets only the diagnostic render peak.

`measure_cpu.py` performs controlled captures; `run_cpu_midi.py` runs the
MIDI sequence. Raw snapshots, per-second samples and machine-readable means
are in `cpu-results/*.json`; `cpu-results/SUMMARY.md` is generated by
`summarize_cpu.py`, which also verifies exclusive time sums to 100%.

Profiling firmware: `builds/cpu-profile.fwsc` (matching ELF alongside it).
SHA-256 `55bc3d1e265574cec933ed6f16c56f5567bcf47deb049a3f353ed36c3160cbb4`.
Image 187472 B, data+bss 61088 B, pool 78984 B. Firmware checks passed and
the exclusive-accounting host test passed. The earlier A2+ fix/fixed-level
patch is preserved separately in `pre-cpu-profile.patch`; the original
working firmware artifacts remain available.

At the final sample the A2+ was disconnected (audio mode enabled but no
stream), BLE MIDI connected idle, and the test note had been released. The
owner was told it was safe to unplug; no further device access was needed.
The device remains on the instrumented standalone test app, not LOOM.

## Follow-up priorities

1. Validate the selected real LOOM Bluetooth build with a fixed song and
   platform/engine/encoder/radio timings, mean plus worst-block/xrun data.
   SBC on core 0 is a substantial cost to budget; MIDI transport was much
   smaller here, but application MIDI handling can add its own work.
2. Preserve the owner's performance goal: reduce overhead **during playback**,
   not merely obtain a lower number when silent. An idle-only bypass is not
   the target. Profile active-block mixing, neutral master stages, parameter
   recomputation, buffering and CPU1 dispatch/synchronization before changes.
3. Event-driven foreground/UI work can reduce polling/redrawing and possibly
   cache interference, but is not by itself a demonstrated reduction of the
   historical 15–16% audio-render baseline.
