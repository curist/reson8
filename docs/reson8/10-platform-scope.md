# Platform scope — revised

**Owner correction:** preserve base/BSP as supporting infrastructure. RESON-8 is the one maintained
product; deep platform pruning is not an extraction milestone. Keep structure and proven behavior,
adapt build entry points, and make targeted changes only where they clearly benefit the instrument.
The earlier candidate-removal process below is historical investigation, not an execution mandate.
Flash-layout ownership is an explicitly requested targeted exception; see [flash design](11-flash-layout.md).


The same subtractive approach applies to **fm1-base and felucca-bsp**, not just application engines.
RESON-8 needs the dependency closure of our selected working LOOM configuration, its build/package,
update/backup tooling and relevant tests. It does not need to remain a general-purpose firmware SDK.

## Evidence from the current active build

The inspected `app/fm1.toml` selects `ble = true`, `ble_stack = "own"`, pairing, central, A2DP,
USB MIDI host, ten-channel USB capture, dual core and audio ring depth two. Wi-Fi is not enabled.

In `base/tools/build.py`, `build_app()` selects vendor radio units only when
`(BLE and not OWN) or WIFI`. Our configuration bypasses that branch. The Wi-Fi branch does use SDK
Wi-Fi/wpasupplicant libraries and lwIP; it is not part of this LOOM build. The own Bluetooth stack
compiles from the local platform/BSP sources. The presence of SDK support in the generic builder is
not evidence that the firmware links those libraries.

However, the inspected package path still reads three SDK packaging assets through
`base/tools/fm1pkg_make.py`: `uboot.boot`, `cfg_tool.bin`, `cfg/eq_cfg_hw.bin`. Firmware compilation
and complete update-package construction therefore have different dependency sets today.

This is source-path evidence, not a new clean build or SDK-access trace. Recheck the resolved
post-sync source and actual compile/link/package commands before trimming. If that selected path
no longer needs an SDK checkout, do not reintroduce one. If it still needs packaging inputs, retain
only that proven requirement; no unrelated SDK library support follows from it.

No decision depends on whether the community can now build every possible radio/network feature
from open source. Scope is our working instrument, not the capabilities of other firmware projects.

## Retention boundary

| Retain until proven unnecessary | Candidate for subtraction after dependency validation |
|---|---|
| LLVM firmware toolchain path and native host tests | JieLi compiler/Docker fallback and vendor-toolchain acquisition |
| FM-1 board/startup/interrupt/cache/flash support | Other board/example/firmware support absent from our build/tests |
| Own Bluetooth stack and enabled MIDI/A2DP features | SDK-backed vendor Bluetooth and Wi-Fi/lwIP integration |
| MIDI, USB host/capture, audio ring, core scheduling | Unused alternate configuration branches |
| Storage, update loader, backup and package validation | Unused platform examples/templates, once tests no longer depend on them |
| Current required package inputs, notices and hashes | SDK input requirements not reached by the selected package path |
| Relevant host/simulator/diagnostic fixtures | Tests solely for intentionally removed platform capabilities |

Table entries are not deletion commands. Shared RF, clocks, crypto, timers or USB helpers may serve
multiple configurations: directory names and conditional compilation alone do not establish safe
removal. Templates may be test fixtures; preserve or replace those fixtures before removing them.
Do not drop A2DP, USB stems or MIDI central merely because Wi-Fi is excluded; these are current
features and any later product cut is a separate decision.

## Execution and gates

1. Import the selected working source faithfully into the monorepo; capture the active configuration
   and compile/link/package input manifest. Source pinning still waits for sync-complete confirmation.
2. Establish working `make build`, `make host`, `make test` and required package/update checks.
3. Trim one inactive platform capability at a time in separate commits. Remove its build options,
   sources/assets, docs and exclusive tests together; retain tests for the supported instrument.
4. Verify each commit: retained event/audio results, linked map and symbols, firmware/package/loader
   checks and no clock/rail/scheduling regression. Confirm expected dependency disappearance using
   actual commands/input accesses where practical. Keep SDK packaging behavior unchanged unless
   deliberately tested otherwise.
5. Record source reduction, firmware/static-memory changes and runtime changes separately. Unlinked
   Wi-Fi deletion mainly reduces maintenance scope; do not claim it improves CPU or flash.

After success, unsupported Wi-Fi/vendor-stack/compiler configurations should fail clearly rather
than silently entering removed code. Roll back the individual capability-removal commit on regression.
Original upstream repos remain the place to recover optional features later; RESON-8 need not carry them.
