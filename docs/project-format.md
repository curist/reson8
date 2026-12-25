<!-- SPDX-License-Identifier: MPL-2.0 -->
# Project format

There are eight project slots, 64 user presets, and the user kits. `app/container.h` has the byte layout; `app/project.c` reads and writes it.

## What is saved

A project is a *container*: a header, a table of sections, and the sections, each with its own length and CRC-32.

| Section | Holds |
|---|---|
| `SETG` | the settings and every track's parameters, packed |
| `PATT` | the patterns, lanes, scenes and song, packed over the slot's other six flash objects |
| `SLOT` | each track's second insert |
| `MIXR` | the mixer: on, muted or wet a track, and the muted keys |
| `MSTX` | the master's later settings |

The user presets are two objects of 32 (`PRES`), and the user kits one (`KITS`).

A save writes the patterns first and the header last, and the store keeps the previous copy of each object. If the power goes in
between, the earlier save loads; only [two cuts in a row](open-work.md#known-problems) can lose its patterns. A project too big for its slot is not written, and the screen says so.

## Changing it

- **New data is a new section.** An object without it was saved by an older build, and gets the defaults. A section a build does not know is
  kept when it saves the project again.
- **A new track parameter goes at the end** of the track's parameters. The length says which older build saved the project, and the missing
  values get their defaults. An unknown length is refused.
- **`PATT` is told apart by its length** too. Older known lengths are converted on load; any other is refused.
- **A changed meaning needs a converter** (`project_upgrade`).
- **The version changes only when a section can't carry both meanings.** It is 3. Versions 1 and 2 load and are converted, and are written as
  3 at the next save. A higher version is refused.
- **Refused means left alone.** The project opens in no slot, so neither a save nor the autosave writes over it. That goes for a damaged
  one too (PROJECT DAMAGED): `project_load` ends every refusal of something stored in `load_refused`.
- **A converter is tested with a store an older build saved** (`tests/fixtures/`, `tests/host/store_migrate_test.py`), never with one saved
  and read back by the same build.

Going back to an older firmware isn't supported beyond that refusal. Restore the backup you took before the update.

LOOM-8's projects and backups are refused, not converted: the engines are different.

## Backups

`base/tools/fm1_backup.py` saves the projects, user presets and user kits over USB. `tools/project_backup.py` lists what a backup holds and
restores one project from it. The backup's own version is 4; 2 and 3 still restore.
