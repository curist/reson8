# Engine subtraction record

Date: 2026-11-15. Owner decisions: `ROADMAP.md` ("Decided: sound lineup and packaging"), plan:
`../superpowers/plans/2026-11-15-engine-subtraction.md`.

## What the firmware keeps

| Engine | Number | Notes |
|---|---|---|
| `EG_HYBRID` | 12 | the hybrid piano; UI name *hybrid* (LOOM called it `felt`). Its voice lives in one of four `cn_mem` slots in `.pool` |
| `EG_DRUMLINE` | 8 | the kit; its keys' models are drumline's own |
| `EG_MIDI` | 9 | a track type, no synthesis |
| `EG_SAMPLE` | 6 | the sample engine (still user-facing until the packaging milestone) |
| `EG_SLICE` | 7 | the slice engine (ditto) |

`app/dsp/sample.c|h` stays as the codec: hybrid's attack decodes through `smp_one`, the kit's `DM_SAMPLE` model
through `smp_get`/`smp_get_far`/`smp_slots`/`smp_play`.

## What went

Removed engines: knit, rayon, jacquard, bellows, cane, voile, trio. Their numbers stay pinned in `synth.h` as
holes: `EG_NAME` is `"-"`, `EG_DEF` zeros, `eg_valid()` false, `sound_default`/`tp_info` fall back to the hybrid.
Nothing outside `EG_ORDER_EACH` (the one roster) is offered.

Removed with them: `app/dsp/{braids.h,trio.c,trio.h,meng_tab.c,meng_dsp.h}`, tools `gen_wavetables.py`,
`gen_meng.py`, the recipes for those engines, their unit tests and benches, and the `.xy` scenarios whose whole
subject was one of them (`jacquard_scan`, `osc2fine` — the latter tested knit's osc-2 fine tune).

Deleted together with the engines, because they existed only to read them: `ENGINES_V2/V3/V4`, `EG_RETIRED`
substitution, the preset engine marks, `migrate_old` and the pre-21 value conversions, the old preset/kit shapes
and their fixtures (see `07-open-decisions.md`: old formats are refused, not converted).

## Gates

- `tests/host/hybrid_render.sh check` — the engine alone, bit-identical.
- `tests/host/synth_pcm.sh check` — the engine through `synth.c`: the 4-slot cap, a steal, a pending reservation,
  a retrigger, the attack caches, both core ranges, sends/width, partition independence. Added in this work,
  because `hybrid_render` renders one standalone voice and cannot see the slot, cache or mix paths.
- `tests/host/dsp_hash.sh` — every retained engine/preset; re-baselined once, after the removed engines' cases
  went (469 case lines removed, none changed among the survivors).
- `tests/host/lineup_test.sh` — the numbers are pinned, the roster and `eg_valid` agree, holes are named `"-"`,
  and no hole falls back to a removed engine's sound or knobs.

## Measured

| | before | after |
|---|---|---|
| image | 547,712 B | 465,104 B |
| free SRAM | 8,928 B | 28,416 B |
| RAM code | 47,056 B | 29,616 B |
| `.data+.bss` | 92,064 B | 91,680 B |
| source | — | 84 files, +808 / −6,880 lines |

No CPU claim: `FLASH-BUDGET.md` shows gc-sections already collected unreferenced code, and the load profile has
not been re-measured on hardware.

## Decisions taken while subtracting

- **Slots stay 3072 B** (`CN_LEN`): with cane gone the four slots are the hybrid's alone, but shrinking them to
  `hyb_voice_t` (2048 B) is a separate, measured change. The move of `cn_slot_t`/`cn_mem` into `synth.c` carries
  `_Alignas(8)` and a `_Static_assert(sizeof(hyb_voice_t) <= sizeof(cn_slot_t))`, so the layout assumption is
  checked, not commented.
- **Capacity tests rewritten, not retargeted.** The 16-voice pool/steal assertions and `felt_cap`'s shared-slot
  arithmetic described an instrument that no longer exists: the hybrid has four slots, so they now assert the
  retained cap. The coverage lost is the global 16-voice allocator's behaviour with many synth voices — it can
  no longer be reached by construction.
- **Fixtures retargeted by role, expectations re-derived.** `undo_levels`/`undo_deep` turn E2 (a continuous knob)
  instead of E1 (the hybrid's E1 is a discrete set, not a number); `midicc` waits out the hybrid's longer
  release; `usbtracks` lowers T1 so T2 owns a clear share of the master (its pan test needs >1 dB);
  `demo_cmds`/`usbtracks` use retained presets; `projects` records what RANDOMIZE PRESETS now yields for its
  roles. Every re-derived number was read from a run, then re-run to confirm stability.

## Known debt

- `cn_` names (`cn_mem`, `cn_slot_t`, `cn_slot_eng`, `cn_find`, …) are cane's leftovers for what is now the
  hybrid's slot pool. Left as-is deliberately: renaming touches the hybrid's storage, `hybrid.h`'s assertion and
  the profile. Do it when the hybrid's voice layout is next opened.
- During the subtraction, cane and voile's *own* `dsp_hash` cases rendered differently from the pre-change
  reference while their source (`braids.h`, `sha1`-identical), parameters and per-voice prep state were
  identical; the difference looked like a sub-block phase offset. It was not pursued because those two engines
  were deleted in the same milestone, and the surviving engines' cases were byte-identical throughout. The
  evidence is in the plan's review notes.
