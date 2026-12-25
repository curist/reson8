<!-- SPDX-License-Identifier: MPL-2.0 -->
# 31 — The engine renumber: RESON-8's own numbers

**Status:** record, 2026-11-17. Executes the engine renumber design
by its plan, on branch `engine-renumber`. It comes before
landing PM and the pulse, which takes numbers 3 and 4.

## 1. What changed

| engine | before (LOOM's) | **now** |
|---|---|---|
| MIDI | 9 | **0** |
| kit (`EG_DRUMLINE`) | 8 | **1** |
| hybrid | 12 | **2** |

`NENGINE` is 3, and there are no holes: the nine numbers subtracted engines had left (knit, rayon, jacquard, bellows,
cane, voile, sample, slice, trio, and `EG_RETIRED`) are gone from the enum and from every per-engine table (`EG_NAME`,
`EG_KNOB`, `EG_DEF`, `E_GLIDE`, and the RAM ones built from them). `EG_ORDER_EACH`, the display order, is unchanged:
hybrid, kit, MIDI.

**The rule from now on** (`app/dsp/synth.h`): an engine number is permanent; a new engine takes the next; a removed one
leaves a hole. This renumber is the **one recorded exception** to format v1's "the numbering is frozen"
(format v1 design §2).

**A one-time closure, not a migration**. The firmware does not know the old numbers; the container
stays version 1; no conversion code or tool is kept. The one store that held old numbers was converted once, outside the
tree, and is recorded in the workspace memo, not here. An old project or backup on this build is refused (8, 9 and 12
are not engines now), never read as another engine; a renumbered project on an older build is refused the same way.
Only when an engine takes number 8 could an unconverted old file be misread, and none is kept.

## 2. The code the removed engines had left (`3ed5b34`)

Every branch below was reachable only for a number `eg_valid` refuses, so removing it changed no output:

- the slice engine: its note start, release, the every-4th refresh's term, its fills (`fill_slices`), its octave throw,
  its punch FX grouping (`is_slice`, `is_perc` → `is_drum`), its picture (`synth_slice_now`, `engine_slice_now`), and
  the conductor switch on picking it;
- rayon's second-page block in the voice's refresh;
- the sampler's modes (`SM_*`) and slice's counts (`sl_count`);
- the tests of slice behaviour (`seq_test`'s `slice-throws`) and the benches' cane, voile and sample rows.

## 3. The gates

| | before (`66e7604`) | after (`59812ea`) |
|---|---|---|
| `dsp_hash` | 200 cases | **200 cases, 0 differ**: only the labels `synth 12 …` → `synth 2 …` moved, every hash and energy the same |
| `synth_pcm`, `hybrid_render` | — | bit-identical |
| `make test` | 130 ok + 1 skip | 130 ok + 1 skip (`emu`, no Emscripten) |
| image | 452,872 B | **451,176 B** (−1,696) |
| RAM code | 31,080 B | 31,080 B |
| `.data+.bss` | 92,460 B | 91,780 B |
| free SRAM | 18,936 B | **19,616 B** (+680: the per-engine RAM tables at three rows) |

The tests moved with the numbers: an engine this firmware does not have is `NENGINE` or **200** in the tests (3 and 4
become PM's and the pulse's); `synth_test`'s calls that passed engine 0 to mean "a plain synth engine" (knit's old
number) pass the hybrid; the scenario scripts' instrument-track engine numbers moved 12/8/9 → 2/1/0, and the aux tracks'
FX types (`par12.0`) stayed. `tools/demos/busy_project.py` was left alone: its expected engines were holes before this
branch and no test runs it.

## 4. What is next

Landing PM and the pulse, with PM at 3 and the pulse at
4, from `main` once this branch has merged.

## 5. The engines' order (2026-12-24)

The numbers moved once more, so that vox comes after lofi and h1, whose instruments follow it in Band's list, is last:

| engine | container versions 1 and 2 | **version 3** |
|---|---|---|
| vox | 8 | **6** |
| frames | 6 | **7** |
| h1 | 7 | **8** |

One order still: the pickers, Band's list and the factory presets go by the numbers. This renumber has a converter, where
§1's had none: every old number is still an engine, so an unconverted project would open as another sound and say nothing.

- **The store:** `CT_VERSION` 2 to 3. A project's tracks and a user preset convert by their object's version when read
  (`synth.h` `eg_from_v2`); every save writes version 3. A user preset saved into a version 2 object converts the ones
  beside it in the same write. Backups hold the same objects, so an old one restores and converts.
- **Preset packs:** `PRESETS_FORMAT` 2 to 3; a pack of format 2 converts.
- **Going back:** a build before this one refuses a version 3 project (NEWER FORMAT, no slot). Restore a backup taken
  before the update.

`tests/fixtures/store_eg2.bin`, a store the build before wrote with a track of each engine and four user presets, reads
the same here (`store_migrate_test.py`). No sound moved: `dsp_hash`'s 1,167 cases keep their hashes, under the new numbers.
