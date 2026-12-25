# Bluetooth MIDI-only / audio-only: custom-fork tradeoffs

**Historical deb0810 measurements. Superseded for the current no-303 fork by
[BT-MIX-LATEST-NO303.md](BT-MIX-LATEST-NO303.md), based on f668949.**

2026-11-03. Owner explicitly selected the same `deb0810` snapshot as the
full-Bluetooth study, not the main checkout's newer/uncommitted engine changes.
Worktree: `fm1-loom/.worktrees/loom-bt-fit` (`bt-fit-study`). No firmware was
flashed and no main-checkout source was changed. These are measured size
probes, not finished feature-removal implementations or reliable hardware
configurations. Artifacts are labelled NONFLASHABLE.

## Three user-facing combinations

1. MIDI only: computer/phone peripheral **and** MIDI-controller central,
   with LE pairing, all retained in the measurement. A2DP is excluded.
2. Audio only: A2DP source to headphones/speakers, including the A2+ endpoint
   fix and fixed-level output; BLE MIDI protocol/driver excluded at compile time.
3. Both: previous full-BT study. The agreed upstream-oriented fork remains
   the direction for this combination; this study does not change that decision.

Important: current fm1-base's supported build configuration couples audio
to the BLE-enabled own stack. A UI setting that turns MIDI off does not
recover its code/RAM. Audio-only numbers below use `audio_only.c`, a new,
unvalidated platform adapter that keeps the common calibration, store and
radio ABI and existing Classic/A2DP code, without including the BLE stack.
This is additional implementation work, not an existing release switch.

## Uncut measurements (bytes)

| Configuration | Packed image / 581564 | Data+bss / 98304 | Pool used / 303104 |
|---|---:|---:|---:|
| No Bluetooth | 571128 | 88672 | 289728 |
| MIDI only, pairing + central | 622340 | 100996 | 289728 |
| Audio only prototype | 621272 | 111524 | 299328 |
| Both (previous study) | 656812 | 121668 | 299328 |

MIDI-only is over by 40776 flash bytes and 2692 static RAM bytes. Audio-only
is over by 39708 flash bytes and 13220 static RAM bytes, and misses the
8192-byte pool reserve by 4416. Both retains the previously measured 75248
flash / 23364 static RAM deficit. RAMTEXT was also too full in the original
map: radio startup adds a small RAM routine to a nearly full region.

Oversized totals were obtained through the previous diagnostic linker map;
they are not valid physical images. All three fitting alternatives below
were built with the normal map and passed firmware build checks.

## Fitting alternatives

Each row is a **combination** of changes, not a pick-one list of individual
cuts. These are examples that fit, not a proof of mathematically minimal cuts.

| Alternative | Musical changes | Placement changes |
|---|---|---|
| MIDI only | Exclude CZ + its 64 factory presets. Keep all other engines, all Jacquard frames/pitch levels/scan envelope, and five undo levels. | RAMTEXT extra 40960→45056; 4096 bytes transferred from pool to code. Synth and kit remain in RAM. |
| Audio only A: retain every engine | Jacquard 16→8 frames per table and five→one pitch level; undo 5→3. All engines/presets and scan envelope retained. | Move kit rendering to flash, retain synth rendering in RAM; RAMTEXT extra 40960→20480. Move unchanged 13368-byte audio packet queue to pool. |
| Audio only B: preserve Jacquard | Exclude CZ + its 64 presets and phys + its nine presets; undo 5→1. Full Jacquard quality and scan envelope retained. | RAMTEXT extra 40960→45056; canvas strip 40→32 rows (3840 pool bytes recovered). Synth and kit both remain in RAM; audio queue remains in bss. |

Jacquard A tradeoff: all nine table families remain, but morphing has fewer
stored anchor frames and loses the extra high-note anti-aliasing levels.
Eight base frames occupy 18432 bytes instead of 71424. This is a genuine
sound/quality compromise, not merely a storage-layout change. Halving frame
resolution also goes below the original 16-frame layout, rather than only
reverting the local pitch-level extension.

Audio B's smaller canvas does not remove screen content: the existing band
renderer derives strip size from capacity. It requires more drawing passes
and still needs UI/performance validation. Kit-in-flash in A needs audio
load/dropout profiling. Neither placement tradeoff was hardware tested.

### Actual resulting budgets

| Fitting probe | Image | Flash free | Data+bss | Static RAM free | RAMTEXT / capacity | Pool / capacity | Pool free |
|---|---:|---:|---:|---:|---:|---:|---:|
| MIDI only, no CZ, undo 5 | 579724 | 1840 | 96100 | 2204 | 73932 / 77824 | 289728 / 299008 | 9280 |
| Audio A, all engines | 580104 | 1460 | 93028 | 5276 | 52940 / 53248 | 312696 / 323584 | 10888 |
| Audio B, no CZ/phys | 567188 | 14376 | 96452 | 1852 | 73932 / 77824 | 290112 / 299008 | 8896 |

All preserve the 8192-byte pool reserve, but MIDI has only 1088 bytes beyond
it and Audio B only 704. MIDI and Audio A also have little flash headroom;
Audio A has only 308 RAMTEXT bytes spare. Fit is not comfortable growth room.
Production cleanup and any added compatibility handling can change these costs.

## Verification and implementation limits

- Normal linker map and firmware checks passed for logs `13`, `14`, `15`:
  own stack/no JieLi libraries, RAM-text no-call closure, register access,
  soft-double checks, image/static RAM/pool reserve.
- `verify_mix.py` inspected actual ELF symbols. MIDI has BLE engine `bb`,
  driver `drv`, host `bhs`, and no A2DP queue. Both audio alternatives have
  the A2DP queue and no `bb`, `drv` or `bhs`. WT/undo/canvas symbol sizes
  match the selected reductions. Results: `mix-elf-verification.log`.
- The audio-only build retains `FM1B_BLE=1` as an internal platform ABI
  gate. The builder's generic parts line still prints “Bluetooth MIDI”;
  that label is not the measurement truth. The replacement adapter does
  not include BLE advertising/link/GATT/MIDI code. Shared RF setup and
  some platform MIDI ABI scaffolding remain, so this is a conservative
  implementation, not the smallest conceivable A2DP stack.
- No behavioral suite, note round trip, sound comparison, cold-start or
  soak was run for these probes. The common full-stack POC's prior tests
  do not validate the new audio-only adapter.
- CZ/phys exclusions leave their engine IDs/controls needing product cleanup
  and saved-project handling. Audio-only needs truthful UI/build metadata,
  configuration validation and startup/disconnect validation. Do not flash
  the size-probe packages.
- Source snapshots accompany each fitting probe. `measure_mix.py` restores
  source after each sequence; the worktree ends with original custom app
  source and the earlier `ble = true` selection, not with these cuts applied.
- File-sharing flake: the first `10` attempt had stale/truncated shared-file
  reads and failed objcopy; discard it. Retried source writes happen inside
  the existing toolchain container and outputs have fresh subdirectories.
  `10b` yielded the uncut audio totals; its generated-header MMIO false
  positives came from a study directory outside the usual `build/` exclusion.
  That directory was moved out of app; normal fitting builds have no such
  MMIO errors. The first `11` cut failed RAMTEXT by 172 bytes; `12` exceeded
  flash by 7468 bytes. Neither is a fitting alternative.

## Artifacts / reproducing

All paths below are under this worktree's `investigation/`:

- `09-midi-only-uncut.log`, `10b-audio-only-uncut.log`: uncut measurements.
- `13-midi-no-cz-undo5.log` and matching `*-sources/` / NONFLASHABLE ELF.
- `14-audio-8frames-onelevel-undo3-kitram-queue.log` and matching artifacts.
- `15-audio-no-cz-phys-undo1-strip32.log` and matching artifacts.
- `measure_mix.py`, `audio_only.c`, `verify_mix.py`.

With workspace AC79_SDK/JIELI_TOOLCHAIN/PYTHON set, invoke
`$PYTHON investigation/measure_mix.py --next-cuts` to rebuild the three
fitting probes. The script restores source in `finally`. It relies on the
existing worktree's toolchain container for source synchronization; start
the normal builder first if that container has expired. Optional diagnostic
and output-path hooks are confined to this measurement worktree's build.py.

MIDI-only is the least disruptive measured addition if losing CZ is
acceptable. Audio-only can preserve all engines, but at the quality and
placement costs above and with a new unvalidated adapter. Keeping all
features and full Bluetooth still points to the separate upstream-oriented
fork. No new product tradeoff has been approved merely by this measurement.
