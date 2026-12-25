<!-- SPDX-License-Identifier: MPL-2.0 -->
# 28 — The band in the region: the directory, the finder, and guitar

**Status:** record, 2026-11-17. Phase 2 of
the sampler out, the hybrid band is implemented
on branch `band-region` (cut from `main` at `696a932`), seven commits, one a task —
`d913acd` the design and its plan, `0bfeade` the set table and the calibration tool, `48af739` guitar's set,
`d8eef4f` the directory's entries and the finder, `0ffec32` the resolve cache, `e13482f` the identity and its preset,
and this page's own commit. The design is
the band in the region, the plan
its implementation plan. Phase 1's record is
[the sampler out](27-sampler-out-2026-11-17.md); its "before" column is this page's.

**No unit runs this build.** The install is behind the owner's explicit go-ahead, and its run is recorded in the
workspace memo (`fm-1/AGENTS.md`'s "The units now", `FM1-HISTORY.md`), never here. Every number below says where it
came from.

## 1. What the instrument is now

Three engines as before (`hybrid`, `kit`, `MIDI`) and **two factory presets**: `grand` (the compiled-in piano, E1 = 0)
and **`nylon`** (the region's guitar, E1 = 1). The resource region at `0xC1000` carries a `HBS1` directory that
addresses one set — guitar, identity 2 — whose 662 B record and 3,000 B attack stream are read in place. `hyb_bank_hook`
is no longer 0: `app/band.c`'s `band_find` answers it, `app_init` wires it and parses every declared set once, and
`hyb_resolve` keeps one parsed set a slot so a note start on a set in use reads no flash and parses nothing.

## 2. The directory, as built

`app/band.h`'s header is Phase 1's, unchanged: `HBS1`, version 1, count, `len` (the directory's own bytes), reserved.
Its 24-byte entry has its fields now, and the stride stayed **24** — the sketch's 28 carried `nck`, which is derived
(`(n + 127) / 128`, a checkpoint every `SMP_BLK` 128 samples), so Phase 1's bound `HBS_HEAD + HBS_ENT * count > len`
stays true as built instead of failing open by 4 B a row:

| off | field | meaning |
|---:|---|---|
| 0 | u16 identity | the record's own; 1 is the builtin's and the region may not shadow it |
| 2 | u8 family | `HYB_FAM_KEYS`; `hyb_parse` checks it again |
| 3 | u8 flags | 0 in v1: a reader ignores it, never refuses on it |
| 4 | u32 rec_off | the HYB1 record, from the payload's first byte, 4-aligned |
| 8 | u32 rec_len | its bytes |
| 12 | u32 adp_off | the attack stream's IMA bytes: `(n + 1) / 2` |
| 16 | u32 n | the stream's samples; its checkpoints derived |
| 20 | u32 ck_off | those checkpoints, 4-aligned |

The payload is `header · entry × count · then a set at a time: record · pad to 4 · checkpoints · IMA · pad to 4`.
`band.c` also checks the header's own `len` against `HBS_HEAD + HBS_ENT * count` — Phase 1 never read that field, and
it is what makes a torn header visible. `tools/gen_band.py` writes the directory and the sets from
`tools/band_sets.py`, and beside them `build/gen/band_sets.h` (`HYB_SETS`, `HYB_SET_ID`, `HYB_SET_N`), so the build's
list of sets and the region's contents come from one table.

**The payload is 3,696 B** — a 16 B header, one 24 B entry and guitar's 662 + 176 + 2,816 B — a **3,728 B package
record**, one of the region's 22 sectors with 362 B spare, and the package's size is unchanged (one sector before and
after). Version stayed 1: Phase 1's header is byte-identical to this one, and its empty directory is a valid v1
directory here.

## 3. The finder

`const uint8_t *band_find(int identity, uint32_t *len, const uint8_t **adp, const uint32_t **ck, uint32_t *n)`,
in `hyb_bank_hook`'s shape, checks and adds nothing else:

1. **identity 1 is answered 0 before a byte is read** — the builtin is never shadowed by the region (the umbrella's
   D1), while a host test's own hook keeps the order it always had (the hook first, so its own identity-1 set can still
   shadow the builtin: `hybrid_test`'s cases did not move);
2. the header's checks (`hbs_head`: magic, version, table fits the payload, `len == 16 + 24·count`);
3. per entry: `rec_off`/`ck_off` 4-aligned, `rec_len >= 32` and inside the payload, `adp_off` inside and `n` bounded by
   `2 · (len − adp_off)` *before* `(n + 127) / 128` is computed from it, the checkpoints inside;
4. what the record says about itself is `hyb_parse`'s, as for the builtin.

`app_init` then parses every set `tools/band_sets.py` declares, once: `band: sets OK` when the region holds them all,
`band: a set is missing - reinstall` when it does not. A voice whose set is absent falls back to the exciter, which is
the documented floor; the log is what names the problem at boot instead of at the first note.

## 4. The resolve cache, and what it costs

`hyb_resolve` keeps its order (the hook's answer first, then the builtin for its identity, then the exciter) and gains
one slot per band identity (`HYB_BAND_MAX` 8, indexed by `identity - 2`), parsed at that set's first note and never
reused: a voice holds `const hyb_set_t *` for its whole life and reads it every chunk, so a slot that was reused would
render another instrument's bytes. One slot an identity (as many as a project has tracks) is therefore the bound, and
there is nothing to evict — no LRU, no walk of the sounding voices. A set the finder lacks, or one `hyb_parse` refuses,
is remembered as refused: one call and one parse a boot, not one a note. `hyb_band_forget()` clears the slots, and
`app_ui_init` calls it — the platform re-runs that after a resource write, a restore or a panic, always after the app's
sounds have stopped (`res.c`'s `rs_begin` before the erase). The host simulator's `res` toggle re-runs it with no such
stop; a host test that toggles the region stops playback itself.

Measured on this Mac (`build/resolve_cost.c`, a throwaway probe: the same C, x86-64, instructions from libproc):

| path | instructions |
|---|---:|
| a band set's note start, a hit | **35** |
| a band set's first resolve (one `plat_res`, the table's scan, one `hyb_parse`) | 27,054 |
| the builtin's note start (the finder refuses identity 1 at once) | 56 |

Not a device measurement: the design's §5.3 asked for the emulator and the unit, and this environment has no emcc and
no plugged unit. The device's own numbers are the install's to take.

**The defect the tests caught.** The first cut recorded a refusal only when `hyb_parse` refused a record; a set the
finder did not hold fell through to the builtin without being remembered, so a *missing* set would have called the
finder on every note. `hybrid_test`'s "an identity the region lacks is the exciter … refused once, not retried on the
next note" caught it, and the state is recorded for both cases now.

## 5. Guitar, the first set

**Source:** FreePats Spanish classical guitar, 2019-06-18, recorded 2008 by roberto@zenvoid.org,
*"Published under the terms of Creative Commons CC0 public domain dedication"*, repo
`freepats/spanish-classical-guitar` at `6f4eb1b092acc88f5448cea1a0001bd07b971af8`. It is the recording round 11 of the
hybrid spike already heard through this engine (fm1-loom's design, 2026-11-12): *none of 12 blind clips heard as
artificial, no preference on any*, A1 to F#5. `tools/hybrid/guitar/SOURCE.txt` carries the credit and each root's
SHA-256; `LICENSING.md` carries the licence line beside VCSL's.

**The set:** **six zones, round 11's roots 33 (A1), 40 (E2), 48 (C3), 60 (C4), 69 (A4), 72 (C5)**, boundaries at 36,
44, 54, 64 and 70, one velocity layer, a 10 ms fade floor. As calibrated: a **1,632 B record** (136 partials, 36
beats) and **6,196 B** of attacks at 2,321 / 1,991 / 1,764 × 4 samples, 7,188 B of set. The record keeps **12 partials
a zone, the voice's own cap** (`HYB_KMAX`): the analysis fits up to 24 and the firmware could never play past 12, so
the other ten were 640 B of region that no voice reads. Trimming them changed no sound — `dsp_hash`'s two `nylon`
cases hash **identically** before and after, which is the proof — and the calibration tool's `keep_partials` makes it
a per-set choice (`0` = every partial the analysis keeps, which is the builtin piano's).

**Why six, and not the three the plan's target bought.** The first listening round (`build/guitar-listen`, 17 blind
pairs, 2026-11-17) marked the computed tail artificial in **11 of 17 rows**, and its four "can't tell" rows were the
ones at or beside a root — the design's §9 risk, exactly. A measurement of the same pairs (level error in the tail
against each note's own recording, every note the set covers) agreed with the ears and made the zone count the lever:
3 zones 4.3 dB mean / 10.4 p90 / 25.6 worst; 4 zones 2.9 / 6.7 / 17.5; **6 zones 2.9 / 6.4 / 13.0**; 8 zones
3.0 / 6.5 / 17.6. The two things that did *not* help, both tested: the fade (10 ms and 20 ms give identical numbers)
and shorter level windows (every fit is refused by the record's rate code, `|v| <= 127`; clamped, the error moves
4.5 -> 4.3 dB). A four-zone set at E2/G3/A4/A5 measured 3.5 dB *and* cannot be built: G3's recording fits an
inharmonicity of B = 0.0073, past the zone row's `b7` field (a u16 of B x 1e7, so B <= 0.00655).

**A tool fix this needed.** `hybrid_spike.analyse`'s three level windows assume a piano's multi-second decay
(`W_E` 0.1–0.3 s, `W_A` 0.3–1.0, `W_B` 1.5–2.5); a recording shorter than 2.5 s hit an empty window and an rfft of
zero points, which is what round 11's C6 hit (0.89 s) and what E5 (1.34 s) hit here. The windows now scale to a
recording shorter than the late window, and `floor()` takes them rather than the module's constants. The piano's
recordings all run 4.1 s or more, so the scaling never triggers for them: `piano.rec`, `piano.atk`, `SOURCE.txt` and
`hybrid_ref.json` all still regenerate byte for byte, which `hybrid_cal_test.py` checks.

**The listening rounds, and what they settled.** `build/guitar-listen/` (git-ignored; `make.py` renders the pairs,
`key.json` says which of A and B is which, `answers-round1.json` and `answers-round2.json` are the owner's marks).

- **Round 1** (three zones, 17 pairs, one question a row): the computed tail marked artificial in **11 of 17** rows,
  and the four "can't tell" rows were the ones at or beside a root. That is what sent the set to six zones, with the
  measurement in §5 agreeing. Its answers are also what the page's three questions were separated for: the owner's
  note said *"some are obvious, and some i could tell the difference, but have no strong preference"*, and the first
  page had no box for that.
- **Round 2** (six zones, 16 pairs, three questions a row — a difference at all / which sounds artificial / which you
  would rather play): a difference heard in 12; **the hybrid marked artificial in 0**; the **real recording** marked
  artificial in 4 (rows 08, 11, 12 — A4, G5, C6 — and 15, a phrase); the hybrid preferred in exactly those 4, the
  recording in none, "either" in 12.

  The owner's note named the cause before any measurement did: *"all the ones i picked have artificial, are those
  with a constant noise bed in the background. i'm not actually sure if it's the synth one or not"*. It is the
  recording's. The design's own measure of the bed — the level **between** the note's partials, 0.15 to 0.85 s, each
  partial's band notched out — puts the recording **4 to 36 dB above the hybrid in all twelve notes measured**
  (+23.4 dB at A4, +20.2 at G5, +29.2 at C6): FreePats' README says the sessions had noise and filters were applied,
  and the computed tail has no noise at all. The marks and the preference therefore point the same way, at the source,
  and the set is the clean one — which is what the umbrella's §9a asked of the hybrid's tail on the piano ("a clean
  tail is the target, not a gap").

**Six zones is accepted on the ears**, with no row accusing the set. A mark on the hybrid would have moved a root, a
fade or a gain in `tools/band_sets.py` and re-run the calibration as its own commit; there was none.

## 6. The identity, the preset, and E1

`tools/presets/guitar.py` is `nylon`: role `pluck`, engine `felt` (the hybrid), `set: 1` = identity 2, the felt
preset's envelope and width, the knobs at the measured 64. `grand` stays the hybrid's first sound (a new hybrid track's)
and `nylon` follows it.

**E1's range is the build's list, not the region's contents**, and that is a decision with a reason: `app/project.c`
clamps a loaded track's parameters to the knob's `hi` (`:356-360`, and P-lock lanes at `:407-413`), so narrowing the
range to what the payload happens to hold would turn a saved `set: 1` into `grand` — a neighbour's sound, the one
outcome this design refuses. A declared set the payload lacks is an incomplete install: the boot log says so, and the
set resolves to the exciter.

## 7. The numbers

Before: `main` at `696a932`, the Phase 1 record's §5. After: this branch's head, native pi32v2 LLVM 23.1.5-5,
`./build.sh`.

| figure | before | after | delta |
|---|---:|---:|---:|
| image | 450,792 B | **451,272 B** | +480 B (`band_find`, the cache's code, nylon's recipe) |
| package | 619,796 B | **623,892 B** | +4,096 B (the region's record is two sectors now) |
| region payload | 16 B | **7,220 B** | the directory and guitar's six zones |
| region record | 48 B | **7,252 B** | 2 of the 22 sectors, 940 B spare |
| RAM code | 31,080 B | **31,080 B** | 0 |
| `.data+.bss` | 91,692 B | **92,468 B** | +776 B (eight 96 B slots and their state) |
| free SRAM | 19,704 B | **18,928 B** | −776 B (10,736 B over the 8 KiB reserve) |
| `dsp_hash` | 198 cases | **199 cases** | §8 |
| `make test` | 126 ok, 1 skip | **all green** (the counts grow with the new cases) | — |
| CPU1's stack | 1,244 B of 2,560 | 1,244 B of 2,560 | — |

## 8. The gates, and what moved

| gate | result |
|---|---|
| `hybrid_render.sh check`, `synth_pcm.sh check` | **bit-identical** in every task |
| `dsp_hash` | **198 → 199**, one case re-shaped and nothing else moved: `preset grand / grand` (one preset, its own partner) became `preset grand / nylon` and `preset nylon / grand`; 0 differ, 0 gone |
| `band_test` | 9 header cases + 14: the generated payload's guitar by identity 2, the entry's `rec_len` against the record's own, identity 1 answered 0, and each bound refused |
| `hybrid_test` | 195 → 206: a set parses once, a hit calls no hook, a refusal is remembered, `hyb_band_forget` re-parses, and the identity-1/out-of-range path keeps the old order |
| `hybrid_cal_test` | the piano rebuilt byte-identical through the set spec; guitar's record, attacks, fixture and size |
| `install_contract`, `flash_map`, `res_test` | the payload's length is this build's, not 16: `FM1B_RES_LEN` from the generated header, or `gen_band.py`'s own output; `flash_map` checks the directory's arithmetic and each entry's bounds |
| `synth_test`, `factory_test`, `dump_test`, `undo_deep.xy` | the two-preset list: E1's two names and hi 1, grand 1 of 2, the dump's T8 line matching factory #2 exactly, and undo_deep's panel taps bounded rather than counted (its claim — three undos restore E1 0 and tone 50 — is now asserted exactly) |
| `make test`, `make check` | green; `base/` untouched (`make test-base` not run) |
| `probe_engine_editing_size.py` | exit 0; 130,296 B free flash, 10,736 B above the reserve (its limits moved to this build's figures) |

## 9. Deviations from the design and the plan

| # | what the design or plan said | what the work did, and why |
|---|---|---|
| D1 | the boot log names the set count (`band: N sets OK`) | the target is freestanding with no formatter: the log keeps Phase 1's `band: region OK` and a self-test line (`band: sets OK` / `band: a set is missing - reinstall`) carries the verdict, without a hand-rolled digit writer |
| D2 | the payload-length fixes were Task 7's | they are Task 4's: the payload stopped being 16 B there, and three tests hardcoded it (`res_test.c`, `install_contract_test.py`, `flash_map_test.py`) — a task must leave the suite green |
| D3 | `dsp_hash` moves for the guitar preset's lines | it also re-shapes the partner rule's case: the table's rule (seven places back, wrapped) over two presets is the other one, so the self-pair became two cross-pairs — one case becomes two, and that is the only move |
| D4 | the design's §6.2 table (attacks at 90.3 / 70.7 / 70.0 ms) | the calibrated attacks are 90.3 / 80 / 80: `attack_ms`'s 80 ms floor binds above E2, so the whole set is 3,662 B rather than the table's 3,591 B — still one sector. The design's table is corrected in place |
| D5 | the plan's `undo_deep` expectation | the three undos are still exact; the panel taps after them are bounded (`<50`, `<48`), because how many of the three land depends on the screen the randomize left behind, which the two-preset list changed |
| D6 | (not named) | `hybrid_spike.analyse`'s windows scale to a short recording, and `floor()` takes the same windows: a plucked source under 2.5 s crashed the analyser (round 11's C6, and E5 here) |
| D7 | guitar at 3 zones, <= 4 KB, one sector | **six zones, 7,828 B, two sectors.** The first listening round refused the three-zone set (11 of 17 rows artificial) and the measured error halves at six; the 4 KB one-sector target was the umbrella's proof that a set is cheap, and it was met before the ears spoke. 9 % of the region's payload, and the band still has 82 KB |
| D8 | the page plays the set the firmware plays | round 1's page rendered the *spike's* tail (`hybrid_spike.render`), which differs from the record's own by up to ~5 dB because `hybrid_cal.build` refines each partial's last stage from the recording past 2.5 s and the spike's analysis does not. Round 2's page renders `hybrid_cal.render_record` over the committed record: what the FM-1 plays |

## 10. Still open

- **The recording's noise bed** (§5): round 2's four marks were the source, not the set, and the set is preferred in
  each of them. That is the right outcome for a hybrid, and it is also a character question for later: a player who
  *wants* the session dust on a nylon guitar has no way to ask for it yet (a noise bed is a tail-model feature the
  design does not have — the piano's rounds dropped beds as "too much").
- **The install, and the device's own resolve cost** (§4): both need the unit and the owner's go-ahead. The install
  must be preceded by a backup, and the region change is build-tied: a unit upgrading keeps whatever the payload's one
  sector does not cover — the 21 sectors a sampler build left are still there, unread and unerased (Phase 1's §4).
- **Guitar at 4 zones**: if the ears ask for a fourth (the extremes' stretch is the one thing three zones cannot make
  even), the set grows to ≈ 4.8 KB, two sectors. The budget allows it; the target was 4 KB.
- **The second listening round** is done (§5): six zones, no row accusing the set.
- **The band's next sets** (upright bass, strings, electric piano, brass, flute, a mallet, a pad): each is one row in
  `tools/band_sets.py`, one calibration with its listening round, one preset — and the region's remaining room is
  ≈ 86 KB of payload, about twenty sets of this size before the relocation question is live.
- **The piano's re-cut** stays deferred (its own placeholder): guitar's presence does not change its 9,942 B.
- **The emulator's note-start measurement** (§4) was not taken: this environment has no emcc. The instruction counts
  above are a host measurement, and the design says a host number does not settle a device budget.
