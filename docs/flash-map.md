<!-- SPDX-License-Identifier: MPL-2.0 -->
# Flash map

The FM-1 has 1 MiB of flash: 256 sectors of 4 KiB, the smallest piece that can be erased. The addresses here are flash offsets.

The comment and constants in `app/app.h` are the source of this table; asserts in `app/app.c` and `base/device/` check them.

| Range | Sectors | What is there | Written by |
|---|---:|---|---|
| `0x00000..0x04000` | 4 | the bootloader and its settings | a bootloader install or a flash programmer |
| `0x04000..0xA3000` | 159 | the application, encrypted; room for 647,100 B | an install |
| `0xA3000..0xC9000` | 38 | the store: eight projects and the user presets | the application |
| `0xC9000..0xDC000` | 19 | resource region, run A: the hybrid's instruments, guitar picks | an install |
| `0xDC000..0xDE000` | 2 | the panel's calibration | the calibration screen |
| `0xDE000..0xE0000` | 2 | the user kits | the application |
| `0xE0000..0xE5000` | 5 | the update's work area, a restore's journal, the crash log | the update; erased by every install |
| `0xE5000..0xE7000` | 2 | free | |
| `0xE7000..0xEA000` | 3 | the radio's own settings | **never write here** |
| `0xEA000..0xFC000` | 18 | resource region, run B: wavetables, the bold and big letters, factory presets, vox's table, the cello | an install |
| `0xFC000..0xFE000` | 2 | Bluetooth's address, pairing and settings | the application |
| `0xFE000..0xFF000` | 1 | free | |
| `0xFF000..0x100000` | 1 | the unit's MAC address and key | the factory |

## Fixed boundaries

- `0xDC000` (calibration) and `0xFC000` (Bluetooth) are where every fm1-base firmware keeps them, so they survive a change of firmware.
- `0xE7000..0xEA000` belongs to the radio, and `0xFF000` to the bootloader.
- `0xA3000..0xDC000` is one stretch that the store and run A divide between them. That split is `app/app.h`'s choice.

## The resource region

The application reads it in place, but for the presets, which it unpacks one at a time; only an install writes it.
`tools/gen_instruments.py` packs both runs and prints the bytes left in each. The build fails if one is over.

The guitar picks go after run A's instruments while they fit there, which leaves run B's room for what grows. The factory presets are packed, about 18 B
each. Run B's padding depends on the bytes in it, so a small change to a preset can take up to 512 B of that room. One instrument
has to fit whole in one run.

Without a valid region the application still starts: a few built-in presets and a smaller typeface stand in.

## What an install does

It writes the application, then the resource region. If the application installed before ended lower in flash, it also clears
`0xA3000..0xC9000`, so that old data can't be read as projects: the store is then empty until the backup is restored.
**Back up first**; `make flash` does, and stops if this build's store has too few sectors for what the FM-1 holds.

An older build whose store began at `0x9F000` and that reads container version 3 (`D6277299` and later), put back over this
one, keeps the projects. Any older build needs a backup from its own time.

**Finish an install that was cut off with the same package.** The loader already on the FM-1 does the writing, for its own
map; another map's package is refused or leaves an incomplete application. After an install through the bootloader's MIDI mode
over an older map, restore the backup before using the projects: that way doesn't clear the store.

It doesn't touch the bootloader, the calibration, Bluetooth's settings or the user kits.

## Names that are easy to mix up

- **Resource region:** the packaged sounds above. A *package region* is an entry in the update file, and a *write window*
  (`FM1_FLASH_WRITE_REGIONS`) is only a permission.
- **Pool:** the *store pool* is flash. `.pool` in the build's output is RAM.
