<!-- SPDX-License-Identifier: MPL-2.0 -->
# 54 · The store's rules, made concrete

2026-11-27 · `main` · the programme's landing 1 ([53](53-upstream-capability-programme.md),
plan)

## The rule

Written in `app/project.c` above `project_load`, where the next reader looks:

- **New data is a new section**, with its own length and CRC. A section added after format 1 is never required: an
  object without it is one an older build saved. A section this build does not know is carried by a save, verbatim.
- **A change of meaning gets a converter** in `project_upgrade`, keyed on the new meaning's section being absent —
  never on the version.
- **Not for this programme's landings: no backward compatibility and no old/new conversion.** The
  converter rule above no longer applies to this programme's landings ([53](53-upstream-capability-programme.md)): no converter, no newer-format
  rule, nothing kept so that an older build reads or carries new data. The arp's 1/4D (landing 7b) moved a saved
  speed's meaning with no converter: an older save's arp reads one step slower, and the frozen stores and unit 1's store
  hold no arp track ([65](65-ergonomic-band.md) §7b.1). A track parameter appended to `par[]` and packed in `SETG` (the low
  cut, landing 7c) is the rule's other case, and **the one exception to it**: a project saved before
  the low cut loads at the shorter stride with the low cut off (and one saved before the mod envelopes, landing 6b, at its stride with both envelopes off), its own values kept, and saves at this build's stride
  (`settings_unpack`, `tracks_from`, as upstream's older formats load). Unit 1's projects made by hand were saved before
  it and have no score; they opened as OLD FORMAT until then. A `SETG` stream of any other stride is still refused with
  no slot (`settings_unpack`'s -2, "an older project format"), never written over. A user preset's value of it is the
  presets object's `PRLC` section, absent = 0 ([65](65-ergonomic-band.md) §7c.1, §7c.8). **Master FX (landing 5a) is the third case**: the master's five values past
  the head's sixteen (`MS_CK3`, `MS_CX1..4`) are a section, `MSTX` (5 B, inline, written by every save, never carried as
  unknown; **9 B since landing 5b**, which appends the master filters' four values `MS_DFILT`, `MS_MELF`, `MS_MFILT`, `MS_FRES`, defaults 64, 64, 64, 0: a 5 B `MSTX` from 5a loads by the element rule with them at their defaults, [69](69-master-fx.md) §5b), because `SETG`'s head is frozen and a longer one would make every older project fail as "its settings". A
  load without it leaves them at their defaults. **`MS_CTYPE`'s meaning moved with no converter**: it was the colour's
  id (0 off, 1 tape, 2 sampler) and is a catalog id, so a project saved with the colour's tape opens with the catalog's
  drive and one with its sampler with fold; off stays off. Unit 1's store held no master colour on ([69](69-master-fx.md)
  §5a.3).
- **The MOD track (landing 6) is the fourth case, and it is in PATT, not a new section** (
  [71](71-mod-track.md) §3). MOD's 48 B (`mod[8]`, `scene_mod[32]`) are `patterns_t`'s last, as upstream's, so PATT
  carries the whole struct: a save writes `RAW_LEN`; a load accepts `RAW_LEN` or `RAW_LEN31` (`offsetof(patterns_t,
  mod)`, upstream's prefix rule kept as the bare-minimum fallback: such a PATT loads with an empty MOD track). **A PATT of
  any other length is refused with no slot** ("OLD FORMAT", `proj_slot` `NPROJ`), decided by its length before any
  decompress, **never opened empty**: through the torn-save path the slot would open on empty patterns and stay owned,
  so the next save or autosave would write over it (a bisect across a length change is the likely way to meet one). A
  torn save keeps a known length and fails its CRC, so it still takes the previous copies. **`PROJ_FORMAT` is
  unchanged**, and `PROJ_OWN`, `SETG_RESERVE` and `unknown_section` with it; no converter. The limit that remains: a
  build older than landing 6 meets a length it does not know and runs its own torn path; the backup is the safety there.
- **The mod envelopes (landing 6b) are the fifth case** ([72](72-mod-envelopes.md) §5). Their fourteen ids come after the
  low cut in `par[]` and `SETG`, which is the 7c case again with **three strides** read: this build's, `main`'s before 6b
  and the one before the low cut (`NTP_V2LC`). A project saved at either older stride loads with both envelopes at their
  defaults (off; the earlier one also with the low cut off), its own values kept (this reversed the
  spec's refusal), and saves at this build's stride; any other length is refused with no slot. The user presets' envelopes
  are the presets object's `PRME` section (224 B, 16 × 14), written by every save, never carried as unknown; absent =
  every user preset's envelopes off, so a presets object an older build saved loads. A build before 6b refuses a project
  saved by this one as OLD FORMAT and never writes over it.
- **The drum filter envelope (landing 2 of 81) is the seventh case** ([83](83-drum-filter-envelope.md)). Its 22 ids (a
  drum's filter attack and decay) come after the mod envelopes in `par[]` and `SETG`: the 7c case again, **four strides
  read** (this build's, `TP_DFE0`, `TP_ME0` and `NTP_V2LC`), a project saved at the older ones loading with every drum "as
  amp" and its other values kept, and any other length refused with no slot, a longer one too (the current stride's
  stream must be used up). The user kits take it in **the carrier bytes' top bits**, with no section and no converter:
  the kit element stays 315 B, the presets object 3,692 of 3,840 B, and a kit saved before this build loads neutral
  (attack 0, decay as amp). The parent build does not check that a project's stream is used up, so it refuses this
  build's projects only when no token ends at its stride, and its `kit_apply` turns a drum with an envelope into the
  kick. The way back is the older package and the backup.
- **The user presets' own objects (landing 4 of [90](90-loom-v038-programme.md), 2026-12-18) are the eighth case, and a
  new object, not a section** (the design). U1..U64
  live in `OBJ_UP0` and `OBJ_UP1` (ids 58, 59: pooled after the slots' objects, `OBJ_BLE` moved to 60), each an `RSPR`
  container of `CT_VERSION` with one `PRES` section of 32 `user_preset_t` (74 B: the low cut, the mod envelopes and
  Insert 1's six are its fields now; 2,404 B with the frame) and the unknown sections it carries. The presets object holds `KITS` alone. **No converter** (owner):
  an older presets object's `PRES`, `PRLC` and `PRME` are known, not read, and dropped by its next save; unit 1's
  presets object was empty (its 2026-12-18 backup). The backup's version moved 3 → 4 (the two objects at the list's
  end) so that 3's and 2's images still restore; that is the backup format's version, not the store's. A build before
  this one over this build's store (a downgrade): the pool's copies of ids 58 and 59 are not its objects (58 is its
  mapped `OBJ_BLE`), so its saves may take their sectors, and its own radio record reads as none; the way back is the
  backup taken before the install. Its presets object is still refused at its head when it is a newer version
  (old_reader_test.sh). The pool's room: with both objects saved
  eight songs of up to five sectors still fit and stay saveable, full seven-sector slots four instead of five
  (store8_test).
- **Variable patterns (landing "variable patterns") are the sixth case, and again in PATT, not a new section**
  (the design §2). A pattern's steps move to a pool of 80
  pages of 64, each pattern naming a page for every quarter that has steps (`pg[]`, 0 none; the header is 12 B), and PATT
  grows from 71,620 to 71,940 B. **Three lengths load, told apart by PATT's length before anything is decompressed**
  (`PROJ_FORMAT` stays 1; no section is added, no converter is keyed on a version): `RAW_LEN` 71,940 as is; `RAW_LEN -
  PAT_GROW` 71,620 (`main` from landing 6 to this landing) and `RAW_LEN31_OLD` 71,572 (before the MOD track) move to pages
  at load (`pages_from_old`, run after the CRC is checked on the stored bytes; the older one then `modpats_init`); a static
  assert keeps the three distinct. **Any other length is refused with no slot**, never opened empty, as landing 6's rule.
  `patterns_clamp` drops a page past the pool or named twice, clears every page no pattern names, and clears a pattern's
  saved loop of bars (nothing sets one now). The recovery table:

  | Case | What happens |
  |---|---|
  | A project an older build saved, loaded now | migrated in RAM at load; the slot is rewritten in the new layout only by the next save or autosave; the load path writes nothing |
  | A project this build saved, loaded by `main` before this landing | its PATT is 71,940 B, a length that build does not know: OLD FORMAT, no slot, nothing written over (old_reader_test.sh's second leg, on `d6d69775`); its other slots load as before |
  | The same, by a build before landing 6 | the stated limit below: that build runs its own torn path; the backup is the safety |
  | A save torn by a power cut | unchanged: a known length that fails its CRC takes the previous copies |
  | Old and new slots side by side | each slot by its own length |
  | The way back | flash the build before, then restore the backup taken before the install (`make flash` takes one; magic `R8BK`); songs written as scores go through `song_to_unit` on that build's host |
  | A USB restore of an older backup | its projects are old-layout objects and migrate at load |

  The proof is a store an older build saved: `tests/host/store_p64.bin` (a 64-step project of `d6d69775`, frozen as
  `store_v1.bin` is) and its dump, read by `store_migrate_test.py`'s p64 and clamp cases.
- **Songs cross a format change as scores, not as saved projects.** A song written with
  `tools/demos/songkit.py` is a `.xy` score, and `tools/song_to_unit.py` builds it into a store on the host built
  from the firmware the unit runs, so every build — a bisect's too — writes it in its own format with no compatibility
  code. What the store keeps is only the bare-minimum fallback: a project a build cannot read is refused with no slot,
  never opened empty and written over (landing 6's PATT length rule, the design §4).
  A project made by hand on the unit has no score yet; the tool that writes one from a project is a row in
  [the to-do](TODO.md).
- **The version moves only when no section can carry both.** A version this build does not read is refused, never
  read as something else. It is 3 since the engines' order ([31](31-engine-renumber-2026-11-17.md) §5): a track's and a
  user preset's engine byte is valid under both numberings, so only the version says which one it is in. That converter
  (`synth.h` `eg_from_v2`) is the one keyed on the version.
- **A migration is proved by loading a store an older build saved**, not by saving and reading back in one build.

**Not a case we support: an older firmware over a newer-format store** — one whose container version
is above the one the firmware reads, which only a downgrade leaves. Beyond the refusal nothing guards it: SAVE TO, NEW
PROJECT and a user preset's save may replace such an object, as upstream's would. Guards for it (the presets object
refusing a save, its slot counting as held so SAVE TO asks) were written during this landing and taken out again.

## What the tree turned out to hold

- The presets object is already a container (`RSPR`, sections `PRES` and `KITS`, `CT_VERSION`): no version to add.
- There is no older RESON-8 format to convert (format 1 is the first; LOOM stores are refused), so
  the first draft's version dispatch went: the first real converter keys on a section.
- **A gap, closed (review):** a USB restore re-opened a refused slot as slot 1 (`app_backup_restored` set
  `proj_slot = 0` after any failed load), so the next autosave wrote defaults over the refused project there — another
  firmware's, or a newer format's. It now keeps the refusal's no-slot, as HOME's LOAD does; the test's restore case was
  red before the fix (the autosave wrote the open project into slot 1).

## The proof

- `tests/fixtures/store_v1.bin` — the store `tests/host/dump_make.xy` saves at `5024c10f` (slot 2's golden project and
  user preset U1), frozen; a later format adds a fixture beside it, never regenerates this one.
- `tests/fixtures/store_v1_dump.txt` — that store as the dump reads it; rewritten only from the frozen store
  (`python3 tests/host/store_migrate_test.py --save`), after a change to the dump's wording or the factory data it names.
- `tests/host/store_migrate_test.py` (`run store-migrate` in `tests/run_tests.sh`): the frozen store loads line for
  line with 31 stored-value lines named; opened, played and saved to slot 3 it reads as slot 2 (1,137 lines); an object
  without `PATT` loads its settings and says why; version 2 on a project and on the presets object is refused, and the
  project is not written over by the autosave, also after a USB restore, while the same edits on the frozen store do
  write (the positive controls).
- The other direction (an older build reading a newer store) stays with `tests/host/old_reader_test.sh` and the carried
  sections with `tests/host/sections_test.py`.

`project_upgrade` is empty: format 1 has no older meaning. The first landing that changes one writes its rule there and
one more case in the test.
