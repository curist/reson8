<!-- SPDX-License-Identifier: MPL-2.0 -->
# Upstream sync

What each upstream has been read up to, how a round is run, what we change on top, and what we left out and might still
take. It says what is true now.

## Keeping this page small

**Every change to this page includes a tidy-up pass over the whole page, in the same commit.** It is not a log: a round
leaves the page about as long as it found it. In the pass:

- **Replace, don't append.** Move a marker by overwriting it. No round sections, no dates of landings, no "since" or
  "also", no struck-out text.
- **What a round did goes in its commits**: what was taken, path mappings, adaptations, sizes, test counts, unit figures.
- **Remove what is finished**: a skip that was taken since, a condition that can't come true any more, a local change
  that upstream now has or that the code no longer has.
- **One line an item**, merged with its neighbours where the reason is the same. The reason in full belongs in a comment
  in the code.
- **Work we want goes in [open work](../open-work.md)**, not here.

The rounds up to 2026-12-24, with every sha and its reason, are in git: `git show 073a2d31:docs/upstream/SYNC.md`. For
what became of one commit, search there and in `git log --grep=<sha>`.

## Where the tree stands

| Component | Upstream, `main` | Reviewed to | On |
|---|---|---|---|
| `app/` | LOOM, `charlesvestal/fm1-loom` | `98ba14c6` | 2026-12-24 |
| `base/` | `charlesvestal/fm1-base` | `6701f09` | 2026-12-24 |
| `base/bsp/` | `hugelton/felucca-bsp` | `c29b169` | 2026-12-24 |

"Reviewed to" is the last upstream commit someone read. Everything up to it is either here or left out on purpose. It
moves in the commit that does the review, even when nothing was taken. What came after it:

```sh
git -C ../fm1-loom fetch --no-recurse-submodules origin && git -C ../fm1-loom log --oneline 98ba14c6..origin/main
git -C ../fm1-base fetch origin && git -C ../fm1-base log --oneline 6701f09..origin/main
git -C ../fm1-base/bsp fetch origin && git -C ../fm1-base/bsp log --oneline c29b169..origin/main
```

LOOM needs `--no-recurse-submodules`: its `base` can name an fm1-base commit that a plain fetch refuses.

The clones beside this repository are only read, never merged, rebased or pushed. The [source manifest](source-manifest.json)
and the `reference/*-2026-11-15` tags are the original import and don't move.

## What we take, and why

RESON-8 is the instrument at the rated clock: 320 MHz at the bootloader's voltages. Upstream LOOM runs at 360 MHz, with
396 as an option. So:

- **Never** anything that raises the clock or a supply, or reads, sets or offers one. `APP_CPU_396` stays undefined.
- **Optimisations first**, each when it measures here on the unit.
- **Fixes always**, when our code has the defect.
- **Pages, knobs and workflow**: upstream's solution, when it has solved one.
- **Capabilities** only when their load, measured on our engines at 320 MHz, leaves the songs clean. Upstream's load
  figures don't carry over.
- **Sound engines are chosen here, not synced**, by what they sound like for their load.
- **How it is ported depends on where it runs.** Audio-path code is rebuilt in this tree's shape and measured. Everything
  else (sequencer, pages, store) stays close to upstream's names, structures and function boundaries, and differs only
  where this tree forces it, so the next change upstream is a small diff here too.

## Running a round ("let's sync")

Ask only where a step says the owner decides.

1. **Work in a worktree**: `git worktree add -b sync-<date> .claude/worktrees/sync-<date> main`. A build there needs
   `PI32V2_LLVM` set to the main checkout's copy of the release the Makefile pins, and `AC79_SDK` and `PYTHON` exported.
   Run one `make test` at a time per tree.
2. **Read the three ranges** with the commands above: every commit's message and stat, and the diff of anything that
   could be taken. Read a LOOM commit that only bumps `base` in fm1-base. Check for each fix whether our code has the
   defect.
3. **Sort every commit into one of three lists.** Take a bundle apart item by item: an effect, mode or page is not an
   engine. Compare upstream's catalogs (effects, reverb modes, extras, LFO targets, players' shapes) with ours, so
   nothing goes missing without a decision.
   - **Ported this round**: fixes, control-rate capabilities, pages, words, the manual, platform fixes.
   - **A landing of its own**: audio-path DSP, store or flash-format changes, anything that needs a design or the owner's
     ear. Each gets an item in [open work](../open-work.md) in the round's own commits.
   - **Not taken**: with the reason, and what would change the answer. "If we raise the clock" is never that.
4. **Report the three lists to the owner and wait for the go** before porting. The second list waits for its own go.
5. **Port and verify**: one commit for each upstream item or tight group, with upstream's own tests. Then `make test`,
   `make check` and `make build` (image and free SRAM against `main`'s); `dsp_hash` 0 differ unless the change is meant
   to move audio. `make test-base` once, last, and only if `base/` changed.
6. **Record it.** Each port's commit gives the upstream sha, the path mapping where the paths differ, the adaptations and
   the verification. The round's merge commit gives the ranges read and the commits not taken, with reasons. On this
   page: overwrite the markers, in the table and the commands; update the two lists below; then the
   [tidy-up pass](#keeping-this-page-small).
7. **Merge to `main` when the owner says go.** A round never installs on a unit.

## What we carry on top

A port or a re-vendor must keep these. For the exact difference, compare `base/` with the reviewed commit (and `base/bsp`
with felucca-bsp's in the same way); it also shows the SD card, companion and Wi-Fi changes that were left out:

```sh
mkdir -p build/upstream-base && git -C ../fm1-base archive 6701f09 | tar x -C build/upstream-base
diff -ru -x bsp build/upstream-base base
```

### `base/`: the device

- **Clock and voltages** (`main_fm1.c`): the start raises no supply and sets no clock. It runs `fm1_power_stock()` once.
- **Output ring** (`audio_ring.c`): blocks rendered ahead of the output, on the BSP's soft interrupts.
- **Start** (`main_fm1.c`, `lcd.c`): `audio_init()` before the screen, which removes a pop at power-on; the panel's waits
  at their minimums; no 400 ms wait for an app with `APP_SPLASH_FRAMES`; the log's `boot` line.
- **Screen** (`lcd.c`, `gfx.c`): full-width transfers queued and started by TIMER5; small blits kept clear of the panel's
  scan (`lcd_scanline`, `lcd_blit_clear`); a canvas x offset (`cv_ox`); the canvas is 40 rows (`cv_mem`), and is what the
  radio's start-up program is unpacked in.
- **Flash windows at 250 µs**: erases, page programs and the restore's journal, or the LEDs flicker during a save.
  `tools/lint_flash_windows.py` holds it. The `erase` log line counts them.
- **Store and backup** (`storage.c`, `backup.c`): the store's and a restore's buffers are the application's
  (`plat_store_buf`, `APP_BACKUP_BUF`, never the same one); a restore whose host proves it holds the current store asks
  nothing (`bu_store_crc`), unless the app holds unsaved edits (`app_backup_unsaved`). The pool takes a previous copy the
  app still needs last (`APP_STORE_POOL_KEEP`): fm1-base ranks it with the rest, and a power cut could cost the patterns.
- **Resources** (`res.c`, `unity.c`): the region is read without a backup build.
- **Audio levels** (`uac_mix.h`, `main_fm1.c`): MASTER goes on after the Bluetooth feed; USB and Bluetooth each choose
  full level or MASTER's (`uac_render_gain`, `uac_bt_local`, `APP_GAIN_REBASE`).
- **LEDs**: a quarter level (`plat_lights_qtr`), for the content lights.
- **USB host raw input off** (`FELUCCA_USB_HOST_RAW 0`): nothing here calls it.
- **Millisecond stamps** (`include/ms_stamp.h`): `ms_stamp`, never ahead of the clock, where upstream ORs the clock with
  1 (`bt_acl.c`, `plat_fm1.c`, `plat_host.c`, `sd_fs.c`, `sd.c`). `tools/lint_ms_stamp.py` holds it.
- **`plat_midi_ago`** (`plat_fm1.c`): the stamp is read before the clock (`midi_t` is volatile), so an interrupt's stamp
  between the two can't wrap the age.

### `base/`: Bluetooth

- **The encoder runs a block at a time on a free core** (`bt_handoff.h`). `bt_audio_jobs`, upstream's way of doing the
  same, is refused by the build: it would add 1,280 B of pool and save nothing.
- **The rate is converted where the block is encoded**, by the chip's converter (`bt_rate_block.c`, `bt_rate_hw.c`).
  Upstream's kernel (`bt_rate.c`) is for the host and the tests; take its changes there.
- **Buffers**: the handoff is in the spare RAM (`BT_SPARE`); the `bt_queue_pool` option puts the packet queue in the pool
  (not used here: the app lends that memory, `bt_audio_mem`).
- **The SBC encoder is cheaper**, with the same stream: `sbc_encoder.c`, `sbc_packing.c`, `sbc_analysis.c`, `sbc_dct.c`.
  `bt_sbc_test.c` pins the bytes.
- **Two BLE driver fixes** (`ble_hw_wl82.c`): the event counter's wrap at 65535, and no new link while the engine is
  still busy. Drop ours when upstream has them.
- **A full scan list across the clock's wrap** (`ble_scan.c`): the slot given up is chosen by age, not by stamp;
  `tests/bt/ble_scan_test.c` pins it.
- **No radio VM reader**: `ble_vm.c` is gone, and the trims are fm1-base's constants (`ble_rf_trims.h`, `OWN_TRIMS`).
- **Logs**: a stream starting and ending is logged; a `FM1B_BT_LOG` build's reboot is `bta 32`.

### `base/`: tools, host and tests

- **Build** (`tools/build.py`): native LLVM only, nothing downloaded; `FM1B_OUT`; `FM1B_OPEN_CFLAGS` and
  `FM1B_OPEN_LDFLAGS`; the old package removed before a build; the build number also hashes the generated sources; the
  loader's windows; `FM1B_BT_AUDIO_SIM`; `FM1B_SOURCE_URL`, the source an `.rfm1` names (the `rfm1` test sets it).
- **Package** (`tools/fm1pkg_make.py`): RESON-8's `VM` and `BTIF` areas.
- **Stack check** (`tools/stack_depth.py`, `stack_ir.py`): tables bounded from the ELF's symbols, masks and spilled
  indexes; cycles unrolled to their bound; RAM code read; an unknown call fails; the render's soft interrupts counted.
- **Restore tool** (`tools/fm1_backup.py`): sends MIDI Stop, keeps a way back and sends the proof.
- **Simulator** (`host/plat_host.c`): `res 0|1` starts the UI again; the app draws its own splash; the lent USB and
  Bluetooth audio stand-ins; `plat_host_script`, `uptime MS` (the clock moved). Linux links `-pthread`.
- **Tests**: monorepo paths, the suite run side by side by `tests/run_parallel.py --base`, the BSP's tests run from
  `run_tests.sh` (the loader's bounds and USB audio one test a configuration), and the Wi-Fi suite as one test.
- **Installer** (`web/fm1ota.js`, `web/fm1ports.js`): timings exported for the tests.

### `base/bsp/`

- **Soft interrupts**: `fm1_irq_soft_pend` and `_clear` (`chip/fm1_irq.h`).
- **USB host times** (`chip/usb_host.c`): the last probe's age is unsigned and a retry holds off only while at most
  500 ms ahead, so neither stops probing once over 24.8 days old; a drive's read timeout is judged with the interrupts
  off, so the tick can't restamp a packet between the clock's read and the stamp's. `tests/usb_host_test.c` pins them.
- **Our own headers**: `chip/fm1_fpu.h` (round to even, the maths coprocessor, and `fm1_in_order`, which keeps an
  unrolled loop's turns in order) and `chip/fm1_src.h` (the rate converter). Upstream's `fm1_copex.h` is not used.
- **Loader windows** (`loader/ldr_core.c`): X0 closed, X1 open at `0xEA000` for run B, and `ldr_tail_ok` before each
  program there.
- **Flash read mode** (`fm1_flash_quad.h`, `main_fm1.c` `fq_boot`, `flash_quad` in `fm1.toml`): the window read in quad I/O after a check at each start.
- **Flash** (`fm1_flash.h`, `fm1_flash_api.h`, `fm1_flash_slice.h`): an erase that a reset left suspended is resumed at the
  start (`fls_boot_resume`); the `FL_ERASE_JOB` hook.
- **USB audio** (`chip/usb.c`): the ten-channel ring is lent by the app (`FELUCCA_UAC_MEM`); unlent, it sends silence.
- **Panel and LEDs** (`boards/fm1/`): `fm1_lcd_read`, `fm1_lcd_done`, `fm1_lcd_ack`, `fm1_led_qtr`.
- **Wording**: `docs/CPU.md` and the second core's comments say what was seen at 360 MHz, not that this chip has a fault.

### `app/`

The flash map, package identity, engine numbers and store format are ours, and upstream doesn't move them. The audio path
is ours in shape throughout. Where the control code differs on purpose:

- **MIDI clock in** uses our own loop (`ext_steer`), not upstream's `pll_*`.
- **MOD's lanes** match the target and parameter as well as the generation (`lane_gone`; `loadlanes.xy`).
- **Mod envelopes**: the `me_prepare` cache key holds more, held chunks are remade when a target or amount changes, and
  targets nothing reads are refused (`menv_target_ok`).
- **Patterns**: no bar queue (`seq_bar_go`, `bq_*`); every edit counts its pages first, including those the pool can take
  back, and is refused whole.
- **SEL lists**: a finished row goes up one list, a refusal stays on its row (`tools/lint_sel_exits.py`).
- **The drums group** is rendered on the first core in our own order; a MIDI track is never in it.
- **Insert 1** rings out by Insert 2's rule.
- **PROJECTS** keeps its eight slots in flash, and REC's question says when unsaved edits would go.
- **Not here at all**: the sampler and slices, large type, the SD card build, WAV and MIDI export pages, the live mirror.

### h1

The h1 engine's instruments come from Jake Handy's h1 at `c7734d9`, sound code only: no pictures, UI or effects. The
adaptations, which the reference in `tests/host/h1_ref` carries as patches where they change samples:

- An instrument's per-block parameters are the caller's, not a file-scope struct, so voices and cores share nothing.
- Sines are `qsin`, or rotations where the pitch holds still, not h1's table.
- TIDE's filter is the track's.
- HAUNT's and ORBIT's sines wrap their phase once a render, not every sample, and their gains are one coefficient each.
- WARP's lowest saw, ORBIT's, moves on by its own step alone: h1 let its phase fall under 0 at each turn's end.
- What the knobs alone decide is worked out only when `h1_blk_t.moved` says one moved.

## Left out, and what would bring it back

A commit that is simply not for us (an engine we don't have, upstream's site, releases and notes) is not listed.

| What | Upstream | Look again when |
|---|---|---|
| Everything for an SD card: streams, card files, `lib/cards`, SFZ, the Sampler, m-apps, card pages, the USB drive | LOOM, fm1-base and felucca-bsp, many | card samples are wanted |
| Waking an SD card before the panel, so a card firmware installed next can read it | LOOM `ad2f6efc`, fm1-base `52be428` | someone here uses a card firmware |
| Upstream's engines: tartan, lace, velvet, tulle, knit, rayon, cane, slice | LOOM | one is chosen for RESON-8 |
| USB audio: stereo without the tracks, 24-bit, the computer's audio as an input; with it the serial number that changes with the settings | LOOM `d6a681b`; fm1-base `d35b932` to `db2618d`, `01c74c5`, `60a5be0` | wanted as a feature; the computer then sees a new device |
| USB and TRS notes placed inside a block by their time | LOOM `3aacb093` | jitter, latency and dropouts are compared on the unit |
| Adding the recorded tracks on the second core only where it played | LOOM `0cc5b9dc` | a design keeps the sum off the first core; the port measured dearer |
| Bluetooth: admission at 80 while streaming, 12 packets of buffer, `bt_catch` | LOOM `589d332c`, `eaa7b373`; fm1-base `191b06d` | the log's `ring … under` is above 0, or gaps are heard |
| Split-bus balancing; the overload guard's new order; joining a late second core | LOOM `0bf82862`, `59ffc742`, `a6a83d3b` | our voice queue, output ring or join changes |
| Voices that end at exact silence | LOOM `12f3c78` | an engine whose held notes die away takes a real share of the load |
| The panel's full set-up, and a slower clock for newer panels | fm1-base `9272e82`, `4a2b9fa`; felucca-bsp `7211762`, `b463e7d` | a panel shows wrong colours or noise, or a newer FM-1 arrives |
| The clock out's ticks straight into USB (`APP_TICK_FAST`) | fm1-base `134cb21`; vendored, off | gear complains about our clock |
| Asking the app to stop before an update (`APP_UPDATE_BEGIN`) | fm1-base `ececeec`, `b0c4ead`; vendored, off | an install leaves notes hanging |
| Names as `FM1-XXXX` (`usb_name_fn`) | fm1-base `20df66d`; vendored, off | the naming changes |
| Raw packets from a USB device (`plat_usb_host_raw`) | fm1-base `d03b6b5`, `4b20c2a`, `9cf3aaa` | the FM-1 should speak to a device that isn't MIDI |
| A failed backup ending with a status instead of silence | fm1-base `a214ed5`, `bu_end(1)` | the backup tool changes next |
| A backup page that knows a firmware's two builds | fm1-base `b12a2ec` | RESON-8 has two builds |
| Chosen `-O2` units built for size | fm1-base `b533579` | the slot is short |
| Size work that didn't fit our code: the draw merges, the list dispatch tables, `x_blep_pair` out of line | LOOM `1af89ec1`, `52db72d2`, `94af3196`, `89e0e8e6` | the slot is short; the last costs CPU |
| Builds without diagnostics, and tracing | LOOM `1fb9573a`, `c6c43136` | a release build is wanted |
| Importers for Juno and Prophet patches | LOOM `b8972fb`, `2486ee3` | those banks are wanted |
| The rewritten manual | LOOM `9f5b9e36` | ours is restructured |
| Export pages for WAV and MIDI | LOOM `84acec8`, `7feccf0` | exporting is wanted |
| The companion, live mirror, Wi-Fi and Bluetooth remote | fm1-base | the owner asks |
