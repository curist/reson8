<!-- SPDX-License-Identifier: MPL-2.0 -->
# 59 — SRAM: the corners a generic platform leaves

**Status: an audit, 2026-12-01, read from build `81274FD2` (`app/build/reson8.elf`, `llvm-nm -S`), nothing changed.
Revised the same day after its review** (a reviewer who verified every figure against the ELF and made a scratch build
with `stack_check` on; §*What the review changed*). It applies the question the slot change asked of the flash
: fm1-base and felucca-bsp serve many firmwares and set-ups, so which of their bytes does RESON-8
hold without needing them, or hold all the time when it needs them only now and then? The answer is a ranked list of
candidates, each with what it would take and who decides. None of it is a landing yet.

## Where the SRAM is

The build's line: `SRAM 466800 B of 475136: RAM code 30560 B, .data+.bss 95156 B, pool 341080 B; free 8336 B (8192
kept spare)`. The stacks come on top of that: the main loop's is 24,320 B and the interrupts' is 7,936 B (fm1-base's
defaults, `base/tools/build.py:1558`; `app/fm1.toml` sets neither). The effects pool is a fixed `EFX_NB 66`
(`app/engine.c:80`, 135,168 B). So any byte saved here goes to **free SRAM, the gate's margin**. It doesn't grow the
effects pool unless the owner decides it should.

**The kept spare is 8,192 B — a policy hold, not a requirement**: nothing reads free SRAM at
runtime, and it is a build gate (`fm1.toml` `pool_spare`, `base/tools/build.py:1802`) that moves on request. Lowering
it yields about 3 more effect blocks per 6 KB, because `EFX_NB` was derived from it (`app/engine.c:80-85`), and the
stacks keep their own static check with margin on top (§1): upstream LOOM runs `pool_spare = 1984`, later 1,664.

The largest statics, and what they are:

| Bytes | Symbol | What | A corner? |
|---|---|---|---|
| 135,168 | `efx_mem` | the effects pool (landing 2) | no: the product |
| 71,572 | `pats` | the project's patterns | no |
| 24,320 + 7,936 | (main stack, irq stack) | fm1-base's defaults | **yes** (§1) |
| 20,864 | `synth_mem` | the voices | no |
| 19,200 | `cv_px` | the drawing canvas (240 × 40 × 2) | no: already halved upstream |
| 15,360 | `ua_ring` | USB audio input's ring, 10 channels | **yes, shared with Bluetooth** (§2) |
| 15,360 | `vx` | the voices' extra state | no: audio path |
| 13,368 + 4,368 | `bp_mq`, `bti_ring` | Bluetooth audio's packet queue and reception ring | **yes, shared with USB** (§2) |
| 8,540 | `seq` | the sequencer | no |
| 5,168 | `bti_tab` | the Classic radio's DMA table (`bredr_up` is never cleared, `bt_inq.c:240-249`) | no |
| 5,076 + 1,288 | `uh_buf`, `lst` | undo history, the SEL list | features. **Movable to cache RAM** (§4) |
| 4,544 / 4,277 / 4,277 | `proj`, `proj_par`, `epar` | the project and the audio side's copy of its parameters | no: the two threads' boundary |
| 3,840 × 3 | `plat_store_buf` (= `io_buf` = storage's `st_buf`), `stage`, `bu_buf` | the store's object buffer, a project's assembly buffer, a restore's buffer | **yes, one lent** (§3) |
| 4,096 × 4 | `abuf`, `ring_buf`, `fx_ret`, `c2_trk` | audio blocks and the output ring | no: audio path |
| 1,024 × 21 | `c2_*`×4, `d2_*`×4, `perc_*`×2, `mel_*`×2, `mix_*`×2, `tl`/`tr`/`ts1`/`ts2`, `s1`/`s2`, `hyb_np` | the render's stretch buffers (both cores) | no: audio path |
| 1,024 + 512 + 640 + 648 | `ota_stage.hdr`/`.b`, `ota_dec`, `sx_frame` | the update's staging and SysEx framing | small (§5) |
| 2,048 | `scope_ring` | the scope's display | no: a feature |
| 776 | `act_keep_weave.out` | one pattern, static in a menu action | small (§5) |

## Why upstream holds 78 effects blocks and we hold 66

Upstream LOOM's `EFX_NB` is 78 (76 in its demo build). Ours is 66. Measured by building upstream's `origin/main`
(`b110434`, fm1-base `0a31f39f`) natively in a scratch worktree. Only that build's flash check failed, because this
workspace's LLVM release is different. Its SRAM line:

    upstream  SRAM 484992 B of 487168: RAM code 20700 B, .data+.bss 95072 B, pool 369216 B; free 2176 B (1984 kept spare)
    RESON-8   SRAM 466800 B of 475136: RAM code 30560 B, .data+.bss 95156 B, pool 341080 B; free 8336 B (8192 kept spare)

| Where the difference goes | Bytes | Upstream | Ours |
|---|---|---|---|
| **The main stack** | 12,032 | `main_stack = 12288` ("its static worst 9,068 B") | fm1-base's default 24,320 (§1) |
| **The kept spare** | ~6,160 | `pool_spare = 1984`, the 8 KB margin spent knowingly | fm1-base's default 8,192. Nothing reads free SRAM at runtime (the boot decoder's tables sit in the pool, `main_fm1.c:2092-2100`): a margin policy, not a need. **A policy hold, movable on request** (the paragraph above) |
| **RAM code** | −9,860 | `synth_note_on` (10,458 B) and `master_process` (5,892) in RAM | `voice_render` (9,976), `hyb_seg` (7,214), `knot_render` (2,846), `master_process` (4,894), the bus helpers: our engines' renders bought into RAM for audio CPU at 320 (the owner's rule: ≥ 1 load point a KB). **Ours on purpose** |
| **Cache RAM** (outside the SRAM line) | 8,192 | `cache_ram_ways = 2` (`34509a9`): `loom_io_buf`, undo and the SEL list in two of the data cache's ways | none (`.cache_ram` 0 B) (§4) |
| `.data+.bss` | ≈ 0 | 95,072 | 95,156: it only matches because ~8 KB of upstream's statics live in cache RAM |

12,032 + 6,160 + 9,860 + 84 = 28,136 B, the pools' difference. So the honest answer: upstream does have ~8 KB more
RAM in effect (the cache ways), **and** it spends two defaults we keep: the stack and the spare. The RAM code is a
deliberate CPU purchase that upstream, at 360–396 MHz and without the hybrid or h1, doesn't make. The other upstream
settings net out inside `.data+.bss`: its `audio_ahead` (2 KiB) against our `audio_ring = 2` (`ring_buf` 4 KB),
`cpu2_stack = 4096`, `usb_host` (~450 B here), and `ble_diag` / `mirror` (off on both).

## The candidates, largest first

### 1. The stacks: ~14.8 KB, and the static numbers are in

**Taken, 2026-12-01, in `main`** (branch `the-stacks`: `fe087cb5` the tool, `b52b231d` the sizes;
the plan). Today's figures beside the review's: main **7,300 B** (the
power-on splash; the review's 7,812 was the undo path), interrupts **3,840 B** (3,836), image 582,056 B, free SRAM
**23,096 B**. The undo path is 7,272 B now, and no real frame on it shrank (`input`'s grew 8 B): `action_run`'s frame
is 720 B in both builds, but the tool reads its switch's inline table of 83 words as code (the native disassembly
prints the table's base as `<immediate>`, not the `<sym : hex >` form `word_table_end` looks for, so no word table
is recognised in this build), and the stack moves decoded from those bytes summed 880 B on `be6df548` and 332 B now:
an overcount, the safe side. **Fixed the same day**: the tool reads the native form, and the preset path is 6,940 B
from `_start`. The tool now counts the render's soft interrupts (`isr_soft0`, `isr_soft7`) at level 2, where they tie
BLE's 2,416 B. The check also found a second recursion the review's line below missed: the sequencer's note-ends
(`fire_off` > `step_arp_end` > `arp_off` > `fire_off`), one pass at most, bounded at 2 in `stack_bounds`. The tool
counted a cycle through several functions once (and cached the shortened figure); **fixed the same day**: a bounded
cycle is unrolled to its bound (`fire_off=2`, `arp_off=1`), and an unresolved named callee fails the build. The
measured high-water mark is the follow-up ([the to-do](TODO.md)).

The upstream optimisation `8b5d76e` took LOOM's main stack from 24 KB to 12 KB. The review built this tree with
`stack_check = true` (the static worst path, `tools/stack_depth.py`, the build's margin of 25 % or 1 KiB on top):

| Stack | Static worst | Path | The margin wants | Proposed | Frees |
|---|---|---|---|---|---|
| main | **7,812 B** | `uh_close > uh_diff > uh_run > memcpy` (undo) | 9,765 B | `main_stack = 12288` (4,476 B over the worst; upstream had 3,220) | 12,032 B |
| interrupts | **3,836 B** | `plat_unlock > uac_service > bti_clkn > loom_text` | 4,795 B | `irq_stack = 5120` | 2,816 B |
| core 1 | 1,196 B | | | 2,560 as it is | — |

**2026-12-09: the interrupts' figure read low.** `stack_depth.py` skipped the RAM code (a jump table's reach ran past
the flash, so every `.ram_text` function read 0 B with no calls; fixed in the vendored copy, SYNC records it). With it read
the interrupts' static worst is **4,608 B**, under 5,120's margin (5,760 wanted), so `irq_stack = 5888` (the next
multiple of 256; 768 B of SRAM, free 33,080 -> 32,312 B). The main stack's worst is unchanged by the fix (7,348 B).

No unbounded recursion: the USB host's probe cycle is bounded at 2 (`app/fm1.toml` `stack_bounds`). Nothing found
makes 12 KB unsafe here.

`stack_check = true` alone **fits** (image 581,264 B, unchanged) and should stay on for good, as the guard that fails a
build whose worst path outgrows its stack. A *measured* high-water mark doesn't fit yet:

- `crash_history = true` (which paints the stacks, `base/device/main_fm1.c:607`) overflows today's slot (image
  583,608 B against 581,564 B). It fits after the slot change.
- Nothing in this tree reads `plat_stack_left` outside a crash. Upstream reads it with `perf_read.py --stacks`, which
  isn't ported here (`tools/perf_read.py` has no `--stacks`). `debug_stats` (F0 7D 4C 53) would read it too, but needs
  more flash still.

So: land the sizes on the static evidence with `stack_check` permanently on (upstream's own basis), and after the slot
change take one measurement build (`crash_history` plus upstream's `--stacks` readout ported) through the demos, the
owner's songs, a save, a restore and an update. The programme places this after landing 3
([53](53-upstream-capability-programme.md) "The order").

### 2. USB audio and Bluetooth audio, one at a time, sharing one block: 15,360 B, no effects trade

**In `main`, 2026-12-01** (its device run is recorded in the workspace memo, not here): `a7b1ddf4` the BSP's `FELUCCA_UAC_MEM` for the 10-channel input (+40 B of text in `uac_render_start`),
`57872b16` the base's `usb_audio_mem` and `plat_usb_audio_stats` from upstream's `cab98a3` (the hooks alone; the device
build is unchanged), `17102b27` + `9e0a12c2` the app (AUDIO TO on Setup's knob 4, the arbiter in `bt.c`, one 17,728 B
block in `.pool`; the review's fix), `7f70daec` + `49972416` Setup's audio-to row the choice alone. Measured build `FF1C485A` against `3E23FBA9` (`main` at `8e32f6ab`): free SRAM
**23,096 → 38,408 B (+15,312 B)**, which is the 15,360 B of `ua_ring` less the arbiter's 48 B of statics (the block
itself replaces the 17,728 B Bluetooth static one for one); image 582,160 → **583,664 B (+1,504 B of flash)**, slot
spare 15,788 → **14,284 B**; the 8,192 B kept spare is untouched. `dsp_hash` 603 cases, 0 differ; `make test`,
`make test-base` (119) and `make check` pass. The owner's decision of the same day stands: **the USB audio band is not
wanted** (no computer audio into the FM-1), so only its `usb_audio_mem` hooks were taken.

**The owner's idea (2026-12-01):** RESON-8 sends its audio to the computer over USB or to Bluetooth headphones, never
both, so their buffers can be one block. Today they are three statics: Bluetooth's queue and ring (`BP_MEM_BYTES`
**17,728 B**: 13,360 + 12 × 364, `bt_page.c:90`, `BTI_RING 12u` at `bt_own_audio.c:29`; the 8 B of `bp_mq.w/r` stay
static) and USB's 10-channel ring (`ua_ring`, 15,360 B). One app-owned block of 17,728 B, lent to whichever side is
active, saves **15,360 B (about 7 effects blocks) permanently** and takes nothing from the effects pool.

**Decided: Bluetooth audio wins over USB audio.** That makes the arbiter simple. USB holds the block
from boot whenever Bluetooth audio is off. The app reacts only to Bluetooth audio's on, off and scan, never to the
computer (it has no way to see the computer start streaming anyway: no `plat_usb_audio_stats`/`in_alt` in this tree).

- **Bluetooth on (or a scan for headphones):** `uac_mem(0)` → wait two audio blocks → `plat_bta_mem(p)` →
  `plat_bta_on(1)`. A recording the computer has open turns to silence. The screen says why.
- **Bluetooth off:** `plat_bta_on(0)` → retry `plat_bta_mem(0)` until it returns 0 → `uac_mem(p)`. The stream re-primes
  from silence, so a recording gets a gap at the switch.
- **Given up:** monitoring on Bluetooth headphones while recording the FM-1 over USB.

**A rule in the UI isn't enough by itself.** The computer decides when USB audio streams, and the USB interrupt writes
the ring on its own. So the exclusion has to sit in the drivers. The work:

- **Bluetooth:** fm1-base's `bt_audio_mem = "app"` (`plat_bta_mem`, `plat.h:327-339`) is vendored and works as needed.
- **USB, the base half:** `usb_audio_mem` **doesn't exist in our vendored fm1-base**: no `build.py` key, no
  `plat_usb_audio_mem`/`_bytes`, no wrapper around `uac_mem` in `plat_fm1.c`. It is in upstream fm1-base's USB audio
  band (`origin/main` `tools/build.py:86,1238-1242`, `include/plat.h:750-759`, `device/plat_fm1.c:369-380`,
  `host/plat_host.c:1537`), which SYNC records as skipped (`SYNC.md:1181`). So those hooks are ported first.
- **USB, the BSP half** (`base/bsp/chip/usb.c`). `FELUCCA_UAC_MEM` is written for the stereo/capture input and
  `#error`s with our 10 channels (`:224-226`). Carrying it into the multichannel (`UA_MC`) path:
  - drop the `#error`, and under `FELUCCA_UAC_MEM` replace the static ring (`:438`) with
    `static int16_t (*volatile ua_mem)[UAC_NCH]`, read once into a local by each user;
  - `uac_render_start`'s MC arm (`:2829-2851`): `feed = alt && config && flowing && ua_mem`. Its prime loop and
    `ua_clear_app` (`:2818-2824`) use the local;
  - `uac_ch_frame` (`:2863-2873`) and `uac_tap`'s MC arm (`:3187-3208`) are already gated by `uac.feed`, so they only
    need the local;
  - `uac_packet`'s MC arm (`:3386-3436`): `|| !ua_mem` joins the `!uac.go` silence branch;
  - `uac_mem()` (`:602-626`) works as it stands (`UAC_MEM_IN` = 768 × 10 × 2 = 15,360, 8-aligned). `ep4tx` (920 B) and
    `ua_last` stay static, because the silence packets need them;
  - a 10-channel `TEST_MEM` case in `base/bsp/tests/uac_test.c`.

  It is safe across contexts because every ring user is an interrupt on core 0: `ring_app` in SOFT0
  (`uac_render_start`, the app's taps, `uac_tap`, `main_fm1.c:97-115`), and `uac_service` and `usb_poll` in TIMER5,
  nested in the render (`:480-486`). RESON-8 writes the ring only from core 0 (`tap_set`, `tap_c2`,
  `app/engine.c:1437-1475`). Core 1 writes only `c2_trk`. So `uac_mem(0)` from the main loop with interrupts off can't
  land mid-render. The "free two audio blocks later" contract stays anyway.
- **Not hazards (checked):** the Bluetooth feed doesn't use the USB ring (`own_bta_feed` reads the block's output,
  `main_fm1.c:116-125`; `uac_bt_block`, `uac_mix.h:51-60`, doesn't touch it). The descriptor keeps advertising 10
  channels, and the computer records silence. Setup says why.
- **CPU:** one pointer load per call in audio-path code. That's negligible, but it is not "none".
- **Tests and runs:** host scenarios on both stand-ins, the BSP's `uac_test`, and a device run (ten channels into a
  DAW, headphones on and off, playing throughout).
- **The design:** AUDIO TO, with the Setup page (the knob where
  THEME is, the rows, the SEL list), the arbiter, the saved setting and its tests.

### 3. A restore's buffer, lent by the app: 3,840 B. **Not `io_buf`**

**Built 2026-12-01** (branch `restore-buffer`: `4dedb913` the base tests, `994740ff` the lend; [63](63-restore-buffer-lent.md)): `stage`, renamed
`proj_stage`, lent; the pool 3,840 B smaller, free SRAM 38,376 → 42,216 B, the image unchanged. **In `main`**; its unit
run passed (2026-12-01, the workspace memo) and unit 1 runs it.

`bu_buf` is the restore's own object buffer in the pool. fm1-base's `APP_BACKUP_BUF` (`plat.h:1106-1112`) lets the app
lend one instead. The draft proposed `io_buf`, the base's own example. **In RESON-8 that breaks restore.** Here
`io_buf` is `plat_store_buf` (`app/project.c:540`), which is storage's own `st_buf` (`base/device/storage.c:107-108`).
Upstream's `loom_io_buf` is a separate buffer. With `bu_buf` = `st_buf`:

- `rs_stage` stages a non-pooled object through `st_current()` (`backup.c:365`), which loads the flash's current copy
  into `st_buf` (`storage.c:207` → `st_current_ex(…, 1)` → `st_body`, `:135-137`). That overwrites the payload just
  fetched.
- `:381` copies the buffer onto itself and programs the **old** payload.
- The verify at `:387` fails, `RS_E_VERIFY`.

`OBJ_PRESETS` is the first backup object (`app/app.h:83`) and isn't pooled. So every restore whose presets differ from
the unit's would fail. It fails safe, before anything is committed, but restore would still be broken. Neither the
host simulator (its own store, `plat_host.c:1473-1515`) nor the base's `backup-appbuf` test (a separate
`app_io_buf`, `base/tests/backup_test.c:125-127`) would catch it. The draft's window premise was wrong too: the whole
restore runs with the app's frame stopped (`rs_begin` → `app_panic()`, `base/device/unity.c:441-446`), and the
question is the platform's own loop (`rs_ask`, `:464-485`), so autosave is irrelevant.

**The fix: lend `stage`** (`app/project.c:89`). It is scratch within each call (`presets_image`/`presets_save` fill and
save it in one call, `:1338-1351`, and so does the project save, `:1135-1144`), it is separate from `st_buf`, and no
interrupt touches it. It needs its `static` dropped (plat.h asks for a non-static name). Add a base test variant with
`APP_BACKUP_BUF` = `plat_store_buf` and a non-pooled object whose flash copy differs, so the hazard is pinned, plus the
same with a separate buffer passing. (The other way round, a one-line vendored change at `backup.c:365`,
`st_current_ex(e->obj, &h, 0)`, would make `io_buf` safe too. Lending `stage` needs no vendored change.)

### 4. Cache RAM, as upstream has it: 8,192 B, at a measured CPU risk

Upstream sets `cache_ram_ways = 2` (`34509a9`): two of the data cache's eight ways become 8 KB of RAM for objects in
`.cache_ram`. Ours is 0 B. The movable objects here are `uh_buf` (5,076), `lst` (1,288) and possibly `stage` (3,840,
if §3 doesn't lend it). `plat_store_buf` can't move, because the flash driver programs from it (`backup.c:381-382`).
**The risk is audio CPU.** The data cache drops from 8 ways to 6 while the wavetables (`WT`), `HYB_PIANO_ADP` and the
instruments are read from flash, and [58](58-idle-cost-and-effects-runner.md) already declined it for the idle
regression ("the one change that could make this regression worse"). Under the owner's rules it needs a device
measurement (the `aud all` means on the demos and the owner's songs, with and without). It is a candidate with a test
attached, not a saving to bank. **Not planned** ([53](53-upstream-capability-programme.md)): §1
and §2 answered the margin it was the lever for; reopened only if a landing runs short of SRAM, with that measurement.

**Measured, 2026-12-24: 24 KB costs nothing.** With 6 ways holding `proj`, `uh_buf` and `seq` (24,160 B; free SRAM 10,320 ->
34,304 B) four songs load as `main` does ([SYNC](../upstream/SYNC.md) "Round 2026-12-24"). The support is in the tree and
off (`cache_ram_ways = 0`), for the landing that needs the room; what to check first is the to-do's.

### 5. Small corners, probably not worth a change each

- `act_keep_weave.out` (776 B, `app/ui.c:4120`): a whole `tpat_t` held static for a menu action that runs once. It
  could live on the main stack (still 4 KB over the worst at 12,288). App-side.
- `fm1_clock_set_stock_ram` (140 B of `.ram_text`): kept by the linker script's `KEEP` (`base/device/app_packed.ld:45`)
  but never called. That is dead generic code, and code that sets the stock clock, which the rated clock rule says
  firmware never does. Removing it is a vendored one-liner that also tidies the rule's surface. (`fm1_clock_pll1_ram`,
  142 B, is still called through `fm1_clock_restore`, `main_fm1.c:1534`.)
- The update's staging and SysEx framing (~2.8 KB): live only during an update or SysEx. **Not proposed**: a vendored
  change in the code an update depends on.

## What is not a corner (named so nobody asks again)

- The render's stretch buffers, the second core's copies, `snd_acc` (2,048), `cq` (2,048), `la_q` (2,304): audio-path
  buffers. Sharing them would serialise the cores or add copies, which costs audio-path CPU, and that is not planned
  (owner).
- Bluetooth audio's other statics, ~5.5 KB (`ba` 1,892, `ba_hand` 1,300, `ba_sbc` 1,160, `bp` 440, `ba_mbuf` 384,
  `bp_ssp` 308): moving them into §2's block saves nothing, because the Bluetooth side is already the larger.
- `proj_par` / `epar`: the main loop's values and the render's, the boundary the command queue crosses.
- The canvas, the scope, the voices' state: features, sized by their own designs.
- RAM code (30,560 B): placed for audio CPU (`tools/size_fns.py` RAM_SETS), the reverse of a saving.
- `.spare` (8,768 B, the kits' memory) and `.noinit` (1,848 B, the crash record and the radio's log): already reused
  or reset-kept room.

## Order, if taken

1. **§1 the stacks**: ~14.8 KB with `stack_check` on for good, on static evidence. **Done** (2026-12-01, branch
   `the-stacks`, ahead of landing 3 by the owner's order). The measurement build follows.
2. **§3 the restore's buffer, lending `stage`**: 3.8 KB, app-side plus a base test. **Built** (2026-12-01, branch
   `restore-buffer`, [63](63-restore-buffer-lent.md): free SRAM 38,376 → 42,216 B; **in `main`**, unit 1 runs it).
3. **§2 one block for USB and Bluetooth audio**: 15 KB (Bluetooth wins). **In `main`** (2026-12-01, branch `audio-to`;
   free SRAM 38,408 B; its device run in the workspace memo). Its own landing, because of the base port, the BSP
   change and the Setup UI.
4. **§4 cache RAM**: 24 KB, measured at no cost, in the tree and off until a landing needs it.
5. **§5** only when a landing is short by a few hundred bytes.

For scale: §1 + §3 + §2 come to ~34 KB above today's margin, about 16 effects blocks if the owner later spends some of
it there, with the spare left at 8 KB. That is more than upstream's 78, before §4.

## What the review changed

- **§3 (was §4) was blocking:** `io_buf` is `st_buf` here, and lending it makes every presets-changing restore fail.
  The lender is `stage` now. The window premise is corrected.
- **§2 understated the work:** the base's `usb_audio_mem` hooks have to be ported, the BSP change is now itemised, and
  with "Bluetooth wins" the app never watches the computer. `BP_MEM_BYTES` is 17,728.
- **The upstream comparison missed cache RAM** (`34509a9`, 8 KB). It is a candidate now (§4), with its CPU risk.
- **§1's method didn't fit the flash**, and nothing reads the painted stacks. The static numbers are in. The irq stack
  gets a number (5,120).
- Smaller: `ota_stage.hdr` is 1,024; the stretch buffers are 21; `master_process` is in our RAM code too; the dead
  `fm1_clock_set_stock_ram`; Bluetooth audio's other statics and three audio-path buffers named as not corners.
