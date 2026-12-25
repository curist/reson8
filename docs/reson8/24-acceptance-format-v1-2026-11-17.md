<!-- SPDX-License-Identifier: MPL-2.0 -->
# Acceptance, format v1, on unit 2

2026-11-17, after format v1 landed on `format-v1` (then merged
into `main` as `65d7fab`, `--no-ff`, so the branch's commits stay ancestors). The run
[the record](23-format-v1-record-2026-11-17.md) §6 asks for, on the same unit as
[milestone 3's acceptance](21-acceptance-2026-11-17.md). The package: `format-v1` at `691ba15`, build `EE7D3740`,
image 458,388 B, package 705,812 B, region 88,640 B at `0xC1000`.

## What was observed

| Step | Evidence |
|---|---|
| identify, before | `fm1_install.py --info` → `FM-1_1000 [running] port: LOOM-8 FM-1` — the pre-v1 build (`34336B00`), the MIDI port named by fm1.toml's `usb_product` |
| log, before | `no crash recorded`; `rails boot 0B 1B now 0B 1B x0`; `power boot 77 47 00 00 fix 1` (the unit had just been plugged in: a power cycle, so `fm1_power_stock()` applied M-VAVE's setup — the sanctioned exception); `clock boot sys 02 mux 000001C1 fix 0`; `clock pll1 00000000 00000000`; `advertise: FM-1 0FD2`; `ring 2 min 0 under 0` |
| backup, before | `build/backups/20261116T044527.826772Z/projects.bin`, **2,723 B payload, 2 of 57 parts**, head `R8BK` **version 1** — the pre-v1 image the run needs |
| install | `fm1_install.py app/build/loom.fwsc --yes --port 'LOOM-8 FM-1'` → "the loader writes only the sectors that changed (fast install)", `restarting`, `done: the FM-1 runs FM-1_1000`, `resources: on the FM-1` |
| log, after | `no crash recorded`; `rails boot 0B 1B now 0B 1B x0`; **`power boot FB 44 A5 C0 fix 0`** — a **soft reset** (the loader's restart keeps what the app wrote), which is the correct signature for an install; `clock boot sys 02 mux 000001C1 fix 0`, `clock pll1 00000000` (PLL1 off); `advertise: FM-1 0FD2`; `sounds: 12 factory samples x2`; `ring 2 min 1 under 0`; no crash |
| backup, after | `build/backups/v1-125416/projects.bin`, head `R8BK` **version 2** — the unit runs format v1 (`APP_BACKUP_VERSION` 2) |
| sounds region | `fm1_resources.py app/build/loom-res.bin` → `the resources are on the FM-1` (the app answers with the length and CRC-32 of the 88,608 B it holds) |
| upgrade is destructive, as designed | the pre-v1 project reads as absent: the unit opened the defaults (S1 `TEMPO 120.0`, `T1 PAT 1`) instead of the project it held before the install, and no migration ran |
| save reaches flash | tempo 130, `SAVE`; a backup taken after (`build/backups/v2a/projects.bin`) holds object 2 as **690 B, a v1 container**, whose `SETG` reads **tempo 130.0**; tempo 140, `SAVE`; the next backup (`v2b`) reads **140.0** |
| pre-v1 backup refused | `fm1_backup.py restore 20261116T044527.826772Z/projects.bin --yes` → `error: not restored: the file's head (a backup of another firmware, or of another version). Nothing changed.` The project stayed as it was (tempo 130 at that point) |
| a v2 restore asks, and its no/timeout path is safe | `fm1_backup.py restore v2a/projects.bin --yes` → `received and checked. On the FM-1: RESTORE FROM USB? SEL yes, HOME no`; unanswered (the remote channel's SEL does **not** answer it — see below) → `not restored: answered no on the FM-1. Nothing changed.`, twice, with the project left at 140 |

## Two things the run taught, one of which corrects the milestone-3 record

- **The restore's question cannot be answered over the remote channel.** `rs_ask` masks `remote.btn` and the web
  mirror's buttons out ("The hand's buttons only", `base/device/unity.c:411`), so `fm1_remote.py tap SEL` — which sends
  on the remote channel (`F0 7D 4C 43`) — is ignored. It is 60 s or SEL/HOME from the key matrix. The milestone-3
  record's line "the confirmation was pressed over MIDI (`fm1_remote.py tap SEL`) while the restore tool held the
  port" is therefore wrong about the mechanism; the restore it describes did complete, so that press was a hand press
  on the unit. (Worth knowing for every later install: the restore's yes is physical.)
- **Repeating a package install restarts the app as a soft reset**, so the boot log's `power boot FB 44 A5 C0 fix 0`
  after an install is the loader's restart, not a fault; a power cycle is the only way to see `77 47 00 00 fix 1`.

## The install path itself: `make flash` now passes `--yes`

The first attempt at this run went through `make flash`, and it sat still: `tools/device.py` called `fm1_install.py`
without `--yes`, so the installer waited on its own `y/N` question, and a job or anything else without a terminal waits
with it. `make flash PORT=…` *is* the confirmation — the port names the unit, its identity has just been checked, and
the backup is taken before the install — so `device.py` now passes `--yes` and says so on its own line; a direct
`fm1_install.py` keeps its prompt. `tests/host/install_contract_test.py` pins it (`flash never waits on a prompt:
--yes`), which failed before the change.

## The round trip and the power cycle (the owner's two presses)

| Step | Evidence |
|---|---|
| v2 restore, accepted | the run above's `v2a` image (`R8BK` version 2, 2,407 B, 2 of 57 parts) restored with **SEL pressed on the unit** while the tool held the port: `done: restored`. The project came back: the screen read `S1 TEMPO 130.0` (it had been 140) |
| v2 backup after the restore | `build/backups/v2c/projects.bin`: version 2, **objects 2 and 3 byte-identical to `v2a`** — the restore wrote exactly what it was given, and nothing else |
| power cycle | `power boot 77 47 00 00 fix 1` (P33 at its power-on state, so `fm1_power_stock()` applied M-VAVE's setup — the sanctioned exception), `rails boot 0B 1B now 0B 1B x0`, `clock boot sys 02 mux 000001C1 fix 0`, `clock pll1 00000000 00000000` (PLL1 off), `advertise: FM-1 0FD2`, `ring 2 min 1 under 0`, no crash |
| the saved project after the power cycle | the unit opened it: `S1 TEMPO 130.0, GROOVE swing, AMOUNT 0, T1 PAT 1, stopped, tempo 130, scene 1` — the slot saved last is the one the boot opens, and its settings came from flash (object 2, a 690 B v1 container whose `SETG` reads tempo 130.0) |

**Acceptance: passed** for every claim format v1 makes that a unit can settle.

## What this run does not settle

- A soak: 30 minutes, ten power cycles, a BLE MIDI central keyboard — milestone 6's.
- The bootloader's own `WIPE USER DATA`: the restore above exercises the same erase-then-write path without touching
  the sounds region, and the milestone-3 run covered the wipe itself.
- The installer paths we do not own (the web installer, The Firmware Hub, M-UPGRADE), and the `smk` board variant.
- Room at the settings ceiling on hardware: `capacity_test.sh` proves the refusal in the simulator; this run had no
  project near it.
