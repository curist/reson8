# 92 · The install-start crash and the converter's far writes

Status 2026-12-20: the trigger of the far writes is found and patched on `main` (`6d1a3358`): a converter job stopped
while it runs. Which address the far writes broke to crash the unit is a hypothesis (two paths, below), and why the
chip writes far when a job is stopped is not known. This page holds every finding, so a reader
without the sessions' history can check the cause.

## The symptom

Installs on unit 1 (`make flash` over USB-MIDI) crashed at "checking the package", after a few reads and before
anything was written: the red RESON-8 CRASH screen, vec 1, pc `00000002` or `00000496`, `dbg` `00080000` (CPU0 fetched
from an invalid address), rets in `ota_read` or `fm1_main`. Once the screen stayed (the reset write lost) until a power
cycle. A retry from a fresh boot installed. It came after long uptime with Bluetooth audio streaming
(`../../../FM1-HISTORY.md` 2026-12-19).

## The parts

- **The converter.** The chip's sample-rate converter, `JL_SRC` at `0x14300`, takes Bluetooth audio from 2500 frames to
  2499. It works by DMA: it reads `in`, writes `out`, and keeps a filter history at `FADR` between jobs.
  Register use is in `base/bsp/chip/fm1_src.h`, read from the AC79 SDK's `cpu/wl82/liba/cpu.a` member `src.c.o`
  (LLVM bitcode; `llvm-dis` reads it). The SDK's history is `fltb_buf[24 * 2]`, 48 halfwords for two channels.
- **The driver.** `base/bt/br/bt_rate_hw.c` runs one job a block behind: each call ends the last call's job, then
  starts this block's job. It runs inside `bh_take` (`base/bt/br/bt_handoff.h`), on core 1 as part of the render, or on
  core 0 if core 1 did not take the block. `brh_reset` (a new stream, from the audio interrupt on core 0) and
  `brh_drop` (a dropped block) both stopped a busy job until `1b0b9488`; now each sets a flag, and the reset happens
  once no job runs.
- **The flash erase.** The update's staging erase (`ota_erase` on `0xE0000..0xE4FFF`) holds interrupts off about 18 ms
  for each 4 KB sector, five sectors.

## The path to the crash (a hypothesis)

The converter at times wrote its history far past 48 halfwords. Before `1f531a99` the history was inside `brh`, the
driver's state, at the top of NOINIT. In that layout (the `erase-probe` ELF: `brh` at `0x01C7F428`, `in` 1,024 B and
`q` 1,120 B before the history) the history began at `0x01C7FC88`:

| History index | Address | What is there |
|---|---|---|
| 52-53 | `0x01C7FCF0` | `brh.qn`, the queue count |
| 124 | `0x01C7FD80` | the boot mailbox |
| 188 | `0x01C7FE00` | the vector table |
| 210-211 | `0x01C7FE2C` | the audio interrupt's vector |

The far writes seen reached index 194-214, so two paths fit the crash (vec 1, an invalid fetch):

1. **Direct**: the history write itself overwrote the vectors, and the next interrupt fetched garbage.
2. **Through the queue count**: the write overwrote `brh.qn`; the next job's output room (`brh.q + 2 * qn`,
   `BRH_QCAP - qn`) wrapped, and that job's DMA ran into the mailbox and the vectors.

The logs keep only how many halfwords changed and the furthest index, so they cannot tell the two apart. Either way the
cause is the far write, and moving the history out of `brh` removed both paths.

The fix moved the history into its own array in the app's `.bss`, apart from `brh`. `fm1_reboot` also falls back to the
PWR_CON core reset, for the screen that stayed.

## The trigger (found 2026-12-20, patched in `6d1a3358`)

**A job stopped while it runs.** After an erase holds interrupts off, the audio blocks come back to back. A job can
then still run at the next call. The old driver waited 256 reads of the status bit, gave the job up, and stopped it with
`CON0 = 0` (`fm1_src_stop`). Some of those stops left the history written far.

Evidence, unit 1, branch `fix-probe`: the erase every 3 s (`FM1B_ERASE_PROBE_MS=3000`), a 512-halfword history with
the pattern `0xA5A5` past 48 (`FM1B_TEST_CANARY`), each far write logged as an event when the history is next
touched (a job's end, or a reset, before the pattern is put back). AUDIO TO switched FM-1 -> BT, then 3 min idle:

| Build | Jobs given up and stopped | Far writes |
|---|---|---|
| `D4ED5AFE`: as `main` was (256 reads, then the stop) | 23 | 3, reach index 194-214 |
| `D3843D08`: a job not done waited out, up to 4 ms | 0 (4 waited, the longest 15 µs past the 256 reads) | 0 |
| `31094D9C`: the same at 200 µs, the reset waiting too | 0 (6 waited, the longest 20 µs) | 0 |

The three far writes in the first run look alike:

- All came while an erase round was in progress.
- All were on core 1.
- Each was found at the end of the first job after a stop. That job started from the reset state (offset 0, phase 0)
  and ran normally: 256 frames in, 256 out, 0 left, offset 0 -> 8.

The event is seen at the next job's end, so the far write came either from the stopped job after its stop or from
the job that followed. The logs cannot tell which. Logs: `build/erase-probe/ev1-idle-bt.log`, `ev2-waitjob4000.log`,
`ev3-waitjob200.log`.

The patch: `bt_rate_hw.c` gives a job up only after 200 µs (`BRH_WAIT_US`, on `fm1_ticks`), and `brh_reset` waits a
running job out before its stop. `1600a880` set the history back to the SDK's 48 halfwords: more room only moves
where a far write lands.

## What the SDK does

The SDK never stops a running job. `src_resample` and `src_resample_cbuf` each:

1. write `CON0 = 0` before configuring;
2. start the job (`CON0 |= 8`);
3. wait on `os_sem_pend(src_sem, 0)`, timeout 0, which means forever, posted by `src_isr` on interrupt 58 when the job
   ends;
4. read the phase and offset back from `CON0`, clear pending, and write `CON0 = 0`.

There is no timeout path (`P33_SYSTEM_RESET` there is an argument-check assert). Writing `CON0 = 0` to a running job is
outside anything the SDK does.

## Earlier findings (2026-12-19)

| Condition (the erase probe on) | Result |
|---|---|
| five or four erases every 3 s, Bluetooth audio streaming, history inside `brh` | crashed every run, 12-163 s |
| the same without Bluetooth audio, or right after a power cycle with AUDIO TO FM-1 | no crash |
| `0xE3000` alone every 1 s, streaming | no crash (331 erases) |
| the converter off (`FM1B_TEST_NO_BHRATE`) | no crash, twice |
| waiting for the converter's job before each flash window | crashed (12 s) |
| `brh` in `.bss`, or the history alone in `.bss` | no crash; a pattern past 48 changed through index 71 |
| a history of 72 halfwords in place | crashed (~103 s) |
| the history apart, 256 or 512 halfwords | no crash; pattern reach 0, 213, 0 |

Ruled out: a stale first status read after the erase, the sector, the converter's job overlapping a flash window, and
supply or clock setup (the SDK sets none).

## The stop does not stop (2026-12-20, `fix-probe` `FM1B_TEST_DETAIL`)

Build `C8CCFF85` (the old 256-read give-up, the history apart with 512 halfwords) read the converter's registers
before the stop, just after `CON0 = 0`, and 50 µs later, and scanned the history after the stop (`A`) and before each
start (`P`). 10 min, AUDIO TO BT: 23 stops, 2 far writes, both `A`, found within 50 µs of the stop with no job started
since (`build/erase-probe/ev4b-detail-dump.log`):

| Read | `CON0` | input left | output room left | `FADR` |
|---|---|---|---|---|
| before the stop | `580FB301` | 5 | 13 | history + 24 halfwords |
| just after `CON0 = 0` | `04000000` | 5 | 13 | history + 24 |
| 50 µs later | `2C000580` (pending) | 0 | 7 | history + 192 |

The second event: 3 frames left at the stop, the same end (`FADR` history + 192), writes at 201-203. So `CON0 = 0`
does not halt a running job: it uses up its input and writes its output, and `FADR` is a moving pointer that ran from
24 to 192 halfwords. The written halfwords were `0000`. Clearing `CON0` also clears the channel and offset fields; that
the job then finishes in another mode is a reading, not proven. Both jobs were 3-5 frames from done.

What follows: no write of `CON0 = 0` to a running job is safe. The driver should never stop one, and should leave its
input, its output room and the history alone until it reports done.

## The exposure left

None from the driver. Since `1b0b9488` it writes no converter register, input, output room or history while a job
runs, as the SDK. A job not done within 200 µs is left running; each later call looks once and returns silence, and
once the job is done its frames are dropped and the stream starts again. A reset or a drop waits the same way. A hung
converter only silences Bluetooth audio (`brh_timeouts` in the log's `aud enc0` line). `fm1_src_stop` is gone.

## The next probe

Record, for each far write, every changed index and its value, and read the converter's registers (`CON0`, the
lengths, `FADR`) just before the stop and again just before the next start. That tells which job wrote, where its
pointer was, and whether a fuller clear before the restart prevents it.

## Open questions for a checker

1. **Why does a stop write far?** Partly answered above: the stopped job runs on. One guess for the rest: `CON0 = 0` halts the DMA but not the history pointer inside the
   converter, and the next start's `FADR` write doesn't reset it, so the next job writes its history from where the
   stopped one was. Nothing has tested this. A test: stop a job mid-run on purpose, then start a fresh one with a
   pattern past 48, with and without a full clear in between (write `CON0 = 0`, set pending-clear bit 6, wait, rewrite
   `FADR`), and see which variant writes far.
2. **Does a far write happen without a stop?** On 2026-12-19, before the wait-out, a pattern reached index 71 with
   `brh` in `.bss`. Those runs also stopped jobs, so they don't answer this. In the 200 µs run (`31094D9C`), 31,855
   jobs started, 11 were still busy at the next call, 6 of those needed more than the old 256 reads (the longest 20 µs
   more), none was stopped, and nothing was written past 48. A longer soak with the pattern on would make this firmer.
3. **What else can stop a running job?** A job hung for 200 µs, never seen. A cross-core race is unlikely in normal
   running: `ring_app` (`base/device/main_fm1.c`) feeds Bluetooth, and with it `bt_rate_reset`, after the render, and
   the render (`app/engine.c`) joins the encoder's job on core 1 before it returns. The event log's `o0` counts only
   overlapping `brh_block` calls; it does not see a reset alone.
4. **Why does the job run late after an erase?** In the probe, after the 18 ms with interrupts off, a job was at most
   20 µs from done at the next call. A job takes about 1.5 ms (an estimate, not measured), and a block is 5.8 ms
   apart. Blocks rendered back to back after the stall would explain it; this was not checked against the render's
   timestamps.

## Where to look

- Driver: `base/bt/br/bt_rate_hw.c`, `base/bt/br/bt_rate_block.c`; registers: `base/bsp/chip/fm1_src.h`.
- Host test: `base/tests/bt/bt_rate_hw_test.c` (a fake converter; it counts any start over a running job, or write to its input, room or history).
- Handoff: `base/bt/br/bt_handoff.h`, `base/bt/br/bt_acl.c` (`bt_audio_feed`, `bt_rate_reset`).
- Probe: branch `fix-probe` (`49f05bbf`): `FM1B_ERASE_PROBE_MS`, `FM1B_TEST_CANARY` (events in the log as `src ...` and
  `s<n> ...` lines), `FM1B_TEST_HIST512`, `FM1B_TEST_WAITJOB=<µs>`. Branch `erase-probe`: the 2026-12-19 switches
  (`_ONLY`, `_SKIP`, `FM1B_ERASE_BUSYSEEN`, `FM1B_TEST_NO_BHRATE`, `FM1B_TEST_BRH_BSS`, ...).
- The quick trigger: flash a probe build with AUDIO TO FM-1, then set AUDIO TO BT with `tools/unit_guard.py` (the A2+
  connects and streams) and read the log every 10 s for 3 min.
- The SDK's converter: `.jieli-image/fw-AC79_AIoT_SDK/cpu/wl82/liba/cpu.a`, member `src.c.o`.
- Records: `../../../FM1-HISTORY.md` 2026-12-19 and 2026-12-20; [89](89-bt-true-rate.md) for the converter's design.
