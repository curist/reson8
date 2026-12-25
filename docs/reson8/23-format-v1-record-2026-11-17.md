<!-- SPDX-License-Identifier: MPL-2.0 -->
# Format v1: the record

2026-11-17, phase 2B. The plan (`docs/superpowers/plans/2026-11-17-format-v1.md`, seven tasks) is implemented, one
commit a task, on the `format-v1` branch (merged into `main` as `65d7fab`, `--no-ff`). This page is what a later session reads instead of the plan: the format as it actually
stands, what changed for the user, the measurements, what carries it, and what is still open. The design's normative
statements are format v1, revision 5; the approaches and the
three review rounds are [the approaches record](22-format-v1-approaches-2026-11-17.md).

## 1. The format, as built

`PROJ_FORMAT` is the container's version: **1**. A project is one container in object 0, plus its patterns in the
arena (objects 1..6).

```
off  0  u32 magic      'RSN8' a project, 'RSPR' the presets object
off  4  u16 version    1
off  6  u16 count      sections, 1..8
off  8  u32 arena_len  raw bytes the arena yields (71,572 for a project; 0 for the presets)
off 12  u32 arena_crc  CRC-32 of those raw bytes
off 16  u32 hdr_crc    CRC-32 over bytes 0..15 and the whole table
off 20  count x { u32 tag, u32 off, u32 len, u32 crc }
        then the inline bodies, in table order
```

A tag's bit 31 says the body is in the arena (`off` from the arena's first raw byte); clear, the body is inline
(`off` from `20 + 16*count`). Tags are four ASCII letters little-endian: `SETG` (the settings before the tracks,
their magic and format words dropped, then the packed tracks), `PATT` (the patterns, lanes, scenes and song, in the
arena), `PRES` (16 × `user_preset_t`) and `KITS` (8 × `KIT_LEN`). The arena's first object begins `ARN1`, the packed
length, two zero words.

| | size |
|---|---|
| object 0's frame (2 sections) | 52 B |
| `SETG`'s own head | 50 B + `u32` packed length |
| packed tracks' room | 3,734 B (3,778 before: the table costs 44 B) |
| presets object | 52 + 848 + 2,520 = **3,420** of 3,840 (420 B spare) |
| arena | 6 × 3,836 − 12 = **23,004** packed, unchanged |

**Validation order** (`app/container.c ct_parse`): `n >= 20` → magic → version → count → table fits → `hdr_crc` →
entries (subtraction bounds, no overlap, unique logical tags, no empty body); each body's CRC is checked when it is
used, and a mismatch names the tag. `ct_parse_frame` stops after the table for callers that hold only the frame
(`project_exists`, `dump_check`); `slot_count` reads the whole object anyway and takes the full parse, because it reads one of
the bodies. `setg_section` additionally requires `SETG` to be inline — an arena-flagged one would be read from the wrong
space, since its offset is bounded only by `arena_len`. One deviation from the design's stated order: the count's range is
checked before `hdr_crc`, because the table the CRC covers is `16 * count` bytes and an out-of-range count cannot be
verified within the frame at all. Both answers are corrupt to every consumer.

**Writing.** The sections are packed, the stream measured, the room checked (a refusal writes nothing), the arena
written, **object 0 last** (the commit point), and only then the arena objects an older, longer save left are dropped
(an empty save erases every copy of a pooled object, `base/device/storage.c` `st_pool_drop`). Object 0 is assembled
in a static 3,840 B `stage` in `app/project.c`, because `io_buf` *is* `plat_store_buf` and a save needs both the new
object and the arena's chunks.

**Reading.** `project_load` classifies: another firmware's magic, or a version this build does not read → the
defaults and **no slot** (`proj_slot = NPROJ`, so neither autosave nor SAVE writes over it unasked; SAVE TO chooses),
and the dump names the reason; a corrupt object → the defaults, named; then `SETG`, then the arena, and if the arena's
CRC does not check out, the previous copies of objects 1..6 (fewest first) until one satisfies `PATT`'s length and CRC
— which is what makes a save cut between the arena and object 0 keep the *previous* project whole.

**Additivity.** Bodies are frozen; an addition is a new section whose body is `count` elements of a size its tag
defines, read as `min(len, count * size)` with zero padding (`presets_load` does this today). Unknown **inline**
sections survive both directions: a save re-reads object 0 of the slot the project came from (`kept_sections`,
`sections_source`) and copies those sections into the new object, and the presets image copies them from the object it
replaces. Each is carried only if its bytes are what its CRC says and it fits — the frame grows 16 B a section, and the
candidate is measured with the frame it will have. A *project* whose unknown section fails its CRC is refused whole,
with the section named (design §5.4); a *presets* section that does not fit is dropped, never written past the buffer.
Unknown **arena** sections are not kept — v1 has none, and a later build that adds one drops it on save.

## 2. What a person gets, and what changed on purpose

- **Nothing a project means moved.** Same settings, same patterns; `dsp_hash` 269 cases, `hybrid_render` and
  `synth_pcm` bit-identical; `make test` 125 ok, `make test-base` 88.
- **The upgrade is destructive, by design** ("we are aiming for end clean state"). LOOM's 21 and
  every older store, and also a pre-v1 RESON-8 project, are refused: the eight slots open as defaults. No migration
  path is written.
- **Backups are version 2.** A pre-v1 `R8BK` is refused at its head (error 3, `RS_E_HEAD`) before anything is
  erased, instead of restoring payloads v1 reads as absent. Back up **after** installing v1.
- **A foreign magic leaves no slot.** Another firmware's project used to leave the slot writable, so autosave could
  overwrite it; now it does not (autosave skips when `proj_slot >= NPROJ`). A deliberate change.
- **MEMORY FULL.** A project whose packed tracks do not fit `SETG` says "NOT SAVED / MEMORY FULL" instead of "flash
  error", and writes nothing (`-7` from `settings_pack`; `-1` stays a compressor error).
- **The dump names why a slot is unreadable**: "its settings", "its patterns: every copy is torn", "another
  firmware's project", "a newer project format", "ZZZZ: crc" for a section of a build we do not know, and so on
  (`project_load_why`), where it used to say only "unreadable". A slot whose *frame* is corrupt is one such line too:
  the dump is still written (it used to refuse to run at all and call it a format problem).

## 3. Measurements

| | value | note |
|---|---|---|
| image (`app.bin`) | **458,388 B** (was 455,560: **+2,828**) | the container unit, the presets image, the dump's reasons, and the two review rounds' fixes |
| free SRAM | **28,168 B** (was 32,064: **−3,896**) | the 3,840 B stage + 56 B (`loaded`'s arena words and source slot, `stream_used`); the design expected 28,224 for the stage alone |
| RAM code | 28,536 B (unchanged) | `.data+.bss` 89,112 → **93,032** |
| package | **705,812 B**, identity `FM-1_1000` | unchanged |
| sounds region | **88,640 B at 0xC1000**, 22 sectors | unchanged |
| build id | `EE7D3740` | `make build` at the record's commit |
| object 0, default project | **690 B** (584 packed) | was 646 B: the frame and `SETG`'s head cost 44 B of the packed room |
| object 0, the dump fixture | **843 B** (737 packed) | was 799 B |
| presets object | **3,420** of 3,840 | 420 B spare: not enough for `NUSER_PRESETS` 16 → 32 in one object |
| browser emulator | `app/build/emu/app.wasm` **819,143 B** | was 810,591 |
| host save + load | **≈ 0.7 ms a pair** (≈ 0.4 ms a save) | measured as the difference from a no-op scenario over 100 pairs in `loom_host` |
| `project_mem_pct` | unchanged | it reads the packed length, which the format does not change |

## 4. What carries it

- `tests/host/container_test.sh` — the validator matrix (23 checks, the unit linked alone, its own CRC-32).
- `tests/scenarios/format1.xy` — a project saved, a restart, its tempo and a note back, and `storefmt 1` read from
  the simulated flash.
- `tests/host/sections_test.py` — 12 checks: a project's unknown inline section (16 B, and 3,000 B, large enough to
  overlap its own move) survives a load, a preset save in between and a save; the presets object's survives a save; a
  `KITS` whose bytes are not what it says is refused and named; an arena-flagged section in the presets object is
  refused and named; sections too large for the object are dropped, never written past the buffer; 16 populated presets
  and 8 populated kits with an unknown section load and survive a save; two sections that fit are kept; a project's
  section that is not what it says is refused and named by the dump; SAVE TO keeps a project's section where NEW
  PROJECT does not inherit it; an arena-flagged `SETG` is not followed (the boot survives); and a table pointing a body
  outside the object is refused. Non-vacuous where it matters: disabling the carrying, the `SETG` guard or the
  new-project reset makes the corresponding check fail.
- `tests/host/capacity_test.sh` — a project at the `SETG` ceiling says MEMORY FULL and the store is byte-identical.
- `tests/scenarios/torn_save.xy` — a save cut at the object-0 write (host-only `storefail N`): after a reboot the
  project is the one before, its tempo *and* its pattern cell (the arena's previous copy, found by `PATT`'s CRC).
- `tests/host/identity_test.sh` — 6 checks: the constants, LOOM's project/presets/kits absent, and another firmware's
  slot left with no slot and not autosaved over.
- `tests/scenarios/backup_v1.xy` — a version-1 image refused (error 3), the project untouched, still untouched after
  a reboot.
- `tests/fixtures/dump_expected.txt` — the dump, its `format 1` line the only change; `tests/host/loom_dump_test.py`
  patches the container's version and a `SETG` body (re-stamping the section and the header).

## 5. Gates at the record's commit

Each run on its own, exit read directly: `make build` 0 · `make test` 0 (125 ok, `emu` included, Emscripten on PATH) ·
`make test-base` 0 (88, without Emscripten: with it, base adds `rfm1` — which refuses a dirty tree — and the two `emu`
tests, which race each other under `-j4`) · `make check` 0 (27 doc files, repo check, `git diff --check`) ·
`dsp_hash` 269/0 · `hybrid_render check` 0 · `synth_pcm check` 0 · `container_test` · `dump_test` · `identity_test` ·
`loom_dump_test` · `sections_test` · `capacity_test` · `flash_map_test` · `assets_test` · `factory_test`.

## 6. Open, and next

- **Hardware acceptance of v1 on unit 2 passed** — [the acceptance record](24-acceptance-format-v1-2026-11-17.md):
  the install and its boot log, the sounds region, the destructive upgrade, a save reaching flash as a v1 container, the
  pre-v1 backup refused at its head with nothing changed, a v2 backup/restore round trip byte-identical (SEL pressed on
  the unit: the remote channel cannot answer that question), and a power cycle after which the saved project opened at
  its tempo (`power boot 77 47 00 00 fix 1`, rails `0B 1B now 0B 1B x0`, `clock sys 02`, PLL1 off, no crash).
- **The upgrade empties the slots and the presets** (as the user sees them: the pre-v1 bytes stay in flash,
  unread, until the first save takes their sectors). Say so in the release notes; back up after installing.
- `NUSER_PRESETS` 16 → 32 does not fit one presets object (420 B spare): it needs its own section, which is the
  format's own rule for growth.
- Unknown arena sections are not preserved (stated above; v1 has none).
- **A cut during a save can still cost the previous patterns, in a nearly-full pool.** The platform's `st_save` erases
  its destination sector before programming it (`base/device/storage.c`), and the pooled store picks that sector by
  rank, where "reclaimable" includes a sector holding another object's live previous copy (`st_pool_rank` 3 —
  `plat_store_room` counts it). Once the save has written an arena object, the previous project's copy of it lives
  *only* in its previous copy, so **any later write — not only the commit** — can take that copy away; a power cut then
  leaves the previous project's object 0 with an arena no copy matches, and the patterns fall back to defaults (the dump
  says "its patterns: every copy is torn"). Found by the whole-branch review, reproduced against the real `storage.c`
  with a 40-sector fill at the commit; the walk-through that shows the earlier writes are exposed the same way is in the
  design. Ordering object 0 last is what buys the *arena* tear recovery (section 1); this is the window that remains.
  **Design proposed 2026-11-17**:
  the store's save safety — a save declares its objects
  and no write may erase a previous copy of one of them (rank 3 of the keep set), with the pre-check counting the same
  way. It is upstream fm1-base's code and contradicts that file's own stated intent; the design is not implemented and
  needs the owner's decision because it changes vendored `base/`.
- Latent, left alone: `build_id()` does not hash `bt/` (two firmwares can share an id).

## 7. Deviations from the plan, and why

1. `ct_parse` checks the count's range before `hdr_crc` (§1 above). The design's order lists the CRC first; with an
   out-of-range count the table's length is unknown, so the CRC cannot be verified within the frame.
2. The `loaded` cache costs 80 B beyond the stage (free SRAM 28,144, not 28,224). It holds the `PATT` and arena words
   (so `project_touch` never re-reads or re-packs) and the unknown inline sections' tags and lengths.
3. Unknown inline sections are carried by moving their bytes from the top of `stage` down before `SETG`; `keep_top`
   then points at their new place, so a second pack in the same session is an identity copy and `SETG`'s fill can
   never reach them.
4. `storefail` lives in `app/host.c` only (the simulator's `loom_store_save`); the plan named `app/plat_loom.c` too,
   but a fault-injection hook in firmware is risk for nothing.
5. The presets object's unknown-section test is a Python store test (`tests/host/sections_test.py`), not a `.xy`
   scenario: a scenario cannot read back a dump file nor build a valid injected section, and the Python test proves
   the writer is not dropping (it fails when the carrying is disabled).
6. `slot_reads.xy` needed no re-pin: `project_exists` still reads once a slot (measured 8 reads where the bound is
   `<9`), only 148 B instead of 8.
7. The plan's dump-reason addition lives in `app/dump.c` (`project_load_why`), which the plan's Task 3 file list did
   not name.
8. `make test-base` is run without Emscripten on `PATH` (the brief's "88"); with it, two base tests need a clean tree
   and race each other.
9. **The review's four findings changed the code after Task 6** (commit `cfbb46e`), each reproduced first: a preset
   save reused `stage` while object 0's unknown sections were cached at its top, corrupting them; `slot_count` followed
   `SETG`'s offset after a frame-only parse (the boot read outside the buffer on a corrupt table); a presets object with
   an arena-flagged section and `arena_len` set was dereferenced inline; and `presets_image` could rebuild to 4,236 B in
   a 3,840 B buffer. The object-0 cache is gone: a save re-reads object 0 of the slot the project came from (one flash
   read a save and a touch, `kept_sections`/`sections_source`), which also means a section whose CRC fails is dropped
   instead of re-stamped. `stage` is object 0's alone, as §6 says.
10. **A second review round (commit `7e9f38b`) found more, each reproduced first:** an arena-flagged `SETG` was
   followed as inline and crashed the boot; the sections' room was counted with the worst-case frame, so a 400 B
   presets section that fits was dropped; NEW PROJECT inherited the previous project's sections; a project's unknown
   section with a bad CRC was accepted and then silently dropped (design §5.4 says refuse it, named — it now is); and
   the section cursor was treated as relative to the frame while its callers keep it absolute, so a kept section's
   recorded CRC covered the wrong bytes. The dump also refused to run at all when one slot's frame was corrupt; it now
   reports that slot with its reason and completes. `slots8.xy` gained the `expect ask 1` the plan asked for (the
   question's text is not reachable through the simulator's say channel, so the ask is what is asserted).
