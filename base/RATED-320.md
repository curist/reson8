# rated-320: local fork of fm1-base

## Planned: a second resource region (not built)

For fm1-loom's factory sounds to come in the package (design: `../fm1-loom/docs/superpowers/specs/2026-11-13-resource-region-design.md`
§9). Its prerequisite landed 2026-11-15: `origin/main` (`c8e0599`, felucca-bsp `18eadad`) is merged here, so a
package carries its region and the update loader writes it.

- **felucca-bsp, a second local commit on `rated-320-ring`:** `ldr_res_entry` returns every type-101 entry (at most
  two), not the last; both install paths call `ldr_res` for each, in package order, both counted in the progress bar.
  `ldr_res` accepts a base in the data area (0x97000..0xE0000) *or* wholly inside `PLAT_XDATA1` (0xE5000..0xFC000) —
  never the staging (0xE0000..0xE4FFF). `FL_RANGE_OK` already lets the loader write there. `tests/ldr_bounds_test.c`
  gains the XDATA1 cases and the two-entry cases.
- **fm1-base:** `fm1pkg_make.py` takes `--res`/`--res-base` twice, each checked against its own range; `build.py`
  reads `resources2` (`fm1.toml`) and `APP_RES2_BASE`/`_SECTORS` (`app.h`), writes both into `fm1_res.h`, and refuses a
  region-2 payload with an update record's mark ("AT" at 0xF06 of a sector: `ldr_finish` would erase it);
  `device/res.c` checks both (`plat_res2`); the host write (`RES_REQ`) stays region 1's only.
  `install_fast_test.py` runs classic and fast with both.
- Upstream drift accepted by the owner: an upstream change to `ldr_res`, `ldr_res_entry`, `fm1pkg_make.py`'s `--res`
  or `res.c` now conflicts. On each sync, check those four first; the second region is ours alone.

## The boot pop: the I2S clocks start first (2026-11-09, `e3e4b0a`)

Both FM-1s pop from the speaker at a cold power-on, a second or more in, MASTER at zero. `device/main_fm1.c` moved
`audio_init()` from after `app_init()` (so after the flash repair, `lcd_init`'s 320 ms of waits, the splash and the
app's own init) to inside the boot block right after `irq_restore(f)` and `fm1_power_stock()`: the clocks come up
~0.05-0.1 s after power-on. Ported from ChoralRoot 0.33 (`../ChoralRootFM1`, `debd3e4`, its HISTORY 3y267/3y268),
which placed the pop on `audio_init` with a labelled boot diagnostic ("every time it happens as soon as C starts")
and silenced it the same way.

The DMA loops `audio_init`'s zeroed buffer until `fm1_irq_enable_all()`, which stays after `app_init`, USB, TIMER5
and the radio, so nothing renders before the app's state is initialized. It is `if (!safe_mode)`: the call used to sit
below `if (safe_mode) safe_main()`, which never returns, so SAFE MODE never started the DMA either and still does not.
Core 1 now starts (`cpu2_boot`, and `plat_cpu2_set(1)` inside LOOM's `app_init`) with the silent DMA running, still
before the interrupts. LOOM's own code is unchanged: `fm1-loom` `b713c8c` moves only its `base` pin.

Measured on unit 1 (F508), LOOM build `17F639FC`: install exit 0, log `clock boot sys 02`, `rails boot 0B 1B now 0B 1B
x0`, `power boot FB 44 A5 C0 fix 0`, `aud late 0 0/0/0`, `ring 2 min 0 under 0`, no crash recorded, advertises
`FM-1 F508`. Data and sample bank backed up before and byte-identical after
(`../backups/loom-*-20261109-232510*.bin`). **The owner reports the cold-boot pop is gone.** Not done: repeated cold
starts, a cold start with Bluetooth On and one with two cores, a soak. The switch-off pop is a different event and is
not addressed (no shutdown path: the switch cuts the rails, and the platform has no power-hold line).

Reviewed (2026-11-09, gpt-6.1-sol): no critical or important findings; two comment corrections, applied right after
`e3e4b0a`. The notes worth keeping: the first rendered block uses the gain the app starts on (LOOM's saved master
section), **not** the physical MASTER pot, which the main loop reads — so it is the same gain as before, not a new
guarantee; a coalesced first ALNK0 pending can be serviced partway through a half period, so the busy-wait before
interrupt enable (`usb_start`'s 25 ms, as before) means "no late halves in the log" is evidence, not proof; and
`bsp/chip/fm1_cpu1.h`'s comment that core 1 starts before the audio is now imprecise (the DMA is silent-running), left
as upstream has it rather than adding a local comment to the BSP fork. The patch belongs in the platform, not the app:
it is board start-up behaviour, inherited by every fm1-base app.

Supersedes the 2026-11-03 cold-start hold below in intent: that one held the data line low through boot and reduced
the click without moving the clock start. It was dropped on 2026-11-06; nothing of it is in this tree now.

## Upstream rebase, 2026-11-09: onto `b0976f2` (Bluetooth MIDI central pairing)

`rated-320` rebased onto upstream `317cb86..b0976f2`, 40 local commits, no conflict. Upstream's three commits all
change `ble/midi/le_midi.c` (PR #44: pair when a MIDI keyboard refuses its notes over an unencrypted link, then ask
again; the 10 s give-up also covering a link that encrypts but never sends notes), a file none of our commits touch,
so the JieLi path took them untouched while the own stack (`bt/`) was unaffected. Previous head `531f8e5` is tagged
`rated-320-pre-20261109`.

Nothing else needed re-deriving: our issue #37 patch still applies byte-identically on the new base (checked
commit-for-commit against the tag), the Bluetooth feed's loop fix and `sbc_*` changes are in files upstream did not
move, and the bsp gitlink stayed at `072aabb` through all 40 commits.

Validation: template firmware builds — image 226,068 B (+528 B, upstream's pairing code), loader 11,782 B, package
614,938 B; `tests/run_tests.sh` all pass (rfm1/emu skipped: no emcc). The fork's rule holds by grep: no supply or
clock writes, only the rail readout's `fm1_p33_read` calls. Hardware not touched this round.

### Ported from an unmerged branch: the own stack's late encryption (`0f34137`)

Upstream's `origin/own-ble-late-encryption` (pushed 2026-11-08, not in `main`) is the **own-stack half of #44**: a
central refused Insufficient Encryption on a link that is already encrypted asks again 700 ms later, five times
(`BLE_GATTC_LATE_US` / `BLE_GATTC_LATE_TRIES`, `bt/ble/ble_cfg.h`), then leaves the link. Cherry-picked as
`0f34137` (`-x`, so the message keeps the upstream commit) because LOOM runs the own stack with `ble_central`, where
`le_midi.c`'s fix does nothing at all.

One conflict — both sides adding fields to `ble_central_test.c`'s peer struct — resolved by keeping both. The
auto-merge of `ble_gattc.c` was read by hand: #37's `t_req` guard and `gc_groups_rsp`'s element-length check are
intact, and `gc_send()` still sets `t_req`, so a late retry restarts the 30 s timeout.

**On the next merge: drop `0f34137` once upstream lands it in `main`**; the sync then brings it. **Landed
2026-11-20** as upstream's own `397f6af`: the merge auto-resolved `bt/ble/ble_gattc.c` and `bt/ble/ble_cfg.h` to one
implementation (checked: one `late_n`, one use, the constants defined once). `0f34137` stays in the history as what
this fork ran before; nothing depends on it now.

Tests: `sh tests/bt/run.sh` — 36 ok, the new `test_late_encryption` among them (`ble_central`, `_min`, `_min_bond`,
`ble_driver_central`); full suite passes.

## Upstream rebase, 2026-11-09: felucca-bsp onto `e79a1f8`

`bsp` (branch `rated-320-ring`) rebased onto upstream `5b0879b..e79a1f8`: five commits, four of them other boards
(`boards/pocketamp`, PR #35) and `fm1_rescue`'s update-mode wording. The fifth, PR #31 (`829f7b3`), edits
`chip/fm1_irq.h` — the same file as our one local commit — so this was not a fast-forward even though git merged it
without a conflict. The decision it needed: `fm1_irq_soft_pend`/`fm1_irq_soft_clear` stay **outside** upstream's new
`#if FM1_IRQ_DEFS` guard, beside `fm1_irq_mask`/`_unmask`. They are `static inline` with no definitions, and a
project of several units includes the header with `FM1_IRQ_DEFS 0` precisely so helpers like these are available
(fm1-base's `device/main_fm1.c`, the audio ring, uses them). Our commit is now `072aabb`; the bsp gitlink here moved
to it (`aa873c6`), so a fresh clone resolves the submodule again instead of pointing at a dangling commit.

Same day, housekeeping: the stale `rated-320` branch in `fm1-base/bsp` (the pre-rebase twin of `rated-320-ring`,
same patch on base `f878800`) deleted, `main` fast-forwarded to `origin/main`, and the standalone `felucca-bsp/`
clone at the workspace root — 82 commits behind, no fork branch, no local work, referenced by nothing — moved to
`.retired/felucca-bsp-4bd6d0b/`.

Validation: `bsp/tests` 10 of 11 runners pass. `run_cpu1_stack_test.sh` fails 5 checks on macOS exactly as it did
before the rebase (its header says the chip headers' section names do not build there; confirmed by running it in a
throwaway worktree at the pre-rebase commit). Template firmware builds: image 225,540 B, loader 11,782 B, package
614,938 B. `fm1-loom`'s `base` still points at `8b577d1` (bsp `b2ca889`, same tree) — LOOM takes this on its next
port, not by rebasing.

## Integration candidate, 2026-11-06

Branch `integration-20261106` rebases the fork onto upstream `698e2cb`; with the Bluetooth feed's loop fix
(`6fa7a71`, below) it became `rated-320` on 2026-11-06 (owner; previous head tagged `rated-320-pre-20261106`,
`fab9a05`). The BSP is unmodified upstream `f878800`.

At the owner's request, this candidate drops delayed codec release at boot:
there is no early PC6 hold, silent-boot render gate or release after UI init.
Audio starts with upstream's checked initialization and release timing.
The separate PC6 mute during Bluetooth streaming remains, to prevent local
full-level crackles on a late render. The older codec-hold notes below describe
the previous `rated-320` version, not this candidate.

Preserved: bootloader-owned clock and core supplies, M-VAVE power setup,
fixed Bluetooth output level, the A2+ endpoint fix, pool queue, SBC optimization
and encode handoff, audio profiling, shared store buffer and Colima trim fix.
`ramtext_extra` now feeds upstream's parsed memory-layout checks; combining it
with the packed layout is rejected. LOOM uses packed SRAM and disables optional
BLE diagnostic counters to fit; other new optional features stay at defaults.

Validation: template firmware build and full base suite pass (WebAssembly tests
skip because emcc is unavailable). LOOM build and full suite pass, including
the saved DSP fingerprints, project backup/restore and UI/layout scenarios.
BSP board/flash, busy-wait, loader bounds/screen, OTA and SysEx queue tests pass;
Linux board fixture verifies checked audio startup and stop/restart. Hardware
startup, click behavior, Bluetooth and performance validation remain pending.

### The Bluetooth feed's loop (2026-11-06, `6fa7a71`)

A fifth local change, unrelated to the clock: `device/bt_own_audio.c` `own_bta_feed` tests its `o` (upstream 698e2cb's
`APP_BT_FRAMES` silence) once a piece instead of per sample; at -Oz the test stayed in the loop, 512 times a block in
the audio interrupt (feed 135 -> 140-141 us a block on F508, back to 135 with it). Same samples. Kept local: negligible
at upstream's 360 MHz, so no PR. On a merge from upstream: if upstream rewrites `own_bta_feed`, keep the test out of
the loop in the resolution, or revert the commit if upstream did the same. The rest of that rebase's audio-path delta was audited and is below a microsecond a
block; the DSP's flash placement (~20 us, moderate evidence) is accepted, not pinned (fm1-loom `RATED-320.md`,
"Dropout investigation, 2026-11-06").

### Issue #37's BLE fixes (2026-11-06, `7d5ea5a`)

A sixth local change: the patch from our upstream issue charlesvestal/fm1-base#37 (open, no reply), as filed. Encrypted
250/251-octet PDUs no longer wrap a `uint8_t` length (`ble_ll_hw_tx`'s return, `ble_ll_hw_rx`'s `len`, the driver's
`n` and cast: `uint16_t`); `gc_groups_rsp` fails discovery on an element shorter than 6 octets (an element length of 0
hung the radio interrupt); `bgc.t_req` is cleared only by the answer to our request (a stray response turned off the
30 s discovery timeout). LOOM builds with `ble_pairing` and `ble_central`, so all three apply. Tests: the `malformed`
group in `tests/bt/ble_central_test.c`; without the fix `ble_central`, `_min` and `_min_bond` fail. When upstream takes
#37 (or fixes these its own way), a merge keeps this commit: resolve to upstream's version, or revert ours, then rerun
that group (`bt/ble` changed only by `ble_time` between `3c4a57e` and `698e2cb`).

A local branch, never pushed. Upstream is `origin` (github.com/charlesvestal/fm1-base). Workspace policy and the
full procedure live in `../AGENTS.md`, "Local fork policy". Design: `../FM1-RATED-CLOCK-DESIGN.md`.

## What the fork changes, and why

The bootloader owns the clock and the voltages: 320 MHz at VDC14 1.40 V and SYSVDD 1.26 V, set by
m-bootloader 1.2r or by M-VAVE's V16 bootloader. Firmware never changes them.

- `device/main_fm1.c` `fm1_main`: no supply raise (`fm1_vdc14_raise` / `fm1_sysvdd_raise`), and no
  `fm1_clock_stock()`. The start reads the rails and the clock for the log readout; `clock_fix` and `rails_tries`
  stay 0, so the log format is unchanged.
- **It does run `fm1_power_stock()`**, as upstream does (`5e1e79f`; since 2026-11-03 here, the owner's decision): the
  rest of M-VAVE's power setup (felucca-bsp `a449b48`, from V15's `__hw_power_init` and the SDK's `power_hw.c`): the
  1.3 V supply from its linear regulator onto its DC-DC (tuned), VDDIO 3.2 V, the radio's 1.2 V regulator on
  automatic, the VDD-OK detector off. No core supply and no clock: not what the rule is about. Without it, Bluetooth
  with both cores running crashed every few seconds to minutes at the bootloader's rails (see "The power setup"
  below). The log reads `power boot .. fix 1` once on a unit that lacked it (the always-on P33 keeps it across a
  reset), `fix 0` after.
- felucca-bsp (`bsp/`) carries **one local commit**, `072aabb` (the soft-interrupt helpers, `fm1_irq_soft_pend` /
  `_clear` in `chip/fm1_irq.h`), on `e79a1f8`, on branch `rated-320-ring`; it is otherwise upstream's. A second is
  planned (below, "Planned: a second resource region"). Its raise and clock helpers stay, uncalled. The commit is kept on branch `rated-320` in this
  clone's `bsp/` and in fm1-loom's `base/bsp/` (a ref, so nothing prunes it); GitHub does not have it and `.gitmodules`
  points there, so a fresh clone must take it from these clones (`git -C bsp fetch <this clone>/bsp rated-320`).
- `web/m-bootloader/` still holds upstream's 1.2. We never build or publish a web installer from this branch, so
  that matters only on public pages: **never tick "Also install m-bootloader" on any web installer** (upstream
  fm1-base's or LOOM's site, or any other fm1-base firmware's). On a unit with 1.2r it would install upstream 1.2,
  which shows BAD CONFIG at every start; recover from its menu, then reinstall 1.2r. The bootloader is installed
  separately (see `../m-bootloader/RATED-320.md`).
- Why upstream raised the rails (commit `771e8af`): at the bootloader's levels and 360 MHz, Bluetooth start-up
  crashed (corrupted flash fetches). This is untested at 320 MHz, so treat Bluetooth (`ble = true`) apps built
  from this branch as unverified until they have been soaked.

Never: raise a supply, set the clock, or add per-bootloader clock logic to firmware.

### The stack check: a switch's table whose bound is a mask (`tools/stack_depth.py`)

`stack_check` reported `tables' ends: draw_page 2016d30` on LOOM-8. The cause: where the compiler bounds a switch's
index with a **mask** (`r13 = r7 & 0x3`, four entries) instead of a test (`if (rN > 3)`), the tool found no entry
count, guessed a 128 KiB table, then narrowed it with every byte it read — including the code after the real (4-byte)
table — until the guess cut an instruction. `table_entries()` now follows the index register's last write in the
function (a copy, a `<< 1`, up to four steps) and takes `K + 1` entries from a mask of a run of ones; the compressed
branch reached `uh_probe`'s cycle by another of its members, so a cycle names **each** of its members in
`stack_bounds` (the app's `fm1.toml`). Both changes only widen what the tool knows: no stack number moved (LOOM-8
5,792 B main, 3,772 B interrupt, before and after), and no `STRADDLE` remains in the build. Tested in
`tests/stack_depth_test.py` (a mask-bounded `tbb`, a two-function cycle). A bounded **mutual** recursion is counted
once (the tool's model counts levels for a direct self-call), so the figure is short by one pass of that cycle.

### An opt-in for more RAM code (`ramtext_extra`)

A second, separate change, unrelated to the clock: `tools/build.py` accepts `ramtext_extra = N` in an app's
`fm1.toml` (bytes, a multiple of 4096). The build then links a copy of `device/app.ld`, written to the app's
build directory, with RAMTEXT N bytes longer, RAM and POOL moved up by N, and POOL N bytes shorter. Its size
checks follow. The PC guard reads `_rt_start` / `_rt_end`, so it widens by itself. An app without the key builds
exactly as upstream. fm1-loom uses it to run its per-sample voice code from RAM (`../fm1-loom/RATED-320.md`).
If upstream changes those three lines of `app.ld`, `app_ld()` stops the build with the line it can't find:
update its strings to match.

### `ble_trim` under Colima (a build fix)

A third change, also unrelated to the clock (2026-10-26). Upstream's `ble_trim` (`tools/build.py`) wrote each stubbed
library member on the host (a copy of `llvm-link`'s output) and had `llvm-ar` read it in the container at once.
Colima shares the workspace over sshfs, so `llvm-ar` saw the member before the copy: the trimmed libraries kept
JieLi's code and lost those members' symbols from their index, and any `ble = true` build failed to link
(`undefined reference to ll_scan_open`, `gatt_client_*`, ...), upstream's own included. Here `llvm-link` writes the
member straight to `out/MEMBER`, which `llvm-ar r` reads: both in the container. A cache built before the fix holds
the broken libraries: delete the app's `build/ble/trim` once. Upstreamable; fm1-loom builds without Bluetooth for now,
so it is not exercised there.

### Bluetooth audio for fm1-loom (three changes, 2026-11-03)

From the Bluetooth POC at 320 MHz (`../FM1-BT-320-FINDINGS.md`; its worktree `../fm1-loom/.worktrees/fm1-base-bt-320`,
without its profiling), for fm1-loom's Bluetooth (`../fm1-loom/RATED-320.md` "Bluetooth"). None touches the clock or a
supply.

1. `6f70423` the A2+ fix (`bt/br/bt_avdtp.c/.h`, `bt/br/bt_acl.c`, `tests/bt/bt_avdtp_test.c`): AVDTP keeps every
   free audio sink of DISCOVER and asks each for its capabilities until one has a usable SBC (the A2+'s is its second
   endpoint). Upstreamable.
2. `6914001` a fixed level while streaming (`device/bt_own_audio.c`, `device/main_fm1.c`): the render and the
   computer's audio at unity into the SBC encoder, MASTER for the FM-1's own output only (back on the block a link
   ends in). The owner's request; drop the commit to undo it.
3. `bt_queue_pool = true` (`tools/build.py` -> `-DBP_MQ_ATTR=PLAT_POOL`, `device/bt_own_audio.c`): the A2DP packets'
   queue, 13,368 B, in the pool instead of RAM. Without the key, as upstream (the commit after the two above).

On a merge from upstream their conflicts are in those files only; rerun `sh tests/bt/run.sh`.

### The radio's start-up before the second core: dropped (2026-11-05)

`f1da25d` (2026-11-03) started the radio and ran its calibration before `app_init` started CPU1 (`ble_rf_early`, the
`RFS_RF_MAY_START` gate): without the power setup below, fm1-loom crashed at every Bluetooth start with two cores
(second unit 4/4; one core 3/3 clean), a branch of `fm1_delay_us`'s loop mis-fetched inside the calibration. That was
measured before the power setup existed. Retested with it (fm1-loom on fm1-base `075b5d5`, probe branch
`ble-cal-probe`: the start-up in `ble_start` as upstream, CPU1 running, rated rails): 5/5 clean power-on starts on the
second unit, calibration and advertising each time, A2DP to the A2+ after. Reverted, so the start-up order is
upstream's again. Kept from it: `device/radio.c`'s `radio_quiet` comment corrected (only the crystal ramp runs from
RAM, `fm1_rf_burst_run`; the calibration after it runs from the flash; upstream says the whole trim does).

### The power setup (2026-11-03)

With the radio started before CPU1 (above), fm1-loom's Bluetooth still crashed in use on both units at the rated rails: single
values wrong on either core (core 1's job counter with bit 28 or 23 set; a loop's branch to a garbage target; a pool
pointer two bits off), every 8 s to 3 min with the radio busy (scan, a BLE MIDI link, A2DP). One variable at a time,
from upstream's start (fm1-loom's ledger: `.superpowers/sdd/2026-11-03-loom-bluetooth/progress.md`):

| Run | Core rails | Power setup | Clock | Result |
|---|---|---|---|---|
| rated | 1.26 V | no | 320, main PLL | crashes (both units) |
| raised | 1.38 V | no | 320, main PLL | crashed, 8-14 s |
| 360 | rated | no | 360, PLL1 | crashed at its first start |
| PLL1 | rated | no | 320, PLL1 | crashed, 8.6 s |
| upstream's | 1.38 V | yes | 360, PLL1 | clean |
| **power setup** | **rated** | **yes** | **320, main PLL** | **clean, both units** (A2DP + MIDI + playing) |

Why it matters (the 1.3 V supply's regulator, the 1.2 V regulator's mode, the VDD-OK detector) is not isolated.

### The store's buffer shared with the app (`plat_store_buf`, 2026-11-05)

For fm1-loom's third undo level: storage.c's payload buffer (`st_buf`, 3,840 B of RAM) is exported as
`plat_store_buf` (`include/plat.h`), and LOOM's `project.c` builds and loads its objects in it instead of an
`io_buf` of its own. To make that safe, a save and what it calls never write the buffer except to take `src` (which
may be the buffer itself): their payload checks (`st_check`: the CRC read through 256 B of stack) replace `st_body`
in the pool's scan (`st_pool_read`, so `plat_store_room` too), the A/B save's current-copy lookup (`st_current_ex(...,
0)`) and the save's read-back. Loads, `st_size`, `st_load_head` and a backup's steps still fill it. The host simulator
(`host/plat_host.c`) does the same, so a host test catches an app keeping data in it across a load.
`tests/storage_pool_test.c` saves from it, pooled and A/B, through `plat_store_room`. Nothing changes for an app that
does not use it. After a merge from upstream: any new `st_body` / `st_current` / `st_pool_find` call on a save's path must be the
`st_check` kind.

## Taking upstream changes

Merge, never rebase (`../AGENTS.md` has the reasons): the fork's commits keep their hashes, which
these notes cite, and a conflict is resolved once. The dated "Upstream rebase" and "Upstream sync" entries below are
history from before that rule. `bsp` (`rated-320-ring`) still rebases onto felucca-bsp's `origin/main`; commit the new
gitlink after the merge.

```sh
git fetch origin
git merge origin/main       # on rated-320; conflicts are usually in fm1_main's start-up block
grep -rn -E 'fm1_(vdc14|sysvdd)_raise\(|fm1_clock_stock\(' device include lib   # must find nothing
grep -rn 'fm1_power_stock(' device                       # exactly one call, in fm1_main's start
```

### Upstream merge, 2026-11-15 (`c8e0599`, bsp `18eadad`)

Eleven commits: the package's resource region, the input scan's rate (`input_hz`), `cpu_clock = 396` (off), the aside
a block ahead (`audio_ahead`, off), the USB audio input sized by the crystal, the installer's short identity, the
emulator's session recording, `docs/SECOND-CORE.md`. bsp rebased as `801b9c5` (the soft-interrupt helpers on
`18eadad`); pre-merge heads tagged `rated-320-pre-20261115` and `rated-320-ring-pre-20261115`.

Conflicts were the three the notes name: the bsp gitlink, `fm1_main`'s ALNK0 interrupt (the ring's branch first, the
aside's `audio_ahead` branch inside the aside group) and `tools/build.py`'s docstring and flags. **One local
resolution, new:** `fm1_main`'s update path called `fm1_clock_restore()` before `ota_session()` unconditionally; here
the loader runs at the clock the bootloader set and the firmware never sets it, and without the guard a failed install
left the running app at the stock 360 MHz. It is under `FM1B_CPU_396` now (a build with `cpu_clock = 396` keeps its
meaning).

Template builds (image 226,664 B); `sh tests/run_tests.sh` passes but for upstream's `install_fast_test.py` "the region
kept, its record read once", which is flaky on this Mac (0-2 of 2 a run). Only the staging area at 0xE4000 differs:
`ldr_finish`'s record sweep erases it or not. The region itself is kept and its record read once in every run, and a
duplicated request was checked for (`reads == 1` in the failing runs too). The loader and that test are upstream's
byte for byte: worth reporting upstream, not fixing here.

### Upstream merge, 2026-11-20 (`7337375`, bsp `2a5af3d`)

Thirty-five commits: the companion (an app's files and parameters over SysEx, commands `0x60..0x6F`, the capability
answer at protocol 3, and the browser librarian that backs a store up as a zip), the microSD card on the m-card board
(`sd`, opt-in), the SysEx stream held for 250 ms let go by the main loop, MASTER slid across the block with USB audio
full (the zipper), `plat_ble_rssi`, `ble_in_time`'s odd-stamp guard (issue 54), the optional USB serial number, a build
removing its stale package before it starts, the pinned toolchain and Python fetch (`tools/setup_toolchain.sh`,
`pyproject.toml`, `uv.lock`) and `web/m-bootloader` 2.3 then 2.4. bsp rebased as `acb18b5` on `2a5af3d` (the
soft-interrupt helpers keep their patch byte for byte); pre-merge heads tagged `rated-320-pre-20261120` and
`rated-320-ring-pre-20261120`.

Four conflicts, all read and resolved to both sides' intent:

- the bsp gitlink: `acb18b5`;
- `device/main_fm1.c`: the update path's `fm1_clock_restore()` keeps this fork's `FM1B_CPU_396` guard, and upstream's
  `sd_bus_release()` under `FM1B_SD` follows it (nothing installs a card in this fork's builds; the loader's contract
  is unchanged);
- `tests/bt/ble_central_test.c`: the late-encryption stand-in's fields arrived on both sides (ours from `0f34137`,
  upstream's from `397f6af`); ours kept whole, which is upstream's meaning;
- `tools/build.py`: upstream's `toolchain()` docstring, this fork's `llvm_toolchain()` block kept above the JieLi
  lookup.

**One local adaptation, in a test:** upstream's new `slide()` check in `tests/uac_mix_test.c` read the capture ring
as the interleaved one (`ua_ring[x] & 0xFFFFu`), which does not compile against this fork's ten-channel ring, and it
called `uac_mix` alone, while this fork's `TEST_SPLIT` path publishes the capture in `uac_tap` before it. `rec_l()`
now reads channel 0 by `w % UA_N` (768 frames is not a power of two, so the mask was wrong as well as untyped) and
`slide()` taps before it mixes, as `block()` does. All four builds of that test pass.

**bsp, one local commit new:** the flaky `install_fast_test.py` check the 2026-11-15 entry left to upstream is fixed
here (`1bf4367`): the flash was snapshotted before `done()`, which waits and erases the record's sector, so the check
compared a mid-install flash and failed about two runs in three. 1 of 3 passed before, 4 of 4 after. Still worth
reporting upstream: the fix is in the test, not the loader.

Verification: template image 229,132 B (226,664 B before), `.ram_text` 9,296 B of 32,768, `.data+.bss` 76,596 B of
98,304, pool 98,392 B of 344,064; `sh tests/run_tests.sh` green (rfm1 and emu skipped: no emcc or node here); the
raises/clock greps find nothing and `fm1_power_stock` is called once.

Conflicts from `ramtext_extra` are confined to `tools/build.py`: the docstring line, the linker-script choice before
`ld`'s call, and the `bss` / `pool_max` lines of `check`.
The `ble_trim` fix's conflicts, if upstream changes that loop, are in `ble_trim()` alone.

Then build and test with the variables AGENTS.md sets (`AC79_SDK`, `JIELI_TOOLCHAIN`, `PYTHON`):
`"$PYTHON" tools/build.py template` and `sh tests/run_tests.sh`. A bad conflict resolution is permanent and invisible in
a merge, so these checks are not optional. Merge this branch before porting into the firmware that uses it (fm1-loom),
and make sure it contains the fm1-base commit that firmware's upstream pins.

After flashing a firmware built on it, `tools/fm1_remote.py log` must show `clock boot sys 02`,
`rails boot 0B 1B now 0B 1B x0`, `fix 0` and a `power boot ... fix 0` line.

### Cold-start output click reduction (2026-11-03, dropped 2026-11-06)

**Not in this tree any more** (the BSP pin and main_fm1.c's release were dropped at the owner's request; see the
"Integration candidate, 2026-11-06" section). Kept here because its measured effect — a much quieter click with the
clocks still late — is the counter-evidence to a purely timing-based explanation; the fix that replaced it is at the
top of this file.

PC6 stays low from early C startup until boot completes, with silent I2S running
through the settling interval. The BSP pin includes local commit `ce83c31` on
`41a6e86`, on branch `rated-320` in both BSP clones (fm1-base's `bsp/`, fm1-loom's
`base/bsp/`): retain/import it when updating submodules; it is not available from
upstream. Note: `fm1_audio_init` no longer releases PC6 itself, so any other user of
this BSP (its examples, another app) must call `fm1_audio_unmute()` or stay silent. No clock or additional supply changes. Tested on both
units; the owner reports the residual click is much quieter and acceptable.
Details and limitations: `COLD-START-AUDIO.md`. On future BSP updates, carry the
PC6 hold/release patch forward and preserve the explicit release in main_fm1.c.

### Upstream sync, 2026-11-05

Rebased on `origin/main` `3c4a57e` (from `02f422c`; pre-sync head tagged `rated-320-pre-20261105`, also in `bsp/`):
interrupts restored as found by `plat_lock` / `shim_irq_*`, the BLE peripheral's receive window, the updater only at a
frame none took, M-UPGRADE 3.11's handshake (bsp `41a6e86`), known flash parts (`FM1B_FLASH_JEDEC_OK`), disk mode and
the emulator's options (off). One conflict, `fm1_main`'s start-up: `fm1_clock_stock()` kept out, upstream's flash check
taken. bsp's codec hold rebased: `ce83c31` on `41a6e86`. The fork's commits have new hashes (match by subject).
Template builds, tests pass; fm1-loom: image +188 B, RAM +16 B.

### Upstream sync, 2026-11-07

Rebased `rated-320` onto upstream `317cb86` (previous head `5892194`, saved as
`rated-320-pre-20261107`). All 34 local commits retained; code head `4259bba`.
Upstream adds configurable USB audio channels, 10 kHz multichannel stream servicing,
steadier USB packet timing, Firmware Hub identity detection, and template wording changes.

Resolved the startup conflict by keeping upstream's direct flash check and omitting
`fm1_clock_stock()`. The permitted `fm1_power_stock()` call remains; no clock or
core-supply raise calls occur in device/include/lib. The audio-ring BSP pin now uses
`b2ca889`: our soft-interrupt helpers rebased onto upstream `5b0879b`. Its old head
`821e628` is saved as BSP tag `rated-320-ring-pre-20261107`.

Validation: range-diff reviewed (startup flash-check context and BSP pin are the
manual resolutions), template firmware build passes (image 225,540 B), and full
`sh tests/run_tests.sh` passes. WebAssembly cases skip without emcc. Build/test logs:
`/tmp/fm1-base-rebase-20261107-{build,tests}.log`. No device install or hardware check;
LOOM's base checkout/pin has not yet been updated.

### Multichannel USB with the output ring, 2026-11-07

With `audio_ring` and more than two USB channels, reserve/clear the USB frames
before `app_render` and publish the master with its track channels immediately
afterward. The later DMA consumption uses `uac_output` (computer playback and
local MASTER only), so it neither clears the rendered tracks nor records the
master a second time. Stereo USB keeps its previous consumption-time capture.
The ten USB channels stay aligned with each other; USB capture precedes local
ring consumption by the queued blocks. No extra multichannel staging ring.

Tests: `uac-ring-channels` exercises capture before output on the BSP's real
USB ring, including a wrapped ten-channel block, channel/frame association,
MASTER, USB playback, and playback disabled. Hardware USB timing with the output
ring and simultaneous Bluetooth remains to be checked in LOOM.

The LOOM post-sync UBSan run also found `fm_exp2_nf` shifting a negative signed
exponent. Its exponent adjustment now uses the union's unsigned bits and an
unsigned exponent shift; modulo arithmetic preserves the float bits. The full
fast-math accuracy test passes with UBSan set to halt on errors.

### Shared Bluetooth audio reconnect worker, 2026-11-07

Owner requested boot reconnect to reuse the post-pairing retry path. Both
`plat_bta_reconnect` (boot/manual) and the post-pairing page now arm the same
worker. Three attempts total; retry waits are 3 seconds and 6 seconds measured
from the reported failure, not from page start. A live paging/setup attempt is
never interrupted. Streaming cancels retries; off, scan, hangup, forgetting a
device or a new selection cancels the previous budget. Explicit reconnect of
an already paging/linked/streaming target keeps the current attempt intact.

Validation: `tests/bta_retry_test.c` passes with ASan/UBSan (failure-edge timing,
3/6-second boundaries, three-attempt limit, success/cancellation, missing
remembered device, timer wrap and fresh explicit attempts). The ordinary
template builds; a temporary template with the real own Bluetooth audio stack
also builds (image 185,780 B; source under LOOM's ignored
`build/sync-20261107/bta-retry-check/`). The host-only `tests/bta_app` cannot
build for the device because it includes libc string.h; it was not changed.
This retry change is not in the LOOM F388D251 package tested on F508 today;
LOOM remains pinned at `a06911f`. Hardware reconnect behavior is untested.
