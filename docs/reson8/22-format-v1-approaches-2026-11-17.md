<!-- SPDX-License-Identifier: MPL-2.0 -->
# Format v1: the approaches, and what two review rounds found

2026-11-17. Phase 2B of [the roadmap](ROADMAP.md). This page consolidates the two gate reviews (`reviewer` and
`crosscheck`) that the format work went through, the approaches they costed, and the decision they produced. It exists so
the next session does not re-derive any of it: the findings are facts about this code, each with the evidence that
established it. The design that follows is format v1, revision 5
(approach B, implemented — [the record](23-format-v1-record-2026-11-17.md)).

## 1. The approaches

| | shape | cost, as reviewed | gives | does not give |
|---|---|---|---|---|
| **A** | freeze the C structs, bump the format word per change | a day | a label, not a schema | every later field costs the user's eight slots (no migration, ever) |
| **A′** | keep the frame; append a tagged tail `{tag, len, crc, body}` to object 0, and the same to the presets object; open the format word (`21` grace) | **more than it looked**: a staging buffer or a store re-read per save (§4.3), four presets sites, `dump_check`, a capacity message, a backup-version decision — and it still cannot host what usually grows (§4.10) | additive *scalars* | new per-track parameters (`trk_t.par[]`) and new per-pattern data (`patterns_t`): strided arrays and an exact-length LZ body refuse them |
| **B** | a container in object 0 (magic, version 1, header CRC, table of `{tag, off, len, crc}`), sections inline or in the LZ'd arena | ~1 KB of code, no new RAM, seven fixed-offset consumers, a validator matrix, one fixture re-record, backup version 2 | additive **sections** of any size — the arena has ~21 KB free against a fixture's 1.7 KB — with a per-section CRC that names what is torn | a field-level stream |
| **C** | per-field id/len/value stream | rewrites save, load, dump, backup and every fixture | nothing A′ or B does not already give | — |

## 2. Round 1: approach B, revision 1 — blocked, and rightly

Both gates blocked it. I verified each of these in the code before accepting it.

1. **The header had no CRC field** although the text required one in two places. → `hdr_crc` over the header words and
   the whole table: 52 B for two sections, so `SETG`'s packed tracks get 3,734 B against today's 3,778.
2. **Raw and packed arena bounds were conflated.** `arena_len` is the raw length (71,572 B) but was bounded by the packed
   capacity (23,004 B) and by "object size − header" — that rejects every project. Separate limits are required.
3. **Torn-save recovery would have lost the patterns.** `project_write` writes object 0 first
   (`app/project.c:755-767`) and a v1 object 0 would describe the arena, while `project_load` reads object 0's *current*
   copy only and searches previous copies of objects 1..6 (`app/project.c:707-721`). A save cut off mid-arena leaves a
   container describing an arena that is not there. → **object 0 is written last**; it is the commit point.
4. **Seven fixed-offset readers** would fail silently; two lose data. `project_exists` false for every slot turns SAVE TO
   into an unconfirmed overwrite; `slot_count` 0 makes power-on always open slot 1. The others are `settings_unpack`,
   the presets/kit functions and `dump_check`.
5. **`min(len, we_know)` prefix growth is impossible** for these bodies: `lz_decompress` is exact-length
   (`app/lz.c:126`) and `PRES`/`KITS` are strided arrays. → bodies are frozen; additions are new sections.
6. **"One pass, no buffering" was wrong**: `packed_len` is only known after a full compression, so a save stays two LZ
   passes with today's measure → check room → write order, and MEMORY FULL still writes nothing.
7. **The arena marker was undefined** while `PROJ_STREAM` was deleted. → `ARENA_MARK 'ARN1'`; `app/app.h`'s literal `2u`
   in `APP_STORE_POOL_EMPTY` stays as a legacy value.
8. **The backup claim was false**: a pre-v1 `R8BK` restores *successfully* — erasing the slot first — into payloads v1
   reads as absent. → `APP_BACKUP_VERSION` 2.
9. **`TP_O2FINE` retirement crept into scope** and would have moved the dump fixture's data lines. → left untouched.
10. Minors: `DP_N` is 20 (not "four knobs"); the presets object is 3,420 of 3,840; no new RAM; the packer is LZ, not
    "drop mostly-default tracks".

## 3. Round 2: approach A′, revision 3 — blocked

A′ was chosen after round 1 because it looked like the property for ~150 lines. Both gates blocked it too, and the
findings are what moved the decision back.

1. **The premises held.** `settings_unpack` really does ignore everything past the packed data
   (`app/project.c:657-668`); a 28-byte tail appended to a real object loads fine (measured); `plat_store_load` returns
   the written length when given the full buffer, so a tail walker has a true end; no other parser claims those bytes.
2. **`dump_check` refuses the grace word.** `app/dump.c:25-31` tests `fmt > PROJ_FORMAT` *before* `FORMAT_OK`, so with
   `PROJ_FORMAT 1` a format-21 slot is refused as "newer" — and `dump_cmd` checks every slot before printing, so one
   such slot blocks the whole dump. Verified with a probe against the real function.
3. **The tail has no home between load and save.** `settings_pack` rebuilds object 0 from `proj` alone
   (`app/project.c:632-641`), so *every* save drops the tail; measured: a 674-byte object becomes 645 B after a plain
   load, because `project_touch` writes object 0. Keeping it needs either a static staging buffer (512 B of the 32,064 B
   free SRAM — which falsifies the "no RAM" claim the A′-vs-B comparison rested on) or a store re-read on every write.
   `plat_store_buf` (`base/include/plat.h:489`) is the platform's own 3,840 B staging buffer and would serve, but the
   design never said so.
4. **The presets object would have lost all of it.** Three sites compare the length exactly
   (`app/project.c:839`, `:870`, `:895`) and two write a fixed `PRESETS_LEN` (`:884`, `:913`), so an appended tail is
   truncated away — and once the length check is loosened, `presets_image` zeroes `[PRESETS_KITS, PRESETS_LEN)` and the
   eight kits go. Measured: a 20-byte tail on the presets object made every user preset read empty.
5. **The 512 B cap fits nowhere.** The presets object has **468 B** spare (3,840 − 3,372), and in object 0 the cap is a
   ceiling, not a reservation: at capacity the tail makes the *whole save* fail, not just the new field.
6. **"MEMORY FULL" is not a message that exists.** `app/ui.c:3905-3911` maps every failure to "NOT SAVED / flash error".
7. **A bad entry CRC would cost the whole frame**, contradicting "a missing tag defaults"; and an all-zero tail parses as
   a run of valid empty entries.
8. **Unknown entries must be preserved on write**, not merely skipped on read, or an older build silently deletes a
   newer one's data — and the fix is the same staging problem as 3.
9. **The `21` grace leaves the *downgrade* direction open**: with `APP_BACKUP_VERSION` staying 1, a pre-A′ build accepts
   a v1 backup and then reads the restored payloads as "OLD FORMAT" on all eight slots.
10. **A′ cannot host the data that usually grows.** A new per-step parameter is ≈5.6 KB raw (64 steps × 88 patterns)
    against a 512 B tail and a few KB of object-0 spare; `patterns_t` cannot grow because `RAW_LEN` is `sizeof` and
    `load_stream` requires equality (`app/project.c:602-609`). Most of LOOM's 21 bumps were exactly this
    (`trk_t.par[]` growth: formats 6, 9, 10, 16, 19, 20, 21; `patterns_t` growth: 7, 8, 11, 12, 18).
11. **`identity_test.sh` breaks in substance**, not just in pins: its kit-tail check (`:148-152`, `:186-193`) compares
    the presets object's *last* `8 × KIT_LEN` bytes, so any appended tail moves that window off the kits.

## 4. What both rounds agree any approach must do

Approach-independent, and already folded into revision 4:

1. Freeze the existing bodies byte for byte; additions are new units with their own length and CRC. Strided or array
   additions need an element rule (`count × size`, copy `min(len, count·size)`), not a bare byte prefix.
2. Verify every listed unit's CRC, known or unknown; subtraction-based bounds (`len <= limit - off`), never `off + len`;
   no overlap; duplicate logical tags refused.
3. Decide what happens to data a build does not know, on read *and* on write, and say which.
4. Keep the measure → check room → write order so a refusal writes nothing, and give the user a capacity message
   (`-7` → "MEMORY FULL") instead of "flash error".
5. If object 0 describes the arena, object 0 is written **last**.
6. `dump_check` tests acceptance before "newer"; a text marker cannot be ordered numerically.
7. The presets object's three length-equality sites and two fixed-length writes must change for any appended data.
8. `APP_BACKUP_VERSION` moves to 2, and the restore direction is decided explicitly.
9. `identity_test.sh`'s kit-tail assumption must be rewritten, not re-pinned.
10. Per-object caps, not one global cap.

## 5. The decision

**B, revision 4.** A′ was cheaper only until its findings were counted: it pays in the same places (presets sites, dump,
capacity message, backup version, unknown-data preservation), needs a staging rule the register had claimed away, and
cannot host the growth that the history shows actually happens. B costs ~1 KB of code, no new RAM, seven named consumers
and a validator matrix — and its sections are where a new per-track parameter array or a per-step array can go without a
bump, which is the point of calling v1 permanent.

## 5b. Round 3: the plan and revision 4, blocked

The plan and design revision 4 went to both gates before execution. Three findings changed the design, each verified in
the code:

1. **`io_buf` *is* `plat_store_buf`** (`app/project.c:430-433`, `#define io_buf plat_store_buf`): the staging plan
   ("assemble object 0 in `plat_store_buf` while the old one is in `io_buf`") was two names for one array, and
   `save_buf` hashes and saves that same buffer. Revision 5 adds `static uint8_t stage[PLAT_STORE_MAX]` in `project.c`
   and withdraws revision 4's "no new RAM": **3,840 B of the 32,064 B free SRAM**, approved as the one new allocation.
2. **Object 0 last is not enough while the arena shrinks.** `save_stream` saves the unused tail objects as empty, and an
   empty save of a pooled object calls `st_pool_drop`, which **erases every copy** of it (`base/device/storage.c:288-294`).
   Saving a shorter project would delete the previous project's arena *before* the commit, so a power cut there loses its
   patterns. Revision 5 drops the tail **after** object 0 commits.
3. **`settings_pack`'s overflow returns −1, not −7**, so the promised "MEMORY FULL" could never appear and the plan's own
   test contradicted its implementation. Revision 5 makes the capacity overflow −7 and reserves −1 for a compressor error.

The gates also required, and the plan now carries: the format switch, every format reader, its fixtures and its tests in
**one atomic task** (tasks 2–6 of the first plan could not each land green); the container unit tested standalone with its
own CRC (linking `smp_crc32` made the stated recipe fail to link); `ct_parse`'s error order fixed (count after `hdr_crc`,
version before count); `project_exists` reading the table (148 B, not 8) and `slot_reads.xy` re-pinned; the presets
unknown-section test made non-vacuous (the saved-object hash cache lets a dropping writer pass a naive test); and the
backup edit reduced to `app/app.h` alone (`base/tools/fm1_backup.py` has no version constant — `Kind.version` is a caller
argument). `project_load`'s foreign-magic rule becomes a deliberate change: a foreign magic now clears `proj_slot`.

## 5c. Implemented, 2026-11-17

The plan's seven tasks landed on `format-v1`, one commit each: LOOM's format-10/11 furniture out; `app/container.c`
and its 23-check validator; the atomic format switch; recovery and the three refusals; the presets object; backups
version 2; these records. Every gate green at every task. Numbers as built: image 455,560 → **458,388 B** (+2,828),
free SRAM 32,064 → **28,168 B** (the 3,840 B stage and 56 B; 28,224 was the stage alone), package 705,812 B and
the sounds region 88,640 B unchanged, object 0 690 B for a default project and 843 B for the dump fixture (the frame and
`SETG`'s head cost 44 B of the packed room), the presets object 3,420 of 3,840, `dsp_hash` 269/0, `make test` 125 ok.
Still open — hardware acceptance, the destructive upgrade's release note, `NUSER_PRESETS` 16 → 32 needing its own
section, and unknown arena sections not being kept — with every deviation from the plan:
[the record](23-format-v1-record-2026-11-17.md).

## 6. Facts from the two rounds worth keeping

- Object 0's real fill, measured in the host simulator: default project 646 B (584 packed); the `dump_make.xy` fixture
  799 B; eight drum tracks with all 98 kit-key parameters random 1,400 B; eight tracks with all 318 parameters random
  3,043 B; eleven or more such tracks fail (`settings_pack` −1, `projsave: slot 1 not saved`). So the 44 B that B's
  table costs bite only near the ceiling.
- The arena holds 23,004 packed bytes; the fixture's project uses **1,717 B** of it.
- `PLAT_STORE_MAX` 3,840; the presets object is 3,372, leaving 468 B; the backup envelope carries objects by u16 length
  (≤ 3,840), so a longer object 0 still rides it.
- `lz_decompress` is exact-length; growing `sizeof trk[]` by 4 bytes makes a real object refuse with −1, not misalign.
- `plat_store_buf` exists (3,840 B, app-owned staging) — the answer to "where does a rebuilt object live".
- Latent issues found on the way, worth a line in their own commits: `dump_check`'s ordering (`app/dump.c:25-31`), the UI
  collapsing every save failure to "flash error" (`app/ui.c:3905-3911`), and `identity_test.sh`'s kit-tail window
  (`:148-152`).

## 7. Evidence

Round 1 and round 2 gate reports: `reviewer` (gpt, high) and `crosscheck` (flash, high), 2026-11-17; their findings were
re-verified in the code here, and the measurements above are the reviewers' own host probes (a `/tmp` harness against
`app/lz.c`, `app/build/host/loom_host` with `projsave`/`storeload`, and compiled layout probes against the real headers),
re-checked where they changed a decision. Files cited throughout: `app/project.c`, `app/lz.c`, `app/dump.c`, `app/ui.c`,
`app/app.h`, `base/include/plat.h`, `base/device/storage.c`, `base/device/backup.c`, `tests/host/identity_test.sh`.
