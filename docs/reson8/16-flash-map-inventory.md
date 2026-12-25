# Flash map inventory — readers, writers and reset consumers

Date: 2026-11-16. Status: **evidence only. No address map is approved and nothing was relocated.**
Scope: the map the tree has today (`b713b46`, milestones 0–2 complete), enumerated from the source,
because milestone 3's first step is exactly this inventory (`11-flash-layout.md`, "Dedicated
milestone and acceptance"). Everything below is read from this repository plus the installed
bootloader tree at `../m-bootloader` (`505cb43`); no device was probed.

> **LOOM-era record (banner added 2026-11-21).** The tree moved on since: the sample bank this
> enumerates was removed, the app's resource region is 22 sectors at `0xC1000`, and the store pool is
> 42 sectors. Read [40 — the flash map](40-flash-map.md) for the current map and vocabulary; this page
> stays as the readers/writers evidence it is.

Half-open ranges, flash offsets from 0 (the package's `flash.bin` base). 1 MiB part, 4096 B sectors,
256 sectors. `boot.c:432` of m-bootloader requires exactly 1 MiB.

## 1. The map as it stands

| Range | B | Sectors | Who owns it | Where |
|---|---|---|---|---|
| `0x00000..0x04000` | 16 K | 4 | Boot head: JieLi flash header, JLFS top entries, SDK SPL, `isd_config` (the chip key) | `base/tools/fm1pkg_make.py:flash_image` |
| `0x04000..0x93000` | 572 K | 143 | App area: `app_area_head`, `app.bin`, `cfg_tool.bin`, region descriptors, SFC-encrypted | `fm1pkg_make.py:APP_SLOT` (0x8DFBC), `ldr_core.c:LDR_APP_LO/HI` |
| `0x93000..0x97000` | 16 K | 4 | `PLAT_XDATA0`; **user bank window 2** | `plat.h:365`, `sample.h:SMP_REG2` |
| `0x97000..0xC1000` | 168 K | 42 | Store pool: the 8 project slots' objects (`APP_STORE_POOL_BASE/N`) | `app.h:50`, `storage.c` |
| `0xC1000..0xDC000` | 108 K | 27 | **User bank window 0**; `APP_RES_BASE` (a region of 0 sectors today) | `sample.h:SMP_REG0`, `app.h:60` |
| `0xDC000..0xDE000` | 8 K | 2 | Panel calibration (`OBJ_PANEL`) | `app.h:38`, `panel.c:41,104` |
| `0xDE000..0xE0000` | 8 K | 2 | User presets/kits (`OBJ_PRESETS`) | `app.h:38`, `project.c:828..905` |
| `0xE0000..0xE1000` | 4 K | 1 | Update staging: the staged loader's head/body | `ota.c:33` (`OTA_AREA`) |
| `0xE1000..0xE2000` | 4 K | 1 | Restore journal (`RS_REC`) | `backup.c:82` |
| `0xE2000..0xE4000` | 8 K | 2 | Crash history ring | `crashlog.c:CL_LO` |
| `0xE4000..0xE5000` | 4 K | 1 | Debug stats; the update record at `0xE4F00` | `dbgstats.c:DS_LO`, `ota.c:OTA_RES` |
| `0xE5000..0xFC000` | 92 K | 23 | `PLAT_XDATA1`; **user bank window 1**; SDK BLE VM/trims at `0xE7000..0xE9FFF` | `plat.h:367`, `sample.h:SMP_REG1`, `bt_own.c:14`, `base/bt/ble/ble_store.h:5` |
| `0xFC000..0xFE000` | 8 K | 2 | Radio identity/bonds/settings (`OBJ_BLE`) | `app.h:39`, `bt_own.c:36` |
| `0xFE000..0xFF000` | 4 K | 1 | Unclaimed (`PLAT_XDATA2`, off unless `xdata2 = true`) | `plat.h:369` |
| `0xFF000..0x100000` | 4 K | 1 | `key_mac`: MAC and fallback key; boot-protected (`capacity - 0x1000`) | `fm1pkg_make.py:128`, m-bootloader `core.c:wipe_safe` |

Sector arithmetic checks out: 4 + 143 + 4 + 42 + 27 + 2 + 2 + 1 + 1 + 2 + 1 + 23 + 2 + 1 + 1 = 256.

The BSP's own view of the same bytes (`base/bsp/chip/fm1_flash_policy.h:38-51`) splits the middle
differently — `FL_DATA` `0x97000..0xE0000`, `FL_OTA` `0xE0000..0xE5000`, `FL_AUTO`
`0xE5000..0xE7000`, `FL_XDATA1` `0xE7000..0xFC000`, `FL_GLOB` `0xFC000..0xFF000`,
`FL_XDATA0` `0x93000..0x97000` — and `plat.h`'s `PLAT_XDATA1` is the union of `AUTO` and
`FL_XDATA1`; `plat_fm1.c:257` asserts the two agree. **Writable from the app** (`FL_WRITE_OK`):
`0x93000..0x97000` and `0x97000..0xFF000`, i.e. everything except the boot head, the app area and
`key_mac`. The app area is written only by the update loader.

## 2. Consumers, by range

### Boot head `0x00000..0x04000` — **read** by
`ldr_core.c:ldr_chip_key` (isd_config blob → chip key), `ota.c:ota_boot_valid` (SPL shape when a
foreign writer brings its own flash image), m-bootloader `core_top_find`/`core_header_read`.
**Written** only by a whole-flash programmer, never by an update (`ldr_core.c` step 3 writes
`[0x4000,0x93000)` only).

### App area `0x04000..0x93000` — **written** by `ldr_core.c` steps 3/3′ (sector compare, erase,
program, verify), the fast install's per-sector CRC table (`LDR_TBL`). **Read** by
`ota.c:ota_boot_valid`, m-bootloader `core_app_check` (per-file CRC16) and
`core_app_mount_header` (which yields `files` = attribute `0x82` entries and `regions` =
`0x12`/`0x92` entries). Nothing else may write it.

### `0x93000..0x97000` (xdata0 / bank window 2) — **read/written** by
`sample.h:smp_reg_*` + `plat_data*` through `app/samples.c` (`sb_flash`, `sb_erase`, `sb_write`,
`SB_READ`), `tools/sampleio.py:REGIONS`, `app/web/samples/loom_samples.js:REGIONS`,
`tests/host/bank*.{c,h}`, `tests/host/bank_test.py`, and the host simulator's
`base/host/plat_host.c:DATA_BASE`. **Also read, at every radio start**, as the own BLE stack's
VM/trim candidate areas A and B (`base/bt/ble/ble_vm.h:35-36`: `0x93000`, `0x95000`, 8 KiB each,
read-only). **Reset**: inside m-bootloader's VM window (below).

### `0x97000..0xC1000` (store pool) — **read/written** by `base/device/storage.c`
(`st_sector`, `st_pool_*`, `st_pool_boot`, `st_save/load/erase`), through it `app/project.c`,
`app/dump.c`, `base/device/backup.c` (`APP_BACKUP_OBJS`), `base/device/panel.c` and `res.c`
(the region/pool disjointness assert). **Reset**: inside the VM window. **Update**: `ldr_res`
refuses to write a region that covers a sector holding a store record (`LDR_ST_MAGIC "X0X0"`).
Tests: `tests/host/store8_test.c` (capacity), `base/tests/storage_pool_test.c`,
`base/tests/backup_test.c`.

### `0xC1000..0xDC000` (bank window 0, `APP_RES_BASE`) — **read/written** by the same bank code as
above; `APP_RES_BASE` itself is only a constant today (`APP_RES_SECTORS 0`, no `resources` in
`app/fm1.toml`), so `base/device/res.c`, `base/tools/build.py:543-572` and
`fm1pkg_make.py:ufw` are compiled/packaged paths but **not exercised by this firmware**.
`base/tests/*` and `tests/host/store8_test.c:29-31` assert the boundary
`pool end == APP_RES_BASE` and pin `APP_RES_SECTORS == 0`, so any region here rewrites those three
lines. `base/tools/build.py:534-580` and `tools/make_pages.py:200-213,238` are the build and publish
sides of the same region (`NAME-res.bin` beside the package), exercised only on the platform's own
suite today (`base/tests/installer_res_test.mjs`).

### `0xDC000..0xDE000` (panel calibration) — **read/written** by `base/device/panel.c`
(`plat_store_load/save(OBJ_PANEL)`), `.noinit` copy across restarts. Excluded from backups
(`APP_BACKUP_OBJS`). Inside the VM wipe window today.

### `0xDE000..0xE0000` (presets) — **read/written** by `app/project.c` (`presets_load/save`,
`OBJ_PRESETS`), included in backups. Inside the VM wipe window.

### `0xE0000..0xE5000` (staging) — four owners sharing five sectors:
`ota.c` stages the loader here (`OTA_AREA`, erased whole at `ota_stage`, `ota_unstage`,
`ota_boot_cleanup`) and keeps its record at `OTA_RES` (`0xE4F00`); `backup.c`'s journal at
`RS_REC`; `crashlog.c` (2 sectors, last 256 B of each sector kept erased because of the loader's
record scan); `dbgstats.c` (1 sector, same tail rule). **Every install erases the whole band**
(`plat_host.c:1246,2792` models this), so crash history and the restore journal do not survive an
update — accepted, documented in `crashlog.c`.

### `0xE5000..0xFC000` (xdata1 / bank window 1) — bank traffic as window 2, plus the SDK's radio
VM/trim records `0xE7000..0xE9FFF` (unused by the own BLE stack, which recalibrates at every start,
`bt_own.c:14`), `dbgstats.c`'s `_Static_assert` tie to `PLAT_XDATA1_LO`, and m-bootloader's
`BTIF` descriptor `0xE9000..0xEA000`.

### `0xFC000..0xFE000` — radio state through `storage.c` (`OBJ_BLE`), `bt_own.c:36-`.
### `0xFE000..0xFF000` — nothing today.
### `0xFF000..0x100000` — read by every boot (MAC/key fallback), refused by `wipe_safe`.

## 3. Reset: what "WIPE USER DATA" actually erases

m-bootloader derives the plan from the **installed app's** descriptors (`core.c:core_wipe_plan`,
`boot.c:menu`): regions named `VM` or `BTIF`, attribute `0x12`/`0x92`, address and length 4 KiB
aligned, inside the part, ending at or before `capacity - 0x1000`, **not overlapping any file entry
(`0x82`)**, at most two, non-overlapping. Erasure is 64 KiB runs where aligned, else 4 KiB
(`core_wipe_next`).

The packer currently advertises (`fm1pkg_make.py:145-148`):

- `VM  0x93000 + 0x56000` → `0x93000..0xE9000`
- `BTIF 0xE9000 + 0x1000` → `0xE9000..0xEA000`

So **WIPE USER DATA erases `0x93000..0xEA000` (356 K)**: bank windows 0 and 2, the project pool, the
**panel calibration**, the presets, the whole staging band and the first 20 K of window 1
(`0xE5000..0xEA000`). The unit
keeps only its app, the boot head, `0xEA000..0x100000` and `key_mac`. Two consequences that matter
for milestone 3:

1. Whatever milestone 3 packages as factory material must **not** sit inside the descriptors' window,
   or a reset silently empties the instrument — the failure mode the packaging decision exists to
   remove.
2. The descriptors are generated by *our* packer and read from the *installed* image at reset time,
   so the reset plan is ours to declare. It must keep excluding the app area (automatic: files) and
   the panel calibration (per-unit data), and it must still cover the store pool and the presets if
   a reset is meant to clear them (`BTIF` is the only other slot m-bootloader accepts).

## 4. Update: what runs before the first erase

`bsp/chip/ota.c:ota_stage`, in the **running** firmware: parse UFW, check the package's writer is a
well-formed loader (`FELUCCA-LOADER-1` at `ota.c:376`, load address `0x01C0A800`, size ≤ `0x14000`),
check a foreign writer's boot area if it brings a `flash.bin`, **then** erase
`0xE0000..0xE4FFF`, write the loader, verify, write the head, wait for `success` at
`0xE0000000`, commit the record at `0xE4F00`, reset. **There is no layout-version check**: the
signature proves "a Felucca loader", not "a loader that agrees with this map".

The staged loader (`ldr_core.c`) then: checks the whole `flash.bin` CRC before any erase (or the
fast install's CRC table), writes `[0x4000,0x93000)`, writes the package's `res.bin` (type 101) if
present, and kills records — sweeping `4K boundary - 256` windows from `0xFC000` down to
`0x93000`, skipping `0x97000..0xE0000`.

`ldr_res` limits, which a new map must respect: base in `[0x97000, 0xE0000)`, whole sectors, region
entirely inside the data area (`size <= LDR_DATA_HI - base`), 32-byte commit record `RES1`
(payload length + CRC-32), and **refusal if any region sector carries a store record** — the
"another firmware's saves" guard. `res.c` adds `APP_RES_BASE + APP_RES_SECTORS*4096 <=
PLAT_DATA_HI`, no overlap with the pool, and the app-side repair path `RES_REQ` (`0x44`) which
itself refuses while the store's own move is unfinished.

Pre-erase surface to verify in the design, not here: old-firmware → new-package (the running
firmware's staging addresses and its record), new → new, and new → old (not supported, must be
refused cleanly).

## 5. Capacities, measured today

| Item | Bytes | Note |
|---|---|---|
| App image | 465,104 | `make build`; slot `APP_SLOT` 581,564 → **116,460 free** |
| App slot | 581,564 | `fm1pkg_make.py:APP_SLOT` |
| Factory set (12 samples: 4 909 drums, sweep, 6 instruments, vinyl) | 88,444 | ADPCM 83,220 + checkpoints 5,224 (`tools/gen_samples.py`) |
| Breaks (4, the slice engine's) | 88,498 | ADPCM 84,286 + checkpoints 5,212 |
| All factory material | **176,942** | plus a 32 B `res.c` commit record → 176,974 |
| User bank windows (all three) | 221,184 | 54 sectors: 27 + 23 + 4 |
| Store pool today | 172,032 | 42 sectors; `store8_test`: 8 songs of 2 sectors use 16, of 4 sectors use 32, 8 of 5 → 7 fit, 5 full slots fit |
| Package `.fwsc` | 615,646 | 465,104 app + 143 K head/app padding + 12,490 loader |

Where the factory material sits **today**: not in the image. Since 0.8 the FM-1 build compiles only
the rows (`SMP_FACT`) and reads the bytes from the bank's factory-set entries by name
(`gen_samples.py:15`, `sample.c:fact_init/smp_user_scan/moved[]`). That is why a fresh install is
silent until the installer's upload step runs, and why `SMP_FACT_NSET`/`SMP_E_FACTORY` exist.

## 6. Hazards found while enumerating

- **H1 — assets under the reset window.** Today's plan erases `0x93000..0xEA000`, which contains
  every window the factory material is uploaded into. Any packaging that lands inside it inherits
  the silent-after-reset failure.
- **H2 — the first install from a LOOM unit collides with the old pool.** A single factory region
  placed where `0x97000..0xC1000` is today would be refused by `ldr_res` on any unit with LOOM
  projects (`LDR_ST_MAGIC` guard), so the app would start without its sounds. The owner's units are
  LOOM units with projects.
- **H3 — record-shaped asset bytes.** m-bootloader's `core_request_scan` selects the **highest**
  `4K boundary - 256` window below the part whose bytes at `+6` are `"AT"` and whose CRC16 over
  `+2..79` matches `+0` — it does **not** require a nonzero type or CRC at selection time; those are
  `core_request_valid`'s, applied afterwards (`core.c:543-580`, `boot.c:250,456`). So any window of
  any content, anywhere in the part, can shadow a legitimate update record. The stride is
  `alignment*256` when the **decrypted** flash header's byte 13 is 1..16, else 4096 (our packages hold
  `0x10` there — `FLASH_HDR[11]` — so 4096), and the
  scan runs from `capacity - step` down to `> 0x1000` — it fires exactly when the app does not mount
  (`contract.c:41-43`; also unconditionally in the boot menu). A second writer exists: the
  bootloader's own installer runs `core_request_retire` over the same windows with **no** store-band
  skip and programs two zero bytes into a matching window whose outer record ends the update stream
  (`core.c:856-877`, `installer.c:75`).
  The loader's own sweep skips `0x97000..0xE0000`; neither of the bootloader's does. Today only the
  bank's extra windows are guarded, at upload time, and only for the two `"AT"` bytes
  (`samples.c:sb_record_mark`). A packaged payload of arbitrary audio must be checked
  deterministically at build time, over the whole part, against the selection predicate.
- **H4 — the bank already spills into the radio's SDK VM band.** The factory set plus the breaks
  (175 K) exceeds window 0 (108 K), so a full upload continues into `0xE5000..` and crosses
  `0xE7000..0xE9FFF`, the band the vendor's loader is documented never to touch. Nothing stops it.
- **H5 — staging is shared by four owners** and is erased by every install. Not a defect, but a
  fixed contract any relocation must carry (or replace with a layout-version check).
- **H6 — panel calibration is inside the reset window.** A bootloader reset loses the per-unit panel
  calibration today. Milestone 3 should decide whether that stays true.
- **H7 — no layout check before the first erase** (§4). If milestone 3 moves staging at all, this is
  the gap to close first.

## 7. What the inventory implies for milestone 3

- The **only** packaging mechanism in the tree that already writes factory data with the firmware is
  the resource region (`res.c` + `ldr_res` + `type 101` + `fm1_install.py`), and it can only live in
  `0x97000..0xE0000` and can be at most 73 sectors. 176,974 B of material needs 44 sectors; the
  data area is 73 sectors and already holds the pool (42) + calibration (2) + presets (2).
- So a single-region packaging **necessarily** reviews the pool's size, and the choice of what
  factory material is packaged decides whether any relocation is needed at all.
- The reset descriptors, the boot scan and the first-install collision are all decisions in the
  same design, not follow-ups: each of H1–H3 fails silently on hardware and none is caught by the
  existing host tests.

Not decided here, and not to be inferred: whether the slice engine and its breaks survive
milestone 3, the pool's final size, and every physical address. Those are the owner's calls, and
this document is the evidence for making them.
