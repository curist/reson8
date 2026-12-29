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
| `app/` | LOOM, `charlesvestal/fm1-loom` | `052be23e` | 2026-12-29 |
| `base/` | `tidelands/fm1-base` | `7bc43d4` | 2026-12-29 |
| `base/bsp/` | `hugelton/felucca-bsp` | `7d779f0` | 2026-12-29 |

"Reviewed to" is the last upstream commit someone read. Everything up to it is either here or left out on purpose. It
moves in the commit that does the review, even when nothing was taken. What came after it:

```sh
git -C ../fm1-loom fetch --no-recurse-submodules origin && git -C ../fm1-loom log --oneline 052be23e..origin/main
git -C ../fm1-base fetch origin && git -C ../fm1-base log --oneline 7bc43d4..origin/main
git -C ../fm1-base/bsp fetch origin && git -C ../fm1-base/bsp log --oneline 7d779f0..origin/main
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
mkdir -p build/upstream-base && git -C ../fm1-base archive 3f3aea9 | tar x -C build/upstream-base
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
  nothing (`bu_store_crc`), unless the app holds unsaved edits (`app_backup_unsaved`). A project's
  objects are saved together (`APP_STORE_POOL_COMMIT`, `APP_STORE_POOL_SAVING`, `plat_store_begin`): a copy whose save never
  reached object 0 is passed over, then erased. fm1-base has `st_revert` instead: the app finds such copies at its load and
  has them erased, so a slot that isn't opened keeps them, and a backup takes them.
- **Resources** (`res.c`, `unity.c`): the region is read without a backup build.
- **Audio levels** (`uac_mix.h`, `main_fm1.c`): MASTER goes on after the Bluetooth feed; USB and Bluetooth each choose
  full level or MASTER's (`uac_render_gain`, `uac_bt_local`, `APP_GAIN_REBASE`).
- **LEDs**: a quarter level (`plat_lights_qtr`), for the content lights.
- **USB host raw input off** (`FELUCCA_USB_HOST_RAW 0`): nothing here calls it.
- **Millisecond stamps** (`include/ms_stamp.h`): `ms_stamp`, never ahead of the clock, and ages compared unsigned, where
  upstream ORs the clock with 1 and compares signed (`bt_acl.c`, `plat_fm1.c`, `plat_host.c`, `sd_fs.c`, `sd.c`).
  `tools/lint_ms_stamp.py` holds it. `plat_midi_ago` reads the stamp before the clock.

### `base/`: Bluetooth

- **The encoder runs a block at a time on a free core** (`bt_handoff.h`). `bt_audio_jobs`, upstream's way of doing the
  same, is refused by the build: it would add 1,280 B of pool and save nothing. Its file (`bt_keep.c`) is upstream's, for
  the tests.
- **The rate is converted where the block is encoded**, by the chip's converter (`bt_rate_block.c`,
  `bt_rate_hw.c`), through the job code that USB's stereo input shares (`fm1_srcs.c`).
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
- **A device's settings service** (`APP_BLE_AUX`, off here): the remote's line buffers in `bt_own_central.c` are longer, as
  its `dbg` line with `BLE_DIAG`'s counts overran upstream's 64 bytes.
- **Logs**: a stream starting and ending is logged; a `FM1B_BT_LOG` build's reboot is `bta 32`.

### `base/`: tools, host and tests

- **Build** (`tools/build.py`): native LLVM only, nothing downloaded; `FM1B_OUT`; `FM1B_OPEN_CFLAGS` and
  `FM1B_OPEN_LDFLAGS`; the old package removed before a build; the build number also hashes the generated sources; the
  loader's windows; `FM1B_BT_AUDIO_SIM`; `FM1B_SOURCE_URL`, the source an `.rfm1` names (the `rfm1` test sets it).
- **Package** (`tools/fm1pkg_make.py`): RESON-8's `VM` and `BTIF` areas.
- **Stack check** (`tools/stack_depth.py`, `stack_ir.py`): tables bounded from the ELF's symbols, masks and spilled
  indexes; cycles unrolled to their bound; RAM code read; an unknown call fails; the render's soft
  interrupts counted; a compiler's outlined piece takes its function's bound; a mask or a bound above a return is no proof of a jump table's length; RAM code that jumps into the flash fails.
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
  unrolled loop's turns in order). Upstream's `fm1_copex.h` is not used.
- **Rate converter** (`chip/fm1_src.h`): two channels at any ratio; upstream's takes any channels too, with the same
  register use. `chip/fm1_srcs.c` runs a stream of jobs on it for Bluetooth or USB, one of them at a time, and leaves a hung
  job alone. `tests/src_model.h` stands in for the chip.
- **Loader windows** (`loader/ldr_core.c`): X0 closed, X1 open at `0xEA000` for run B, and `ldr_tail_ok` before each
  program there.
- **Flash read mode** (`fm1_flash_quad.h`, `main_fm1.c` `fq_boot`, `flash_quad` in `fm1.toml`): the window read in quad I/O after a check at each start.
- **Flash** (`fm1_flash_api.h`): an erase that ended in one window without being waited out is read back too (`j.held`);
  the `FL_ERASE_JOB` hook, for the log's `erase` line.
- **USB audio** (`chip/usb.c`): the ring, ten channels or stereo, is lent by the app (`FELUCCA_UAC_MEM`); unlent, it sends
  silence, and it is given back only when `plat_usb_audio_mem_busy` is 0. The stereo input's 48 kHz is the chip's converter's
  (`uac_two.h`), not upstream's filter (`uac_fir.h`); its serial number ends in another digit, and its setting is stored as 3.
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
- **The song's cut** also quiets a step nudged out of it or played late into it, and leaves the notes of an arp on held keys
  alone (`step_cut`, `cut_start`); upstream asks only whether the cut has begun.
- **SEL lists**: a finished row goes up one list and a question is answered over its list, where upstream closes them all;
  a refusal stays on its row (`tools/lint_sel_exits.py`). Settings, switches and the rows' marks are upstream's.
- **The drums group** is rendered on the first core in our own order; a MIDI track is never in it.
- **Insert 1** rings out by Insert 2's rule.
- **PROJECTS** keeps its eight slots in flash, and REC's question says when unsaved edits would go.
- **Pan** (`tp_pan_pos`): in three places of the synth and in the kits, not clamped inside, as a key's own place is added after.
- **Names and texts** (`names.h`, `tools/gen_cards.py`; `tools/textpack.py` is upstream's): a text is a type of its own
  (`text_t`, `text_in`), the last ones unpacked are kept in RAM, names drawn on every step stay plain, and the simulator
  stops at a text asked for in the render. `longnames.xy` shows every table's longest.
- **Fonts**: the bold and the two big faces are whole in the resource region; the small one stands in without it.
- **Presets** are packed in the resource region, names apart, a template for each engine and h1 instrument (`presets.c`).
- **Hot fields first** in `ui`, `seq_t` and the player: our own order, and none of it in the cache's RAM.
- **Functions kept apart** (`tools/size_fns.py` `NOINLINE`): found by a search on our own image; upstream's list doesn't carry
  over. Search again after a new toolchain or a large change to the pages.
- **The phaser's jet and deep** run 32 frames at a time in three loops, and rumble's tick is a function: the samples are
  upstream's, except in jet's knob ramps.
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
| USB audio: 24-bit, the computer's audio as an input | fm1-base `d35b932` to `db2618d`, `01c74c5`, `60a5be0` | wanted as a feature; the computer then sees a new device |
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
| Size work that didn't fit our code: the draw merges, the list dispatch tables, `x_blep_pair` out of line, packed immediates, `hash_tag2`, `ui_hline`, `cv_box`, the main band's blit said once, the shared `SPU_REG` row, header inlines shared between units, once-a-block functions in `COLD` | LOOM `1af89ec1`, `52db72d2`, `94af3196`, `89e0e8e6`, `dd11a4c4`, `d73c4676`, `26795ca3`, `5de2a982`, `b871aa98`, `e2e80d72` | the slot is short; most of them make our image larger, `x_blep_pair` and the last cost CPU |
| Fonts coded by their neighbours' pixels | LOOM `0b68e2c9` | run B of the region is short (about 4 KB); a page drew far slower |
| A voice's outputs in fewer passes | LOOM `81135c47` | our output path takes its shape |
| Less Tape in the chord presets | LOOM `243ae14f`, `octave pad` | our Tape runs on a track's bus, not on each voice |
| Stereo stem export | LOOM `022df73e` | exporting is wanted |
| Builds without diagnostics, and tracing | LOOM `1fb9573a`, `c6c43136` | a release build is wanted |
| Importers for Juno and Prophet patches | LOOM `b8972fb`, `2486ee3` | those banks are wanted |
| The rewritten manual | LOOM `9f5b9e36` | ours is restructured |
| Export pages for WAV and MIDI | LOOM `84acec8`, `7feccf0` | exporting is wanted |
| Browser builds with Zig instead of Emscripten | fm1-base `63b397f`, `d79031f`; LOOM `2ac49bf3` | a browser build is wanted |
| An app keeping long SysEx out of the queue (`plat_sysex_take`) | fm1-base `d598f31` | a SysEx longer than the queue is wanted |
| The companion, live mirror, Wi-Fi remote (`d91e18b`) and access point's power save (`932f43b`), Bluetooth remote | fm1-base | the owner asks |
