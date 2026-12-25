# Bluetooth options after the acid/303 removal

2026-11-03. This report supersedes the numerical recommendations in the
earlier `deb0810` studies. Branch `bt-fit-study` was rebased with autostash
onto **`f66894942ba642a2e105fd340e3664b3b26e4780`**. Main-checkout edits were
not imported or modified; at capture the only tracked main edit was a host
test, which is not part of these firmware builds. The main checkout was
clean of tracked changes at the final check.

This snapshot includes acid removal `6a1253a`, the newer scope fixes and
the per-core working-memory changes since `deb0810`. This comparison is not
an isolated A/B of the acid commit alone. Base remains `569b5ea` plus the
working POC fixes and measurement helpers; BSP `cd76d43` is unchanged.

## Uncut matrix: actual rebuilt numbers

All values are bytes. App slot 581564; static RAM 98304; pool must keep
8192 bytes free. Uncut configurations retain five undo levels, full Jacquard
and all remaining engines, including CZ/phys, with synth/kit rendering in RAM.

| Mode | Old image, deb0810 | New image, f668949 | Flash free / over | New data+bss | New pool / 303104 |
|---|---:|---:|---:|---:|---:|
| None | 571128 | 550552 | 31012 free | 88516 | 289728 |
| MIDI only | 622340 | 601616 | 20052 over | 100840 | 289728 |
| Audio only prototype | 621272 | 600636 | 19072 over | 111320 | 299328 |
| Both | 656812 | 636124 | 54560 over | 121512 | 299328 |

The new images are 20576–20724 bytes smaller, depending on the radio mode.
Static RAM is only 156 bytes lower for none/MIDI/both, and 204 bytes lower
for audio-only, after all intervening changes. Pool use is unchanged.
This is mainly a flash improvement, not a solution to Bluetooth's RAM cost.

Baseline RAMTEXT is 72160 bytes; radio builds use 72592 / 73728, so the
earlier RAMTEXT overflow is gone. Oversized image/bss totals used the same
nonflashable diagnostic link as before. The no-BT baseline and every fitting
candidate below used the normal physical memory map.

## New fitting examples

Each row is a complete combination. These are measured feasible examples,
not proofs that no smaller cut or different optimization exists. No row
was installed or approved as a product change.

| Mode | Musical changes | Memory/placement changes |
|---|---|---|
| MIDI only | Keep every remaining engine and five undo levels. Remove Jacquard's four extra high-note pitch levels; keep all 9 tables, all 16 frames and the scan envelope. | Move the unchanged 4134-byte engine parameter copy `epar` from bss to pool. Keep synth and kit rendering in RAM and `ramtext_extra=40960`. |
| Audio only | Keep every engine and all 16 Jacquard frames/scan envelope, but remove its extra pitch levels. Undo 5→4. | Move kit rendering to flash; keep synth rendering in RAM. `ramtext_extra=20480`; unchanged 13368-byte audio packet queue moves to pool. |
| Both | Remove CZ and its 64 factory presets; retain phys/noise/trio/wheel. Remove extra Jacquard pitch levels, keep all 16 frames and scan envelope. Undo 5→2. | Same kit-render/packet-queue placement as audio-only; synth rendering stays in RAM. `ramtext_extra=20480`. |

Removing the extra Jacquard pitch levels reduces WT from 71424 to 36864
raw bytes (34560 saved). It loses their high-note anti-aliasing protection,
but does not halve frame/morph resolution as the old audio-only A probe did.
Kit rendering in flash needs load/dropout profiling. Relocating `epar`
preserves its content/capacity; normal initialization clears both memory
regions before app startup. Runtime operation still needs validation.

### Resulting normal-map budgets

| Mode | Image | Flash free | Data+bss | Static RAM free | RAMTEXT / capacity | Pool / capacity | Pool free |
|---|---:|---:|---:|---:|---:|---:|---:|
| MIDI only | 566680 | 14884 | 96712 | 1592 | 72552 / 73728 | 293864 / 303104 | 9240 |
| Audio only | 577852 | 3712 | 95368 | 2936 | 51628 / 53248 | 312696 / 323584 | 10888 |
| Both | 570676 | 10888 | 95576 | 2728 | 51628 / 53248 | 312696 / 323584 | 10888 |

Pool beyond its 8192-byte reserve is 1048 / 2696 / 2696 bytes respectively.
Flash space for audio-only is still narrow; static RAM remains tight across
the candidates. None of these margins establishes runtime reliability.

## What changed compared with the old recommendations

- MIDI-only no longer needs CZ excluded: the new measured example keeps it,
  every other engine and all five undo levels, at a Jacquard high-note quality
  tradeoff and one buffer relocation.
- Audio-only can now retain every engine and all sixteen morph frames,
  instead of eight frames. Four undo levels fit rather than three.
- The measured both-enabled example no longer needs phys excluded and
  retains two undo levels instead of one. It still sacrifices CZ, Jacquard's
  extra levels and kit RAM execution, so it is not “full BT with no cuts.”
- The owner has not changed the agreed upstream-oriented fork direction
  for full Bluetooth. These new options inform that choice rather than
  silently replacing it.

## Validation and limits

- All three candidates passed normal linker and firmware build checks:
  actual slot/static RAM limits, pool reserve, RAM-text no-call closure,
  own-stack linkage/no JieLi Bluetooth libraries, MMIO and soft-double checks.
- `verify_mix.py --latest` checked actual ELF symbols: MIDI-only has BLE
  engine/driver/host state and no A2DP queue; audio-only has the queue and no
  BLE engine/driver/host state; both has both. All have WT=36864 bytes and
  undo sizes 12720 / 10176 / 5088. `epar` is in pool for MIDI-only.
- Audio-only still uses the unvalidated `audio_only.c` prototype adapter,
  not a supported independent fm1.toml switch. The generic builder's parts
  label says Bluetooth MIDI because it retains the internal BLE platform
  gate; ELF/source inspection, not that label, confirms protocol exclusion.
- CZ exclusion in the both-enabled probe still requires proper UI and
  saved-project handling. All size-study packages are labelled NONFLASHABLE.
- No behavioral suite, hardware connection, listening, cold-start or soak
  was run for these candidates. Tests for the unchanged POC do not validate
  these new LOOM configurations. The original LOOM startup fault is still
  unresolved.
- Source reductions/relocations were restored after the sequence. The study
  worktree ends rebased to f668949 with only its existing `ble=true` app
  selection and base POC/measurement changes, not the proposed cuts. Nothing
  was flashed.

Logs / source snapshots / NONFLASHABLE ELF and package artifacts:

- `20-latest-no-bt`, `21-latest-midi-uncut`, `22-latest-audio-uncut`,
  `23-latest-both-uncut` (logs, and ELFs when produced).
- `24-latest-midi-singlepitch-undo5-paramspool`.
- `25-latest-audio-singlepitch-undo4-kitram-queue`.
- `26-latest-both-no-cz-singlepitch-undo2-kitram-queue`.
- `latest-elf-verification.log`.

With workspace build variables set, `measure_mix.py --latest-uncut` rebuilds
the matrix and `--latest-cuts` rebuilds the three candidates. These scripts
use the existing toolchain container for file synchronization. All original
deb0810 logs remain for historical comparison; do not rerun their named
recipes on this rebased branch and present the output as deb0810 results.
