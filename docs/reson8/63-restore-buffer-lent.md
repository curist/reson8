<!-- SPDX-License-Identifier: MPL-2.0 -->
# 63 — The restore's buffer, lent by the app

**Status: in `main` 2026-12-01 (branch `restore-buffer`, from `fccbe182`); unit 1 runs it (owner: kept).** [59](59-sram-corners.md) §3, the last SRAM item of the programme's "rest of the optimisations"
([53](53-upstream-capability-programme.md) "The order"). Design:
spec; plan:
plan.

## What changed, and what it reduces

A restore over USB keeps one object's payload in a buffer. Until now it was its own, `bu_buf`: 3,840 B of `.pool` that
sat unused unless a restore ran. fm1-base's hook `APP_BACKUP_BUF` (`768883c`, vendored: `base/include/plat.h`,
`base/device/backup.c`) lets the app lend one of its own instead, as LOOM `496ed04` does with its `io_buf`. RESON-8
lends project.c's assembly buffer, `stage`, renamed `proj_stage`. It reduces **linked SRAM**: `.pool` is 3,840 B
smaller and free SRAM 3,840 B larger. It changes no runtime cost, no saved data, no page and no audio path. Nothing in
`base/` product code changes.

## Why not `io_buf`

Upstream's lender is `loom_io_buf`, a buffer of project.c's own. Here `io_buf` is an alias of the store's own buffer:
`#define io_buf plat_store_buf` (`app/project.c`), which is storage.c's `st_buf` (our rated-320 change). A restore
fetches an object's payload into the lent buffer and stages it (`rs_stage`). For an object outside the pool,
`rs_stage` asks for its current copy with `st_current`, which loads that copy's payload into `st_buf`. With `st_buf`
lent, that load overwrites the payload just fetched, the old payload is programmed, and the check against the image's
CRC fails: `RS_E_VERIFY`. `OBJ_PRESETS` is the first backup object and is not pooled, so every restore whose presets
differ from the unit's would fail. It fails safe, before the question, but restore would be broken.

A restore of an image the unit already holds passes even with the wrong lender, because the load brings back the same
bytes. So the hazard needs a restore whose non-pooled object differs.

`base/include/plat.h`'s `APP_BACKUP_BUF` entry said so nowhere, and gave `io_buf` as its example. Its example is now
`app_buf`, and it says never `plat_store_buf` or an alias of it, naming the test below (a comment; SYNC's "What we
carry on top").

## Why `stage`

`stage` is separate from `st_buf`, and every user of it is in project.c: the settings section, the kept unknown
sections, a project's save and touch, the presets object and a kit's save. Each fills it and saves it within one call;
nothing is cached in it between calls. No interrupt and nothing on the second core touches it. A restore and a
resource write (`res.c`, the other borrower) run from `usb_cmd`, which the main loop calls between the app's frames,
after `rs_begin` has stopped the app. The reload after a restore reads through `io_buf`, not `stage`. The design
gives the file:line evidence for each.

**The rename** (31 lines, comments included): the lent name sits at file scope for the rest of the firmware's one
translation unit (`base/device/unity.c` includes `backup.c` before the app), and `app.h` declares it for every file
that includes it, so it says whose it is. An alias `#define stage proj_stage` would also have renamed the crash
record's and the breadcrumbs' `stage` fields in `main_fm1.c`. The array gains `aligned(4)`, which the contract asks
for; it was already on a 4-byte boundary by chance.

## The tests

- **The hazard, pinned** (`base/tests/backup_test.c`'s `BACKUP_TEST_APPBUF_STORE`, run as `backup-appbuf-store`): the
  test app lends `plat_store_buf`, set B's first object (not pooled) differs from set A's, and the restore of A must
  end `RS_E_VERIFY` at that object, never asked, the host told, nothing changed. It passes against today's
  `backup.c`: it describes the behaviour. With a separate buffer lent in its place (a scratch copy, not committed),
  both of its checks fail, so it tells the two lenders apart.
- **The pool's fallback with a lent buffer** (`backup-appbuf-noroom`): `rs_late`, which fetches each object into the
  lent buffer again after the question. A store of more than ~21 objects takes that path here, and no test ran it with
  a lent buffer before. It passes.
- **The positive case** stays `backup-appbuf`.
- **The app:** `make test` (the rename runs through every save path; the store fixtures would show a moved byte),
  `dsp_hash` 603 cases, 0 differ, `make check`. `make test-base`: 119 → 121.

## The figures

| | `main` (`fccbe182`, build `5B682A39`) | the branch (build `787CFA43`) |
|---|---|---|
| image | 583,800 B | 583,800 B |
| SRAM line | 451,608 B of 489,984: RAM code 30,556 B, `.data+.bss` 95,336 B, pool 325,712 B | 447,768 B of 489,984: RAM code 30,556 B, `.data+.bss` 95,336 B, pool 321,872 B |
| free SRAM | 38,376 B | **42,216 B** (+3,840) |
| symbols | `bu_buf` 0xF00 `.pool`; `stage` 0xF00 `.bss`, local, `0x01C0EED4` | no `bu_buf`; `proj_stage` 0xF00 `.bss`, global, `0x01C0EED4` |

AUDIO TO was already in `main`, so these are the combined figures: the margin above the 8,192 B kept spare is
34,024 B. The bytes go to free SRAM; spending them is the owner's decision.

## AUDIO TO

The two share no mechanism and no buffer. AUDIO TO lends one block at run time to Bluetooth or USB audio; this is a
link-time alias. That block can't be the restore's buffer: its owner's interrupts write it while it is lent, and a
restore arrives over USB while the USB input may be streaming into it.

## The unit run

Passed on 2026-12-01 on unit 1, details in `../../../FM1-HISTORY.md`.

## Not done

- `res_rx` still has no test in either suite (older than this change, and the same whichever buffer is lent).
- `rs_rewrite`'s erase-before-fetch, the to-do's row on the pooled fallback: this change adds a test on that path and
  nothing else.
