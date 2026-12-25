# Step 0 verification — 2026-11-15

The owner confirmed upstream sync complete. Imported the selected working system into one repository,
preserving LOOM ancestry and original component histories with reference tags. Exact commits and
verified import counts are in [the manifest](../upstream/source-manifest.json). The original LOOM,
base and BSP working trees remain untouched and clean.

## Changes

* base/ and base/bsp/ are ordinary tracked sources, without gitlinks or nested Git metadata.
* Make provides setup/build/host/web/test/test-base/check/env/info/backup/flash entry points.
* The supported firmware path is native pi32v2 LLVM 23.1.5-5, with existing external AC79 SDK
  packaging inputs and Pillow/raqm tooling. No compiler/Docker fallback or new SDK download.
* Build helper lives in tools/; root build.sh remains a compatibility wrapper for inherited tests.
* Builds record actual monorepo content/toolchain/input hashes beside the firmware. The own Bluetooth
  source is now included in the app build-ID hash, covered by a regression test.
* Device helpers select a port and back up projects/presets and samples before invoking the existing
  app installer. These helpers have not been exercised against hardware; no device operation ran.
* Inherited release automation is retained outside active workflow paths as reference, pending a
  real RESON-8 publication identity/URL. No remote repository was created or pushed.

Synthesis, sequencing, UI, storage format, firmware identity and flash allocation remain the imported
LOOM behavior. Flash layout is design-only; [Astra's review fixes](11-flash-layout.md) are folded in.
This is a reproducible repository baseline, not a new instrument release or hardware performance result.

## Verification

An independent source snapshot was regenerated under ignored build/reference/ from the three fixed
reference tags. Its firmware build and full application suite passed. Candidate tests compare against
fresh DSP and hybrid references generated there, not stale artifacts from the original checkout.

| Check | Result |
|---|---|
| Imported source equality before setup adaptations | 502 LOOM + 488 base + 126 BSP blobs verified |
| Native LLVM firmware build | Pass; image 547,512 B; loader 12,490 B |
| Packed RAM | 466,208 / 475,136 B; 8,928 B free; 8,192 B reserve respected |
| CPU1 stack | 1,980 / 2,560 B; required 256 B margin respected |
| RAM code / registers / numeric build checks | Pass; no calls out of RAM text, BSP-only register access, no soft-double routines |
| Application suite | 130 named checks passed, including package/update and simulator scenarios |
| Platform suite | 123 top-level named checks passed, plus its nested own-stack checks |
| DSP reference | All 846 cases match |
| Hybrid reference | Bit-identical render hashes |
| Scenario .png | 285 files byte-identical to reference |
| Scenario .wav | 14 files byte-identical to reference |
| Build ID tests | Four pass, including own Bluetooth source changes |
| Documentation/repo checks | Pass; no source submodules |
| Ordinary fresh clone | setup/check/host/build pass without submodule initialization |
| Fresh-clone reproducibility | App binary, update loader and firmware package byte-identical |

Browser/emulator/rfm1 checks were skipped because Emscripten is unavailable. Platform template-specific
package update checks were skipped because no template firmware package was built; the application's
package/update-loader tests did run and pass. No live CPU/polyphony/underrun measurements, hardware
soak, flashing or bootloader work was performed.

Ignored logs: build/step0-test.log, build/step0-base-test.log, build/reference-*.log,
build/step0-scenario-comparison.json. Firmware and source-provenance.json live under app/build/.

## Next boundary

Ordinary-clone verification is complete. Retain this as the Step 0 checkpoint (`step0-baseline`). Engine subtraction and
flash allocation redesign are separate reviewable work. Do not assume that the new repository needs
its own rewritten platform or that historical LOOM addresses are approved RESON-8 addresses.

The fresh clone reused the documented existing LLVM/SDK/Python installation with WORKSPACE overridden;
it required no source or generated-artifact copy from the working checkout. Emscripten skips above remain.
