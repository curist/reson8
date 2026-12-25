<!-- SPDX-License-Identifier: MPL-2.0 -->
# 40 — The flash map: one table, one vocabulary

**Status: current 2026-12-15** — the N = 8 map: the app area runs to `0x9F000` (`app/fm1.toml app_end`), the store
pool moved up eight sectors to `0x9F000..0xC9000`, run A of the resource region is `0xC9000..0xDC000` (19 sectors)
and run B is `0xEA000..0xFC000` (18 sectors in `USR`) (the N = 8 design
§2). Before that the app area ran to `0x97000` since 2026-12-01 (the slot's design).
The rest was read from the source at `e415243c` (`app/app.h`, `base/include/plat.h`,
`base/bsp/chip/fm1_flash_policy.h`, `base/bsp/loader/ldr_core.c`, `base/tools/fm1pkg_make.py`,
`base/device/{storage,res,storage,panel}.c`) and updated for the map move; nothing outside the map moved in the
move. It replaces [16](16-flash-map-inventory.md) as the map to read — that one, and
[11](11-flash-layout.md), are the LOOM-era observations they say they are (sample-bank windows,
`APP_RES_SECTORS 0`), kept as evidence.

## 1. Vocabulary: three things are called "region"

That is where the confusion starts. Use these names:

| Name | What it is | Who reads it | Where |
|---|---|---|---|
| **resource region** | the app's packaged assets, two runs: `APP_RES_BASE` / `APP_RES_SECTORS` (today `0xC9000`, 19 sectors) and `APP_RES2_BASE` / `APP_RES2_SECTORS` (`0xEA000`, 18 sectors) — also called "the band's region" | the app reads it in place (`device/res.c`, `plat_res`/`plat_res_at`); only the update loader writes it | `app/app.h`, `base/device/res.c` |
| **package descriptor** | the SDK's own region entries inside the app area: `VM`, `BTIF`, `USR`, `CODE` (`0x12`/`0x92` entries in `app_area_head`) | the bootloader (`core_app_mount_header`), not the app | `base/tools/fm1pkg_make.py` |
| **write window** | a permission range, owning nothing: `FM1_FLASH_WRITE_REGIONS`, `FL_*` and `PLAT_XDATA*` | the flash driver (`fm1_flash_region_ok`), `plat_data_write` | `base/bsp/chip/fm1_flash_policy.h`, `base/include/plat.h` |

Two more collisions worth pinning down:

- **"pool"** is two places: the *store pool* (flash, 42 sectors of project objects and the user presets' two) and `.pool` (a RAM
  section, 327,536 B, `.bss`'s neighbour). The flash one never means RAM and vice versa.
- **"window"** was LOOM's sample-bank windows 0/1/2 *and* is `PLAT_XDATA0/1/2`, and the numbering runs
  opposite ways (LOOM's window 2 = `0x93000` = `XDATA0`). The sample bank is gone; only `XDATA*` remains.

Units: one **sector** = 4 KiB = the erase unit, 256 of them in the 1 MiB part. Every hex number below is
a **flash offset**; XIP addresses (`0x02000120`) and SRAM (`0x01C00000`) are written with their own
prefix wherever they appear.

## 2. The map — 256 sectors

| Range | Sectors | Owner (constant) | Written by | Read by |
|---|---|---|---|---|
| `0x00000..0x04000` | 4 | boot head: flash header, `uboot.boot` (placeholder), `isd_config.ini` chip-key blob, `app_dir_head`, `key_mac` entry | a whole-flash programmer only | every boot: `ldr_chip_key`, `ota_boot_valid`, `core_top_find` |
| `0x04000..0x9F000` | 155 | app area: `app_area_head` + `app.bin` (slot `0x99FBC`, 630,716 B, `app_slot(app_end)`) + `cfg_tool.bin` + package descriptors, SFC-encrypted (`fm1.toml app_end`; was `..0x97000` before N = 8, `..0x93000` to 2026-12) | the update loader (`ldr_core.c` steps 3/3′, `LDR_APP_LO/HI 0x4000..FL_APP_END`) | bootloader `core_app_check`, `core_app_mount_header` |
| `0x9F000..0xC9000` | 42 | store pool, `APP_STORE_POOL_BASE/N`: 8 project slots × 7 objects, then the user presets' `OBJ_UP0`/`OBJ_UP1` (32 presets each, a sector each once saved; 2026-12-18, landing 4 of 90) (moved up 8 sectors from `0x97000`, N = 8) | `storage.c` (through `project.c`), backups | `storage.c`, `project.c`, `backup.c` |
| `0xC9000..0xDC000` | 19 | **resource region run A**, `APP_RES_BASE/SECTORS`: the `HBS1` header, the directory and the sets that fit (was 27 sectors at `0xC1000` before N = 8) | the update loader only (`ldr_res`, `res.bin`, commit record `"RES1"`) | the app in place (`plat_res`/`plat_res_at`); 72,984 of 77,792 B payload (18 of 19 sectors written) |
| `0xDC000..0xDE000` | 2 | panel calibration, `OBJ_PANEL` | `panel.c` | `panel.c`; excluded from backups |
| `0xDE000..0xE0000` | 2 | user kits, `OBJ_PRESETS` (the user presets too until 2026-12-18; now pooled) | `project.c` | `project.c`; in backups |
| `0xE0000..0xE5000` | 5 | update staging: `OTA_AREA`, restore journal `RS_REC`, crash log (2), debug stats + update record | `ota.c`, `backup.c`, `crashlog.c`, `dbgstats.c`; **erased whole by every install** | the loader runs from here after a reset into the update |
| `0xE5000..0xE7000` | 2 | `FL_AUTO` — runtime window, **empty today** | — | — |
| `0xE7000..0xEA000` | 3 | the stock radio's VM/trim band — **nothing may write** | — | the radio at bring-up (stock VM `0xE8000`, BTIF `0xE9000`); `base/tests/bt/ble_store_test.c` asserts no write crosses it |
| `0xEA000..0xFC000` | 18 | **resource region run B**, `APP_RES2_BASE/SECTORS`: the frames wavetables' bytes, the two big faces' glyphs (`HBS_FAM_FONT`, 9,537 B: the 23 px face's, then the 32 px one's; without them the bold face draws for both), the factory presets (`HBS_FAM_PRESETS`, 8,580 B), the shared guitar contacts (`HBS_FAM_PICK`, 3,328 B), VOX's glottal table (`HBS_FAM_VOX`, 5,390 B) and the sets run A no longer holds (the cello, 9,536 B), written as the package's type-102 extra in `USR` (was free before N = 8) | the update loader (`ldr_xres`, `res2.bin`; 73,272 of 73,696 B payload with the cello, 18 of 18 sectors) | the app in place (`plat_res_at`) |
| `0xFC000..0xFE000` | 2 | radio identity / bonds / settings, `OBJ_BLE` | `storage.c` | `bt_own.c` |
| `0xFE000..0xFF000` | 1 | last sector of `PLAT_XDATA2` (off unless `fm1.toml xdata2`); **empty** | — | — |
| `0xFF000..0x100000` | 1 | `key_mac`: MAC and fallback key | a whole-flash programmer; boot-protected (`capacity - 0x1000`) | every boot |

4 + 155 + 42 + 19 + 2 + 2 + 5 + 2 + 3 + 18 + 2 + 1 + 1 = 256 sectors.

**What is left in the resource region: 424 B in run B and 4,808 B in run A** (2026-12-23, since the cello). Everything but
the hybrid's sets goes in run B, a factory preset at 52 B among them, so run B has room for about eight more presets, less
any padding its tail rule asks for (4 B a pass). That padding is 32 B now, but it depends on the bytes: with 146 presets it
took 440 B, more than the 424 B left, so a small change of content, a preset's values or their order, can fail the build. A set goes in whole, in one run, and one after the cello goes in run B, so
none fits. A build past either run's end stops: `tools/gen_instruments.py` prints each run's bytes left, or how many too many.

The move stops at the calibration on purpose: `0xDC000` and `0xDE000` are conventions a unit keeps across
firmwares (§3), so the pool and the region's first run took the only bytes that are RESON-8's own. `PLAT_XDATA0`
stays empty (its window is `[0x97000, 0x97000)` once `FM1B_APP_END` is `0x9F000`), `PLAT_DATA_LO` is `0x9F000`,
and the update loader's `LDR_DATA_LO` with it.

The BSP cuts the same bytes differently, by permission rather than by owner: `FL_DATA`
`0x9F000..0xE0000`, `FL_OTA` `0xE0000..0xE5000`, `FL_AUTO` `0xE5000..0xE7000`, `FL_XDATA1`
`0xE7000..0xFC000`, `FL_GLOB` `0xFC000..0xFF000`, and `FL_XDATA0` empty (`[0x97000, 0x97000)`)
(`fm1_flash_policy.h:38-51`). Both views are true; `plat.h`'s `PLAT_XDATA1` is `AUTO` + `FL_XDATA1`,
and `plat_fm1.c` asserts they agree. Run B lies in `FL_XDATA1`'s upper 18 sectors and inside the loader's
`[0xEA000, 0xFC000)` extra-region window.

## 3. Why the spare is not one run

Because the free bytes are **leftovers of three different categories**, and each boundary they would
have to cross is an anchor somebody else holds. Read the map as two axes: what a sector *is for* (store,
assets, calibration, presets, staging, radio, keys) and who *permits* a write. Contiguity only ever
existed inside a category.

The anchors, and who holds them:

| Boundary | Held by |
|---|---|
| `0x9F000` (app area's end, `FL_APP_END`) | the loader and the packager: `LDR_APP_HI`, `app_slot(app_end)` (`APP_SLOT` stays `0x8DFBC`, the *normal* slot's), and `ldr_res`'s bounds — the app area is written by the update loader alone |
| `0x9F000` (store's start) | `PLAT_DATA_LO` / `FL_DATA_LO` (`max(FL_APP_END, 0x97000)`); every object's pooled sector is placed from it |
| `0xDC000` (calibration) | the platform's convention — every fm1-base firmware keeps its panel trim in this pair, so a unit keeps its trim when it hops between firmwares |
| `0xDE000` (presets) | our own store map (`APP_STORE_MAP`) and every backup's object table |
| `0xE0000..0xE5000` | the update loader's contract: `OTA_AREA`, the staged loader's own run area, the record scan at `0xF00` |
| `0xE7000..0xEA000` | the radio's per-unit trim; the stock package's `VM`/`BTIF` sit here, and nothing may write it |
| `0xEA000` (run B's start) | the radio trim's end: the loader's extra-region window opens here (`LDR_X1_LO=0xEA000u`), and run B fills `USR` up to the globals at `0xFC000` |
| `0xFC000` (radio settings) | the fm1-base convention shared with other firmwares (`OBJ_BLE`) |
| `0xFF000` | the bootloader and physical capacity: `capacity - 0x1000`, read at every boot |

The free runs themselves are the **ghost of LOOM's 216 KB user sample bank**: `SMP_REG0` `0xC1000`
(108 KB), `SMP_REG1` `0xE5000` (92 KB), `SMP_REG2` `0x93000` (16 KB) — three windows, because even the
bank could not be one run; it had to be threaded through the same anchors. The sampler left on
2026-11-17 (`8920c46e`); the store pool then took the bank's first window as the cymbals' region shrank
(`7b870e6c`, `0xAF000` → pool on 2026-11-09). The N = 8 map (2026-12-15) took the next step: run A moved
to `0xC9000` (19 sectors at the calibration wall), run B took `USR` `0xEA000..0xFC000`, the pool moved
up eight sectors into what the old region freed, and the app area grew eight sectors to `0x9F000`.

**Within the data area the two owners share one run.** `0x9F000..0xDC000` is one unbroken 61-sector run
(244 KiB) shared by the pool (42) and run A (19), so how much of it is "store" and how much is "assets"
is a policy choice in `app/app.h`, not a physical wall; the calibration is still the wall that limits
run A, and the split into two runs (`USR`) is what let the region grow past it.

## 4. What each free run can actually carry

| Run | Sectors | Available to |
|---|---|---|
| `0xD7000..0xDC000` | 5 (20 KiB) | **Taken** (region-assets plan, 2026-12-02): the resource region grew `22 → 27` there; since N = 8 it is part of run A's `0xC9000..0xDC000` |
| `0xE5000..0xE7000` | 2 (8 KiB) | a runtime data window (`FL_AUTO`); outside the resource range as well |
| `0xEA000..0xFC000` | 18 (72 KiB) | **Taken** (N = 8, 2026-12-15): **run B** of the resource region as the package's type-102 extra, written by `ldr_xres`; the `+0xF00` request-window bit rule applies to every B sector (`ldr_tail_ok`, the generator, the gate and `res_rx`) |
| `0xFE000..0xFF000` | 1 (4 KiB) | nothing on its own: `PLAT_XDATA2` is only useful as the 3-sector `0xFC000..0xFEFFF`, whose first two sectors are the radio pair |

## 5. Reset and update, in one place

- **An install** writes the app area `[0x4000, 0x9F000)`, then run A of the resource region
  (`res.bin` at `0xC9000`), then the package's extra regions — run B at `0xEA000` — and erases the whole
  staging band `0xE0000..0xE5000`. Over a valid installed `app_area_head` with a *smaller* app end it
  first erases `[app_end, app_clear_end)` = `[0x9F000, 0xC9000)` (`fm1.toml app_clear_end`, 42 sectors:
  the new pool), so an upgrade from the `0x97000` map leaves no old store copy readable in the new pool;
  an invalid head and a same-slot reinstall clear nothing. Nothing else in the map is touched by an update.
- **A 1.2-era bootloader's "WIPE USER DATA"** erases only the declared descriptors: `VM` = the store
  pool (`0x9F000`, `0x2A000`) and `BTIF` = the presets (`0xDE000`, `0x2000`). The band's region (run A
  and run B), calibration, staging, radio and `key_mac` survive. m-bootloader **2.4r** (what both units
  run) has no wipe action at all — there is no wipe code in `../m-bootloader/src`.
- **A whole-flash programmer** is the only writer of the boot head and `key_mac`.

## 6. Open

One deferral, in the to-do as `later` (worth doing only as its own reviewed change, and
it is not needed for the map to be correct):

- **The vocabulary at its source.** The cheap half is app-side: an app may declare its own
  `FM1_FLASH_WRITE_REGIONS` under names of its choosing (`fm1_flash_policy.h:9-14` invites exactly that) and
  the map comment in `app/app.h` gains a one-line pointer here. Renaming the vendored `base/` names instead
  is a vendored change, for a comment's worth of clarity.
- The map is authoritative in one place: the comment block in `app/app.h`, plus the `_Static_assert`s
  in `app/app.c`, `base/device/res.c` and `base/device/storage.c`. If a constant there moves, the table in
  §2 moves with it — nothing else checks the two agree.
- [11](11-flash-layout.md) and [16](16-flash-map-inventory.md) carry a banner naming themselves LOOM-era
  and pointing here. Keep them: their measurements are evidence, not status.
