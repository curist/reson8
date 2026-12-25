# Packaging and flash record

Date: 2026-11-16. Milestone 3 of [the roadmap](ROADMAP.md). Branch `milestone-3-packaging`, head `304d117`: ten
commits from `aca17fa`, the milestone's *measurement* baseline, carrying tasks 1–6. Task 0 (`5a1fa71`, the storage
identity) landed before that baseline and is part of the milestone too — §2's first row. The owner's decision was
**option A** of the three in the design §6; the
evidence is [the flash map inventory](16-flash-map-inventory.md) and the instructions are
the plan.

**In one paragraph.** One install now leaves a playable instrument. The twelve factory samples are the app's
resource region at `0xC1000` — 22 sectors holding 88,444 B, the IMA ADPCM (83,220 B) and its 1,306 checkpoint
words — written by the update loader from the same package and read in place through `plat_res`. The 216 KB user
sample bank left with its SysEx upload, its web pages and its tools; the slice engine left with its four breaks. A
bootloader "WIPE USER DATA" now erases the store pool and the presets and nothing else, so the sounds, the panel
calibration and the update's staging survive it. And no LOOM project, preset, kit or backup is read — by identity,
not only by format number. The hybrid is untouched: its attack is its own compiled set
(`build/gen/hybrid_set.h`), so neither the region's presence nor its absence reaches its output.

## 1. The map as built

Measured from the built package (`tests/host/flash_map_test.py` decodes it; `app/app.h:24-45` carries the same
table as a comment). Half-open ranges, 1 MiB part, 4096 B sectors.

| Range | Sectors | Owner |
|---|---|---|
| `0x00000..0x04000` | 4 | boot head: JieLi flash header, JLFS top entries, SDK SPL, `isd_config` (unchanged) |
| `0x04000..0x93000` | 143 | app area: `app.bin` 460,700 B in the 581,564 B slot (**120,864 B free**), `cfg_tool.bin`, the descriptors, SFC-encrypted (unchanged shape) |
| `0x93000..0x97000` | 4 | **free** (`PLAT_XDATA0`; was the bank's third window). The own BLE stack's VM read candidates are here (`base/bt/ble/ble_vm.h:35-36`): free means nothing writes it |
| `0x97000..0xC1000` | 42 | store pool (`APP_STORE_POOL_BASE/N`, unchanged; `APP_STORE_POOL_OLD` 42) |
| `0xC1000..0xD7000` | **22** | **the factory sounds**: `APP_RES_BASE`/`APP_RES_SECTORS`. The region is **88,476 B at `0xC1000`** — 32 B `RES1` record + the 88,444 B payload — with 1,636 B left of its 22 sectors |
| `0xD7000..0xDC000` | 5 | unclaimed spare in the data area, owned by nothing |
| `0xDC000..0xDE000` | 2 | panel calibration (`OBJ_PANEL`, unchanged) |
| `0xDE000..0xE0000` | 2 | presets and kits (`OBJ_PRESETS`, unchanged) |
| `0xE0000..0xE5000` | 5 | update staging: loader `0xE0000`, restore journal `0xE1000`, crash history `0xE2000..0xE3FFF`, stats `0xE4000`, record `0xE4F00` (unchanged) |
| `0xE5000..0xFC000` | 23 | **free** (`PLAT_XDATA1`; was the bank's second window). The SDK's radio VM band `0xE7000..0xE9FFF` is untouched |
| `0xFC000..0xFE000` | 2 | radio settings (`OBJ_BLE`, unchanged) |
| `0xFE000..0xFF000` | 1 | free (unchanged) |
| `0xFF000..0x100000` | 1 | `key_mac` (unchanged) |

Constants and asserts as built: `APP_RES_BASE 0xC1000u`, `APP_RES_SECTORS 22u`, `APP_STORE_POOL_BASE 0x97000u`,
`APP_STORE_POOL_N 42u`; `FM1B_RES_LEN 88444`, `FM1B_RES_CRC 0xAF0540FF`, `FM1B_RES_BASE 0xC1000` (generated into
`app/build/gen/fm1_res.h`). The app asserts the region is whole sectors inside `[PLAT_DATA_LO, 0xDC000)`, clear of
the pool and of the calibration (`app/app.c:27-33`), `res.c` re-asserts the platform's bounds and that
`RES_HEAD + FM1B_RES_LEN <= APP_RES_SECTORS * 4096`, and `tests/host/store8_test.c:28-31` pins the numbers
(`POOL_N == 42`, `APP_RES_SECTORS == 22`, pool end `== APP_RES_BASE`, region end `0xD7000`).

The package: `flash_image` 602,112 B (the app area, unchanged), `ota.bin` 12,490 B, `res.bin` the region padded to
22 whole sectors (90,112 B); `.fwsc` **705,812 B**, identity `FM-1_1000` (unchanged: identity is milestone 6's).

**Where this differs from the design's §7.1 table**, checked line by line:

- The design said the region's 22 sectors leave "1,604 B of headroom"; it is **1,636 B**
  (`22 × 4096 − 32 − 88,444`). The generator's bound is the design's: `BUDGET = 22*4096-32 = 90,080` B.
- The package growth landed on the design's own prediction, to the byte: +90,166 B → 705,812 B (90,112 B of region
  plus the package's 256-byte file alignment). `flash_image` itself did not grow.
- The packer's `PRCT` (`0x0 + FLASH_SIZE`) and `USR` (`0xEA000 + 0x12000`) records are still in the app area and
  still not consulted by the bootloader's wipe plan; only `VM` and `BTIF` are (see §6).
- The four break WAVs stayed in the tree (`app/samples/{classic,heat,choke,ecstasy}.wav`; owner's ruling: they are
  curated recordings and slice may return as a milestone-5 experiment). Nothing reads them — see §10.
- Everything else is exactly where it was: the app area, the pool, the calibration, the presets, the staging band,
  the radio band, `0xFE000` and `key_mac`. One constant got a value it did not have and one descriptor pair changed
  meaning; nothing moved.

## 2. What each task changed

| Task | Commit | Subject | What it did |
|---|---|---|---|
| 0 | `5a1fa71` | Storage identity: RSN8/R8BK, LOOM's projects, patterns, presets and kits are absent | `PROJ_MAGIC` → `"RSN8"` (`PROJ_FORMAT` stays 21: format v1 is phase 2B's), `PRESETS_FORMAT` 11 → 21, `APP_BACKUP_MAGIC` → `"R8BK"` and the one string in `tools/device.py`; `project_load` returns before the pattern stream on a magic mismatch; `presets_image` keeps stored kits only when the stored format matches; `upgrade9` deleted; `presetsreload` added; `tests/host/identity_test.sh` (5 checks, including the kit bytes). 8 files, +246/−59 |
| 1 | `2e576b4` | Generate the factory samples' region payload, with a byte-identity gate | `tools/gen_samples.py --res OUT.bin` writes `build/gen/loom-assets.bin` from the same encode pass: 88,444 B (83,220 ADPCM + 1,306 checkpoint words), `SMP_FACT_CKBASE 83,220`, `BUDGET = 22*4096-32`; `tests/host/assets_test.c` decodes the payload through that array reference. 5 files, +94/−9 |
| 2 | `a6293d4` | Remove the slice engine and its break pack | The engine (`slc_*`, its dispatch, its knobs) and its four break rows; `EG_SLICE == 7` stays pinned as a hole (`EG_NAME[7] = "-"`, `eg_valid(7)` false, hybrid fallback); `SMP_NFACT` 16 → 12; 11 presets and `tools/presets/slice.py`; `dsp_hash.ref` −59 lines, +7 re-recorded (§4); `tests/scenarios/slice.xy`, `tools/slice_renders.sh`. 35 files, +141/−1,005 |
| 3 | `8920c46` | The sample bank leaves, the factory sounds become a packaged region | The bank's three windows, `LSMP`, `SMP_NUSER`/`moved[]`/`smp_user_*`, the upload (`BEGIN/WRITE/END/ERASE/HDR/READ/SINFO`), `app/web/samples/`, `app/web/install_app.js`, `app/web/backup/extras.js`, `tools/loom_samples.py`, the bank tests and the `samples`/`upload` scenarios; one read path (`fact_init` from `plat_res`, `smp_res_ok`/`smp_gen`/`smp_res_refresh`, the boot log line and the "sounds missing: reinstall" notice); `APP_RES_SECTORS 22`; `fm1.toml` `resources` (`resources_what`, `resources_what_ja`); `build.py`'s `_Alignas(4)`; `fm1pkg_make.py`'s two descriptors; `make_pages.py`'s Samples page and the installer's region story; `tests/host/{flash_map_test.py,res_fixture.h,res_header.py,res_gen.sh}`; `sampleio.py` 427 → 197 lines. 82 files, +929/−6,361 |
| 4 | `41601aa`, `5c4ec8c`, `001433a` | Refuse a flash image whose asset bytes could read as an update record | `tools/check_boot_records.py` mirrors m-bootloader's selection predicate (`core.c:554-580` at `505cb43`) over a synthesised 1 MiB part — the step from the decrypted header's byte 13, windows at `4K boundary − 256` declining `> 0x1000`, highest first, type and CRC *not* required at selection; `tests/host/boot_records_test.py` (three cases, two of them planted windows); run on every packaging path by `tools/build.sh` and by `make test`. `5c4ec8c` is the `base/device/` guard repair (§9); `001433a` wired the gate into `--demo`/`--release`. 4+3+2 files |
| 5 | `4597d23` | Test the resource region's validator: good, torn, foreign, absent | `tests/host/res_test.c` compiles `base/device/res.c` unmodified over a simulated 1 MiB NOR: a good record is accepted, and a wrong magic, wrong length, wrong payload CRC, wrong header CRC, a torn payload byte and an erased region all give `plat_res` 0. `res.c`'s validator had no C test at all before this. 3 files, +215 |
| 6 | `304d117` | make flash is done only when the sounds region is on the FM-1 | `tools/device.py`'s `confirm_region` after the installer (the existing `RES_REQ` push: at once when the FM-1 already holds this build's payload), `SystemExit` naming the sounds region and the repair command as it can be run (`uv run --with mido --with python-rtmidi python base/tools/fm1_resources.py app/build/loom-res.bin --port '…'`: the script is mode 644) when it is absent, and a failure before installing when `app/build/loom-res.bin` does not exist; `tests/host/install_contract_test.py` drives the real function and the real flash path against a stub device (173 × 512-byte blocks pinned). 3 files, +284/−4 |

All seven tasks kept the loader side untouched: `make test`'s `update-loader` entry (`base/tests/ldr_test.c`
against the real package) passes **unchanged**, and it is the loader-side coverage for the region at 22 sectors.

## 3. Measured

Before: `aca17fa`, the milestone's measurement baseline (`.superpowers` ledger `baseline.txt`). After: `304d117`,
both with `make build` (`AC79_SDK` and `PYTHON` as `AGENTS.md` names them).

| | before | after | Δ |
|---|---|---|---|
| image | 465,148 B | **460,700 B** | −4,448 |
| free SRAM | 28,416 B | **32,064 B** | +3,648 |
| RAM code | 29,616 B | **28,536 B** | −1,080 |
| `.data+.bss` | 91,680 B | **89,112 B** | −2,568 |
| pool | 325,424 B | 325,424 B | 0 |
| app slot free | 116,416 B | **120,864 B** | +4,448 |
| package | 615,646 B | **705,812 B** | +90,166 |
| region | none (`APP_RES_SECTORS 0`) | **88,476 B at `0xC1000`**, 22 sectors (payload 88,444) | — |
| source | — | 110 files, +1,928/−7,403 (10 commits) | — |
| `make test` | 120 ok | **116 ok**, 1 skip (no emcc) | −4 |
| `make test-base` | 88 | 88 | 0 |
| `dsp_hash` | 393 reference lines | **334** | −59 |

What the test-count change is, exactly: six entries removed (`sample-bank`, `bank-tool`, `samples-web`,
`backup-web`, `install-web`, `bank-too-big`), three scenarios removed (`samples`, `upload`, `slice`), five entries
added (`assets`, `flash-map`, `boot-records`, `res`, `install-contract`): 120 − 9 + 5 = 116.

Read the image/package pair together. The image **shrank**: the payload was never in it (`SMP_FACT_BUILTIN` was 0
on the target), and the bank's scan/upload code, slice and its rows went. The package **grew** by the region,
which is the point: the sounds now arrive with the firmware instead of a second upload of 176,942 B that could be
skipped, land half-way, or be erased by a factory reset.

The boot's device-side work strictly shrinks and was **not timed on hardware**: `res_check` is one CRC-32 over
88,444 B, where `smp_user_scan` CRC'd the bank's data length (176,942 B as LOOM's installer wrote it) and then
parsed up to 44 entries of 40 bytes each. The host cannot price it: `plat_host.c`'s `plat_res` returns the embedded
bytes without validating, so no host number would mean anything.

Not measured, stated rather than guessed: the **wasm** build's size (no `emcc` on this Mac; `make web` is
unverified, as it was before this milestone), the device's CRC cost (above), and `tools/make_pages.py`'s published
site — nothing runs it here: only `tools/publish_pages.sh` does, and it needs a release build as well as
Emscripten.

**Measured 2026-11-17**, once Emscripten 7.0.0 was installed in `build/emsdk` (owner's request, to test before
flashing): `make web` builds `app/build/emu/` — `app.wasm` **810,591 B**, the page 24,313 B — and `make test` then
runs the `emu` entry it used to skip (**118 `ok`**, no skip). The published site (`tools/make_pages.py`,
`tools/publish_pages.sh`) is still unrun here: it needs a release build too. The host binary carries the payload as `fm1_res_data[]` (1,065,736 B built here); it compiled the same
88,444 B in before (`SMP_FACT_BUILTIN` under `PLAT_HOST`), so the host is not where this milestone's size moved.

## 4. Slice: eleven presets, and the `dsp_hash` reference

Gone with the engine: **breaks, heat, choke, ecstasy, jungle, roller, two step,
dusty loop, half time, hits, ghosts** — 11 of 30 factory presets (`tools/presets/slice.py`). Nineteen survive,
unchanged in recipe.

`tests/fixtures/dsp_hash.ref`: **393 → 334 lines**. Exactly **59 removed** (48 `synth 7 …` engine cases plus the 11
slice-preset partner lines) and **7 re-recorded**, because `dsp_hash`'s partner column is derived, not curated: a
surviving preset's partner is *the preset seven places before it in `PRESETS[]`, wrapped, over what is left* — now
`PARTNER[k] = order[(k + 19 − 7) % 19]`. Those seven, with the values the run computed:

| preset | old partner | new partner | hash · blocks |
|---|---|---|---|
| piano | roller | air flute | `6a664cd401f8194a` · 292.8 |
| dusty keys | two step | orch hit | `7540cd61c55f606c` · 456.4 |
| piano stab | dusty loop | dark hit | `d5a9e558bc4b207f` · 35.41 |
| rev piano | half time | vinyl | `4c49daa0b5a3c8d2` · 44.75 |
| upright | hits | riser | `f18acabb6b36a1f8` · 71.77 |
| dusty bass | ghosts | boom | `1012b45d8c91214f` · 362.8 |
| grand | jungle | flute | `ccd1570eee21d60a` · 544.4 |

The other twelve partner lines kept their exact previous hashes, and **no** case outside these reported anything
in check mode — no `>` line at all. The reference was edited by hand (not re-saved): the 48 `synth 7` lines and the
11 slice-preset lines deleted, the seven replaced in place, and `diff` against the computed output was then empty.
That is a *preset pairing* change, not a DSP change, and `hybrid_render`/`synth_pcm` stayed bit-identical
throughout (§12).

## 5. Coverage: what moved, and what went

**Re-pointed, deliberately:**

- **A sample at its own rate.** The bank was the only place this was exercised, at 11,025, 16,000, 22,050 and
  32,000 Hz (`synth_test.c`'s four-rate loop, `drumline_test.c`'s two-rate case). The assertions now run on the
  factory rows at their own lengths — `upright` 11,025, `kick` 16,000, `sweep` 22,050 Hz, each playing its own
  length and half of it an octave up (`synth_test.c:388-408`, `drumline_test.c:911-926`).
- **The steady-signal fixture.** The LFO and pump cases used a calibrated 6-second sine built into a RAM bank: no
  factory row is flat to ~1 % (measured block by block, the looped rows swing 1.23× for `brass` to 5.8× for
  `flute`, and the loop crossfade adds beating). The fixture now plays the **factory `brass` row** — row 8,
  16 kHz, its loop 7200..19646 — over a steady stretch of its body (start/length 55 and 5 → samples 8506..8941) in
  `SM_PINGPONG`, so one 256-frame block spans the stretch and no crossfade is in the path: about 1.1 block to
  block. Two supporting changes keep the assertions' meaning honest about a recording: the wobble's fade in/out
  compare against the fixture's own swing measured in the same test (`src_swing()`), and the shared-LFO case gained
  a third pass with the shared LFO off, which is what "T2 not routed" is now asserted against.
- **The empty user slot** case became the clamp case: `TP_E1 = 20` renders bit-identically to `TP_E1 = 11` (with an
  RMS check, so it is audible), which pins `smp_slots()`'s new 12-row range.
- **The map and the reset plan**: `store8_test.c`'s three boundary asserts, `flash_map_test.py`'s by-name
  descriptor assertions (plus two permanent mutations, so the check bites), and `boot_records_test.py`'s planted
  windows.

**Lost, and not replaceable by construction:**

- **The user sample bank** — 32 user slots, their own-rate upload, the three windows' seams, the bank's CRC
  refusal, the version-2 conversion and `smp_user_gen()`'s cache invalidation. There is no second sample space any
  more; `smp_slots()` is 12.
- **The SysEx upload protocol** and everything that spoke it (`BEGIN/WRITE/END/ERASE/HDR/READ/SINFO`, the samples
  page, `app/web/samples/loom_samples.js`, `tools/loom_samples.py`, the samples/upload scenarios, the bank tests)
  and the installer's factory-set step. `INFO`, `PING`, `PROF`, `BENCH`, `SOUND` stay.
- **One rate**: the factory set has no 32,000 Hz row, so the fourth own-rate case went rather than moved.
- **Slice's tempo-following loops** — the engine sliced its four breaks at the song's tempo; nothing in the
  retained lineup does that, and its 11 presets are gone with it.
- **Seven preset pairings** (§4): the seven presets still have a partner row, but not the pairing LOOM shipped.
- **The dump fixture's user-sample lines**: `T7 e1 (sample)` is a factory row now, so "an edited user sample" and
  "its name is not in the backup" are not expressible. `dump_expected.txt` moved 13 lines in / 14 out over the
  milestone — slice's T3 rows become the hybrid's, `T5`/`T6`/`T8`'s "factory #30 `grand`" becomes #19 (the table
  lost eleven recipes) and T7's two user-sample lines become one factory row. Every changed line is explained in
  the slice commit's report; the milestone's last `dump_test.sh save` produced no change at all.
- **A stored project is not read the same way**: a development project saved with `TP_E1 ≥ 12` clamps to 11 instead
  of pointing past the rows. Stated in the design §7.4; no factory preset or kit is affected (all reference indices
  < 12), and this milestone also makes every pre-`RSN8` project read as an empty slot, so the case cannot arrive
  from LOOM.

## 6. The reset: what "WIPE USER DATA" does now

The packer's descriptors are `VM` = `0x97000 + 0x2A000` (the store pool, 42 sectors) and `BTIF` =
`0xDE000 + 0x2000` (the presets). A bootloader reset therefore erases **projects and presets only**; it used to
erase `0x93000..0xEA000` (348 KiB = `0x57000`), which held both bank windows, the panel calibration, the whole
staging band and the first 20 KB of `xdata1`.

What that changes, all of it worth saying:

- the **sounds survive** a wipe (they did not: the factory material was inside the erased window);
- the **panel calibration survives** (it did not);
- `0x93000..0x97000`, the region with the 5 spare sectors after it (`0xC1000..0xDC000`), and `0xE0000..0xEA000`
  — the staging band plus `0xE5000..0xEA000`, which includes the SDK's radio VM band `0xE7000..0xE9FFF`, erased
  before although it was never ours to erase — are no longer erased;
- the **staging band is no longer erased**: the restore journal, the crash history, the debug stats and a
  staged-but-uncommitted update record now survive a reset. Every install still erases the band
  (`ota_stage`/`ota_boot_cleanup`), so what those four owners promise is unchanged — only the reset path differs;
- on the `smk` board variant the bootloader reserves `0xC1000..0xC2000` as a radio-trim sector. RESON-8 is not
  built for `smk`; the region's first sector is exactly that sector, so a future `smk` build would have it
  rewritten — recorded here, not felt today.

## 7. The install contract

Decided and implemented (design §7.7):

- The **loader stays lenient** — a resource failure never fails an update. Installers we do not own (the web
  installer, The Firmware Hub, M-UPGRADE) keep that behaviour: the sounds arrive with the package or not at all,
  and a unit without them says "sounds missing: reinstall" instead of playing silence.
- **`make flash` is strict**: after the installer, `tools/device.py` confirms the region (`RES_REQ`; at once, and
  free, when the FM-1 already holds this build's payload) and exits non-zero naming the region and the command that
  repairs it (`uv run --with mido --with python-rtmidi python base/tools/fm1_resources.py …`: the script is not
  executable, so an interpreter line is the only form that runs) when it is absent — never a degraded instrument
  installed as though it were whole.
- **A first install on a LOOM unit** works because the region starts on LOOM's *sample-bank* sectors, not its
  project pool; if `ldr_res` still refuses (a sector's tail reading as a store record), the app says so and
  `make flash`'s confirmation is what repairs it. `make flash` also backs up with `R8BK` and retries with the
  running firmware's `LM8B`, which is what a LOOM unit answers.
- **That first install replaces the LOOM sample bank; nothing converts it.** The region's `0xC1000..0xD7000` is the
  first 22 of the 27 sectors of the bank's window 0 (`SMP_REG0`, `0xC1000..0xDC000` at the baseline's
  `app/dsp/sample.h:42-49`), and the bank's own header and entries (`LSMP`, `SMP_BANK_HDR` 2,048 B) sit in the first
  of those sectors — so once the region lands, LOOM cannot read the bank either. It is not a migration: the data is
  **overwritten**, and the backup `make backup` takes (`tools/device.py:74-77`, the store pool) does not cover it.
  The bank has to be read back with LOOM's own `tools/loom_samples.py backup` — a file this milestone deleted, so
  from a LOOM tree — **before** the first `make flash`, or it is lost. [The handoff](18-handoff-2026-11-16.md)'s
  acceptance step 2 carries the command.
- A **repair lands in the same session**: `app_ui_init` re-reads the region after a resource write and moves
  `smp_gen()` when the answer changed (`tests/host/factory_test.c`'s repair case). The simulator's `res 0`/`res 1`
  seam now runs that same entry point and is covered end to end by `tests/scenarios/res_missing.xy` (part of
  `make test`): the "sounds missing" notice and silent output with the region gone, then the same track playing
  again with no reboot.

## 8. Licence text

Two statements said the factory set was *not* in the firmware; both were corrected, with no change of licence
position (the work as a whole is GPL-3.0-only either way):

- `LICENSING.md`'s closed-hat bullet: the hat stays **GPL-3.0**, the athousanddetails credit and its condition stay,
  and the sentence "it is not part of the firmware … aggregated, not linked" now says the region travels in the
  package and the firmware carries the copy.
- `tools/gen_samples.py`'s `DRUMS` comment, same fact. The codec row also lost the deleted
  `app/web/samples/loom_samples.js` path.

No SPDX tag, credit, MPL-2.0 per-file notice, `fm1.toml` credit or JieLi-build caveat changed.

## 9. Provenance: the `base/` edits

The plan allowed two `base/` edits: `base/tools/build.py`'s `_Alignas(4)` on the generated `fm1b_res_data[]` (the
host casts into it as `const uint32_t *`), and `base/tools/fm1pkg_make.py`'s two descriptor entries. Both are as
planned.

There is a **third `base/` edit, beyond the plan**, kept as its own commit (`5c4ec8c`) and recorded here because
the milestone's provenance notes must carry it:

- `base/device/unity.c` — the `fm1_res.h`/`res.c` include leaves the `#if FM1B_BACKUP` block (the region's read and
  check need only the platform's flash and the data window; the *push* needs the backup's transfer);
- `base/device/res.c` — `res_prog`/`res_rx` stay behind `#if FM1B_BACKUP` (they use `bu_buf`, `rs_fetch`,
  `rs_note`, `rs_show`);
- `base/device/main_fm1.c` — the `RES_REQ` block becomes `#if FM1B_RES && FM1B_BACKUP`.

Why it was allowed: turning `resources` on made a supported build path fail — `tools/build.sh --demo` sets
`FM1B_BACKUP=0`, so the demo build died on undeclared `RES_REQ`/`bu`. That regression was **ours**, not upstream's,
and the fix is guard placement only: 8 insertions, 5 deletions. A backup-on build compiles and links the same code
as before, and a demo build now builds and packages the region but does not accept a host's `RES_REQ`.
`base/device/` is otherwise untouched, and nothing in `base/bsp/` or in `base/tools/fm1pkg_make.py`'s layout math
changed beyond those two descriptor entries.

## 10. Deferred: recorded, not hidden

- **Slice's inert traces.** With no way for a track to hold engine 7 (the picker, the project load guard and the
  note-on guard all refuse it), these cannot run but are still compiled: `app/seq/seq.c` (`is_slice`, `is_perc`,
  `fill_slices`), `app/engine.c` (`engine_slice_now`), `app/dsp/synth.c` (`synth_slice_now`), `app/dsp/synth.h`
  (`sl_count`), `app/pages.c` (`pic_slice` and the `EG_SLICE` picture case), `app/ui.c`'s slice note-picking
  guard, `app/project.c`'s slice exclusion, and `tests/host/seq_test.c`'s two cases that inject engine 7 directly.
  Deleting them is a sequencer + UI + test change (~250 lines) and belongs to its own commit. The compile is the
  evidence they are inert: nothing sets `TP_ENGINE` to 7 any more.
- **`smp_crc32`/`smp_crc32_more`** are kept in `app/dsp/sample.c` although nothing in the app calls them now
  (`res.c` has its own `st_crc32`). Dead code in the image (~100 B), recorded rather than silently removed — the
  test fixtures use them.
- **The four break WAVs** stay, unread (§1). They are the owner's curated recordings; `LICENSING.md` still covers
  them accurately.
- **`tools/sampleio.py`** keeps only the codec (197 lines, down from 427); its bank half went with the bank.
- **`tools/make_pages.py`** lost the Samples page, the home's Samples card, the backup extras, the installer's
  bank step and the factory downloads, and the installer now gets the region's story. It is edited but **not
  exercised here** (§3): only `tools/publish_pages.sh` runs it.
- **`tools/demos/render.sh`'s scores**: every retained `.xy` score is historical and stops at its first line the
  simulator cannot take — the bank-driven ones ask for `samples`, the others for presets of LOOM's 93-preset table
  or for slice. The renderer now has no default, refuses with the reason, and its header names each score's first
  failing line; the scores are kept as records. `device_projects.py`, `audition/` and `make_banks.py` were retired
  for the same reason (they existed to build or upload banks).
- **`app/build/loom-res.bin` staleness.** A resource file older than the app is what the installer can push; the
  package is where truth lives, and `make build` regenerates both in one run. The `AGENTS.md`/LOOM warning about a
  stale `-res.bin` still applies to LOOM builds.

## 11. Limits of this record

- **The reset plan is re-derived, not observed.** `tests/host/flash_map_test.py` implements m-bootloader's own rule
  (`core_wipe_plan`, `core.c:671-760` at the revision in `../m-bootloader`) over the built package's descriptors,
  including the file-overlap test and the `smk` trim. It is not a substitute for m-bootloader's suite
  (`../m-bootloader: make test`), and no bootloader was run against this package.
- **No device was installed to, backed up, restored or wiped.** Everything in this record is host-side. The
  hardware acceptance run is the owner's (design §8 item 10, and
  [the handoff](18-handoff-2026-11-16.md)).
- **One pre-existing platform failure, not ours and not fixed:** `tools/build.sh --no-ble` does not compile — the
  rated-320 aprof log block uses `log_dec` unconditionally at `base/device/main_fm1.c:1083`, and `log_dec` is
  defined behind `#if FM1B_BLE` (line 689). It fails the same way at the milestone's baseline, i.e. it arrived with
  the rated-320 fork's log block, not with this milestone. Recorded for the owner; the default build (BLE compiled,
  `ble = true` in `fm1.toml`) is the supported configuration and is green.

## 12. Gates at `304d117`

Each command was run on its own with its exit code read directly (no pipe), and re-run on the tree this record
lands in (whose only changes are documents).

| Command | Result |
|---|---|
| `make build` | exit 0 — image 460,700 B; free SRAM 32,064 B; region 88,476 B at `0xC1000`; package 705,812 B, identity `FM-1_1000`; `boot records: none` |
| `make test` | exit 0 — `all tests passed`, 116 `ok`, 1 skip (no `emcc`); `update-loader` unchanged |
| `make test-base` | exit 0 — `base tests: 88` |
| `make check` | exit 0 — 23 doc files' links, the repo check, `git diff --check` |
| `sh tests/host/dsp_hash.sh` | exit 0 — `334 cases, 0 differ or are gone, 0 new` |
| `sh tests/host/hybrid_render.sh check` | exit 0 — `bit-identical` |
| `sh tests/host/synth_pcm.sh check` | exit 0 — `bit-identical` |
| `sh tests/host/lineup_test.sh` | exit 0 — `one engine set` (slice is a hole) |
| `uv run --no-project python tests/host/flash_map_test.py` | exit 0 — 26 checks: the package's files, the region's 22 sectors and record, the payload against `build/gen/loom-assets.bin` and `fm1_res_data.h`, the two descriptors by name, the derived plan and everything it must leave alone |
| `uv run --no-project python tests/host/boot_records_test.py` | exit 0 — the built image has no window the scan selects; a planted one is refused, naming the boundary |
| `sh tests/host/res_test.sh` | exit 0 — good/torn/foreign/absent: a wrong magic, length, payload CRC, header CRC, a torn byte and an erased region all give `plat_res` 0 |
| `uv run --no-project python tests/host/install_contract_test.py` | exit 0 — present ⇒ 0 and no byte moved, absent ⇒ 173 blocks, missing file ⇒ fail before installing |

After the review, one more gate covers the simulator's region seam: `tests/scenarios/res_missing.xy` (inside
`make test`, `ok scenario-res_missing`) drives `res 0`, the "sounds missing" notice and silent output, then `res 1`
and the same track again with no reboot — the end-to-end counterpart to §7's repair bullet.
