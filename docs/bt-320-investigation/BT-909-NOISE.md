# Full Bluetooth on 27ca0af, keeping cz: the 909 and noise out

2026-11-03. Branch `bt-fit-study` fast-forwarded to **`27ca0af`** (the scope's track sum and low notes, the synth
engines' waveform picture, since `f668949`). Base `569b5ea` plus the POC fixes and measurement helpers; BSP `cd76d43`
unchanged. `measure_mix.py --909-cuts [--only=NN]` (new options `no_909`, `no_noise`, `scope_len`). Size probes only:
every package NONFLASHABLE, nothing installed, every source change restored after its build.

The owner's direction: keep cz (64 presets, the most of any engine), give up the 909 kit and noise first.

## Measured

App slot 581,564 B; static RAM 98,304 B; pool reserve 8,192 B.

| Build | Changes | Image | Data+bss | Pool / capacity | Result |
|---|---|---:|---:|---:|---|
| 27 | no Bluetooth (reference) | 546,468 | 92,612 | 289,728 / 303,104 | fits |
| 28 | full Bluetooth, uncut (diagnostic link) | 632,280 | 125,608 | 299,328 / 303,104 | flash +50,716, RAM +27,304, pool 3,776 free |
| 29 | 909, noise, Jacquard levels out; undo 2; kit render in flash, `ramtext_extra` 20480; packet queue to pool | (link failed) | | | RAM over 6,264 |
| 30 | as 29, undo 1 | | | | RAM over 3,720 |
| 31 | as 29, scope rings 512 | | | | RAM over 3,192 |
| 32 | as 31, `epar` to pool | 592,092 | 97,368 | 313,976 / 323,584 | **flash over 10,528**; RAM 936 free |
| 33 | as 29, `epar` to pool (full scope) | | | | RAM over 2,136 |
| **34** | as 32, **phys out** | **581,164** | **97,368** | **308,600 / 323,584** | **fits: flash 400 free, RAM 936 free, pool 6,792 above the reserve** |
| 35 | as 34, full scope | | | | RAM over 2,136 |

Checked in 32's and 34's ELF: noise's code gone, `d909_render` the 4-byte stub, `WT` 36,864 B (was 71,424), `drumline_render`
(20,770 B) in the flash. Build 34 passed every firmware check (RAM text no calls, CPU1 stack, register access).

## Why the 909 + noise + Jacquard levels alone do not fit

Their code is ~52 KB, but kit rendering has to leave RAM (its RAMTEXT returns 20 KB of pool, which the packet queue
needs) and RAM code is stored LZMA-packed, flash code is not: `drumline_render` costs ~10 KB more in the flash. Net
-40,188 B against the 50,716 B needed. phys (11.4 KB of flash, its slot union 5.4 KB of pool) closes it.

## The candidate (build 34)

Out: the 909 kit (its models, kits, and in practice the cymbals' resource region), noise (4 presets), phys
(9 presets), Jacquard's four extra pitch levels (high-note anti-aliasing; its 29 presets, 9 tables, 16 frames and the
scan envelope stay). Undo 5 -> 2. The scope's rings 2 x 1024 -> 2 x 512 (two periods only above ~173 Hz). Kit
rendering from the flash (CPU: to measure). Kept: cz with its 64 tones, trio, wheel, every other engine, CPU1,
eight slots, USB MIDI host, USB audio in, backup.

Margins are thin: 400 B of flash, 936 B of static RAM. The pool's 6,792 B above the reserve could take more of the
static RAM (the new engines' voice union `meng_v`, 4 KB), which would buy back the full scope or a third undo level.

Not done: behaviour, load, saved-project handling of the removed engines and models, hardware. LOOM's October
Bluetooth startup fault is still open.
