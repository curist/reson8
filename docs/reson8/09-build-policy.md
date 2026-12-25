# Build and tooling policy

Use the proven LOOM `rated-320` build approach: **native pi32v2 LLVM for firmware compilation and
linking**, while retaining the existing AC79 SDK assets used for packaging. No JieLi compiler or
Docker build fallback. This is not an SDK-removal project.

## Verified current LOOM path

Inspected `rated-320` at `5ae6579739244c1953d368332e8ff28f2c7f33d3`; this is an observation, not the
post-sync import pin. The owner subsequently confirmed sync complete; the import manifest now records
the selected resolved revisions.

* `make` / `make build` invokes `build.sh`.
* Make supplies `AC79_SDK=<workspace>/.jieli-image/fw-AC79_AIoT_SDK` and
  `PYTHON=<workspace>/tools/py-raqm.sh` for SDK inputs and font generation.
* `build.sh` selects native pi32v2 LLVM 23.1.5-5 via `PI32V2_LLVM`, `build/`, or the workspace's
  `.jieli-image/`. Missing LLVM stops firmware building.
* `base/tools/build.py` routes compilation/linking and binary tools to LLVM and disables Docker on
  that path. The application uses `ble_stack = "own"`; SDK radio libraries are not linked on this path.
* Firmware packaging still checks/reads SDK `uboot.boot`, `cfg_tool.bin` and `cfg/eq_cfg_hw.bin` through
  `base/tools/fm1pkg_make.py`. Keep those inputs and their existing validation.
* The old optional `make jieli` / `JIELI=1` compiler path is omitted from RESON-8's supported interface.

Reuse installed local LLVM, SDK and Python assets. Keep the SDK outside the repository. No SDK copying,
replacement packaging format, bootloader change or dependency download is implied by this policy.

## Make entry points

Use Make for normal operations; keep nontrivial helpers in `tools/` or component `base/tools/`.
Firmware/test/device targets follow source import; do not add successful no-op placeholders.

| Target | Intended responsibility |
|---|---|
| `make help` | Describe supported targets and environment |
| `make setup` | Validate vendored sources, locate LLVM and existing SDK/Python inputs; no submodules |
| `make build` / `make` | Build firmware using LLVM only |
| `make host` | Build native simulator with host compiler |
| `make test` | Run required host and integration checks |
| `make check` | Source/provenance/layout checks plus appropriate tests |
| `make flash` | Build and invoke device-aware installer with identity/backup handling |
| `make backup` | Explicit project/preset/resource backup |
| `make clean` | Remove narrowly scoped generated output |

WebAssembly, if retained, uses its appropriate tooling. Do not force the embedded target compiler
onto native host tests. Adding a flash target does not authorize flashing during setup.

## Step 0 verification

Match the selected resolved LOOM reference using existing SDK packaging inputs and native LLVM:
firmware/host build, package/loader tests, event/audio equivalence, linked size and stack gates,
rated-clock policy and recorded source/toolchain/input provenance. Verify there is no JieLi compiler
or Docker fallback in the supported firmware path. SDK independence is not an acceptance requirement.

## Narrow platform scope

Keep only the build/package path needed by the selected LOOM configuration; do not preserve generic
vendor-radio/Wi-Fi/compiler support. The SDK assets above describe the inspected path, not an
unconditional future dependency. Recheck after sync: retain proven inputs, and do not add requirements
that are no longer present. See [platform subtraction scope](10-platform-scope.md).
