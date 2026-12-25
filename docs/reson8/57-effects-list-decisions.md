<!-- SPDX-License-Identifier: MPL-2.0 -->
# 57 · The one effects list: the decisions and what each costs

Companion to [56 · the effects list](56-effects-list.md). 56 says what shipped; this says what was *decided* while it
was built, why, and what each decision costs if it was wrong. Every entry is a ruling taken inside the task loop (the
ledger `.superpowers/sdd/2026-11-29-one-effects-list/progress.md` holds the fuller argument, with the measurements), in
the order taken. Read it as the list of things that are arguable: anything here can be reversed with rework, and the
"costs" line is what that rework would be.

## The plan, before any code

1. **The plan's mechanical defects were fixed before execution** (`535cfe7f`): `FX_DLY_LEN` was named upside down in
   three places, every task's commands used `ONLY=<name>` and `tests/run_tests.sh` had no such filter, and `efx` was
   missing from the host loop. *Costs:* a plan revision before the first line of code.
2. **The landing has its own branch, `landing-2-effects-list`,** with `main` reset to the commit before it. *Costs:* a
   branch to merge, and a history that reads as one landing rather than as `main`'s daily line.
3. **The pool's storage is handed in, not declared** (`efx_pool_set(mem, nb)`; `EFX_MAX` 80 sizes the masks, `EFX_NB`
   is measured at Task 6). A 71-block array cannot exist beside the old statics (`fx_mem`, the delay pair, `rv2_line`
   = 121,856 B) and the link would fail. *Costs:* a two-phase allocation and a pool count that is a measured constant.
4. **`TP_*` ids for Insert 2 and the reverb's mode are appended after `TP_RUP`**, per the enum's append-only rule, so
   every index a saved project holds stays where it was. *Costs:* a longer `trk_t` stride (11 B × 3 arrays).
5. **A refused pick keeps the memory rule** the spec states: the effect stays picked, keeps the run it holds, and is
   not re-cleared on its way back. *Costs:* a run kept that the named effect cannot use until the next pick.

## Part A — the track bus

6. **The level leaves the voice; the pan stays in it.** The spec sent both out of `cfg_t.gl/gr`, but the pan is not a
   track-only value (performance pan, the LFO/lock offset, a per-voice key pan for hybrid X3 and pulse E4, recomputed
   per chunk) and upstream keeps it per voice. *Costs:* a slot page whose pan law is the voice's, not the bus's.
7. **The two cores' halves are joined before the level and the send taps** (upstream's bus, without upstream's split
   pairs). The two cores cannot be separated — voices come off one shared queue. *Costs:* a track renders whole on one
   core; measured on the demos at +1.7–3.5 points on the first core, no drops, and upstream's `bus_sp` (~16–32 KB) is
   the lever if any project ever trips the guard because of it.
8. **Single-voice bit-exactness is abandoned for 1e-6 plus a −140 dBFS floor.** Moving the level out of the voice
   reassociates one ULP, unavoidably. *Costs:* `dsp_hash` re-baselined with the reason stated ("every case moves at ULP
   level, more where a track has several voices or a send").
9. **No split bus in this landing.** *Costs:* the same as 7; it is the same decision seen from the RAM side.
10. **The 0-differ set is "multi-voice tracks plus every send case",** and the floor test (`bus_floor_test`) gets its own
    registered target because a test nothing runs cannot fail. *Costs:* a reference re-baselined where the taps moved.
11. **`−125.41 dBFS` is accepted as rounding for a whole render** (the dry-gain ramp inside the sum, ~9 float ULP at
    0.5), with the settled stretches at −141 dBFS as corroboration. *Costs:* a reference saved on a magnitude claim;
    the record states both numbers so the claim can be re-measured.
12. **`engine_slot_test` includes `engine.c`** rather than extending `split_bench`, which links no `engine.c` and is not
    in `make test`. *Costs:* a heavier harness that fails loudly if `engine.c` ever grows a `main`.

## The catalog, the pool, the runner (Task 1–3)

13. **The catalog adopts upstream's `efx_info_t` exactly** — `word[7]` (three knobs, four SEL extras), `def`, `kind`,
    `xdef`, the `EFG_*` groups, `"-"` for an empty knob, 0 for an absent extra; the mix is the page's fourth knob and
    not a table entry. *Costs:* a page that must read the table rather than keep its own words.
14. **`efx_knob_word(ef, mode, k)` exists so the reverb's knobs can change name with its mode** — the plate says
    "motion" where the SPU modes and lush say "decay". *Costs:* one more indirection where the page draws a knob.
15. **`SEND_DB 8.0` for the send column only**, derived and printed every run (a wet-only floor ≈1.5 dB plus the lag's
    0.7 dB ≈ 2.2 dB systematic over a worst 6.9); the slot column stays at 6 dB and the reverb's sizes at 10. The
    alternative — a per-row derived limit — hides which rule applies; leaving rows printed makes a red test everyone
    learns to ignore. *Costs:* a wider limit than the slot's, permanently, on one column.
16. **`DL_WARP`'s rate bound came in with this landing** (reversing an earlier "not now"): the 1.01 s line doubles the
    distance a time step drags the read position, and Task 3b had built the send column that the earlier ruling waited
    for. *Costs:* a tempo change now glides the read position (~123 ms) instead of stepping it.
17. **The delay's fine shows a plain percentage.** A signed "% of centre" was in the first draft and dropped: its
    condition tested `SL_K1` (the TIME knob) where the fine is `SL_X1`, and nothing pins a signed display.
    *Costs:* one extra reads less informatively.
18. **The pool's count is 66, not the plan's ~71**, and the spec's *fallback* sentence is what ships: the default send
    pair (45 blocks) plus a track's 1/4D (23) is 2 short. `8b5d76e`'s stack cut is the named lever. *Costs:* a project
    with the longest sends cannot also hold a track's 1/4D — it says NO MEMORY and plays dry.

## The places and the character (Task 4–5)

19. **A slot's states live at the head of its run (upstream's `efx_big_t`), so a slot is ~216 B, not 1,856 B.**
    Sixteen 1,856 B slots would have cost more than the pool could spare. *Costs:* `efx_need` sizes a run in bytes and
    the pool's arithmetic is less obvious to read.
20. **The character's five level-dependent types moved to the track's bus** (upstream's stage), a designed audible
    change: a chord saturates as a chord. The owner waived the listening round ("louder is a bonus to me anyway").
    *Costs:* a driven track can gain ~+15 dB and nobody listened first; the record says so rather than claiming a
    listen.
21. **A `voice` entry (ring, tape) runs per voice and is skipped on the bus.** *Costs:* two effects are special-cased
    wherever a slot is placed.
22. *(Superseded by landing 8: a kit's character is the slot runner's; [66](66-kit-slots.md).)* **`char_bus` keeps a caller-supplied mix** rather than owning a ramp, which is what lets the kit's ladder
    (`dl_char`) fade one stage per track. *Costs:* the kit's fade is quantised by the 32-frame cell grid (see 30).
23. *(Superseded by landing 8: the kit's Insert 1 sheds per slot with the ladder; [66](66-kit-slots.md).)* **A kit's Insert 1 is shed with the ladder** (the spec says *the tracks'* Insert 1; a driven kit would otherwise be
    the one track the ladder cannot relieve). *Costs:* a kit's character ramps group-wide rather than per kit.

## The store (Task 8)

24. **`CT_SLOT` is a derived carrier and its *absence* is the single key for the whole v1 → v2 conversion** (the stride,
    the pick's namespace, the reverb's mode, the delay's TIME), with the version bump keeping its separate job (an older
    firmware refusing a v2 store). The project's own rule is "keyed on the section that carries the new one being
    absent, never on the version". *Costs:* a redundant section in every save and a converter whose trigger is a
    section's presence.
25. **A presets object converts by its version alone** — it carries no FX pick (`user_preset_t` = `par[NTP_SOUND]`),
    so the spec's "its `FXT_*` picks map row for row" was wrong. *Costs:* nothing; the spec was amended.
26. **`TP_FXMODE` is appended** rather than packing the reverb's mode into the pick's byte. *Costs:* one byte a project.

## The page and the ladder (Task 9–10)

27. **The list marks a row the pool would refuse as "no memory" and refuses it, rather than omitting it** (upstream
    `1482b9e`): the player sees what they cannot have and why. *Costs:* a list with dimmed rows.
28. **A pick is a hand edit**, so `slot_pick` raises `cc_hand` and the pick's CCs go out as a knob's would.
    *Costs:* extra CC traffic on one action.
29. **The `aux_knob` redirect exists for the state a *restore* can put back.** It was first deleted as untriggerable
    (my ruling, from panel probes), then restored when the host simulator's backup restore was shown to leave an FX
    track selected on its Engine page — hardware re-inits the UI after a restore, the simulator does not. *Costs:* a
    branch that exists for the harness's divergence, with `backup.xy` covering both of its faces.
30. *(Superseded by landing 8: no staircase on the runner's glide; [66](66-kit-slots.md).)* **A shed kit's character mix is a function of its absolute ramp position's 32-frame cell, and the cell edges are a
    staircase** (76/127 → 62/127 at position 224) — deferred. A per-sample mix needs `char_bus` to take a ramp, wider
    than the shed gate; the step is a 0.7 ms quantisation of the character's mix during a 10 ms fade, not a
    discontinuity in the signal. *Costs:* a possible zipper on a shed/release, audible only on the unit.

## The review, and the lanes

31. **Stop retrying the gpt lane on store and whole-branch diffs** (it was filtered three times; the last on 1.1 MB),
    and when the Claude lane is out of quota, run the gate as `crosscheck` passes split by concern and say so in the
    record. *Costs:* the branch gate is not one reviewer's prose; it is four narrower ones, and the record must name
    that.

## Deferred, with the reason each waits

- **The sends' own non-GLO pages cannot be opened from the panel** (pre-existing, `dd795b77`): their HP/LP reach the
  slot only by MIDI CC 74/75. Giving the sends a real filter page is a product decision for a later landing.
- **The host simulator's backup restore skips `app_ui_init()`**, so a restored state can hold a selection the device
  starts fresh from. A `base/` change; recorded, not worked around.
- **PRESETS' NO MEMORY was overwritten on screen by the following EFFECT message** — deferred in Task 9 as minor, then
  **fixed** in the review's wave (`say_no` after the pick, `expect msg` in `insert2.xy`).
- **A list row is resolved by its display name** rather than a carried id: a renamed or truncated row fails silently
  (the list stays open, no message). Cosmetic today; a real trap for the next rename.
- **`expect slot` accepts a numeric place past `NTRK`**, so a scenario can check track 4's Insert 1 while meaning track
  9. A test-instrument hole, no firmware path.
- **Free SRAM is 8,480 B, 288 B above the gate**, and the pool is 66 blocks; the next SRAM-hungry landing must know.
- **`split_bench` carries a copy of `split_at`** (production logic in a test), Part A's −125.4 dBFS whole-render
  difference has no in-tree test, `EFX_SMEAR_N` is unobservable in block counts, and the character path's end-of-piece
  flush has no test of its own (the gate judged a lint unnecessary).
- **The two-voice cap release is now the ladder's single step** (3 → 2 restores all voices). The ladder is the spec's;
  the release timing is the owner's ear.
