# Source provenance and upstream ports

Upstream sync was confirmed complete by the owner. See [source manifest](source-manifest.json)
for full import commits, original source trees and byte-verification counts. Reference tags preserve
`reference/loom-2026-11-15`, `reference/base-2026-11-15` and `reference/bsp-2026-11-15` histories.
LOOM history remains the main branch's ancestry; base/BSP histories are retained through their tags.
No files from the original working trees were changed.

All source components are tracked in this repository; `base/` and `base/bsp/` are ordinary directories.
For future upstream ports, record source repository/SHA, path mapping, prerequisites, adaptations,
tests and adopted/skipped/deferred status. Upstream base paths map under `base/`; BSP paths map under
`base/bsp/`. Review gitlink changes separately. Do not merge unrelated upstream repository roots.

The standing record of that — what each upstream is currently compared to, and every round's taken and
skipped commits with their reasons — is [the upstream sync tracking page](SYNC.md). It moves; the manifest
and the reference tags are the 2026-11-15 snapshot and do not.

The reference tag dates are snapshot identifiers, not a claim that later upstream fixes are prohibited.
Upstream review markers initially follow the imported component fork records; advance them deliberately.

## What RESON-8 changes in the platform

A port must keep these. Most are marked `RESON-8` or `local fork` where they are; [the tracking page](SYNC.md) has the smaller ones.

- **Clock and voltages** (`base/device/main_fm1.c`): the start raises no supply and sets no clock. It runs `fm1_power_stock()` once.
- **Output ring** (`base/device/audio_ring.c`, `audio_ring`): blocks rendered ahead of the output. It needs the soft-interrupt helpers in
  `base/bsp/chip/fm1_irq.h`.
- **Audio clocks first**: `audio_init()` runs early in the start, before the screen, which removes a pop from the speaker at power-on.
- **Bluetooth audio**: the chip's own rate converter (`bt_rate_hw.c`, `chip/fm1_src.h`), a full-level stream when MASTER is set not to follow, and the
  packet queue in the pool.
- **Shared buffers**: the store's and a restore's buffers are the application's, to save RAM. A save never writes that buffer.
- **Two resource regions**: the loader's second write window, for run B.
- **Build** (`base/tools/build.py`): native LLVM only, `FM1B_OUT`, `ramtext_extra`, `pool_spare`.
- **Screen**: queued transfers, small canvases, and blits kept clear of the panel's scan.
- **Chip helpers**: `chip/fm1_fpu.h` for rounding and the maths coprocessor.
