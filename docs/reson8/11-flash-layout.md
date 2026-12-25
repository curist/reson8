# RESON-8-owned flash layout — discovery and decision scope

> **LOOM-era record (banner added 2026-11-21).** This is the map as LOOM had it — the user sample bank,
> `APP_RES_SECTORS 0`, the observations below pinned to LOOM `6ddb4fc`. It is not the map the tree has:
> read [40 — the flash map](40-flash-map.md) for the current 256 sectors, their owners and their
> anchors. Keep this page for its reasoning about what may be reclaimed.

Status: design direction, not an approved address map or implementation. No flash writes, device
probes, layout changes or bootloader changes were performed. Keep Step 0 import on the proven map;
make flash-layout ownership a separate early design milestone before resource packaging is frozen.

## Goal

One instrument-owned allocation map with contiguous sections for code, immutable musical assets,
mutable projects/presets and system state. Avoid inheriting scattered user-data windows solely for
generic Felucca compatibility. Preserve useful base/BSP infrastructure; this targeted cross-layer
change is not a mandate to maintain three independently redesigned projects.

Own allocation policy, not every physical byte unconditionally. Boot/recovery metadata, device
identity, calibration and update discovery remain contracts to verify before relocation/reuse.

**Owner direction (2026-11-15):** no user sample bank. One install carries the firmware and all factory
material (hybrid sets, kits, breaks) as packaged regions, so the 216 KB user-bank windows and their
upload path leave the map, and user data is projects, presets and system state. The addresses below
remain observations of the current source, not the RESON-8 map.

## Inspected map

Ranges below are half-open, flash offsets, 4 KiB sectors. Source changed during the ongoing sync:
LOOM HEAD `6ddb4fc54a81ab37d42c9d0206f293c69834cf01` with dirty platform/config/docs state;
base `eae87b344126f0f22594fd937e2e524834f4470f`, BSP
`801b9c5d32038d8e74a9b69e20c2ca50a4d669ca`. These are observations, not import pins. Re-audit resolved
sources and actual device data before accepting a map; old layout specs describe different baselines.

Astra independently checked the numeric map against clean LOOM
`83f206ed639e766ffad0ae62adde73b7f90f5017`, with the same base/BSP revisions above, and m-bootloader
`505cb4346fc1580d98bb3d0517f03197c85f2a60`. The recorded installed revision `7fb341d` has matching
`src/core.c` and `src/boot.c`; installed identity/behavior was not independently verified. The owner
subsequently confirmed upstream sync complete. Earlier dirty-state notes are historical.

| Range | Current allocation / contract | Evidence |
|---|---|---|
| `0x00000..0x04000` | Boot/package header/SPL area | `base/tools/fm1pkg_make.py:flash_image` |
| `0x04000..0x93000` | App package area, including headers/config; executable slot is smaller | `fm1pkg_make.py:APP_SLOT`, `flash_image`; `bsp/loader/ldr_core.c:LDR_APP_LO/HI` |
| `0x93000..0x97000` | 16 KiB extra sample-data window | `app/dsp/sample.h:SMP_REG2`, `base/include/plat.h:PLAT_XDATA0_*` |
| `0x97000..0xC1000` | 168 KiB pooled projects (42 sectors) | `app/app.h:APP_STORE_POOL_*` |
| `0xC1000..0xDC000` | 108 KiB sample window; configured resource region currently zero sectors | `sample.h:SMP_REG0`, `app.h:APP_RES_*` |
| `0xDC000..0xDE000` | Panel calibration A/B pair | `app.h:APP_STORE_MAP`; `base/device/panel.c` |
| `0xDE000..0xE0000` | User presets/kits A/B pair | `APP_STORE_MAP`, `base/device/storage.c:st_sector` |
| `0xE0000..0xE5000` | 20 KiB staged updater; idle reuse by restore journal, crash history, stats | `bsp/chip/ota.c:OTA_AREA/LEN/RES`; `device/backup.c:RS_REC`; `crashlog.c:CL_LO`; `dbgstats.c:DS_LO` |
| `0xE5000..0xFC000` | 92 KiB sample-data window | `sample.h:SMP_REG1`, `plat.h:PLAT_XDATA1_*` |
| `0xFC000..0xFE000` | Radio identity/bonds/settings pair | `app.h:OBJ_BLE`; `device/bt_own.c`; `storage.c` |
| `0xFE000..0xFF000` | Platform allowance, not proven safe reclaimable storage | `plat.h:PLAT_XDATA2_*`; boot scan needs audit |
| `0xFF000..0x100000` | Package key_mac sector contract; preserve | `fm1pkg_make.py:flash_image` |

These are observed software allocations for the 1 MiB target, not silicon-defined partitions.
Keep physical capacity/erase geometry, SFC mapping/encryption, installed boot-header discovery rules,
and application allocation policy separate. `fm1_flash_policy.h` distinguishes capacity, XIP and plain
window bounds; configurable macros do not prove hardware support. Local m-bootloader additionally
requires exactly 1 MiB (`src/boot.c:432`). Normal application updates preserve the boot header, so
changing a generated package header does not change the installed header's scan alignment.
The last sector also supplies MAC and fallback key bytes read at physical capacity minus 256 bytes
(`src/boot.c:142-149`); preserving only its package descriptor is insufficient.

The apparent holes largely reflect reserved consumers or separate ownership contracts. Current LOOM
already fills much of the area. Contiguity simplifies allocation and tooling but does not itself
create capacity, improve decoding speed or reduce CPU. Reclaim only a reservation proven unnecessary.

## What can change, and what must agree

* **BSP already has a policy hook:** `base/bsp/chip/fm1_flash_policy.h` calls its old layout a
  compatibility default; `FM1_FLASH_WRITE_REGIONS(X)` defines ranges. Plain XIP boundaries have
  separate `FM1_FLASH_PLAIN_LO/HI` definitions. Broadening write permissions is not sufficient.
* **Base APIs/storage:** `base/include/plat.h:PLAT_DATA_*`, `PLAT_XDATA*`, `PLAT_DATA_OK` and
  `base/device/unity.c` store guards still encode policy. Storage scans/pool migration assume the
  existing base and object format. Same-base pool compaction is not arbitrary relocation support.
* **Packaging/loader:** `fm1pkg_make.py` embeds app/config and region descriptors; `bsp/loader/ldr_core.c`
  limits app/resource writes and update-record cleanup. App size, package size and encryption/plain
  boundaries must match. Changing APP_STORE constants alone cannot establish a new layout.
* **Recovery/reset is another writer:** m-bootloader derives “WIPE USER DATA” from the application's
  VM/BTIF descriptors (`../m-bootloader/src/core.c:671-723`, `src/boot.c:252-270`). The current packer
  advertises VM `0x93000..0xE9000` and BTIF `0xE9000..0xEA000`, covering sample storage, projects,
  calibration and staging. This is a source-derived wipe plan, not an observed device wipe.
  Generate those descriptors from the intended reset policy and verify the installed bootloader's
  computed plan preserves calibration, identity, recovery state and immutable assets. Application
  write guards do not constrain this path.
* **Update staging is not an empty hole:** `bsp/chip/ota.c` places updater/record at E0000/E4F00.
  Backup recovery and diagnostics reuse that space while idle. Moving it requires all owners,
  boot discovery and power-loss paths to agree. Keeping it costs one physical break in the data area.
* **Record collision is a whole-chain hazard:** loader cleanup inspects candidate records outside its
  protected data band. Separately, local `../m-bootloader/src/core.c:core_request_scan` scans candidate
  update records backwards across flash according to header alignment, not just the named staging
  partition. It tests an AT marker and CRC. A new asset/store map must account for the actually
  installed bootloader's scanning rules too. Do not assume changing loader exclusions fixes boot scan.
  Candidate selection is highest-address first, followed by validity checks; AT+CRC does not prove
  updater execution (`core.c:554-579`, `633-663`). A false higher candidate can mask a legitimate
  lower resume record even when it cannot decode as an updater. Loader cleanup can alter candidate
  bytes or erase their sector if invalidation fails (`ldr_core.c:313-324`). Existing sample avoidance
  covers extra windows, not every boot-scanned location (`app/samples.c:142-165`).
* **Device state:** project backups exclude panel calibration and radio identity/bonds. Move these
  only with explicit same-unit capture/restore or tested migration, never generic factory defaults.
  Include final-sector identity/key bytes in the recovery inventory. Logical project restoration and
  raw same-unit device-state recovery are separate deliverables.
* **Host tools:** Python/JS sample windows, backup/export/import, resource writes, installer and
  simulated flash must share the new map. Hardware erases pause audio; a unified map does not make
  arbitrary live asset writes real-time safe.

## Alternatives

| Approach | Benefit | Cost / decision |
|---|---|---|
| Centralize the existing map first | One source of truth and generated checks, no migration | Useful preparatory step, does not satisfy physical contiguity |
| Consolidate within current update/boot contracts | Contiguous allocations where possible, bounded changes | Staging remains a break; may be adequate if extra segmentation has no product cost |
| Consolidate assets/store and move system metadata/staging to a reserved tail | Large contiguous instrument payload region, predictable ownership | Cross-layer migration, installed-bootloader compatibility, update/restore recovery tests required |
| Enlarge/move executable slot too | Rebalance code versus musical assets | Greater boot/package/encryption coupling; defer unless linked size proves need |

Recommend **one authoritative map first, preserving existing addresses**. Compare contract-preserving
consolidation and tail consolidation after capacity budgeting and migration/recovery review. Select
tail consolidation only if its product benefit justifies changing staging and metadata contracts.
Do not lock addresses or promise reclaimed bytes before that comparison. Keep fixed sector-aligned
regions initially; a general filesystem/dynamic partition manager is not required.

One possible topology for comparison, not a selected target or addresses:

```text
boot contract | executable/package | contiguous assets | mutable store | system tail | identity contract
```

Assets can be a versioned directory of hybrid sets, drums and loops in packaged regions rather than separate
legacy bank
windows. Projects, user presets and possibly bonds can share proven object mechanisms without forcing
identical lifetime/update policies. Erase boundaries and power-loss recovery still require separation.

## Dedicated milestone and acceptance

After source import: inventory authoritative constants and every reader/writer/reset consumer.
First centralize and validate the existing map without relocation. Then choose capacity budgets and
compare migration costs; generate a reviewed map for C/build/package/tools and reset descriptors.
Make should run layout verification alongside normal checks. Generate no broad framework beyond those consumers.

Before installation require: map covers the physical capacity without overlaps/unexplained gaps;
all consumers enforce the same bounds; package/loader/boot discovery compatibility verified; adversarial
payloads at every installed-bootloader scan location cannot launch or shadow a legitimate updater,
prevent power-loss resume, or cause cleanup to alter payload data. Include multiple candidates and an
invalid highest-address candidate. Require recovery-menu wipe-plan tests and torn-save/resource/update/restore fault tests;
calibration and radio identity preserved; backups recover logical content on the new map; safe rejection
of old-layout tools/packages; explicit downgrade/recovery plan and first-install transition.

An upgrade's running old firmware stages the new loader **before** new-layout firmware runs. Test that
transition explicitly, including the old staging addresses, rather than only updates between two
new-layout builds. Specify a layout/protocol compatibility check enforced by the running firmware
before its first erase, covering the package's updater as well as application/resources. The current
`FELUCCA-LOADER-1` signature check is not a layout-version check: `bsp/chip/ota.c:355-390` checks the
package/loader structure, then erases staging without establishing RESON-8 layout compatibility.

Enumerate old→new, new→new and new→old transitions, which firmware/loader owns each write and how
interruption resumes. An old firmware can erase its old staging window before new code gains control;
an old package can restore old loader assumptions. Reusing that space needs a reviewed bridge or
explicitly bounded migration procedure. This is a design gate, not a new-protocol implementation task.
Native host tests and source inspection do not establish installed boot behavior.

Decision still open: retain installed bootloader unchanged with compatible record encoding, or request
a separately reviewed bootloader change if required. No bootloader work is authorized here. Stop before
implementation until the address map, transition and recovery design have been reviewed.
