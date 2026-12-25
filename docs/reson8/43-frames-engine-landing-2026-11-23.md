<!-- SPDX-License-Identifier: MPL-2.0 -->
# 43 — frames, engine 6: the landing, its numbers, and what is not measured yet

Record, 2026-11-23. **Landed, and unit 1 runs it** (`FM-1_1000`, `LOOM_BUILD 0xBAA87F1F` / `FM1B_BUILD 9E72EF1D`, image 518,244 B — the 66-preset
pass's image, §9). Design:
the landing's design; plan
its plan. Branch `frames-engine`, from `main` `4e32f62f` — 29
commits, every task reviewed and the fix rounds with them; **not merged into `main`** at the time of writing. The
install and the soak belong to the workspace memo (`../AGENTS.md`, `../FM1-HISTORY.md`), not here; the provenance
(this is a port, and from where) is `docs/upstream/SYNC.md`'s round of 2026-11-23.

## 1. What shipped

| piece | what it is |
|---|---|
| `app/dsp/frames.h` | engine 6's kernel, header-only and `static inline`, **our LOOM fork's `wt_prep` / `wt_chunk` / `wt_run`** (`fm1-loom` `rated-320` `83f206e`) with its four declared adaptations and the fork's Sub-page branch lifted whole into `wt_sub`; the per-sample state is a `wt_t` (13 floats, 52 B) in the voice's own block (`vx[NVOICE][VOICE_EXTRA]`, `wt_sync` on `osc_sync`), the per-chunk coefficients stay in `cfg_t.ex[0..14]` |
| the roster | `EG_FRAMES = 6` **appended**, `NENGINE = 7`, `EG_NAME` `"frames"`, `EG_KNOB` `{table, scan, bend, ripple}`, `EG_DEF` `{0, 40, 0, 0}`, `E_GLIDE` `0xE` (scan, bend and ripple glide; the table steps), and `eg_meng` with the look-ahead the fork gives jacquard too |
| the panel | Engine: the four knobs and **upstream's `pic_wave`** — the table's sixteen frames stacked front to back and faint, the scanned one bright at its place, bent about the warp point and pushed by the ripple; the bright frame follows **the sounding voice** through the MOD VIEW seam, not the knob, and its tuple is published under a sequence number (table, scan, bend, ripple, and whether a frames voice is there at all). Sub (`P_SUB`, EDIT's fourth page): the scan envelope, drawn by the fork's `draw_frames_env` |
| the tables | `tools/gen_wavetables.py` from the fork (`LEVELS = [(40, 256)]`), its output tracked at `build/gen/wavetables.h`: 9 tables × 16 frames × 256 int8 = **36,864 B**, `tables.sha256` (`8695e877…f80603`) over the decoded bytes |
| the presets | eleven (upstream's own for the engine), §5 — and the fork's eighteen more in the same day's preset pass, so the engine ships all 29 it has, §9 |
| the gates | `tests/host/frames_ref/` (the fork frozen at `83f206e`: 24 kernel cases and 5 lifetime sequences, byte-goldens) and `tests/host/frames_match.c` (this tree's kernel and roster against them); `tests/scenarios/frames.xy` and `frames_reset.xy` with the picture read by `fbdump` bytes (`tests/host/frames_pic_test.py`); the old-reader test on `6e8db7d9` |
| the measurement plumbing | `XY_BENCH`'s two rows through `synth_bench_frames` (`bench.c` may not include the tables: `WT` is one external definition); `BENCH_NAME` 40 in the reply, so the long row's name survives; `--port` on `tools/hw_bench.py` and `tools/perf_read.py`; `frames` in `measure_load.sh`'s `SOUND16` |
| the words | `words.tsv`'s `jacquard → jack ard` line goes with the engine's name (`frames` is an ordinary word, no entry, and `words.allow` untouched); `ann_words.h` points at `343beac1a6.json` now |
| the manual | `docs/MANUAL.md` is the **imported LOOM-8 manual**, and its wavetable row was already jacquard's, so this **renames** it rather than adding a second wavetable engine: `| frames | table, scan, bend, ripple | 11 |` (29 after the pass, §9), the section `### Frames and bellows` with its two new images, the lists that named jacquard, and the Sub table's row. The rewrite is still milestone 6's (§8) |
| the screenshots | `tools/manual_screens.xy` repaired (§8): it ran a preset that no longer exists (`preset 3 ribbon`) and two lines that still wrote engine numbers (`param 3 0 6`, `param 3 0 7`), so it **exited 2 before the landing** and its last engine shots could not be taken; the frames pages are shot as `engine_frames.png` and `engine_frames_sub.png` |
| the licences | the two new PNGs and the tracked words JSON (`343beac1a6.json`) cannot carry an SPDX line, so each directory keeps a sidecar instead (`docs/img/FIXTURES.txt`, `app/web/words/FIXTURES.txt`): a generated-but-tracked file a generator requires keeping keeps its sidecar, not its deletion |

## 2. The kernel gate, and what it says

`sh tests/host/frames_ref.sh` → **24 cases and 5 lifetimes: the goldens regenerate byte for byte**, and
`sh tests/host/frames_match.sh` → **the same 24 rows through `app/dsp/frames.h`, byte for byte**, plus the roster's four
checks. Both run in `make test` (`ok frames-ref`, `ok frames-match`). The reference is the fork's own code,
copied at the pin, and its own `tests/host/wt_test.c` was run at the pin as the gate's **second opinion** (it compares
the same functions against a double-precision model of the read, so a transposition made identically in both copies
cannot hide); its result line — `all wavetable level checks passed`, worst sample 6.9e-08 against the model — is kept
in `tests/host/frames_ref/SOURCES.txt` with the command that produced it.

What the gate is for, stated plainly: a difference between our kernel and the fork's is a difference in what the engine
**sounds** like, and the five lifetime sequences (`cold`, `reuse`, `cross`, `steal`, `mono`) are there because a
23-sample-long kernel call cannot exercise a reused slot, a stolen tail or a queued note — and the review of that step
found a real bug of exactly that shape: a queued mono retrigger overwrote a pending cold start, so the block was never
cleared and the scan envelope did not fire on that note. Fixed in the port, not in the frozen copy.

The integration gate beside it: `synth_test`'s frames cases (a lock on `scan`, the scan LFO and the glide, release,
mono and legato, a same-engine and a cross-engine steal, an idle slot's reuse, uneven call sizes, and ahead on and off
giving the same samples), 17 checks in all.

## 3. The suites and their counts

| what | result |
|---|---|
| `make test` | **all pass**: 167 `ok`, one skip (`emu`, no `emcc` on the `PATH` this run), no failure — `frames-ref`, `frames-tables`, `frames-match`, `scenario-frames`, `scenario-frames_reset` and `frames-pic` among them |
| `make test-base` | **99** |
| `dsp_hash` | **469 cases**: the **392 before this landing, byte-identical** (0 differ, 0 gone), **+48** engine rows (Task 3, 440 keyed before save), **+11** preset rows (Task 6, 451) and **+18** preset rows (the pass, §9, 469). Additions-only by key at every checkpoint, `new 0` at each |
| `factory_test` (the preset gate, `tools/preset_gate.py`) | **48 factory presets** (37 + 11), the whole first-37 prefix frozen. Against the recorded baseline: **5 dry overs, 16 `(preset, rule)` pairs over 12 presets, `new 0`** — the eleven add none. After the preset pass, **66**: the same 5 and the same 16, `new 0` again (§9) |
| the kernel gate | §2: 24 + 24 byte-equal, 5 lifetimes |
| the compatibility test | this build's project (a frames track) and user preset are **refused** by the pre-frames reader (`6e8db7d9`), which hides the user preset; the same store's hybrid project and preset are its controls |
| the layout sweep | every page of every engine, no finding |

## 4. What it costs in the image and in RAM

| | `main` before (`D6A42986`) | this landing (`97AF30DC`) |
|---|---:|---:|
| image | 473,384 B | **517,268 B** (**+43,884 B**) |
| of which the tables | — | 36,864 B |
| free in the app slot (581,564 B) | 108,180 B | **64,296 B** |
| free SRAM | 26,064 B | **25,856 B** (−208 B) |
| CPU1 stack | — | 1,124 / 2,560 B |
| package | — | 661,012 B |

Read it as it is: **36,864 B of the growth is the nine tables**, and the remaining ~7,020 B is the kernel and its call
sites, the picture, the scan envelope's page and the eleven presets. The 66-preset image the unit runs now is
**518,240 B**, +972 B over the landing's, §9. The **−208 B of SRAM** is the per-engine arrays
that grow with `NENGINE` (`synth_prof[2][NENGINE+1]`, `eknob`'s rows, `lparam`, the probe build's `synth_vprof`) and
the engine's own statics; the per-voice block costs **no new arena**, because the extras row (960 B × 16 voices) was
already there. Nothing is reduced by this change: not source, not flash, not RAM, not runtime efficiency.

**The images, by the commit that made them.** Each was rebuilt and compared byte for byte with the restore copy below;
all four packages match.

| tree at | `FM1B_BUILD` | image | restore copy |
|---|---|---:|---|
| `main` `4e32f62f` (the MOD VIEW build, before this branch) | `D6A42986` | 473,384 B | `landing-D6A42986.fwsc` |
| `df1f71a0` (the landing's own code) | `97AF30DC` | 517,268 B | `landing-97AF30DC.fwsc` |
| `02fc8fc7` (the landing's docs commit: 48 presets) | `911527BA` | 517,268 B | `landing-911527BA-48presets.fwsc` |
| HEAD `88f57fe2` (the preset pass: 66 presets) | `911527BA` | 518,240 B | `landing-911527BA-66presets.fwsc` |

The build number moved at `789d7b91`, through `app/dsp/frames.h` (its bench linkage), not at the words edit: Task 8's
`jacquard` removal does not reach the firmware, because `base/tools/build.py:1475-1485` hashes no `.tsv`.

## 5. The presets

Upstream's own eleven for the engine, rewritten in `tools/presets/frames.py` from the fork's `jacquard.py` (its first
eleven) — the sounds `jacquard` shipped, under this engine's name:

| preset | role | preset | role | preset | role |
|---|---|---|---|---|---|
| `frames` | keys (the engine's, and a new frames track's sound) | `octave pad` | pad | `nasal lead` | lead |
| `vowel pad` | pad | `spiral pad` | pad | `digi pluck` | pluck |
| `glass keys` | keys | `chip lead` | lead | | |
| `growl` | bass | `shimmer` | bell | | |
| `wobble` | bass | | | | |

These eleven went in with the landing (the factory at **48** = the 37 + these 11, `dsp_hash`'s partners `(k − 7) mod 48`
over its own zero-based indices, so the eleven paired with the presets at 30..40: `frames` with `wave lead`, …), and the
fork's **eighteen more followed in the same day's preset pass** (§9): the engine ships all **29** the fork has and the
factory is **66**.

**One disclosed deviation:** `glass keys` shipped at **volume 127, sustain 30** — the fork's sustain, and only the
volume moved. The gate measures it at **−40.6 dBFS**: the recipe as copied measured −43.7 and the fork's 106/30 −40.6,
so the volume is what the preset was always played at and the sustain is not. `RANDOMIZE PRESETS` draws from the
engine's roles now; **a new project's curated bands do not gain a frames slot** by this change — that is a listening
decision of its own.

## 6. The device

Unit 1 (`FM-1_1000`), the shipping image, sixteen voices at 120 bpm, `tools/measure_load.sh --only sixteen`. The
figures below were taken on build `97AF30DC`; the unit now runs `911527BA` at 518,240 B, the 66-preset pass's image
(§9; `911527BA` first appears at `02fc8fc7`, where the image was still 517,268 B and the build number came from
`789d7b91` through `app/dsp/frames.h` — the words edit reaches no firmware, `base/tools/build.py:1475-1485` excludes
`.tsv`), and a restore copy of each is in `build/restore/`.
Two runs of the frames case (the first read 15 voices held — a lost key press, not the engine; the second, 16):

| sound | load, taken on | peak | 20 s window | voices | guard | dropouts | steals | per voice |
|---|---:|---:|---|---:|---:|---:|---:|---|
| `frames` (its own preset) | **48.0 %** (reads 47/49/47/49) | 57 % | 47 % / 50 % | 16 | 0 | 0 | 0 | 4.1–4.6 |
| `pm` (e-piano), the same way | **48.0 %** | 58 % | 48 % / 51 % | 16 | 0 | 0 | 0 | 3.6–4.0 |
| `hybrid` (`grand`), the same way | **58.0 %** (reads 57/55/59/60) | 70 % | 57 % / 62 % | 16 | 0 | 0 | 0 | 5.3–7.7 settled (10.0 on the first voice) |

So frames lands **beside PM**: the same 48.0 % on the whole budget, a peak one point lower (57 % against 58 %) and a
slightly higher share per voice (4.1–4.6 against 3.6–4.0). The session song's `aud all` read `2667/3338 2630/3292`
during the frames run; no `main` baseline was taken on the same unit this time, so that is a number and not a
comparison.

**The heaviest engine here is the hybrid, and this landing did not change that.** Measured the same way on the same
build, the hybrid's sixteen voices read **58.0 %** with a **70 %** peak (one read saw 12 voices mid-settle — its stabs
are 4 steps with a 10 s release — while the 20 s window held 16); its per-voice share settles at 5.3–7.7, above
frames' 4.1–4.6. That is the sample-playback engine's streaming and cache behaviour, not arithmetic: the first voice
reads 10.0 and the rest settle once the material is warm. The bench figures in the table above (`frames` 4.4 against
`pm` 3.7) and the ticks table's own note (`34`: PM 20.9 measured, jacquard 21.3 converted from a *six-voice* run on an
older voice path) are not directly comparable across workloads; the same-run columns here are. The headroom question
this raises is the hybrid's, and it is older than this landing.

**The bench, host and device, in their own units:** the host reports `frames still` **55.7** and
`frames scan+ripple at the note's rate` **109.9 instructions a sample**; the device reports minima **6.41 / 14.38
ticks a sample** and medians **7.13 / 15.11**, with the row's share of the frame at **1.18 %** still and **2.64 %**
scanning with ripple at the note's rate, beside lofi's `p1` 0.88 % and the two-pole filter's 5.23 %. The two are not
the same measure — `app/samples.c:171-202` returns elapsed ticks and a sample count, and `tools/hw_bench.py:69-80`
joins in the host's instruction counts — so no equality is claimed. That the row measures the inlined kernel is the
disassembly's: the wrapper has no call, and `dsp_bench.o` references `synth_bench_frames`, not `wt_*`. The 37-character
name arrives whole over USB (`BENCH_NAME` 40 against `NAME_LEN` 12, part 7's frame asserted at 70 B of 320), and
`hw_bench.py` joined it to the host row. The `XY_BENCH=1` image was flashed for the read and the shipping image put
back the same session.

**The install**, backed up first (`build/backups/20261123T115111.467709Z`, and `…T120333.632844Z` from the run's own
flash), then the log's checks: `no crash recorded`; `rails boot 0B 1B now 0B 1B x0`; `power boot FB 44 A5 C0 fix 0`
(the update's soft reset); `clock boot sys 02` with PLL1 off; `instruments: OK`. No clock and no rail is set by the
app; the bootloader's rails stand.

## 7. What is not measured, and what a reader should not take from §4 or §6

- **No device instruction count.** The device reports ticks a sample (§6: 6.41 / 14.38 minima, 7.13 / 15.11
  medians); its instruction count is not measured, and §6's 55.7 and 109.9 are the **host's** instructions a sample.
- **The picture's redraw cost is not a time.** The page's `pic_f` is an animation counter, and no cycle count around
  `pic_wave`'s hash-miss path was taken either. What is known is that it draws only when what it draws moves (the
  table, the frame, bend, ripple and the ripple's own clock), and that ordinary use did not trip the load guard —
  which is not a budget.
- **`XY_VPROF` was not built**, and the per-engine split is therefore not measured: part 7's reply has been over
  capacity since lofi's landing (`60 > 57` at six engines, `70 > 57` at seven, and 358 B against `rp.b`'s 320), and its
  repair is its own item in [the to-do](TODO.md). The per-engine cost comes from part 1 (`synth_prof`), which every
  build carries.
- **The ear, heard after this record was first written** ([44](44-frames-acceptance-2026-11-23.md) §5): the `A = B`
  control passed, the fork's own scan-envelope patch was heard as **no difference** against our port, and pulse, PM and
  lofi were each heard as **different, both kept**. What was first written as "no ear" here:
- **No ear then.** The blind round (`frames` against a pulse pad, PM and lofi on the same phrase, plus a scan-envelope patch
  against the fork's own render) is Task 9 of the plan and has not been marked. Nothing here says the sound earns its
  place; §6 says what it costs next to the dearest voice here.
- **No soak.** No 30-minute session, no ten power cycles, no BLE MIDI central keyboard on this build.
- **High-note aliasing is not fixed by this port.** One pitch level, as the fork ships it: the tables are band-limited
  to forty harmonics (no gross aliasing below about C6) and above that the read aliases a little. The five levels are a
  recorded lever — 71,424 B of tables, +34,560 B over one.
- **16 voices is the case, not a limit claim.** Eight frames tracks would crowd the pool; the look-ahead comes with
  `eg_meng` and no per-engine admission policy was added.

## 8. The manual and its screenshots

`docs/MANUAL.md` is the imported LOOM-8 manual: its preamble says the engine list is still LOOM-8's and the rewrite is
milestone 6. Its engines table already carried the wavetable engine, so this landing **renames** — `jacquard` → `frames`,
29 presets → 11 — rather than adding a second wavetable engine beside it, and the section's prose is LOOM's with the
name and the one claim this build cannot make (`from about C5 up they sound a little less bright`, which was the five
levels') replaced by what it does. `grep -n jacquard docs/MANUAL.md` is empty.

**The screenshot script was broken before this landing, and is repaired here.** `tools/manual_screens.xy` ran
`preset 3 ribbon` (no such preset since the subtraction), so the simulator printed `demo: no preset "ribbon"` and the
script **exited 2** at that line — and two steps above it wrote an engine number straight into a track
(`param 3 0 6`, `param 3 0 7`), which now means frames and a hole: the sample and slice pages can no longer be shot, and
the script was producing a frames page under `sample_engine.png`. The repair is the minimum: the dead shots and the two
number writes are gone, with the reason beside them, and the frames pages are shot where jacquard's was
(`preset 3 spiral_pad`, the preset its old caption named) as `engine_frames.png`, plus its Sub page as
`engine_frames_sub.png` with the scan envelope on a curve a note walks (`scan env 50%`, `attack 32 ms`, `decay 160 ms`,
`up`).

The run: `app/build/host/reson8_host tools/manual_screens.xy build/manual` → **exit 0**, 40 shots, the two new ones
`engine_frames.png` and `engine_frames_sub.png` (173,118 B each at the panel's own size). The manual's images are
`docs/img/screen-engine-frames.png` (27,571 B) and `docs/img/screen-engine-frames-sub.png` (16,022 B), at twice the
size and nearest-neighbour, as `tools/gen_screens.sh` makes them. **The other images are left as the import left them**:
the engines they show are holes here, and regenerating the rest is the manual rewrite's step, not this landing's.

The gate is now explicit, because `make docs-check` did not read the manual at all: `tools/check_docs.py` checks
`docs/MANUAL.md` with the rest, reads its `<img src>` as well as its Markdown links, and refuses a target that is
missing **or empty** (a zero-byte PNG is not a screenshot). Both controls were run: a renamed image and an emptied one
each fail the check by name, and the restored tree passes.

## 9. The fork's eighteen further recipes, shipped (the preset pass)

The fork has eighteen more `jacquard` presets, tuned on LOOM's tree; the landing left them out as candidates for a pass
of their own and **the pass ran the same day**. `tools/presets/frames.py` now carries all 29, transcribed from
`83f206e:tools/presets/jacquard.py` value for value. Six came from the fork's 2026-10-28 listening round — **`throat
bass`, `throat stab`, `radio`, `robot vox`, `nasal brass`, `sitar`** — and twelve from its 2026-10-29 round of the scan
envelope, the part of this engine that is ours: **`vowel pluck`, `prime bell`, `fold punch`, `fib bloom`, `chirp zap`,
`wah lead`, `octave keys`, `soft square`, `yow`, `grit stab`, `grain pad`, `bent pluck`**. Every one of the twelve uses
`x` (`scan env`) non-zero and none of the first seventeen does, so the factory now sounds that part of the engine: the
gate's set comparison below is what proves they cost nothing on the rules the existing fifty-five answer.

The eighteen, in the fork's order, with the values it writes (its `jacquard.py` line, then table / scan / bend / ripple,
the volume, and `x` where it has one; the mode, LFO, character and sends are `frames.py`'s own and the fork's):

| preset | role | fork | table scan bend ripple | volume | x (scan env, attack, decay, direction) |
|---|---|---|---|---|---|
| `throat bass` | bass | :55 | vocal 50 30 45 | 127 (mono) | — |
| `throat stab` | stab | :59 | vocal 60 40 50 | **127**, the fork's 119 | — |
| `radio` | fx | :62 | chirp 60 50 90 | 127 | — |
| `robot vox` | voice | :66 | vocal 50 0 0 | 77 | — |
| `nasal brass` | brass | :70 | nasal 40 0 0 | 127 | — |
| `sitar` | pluck | :74 | nasal 80 60 70 | 127 | — |
| `vowel pluck` | pluck | :79 | vocal 0 0 0 | 127 | 90, 0, 60, up |
| `prime bell` | bell | :83 | glass 0 0 0 | 103 | 127, 0, 78, up |
| `fold punch` | bass | :85 | fold 8 0 0 | 93 (mono) | 70, 0, 55, up |
| `fib bloom` | pad | :88 | spiral 10 0 10 | 98 | 100, 105, 115, up |
| `chirp zap` | fx | :91 | chirp 0 0 0 | 127 (octave +1) | 127, 0, 50, up |
| `wah lead` | lead | :94 | nasal 10 0 0 | 122 (legato, glide 6) | 90, 50, 85, up |
| `octave keys` | keys | :97 | octaves 0 0 0 | 88 | 80, 70, 95, up |
| `soft square` | keys | :100 | shapes 127 0 0 | 77 | 127, 0, 82, down |
| `yow` | voice | :103 | vocal 127 0 0 | 109 (mono, glide 10) | 110, 40, 90, down |
| `grit stab` | stab | :106 | grit 30 0 0 | 80 | 80, 0, 70, up |
| `grain pad` | pad | :109 | grit 0 0 15 | 74 | 60, 112, 122, up |
| `bent pluck` | pluck | :112 | shapes 0 40 0 | 123 | 84, 0, 64, up |

- **The factory is 66** (37 + 11 + 18); `factory_test` pins the eighteen by name and index at **48..65** (the first
  thirty-seven stay frozen in `tests/fixtures/factory_prefix.ref`, the eleven at 37..47 unmoved) and checks that
  exactly the last twelve carry `TP_X1`.
- **`dsp_hash` is 469 rows** (451 + 18). The partner rule is "seven places back **when the row was added**", not
  "seven places back modulo the list's current length": a row's partner is fixed once written and a longer list never
  re-derives an older one. For k = 48..65 that is k − 7 = 41..58, all inside the list, so nothing wraps — `wobble` for
  `throat bass`, `octave pad` for `throat stab`, `spiral pad` for `radio`, `chip lead` for `robot vox`, `shimmer` for
  `nasal brass`, `nasal lead` for `sitar`, `digi pluck` for `vowel pluck`, and then each of the pass's last eleven
  (55..65) paired with one of its first eleven (48..58): `throat bass` for `prime bell`, … `chirp zap` for `bent
  pluck`. The 451 old rows are byte-identical: `0 differ or are gone, 0 new` once the fixture was saved.
- **One name is not the fork's:** the fork's `trumpet` (its `jacquard.py:70`, the NASAL table as a brass) ships as
  **`nasal brass`**, because this tree's preset 4 `trumpet` is the hybrid's held instrument (2026-11-19). Every value
  in it is the fork's; the rename is the only difference, and it is why a reader diffing `frames.py` against
  `jacquard.py` sees one name move.
- **One value is not the fork's:** `throat stab` ships at **volume 127**, not the fork's 119, on the same ground as
  `glass keys` — volume is the level's own knob and nothing else moved. At 119 the preset measured **−46.1 dBFS** on
  the gate's level rule, whose band for a stab is −46..−36; 127 measures **−45.0 dBFS**, inside it.
- **The gate's set, before and after:** the baseline (the 37) is 16 failing `(preset, rule)` pairs and 5 recorded dry
  overs; the 66's run is **the same 16 and the same 5** — `new 0`, `not failing now 0`. Comparing sets, not counts, so
  no new pair is masked by another going away. The renders' distance step ran before `preset_check.py` and exited 0
  for every one of the 66 (a missing distance skips TWIN), and no new preset joins the baseline's dry waivers.
- **The image is 518,240 B**, up **+972 B** (517,268): the device `PRESETS` symbol grew **0x840 → 0xb58** =
  **18 × 44 B** (`NTP_SOUND` = `TP_PLAYER` is 39 bytes, and `preset_t` pads its name pointer, 39 parameter bytes and
  role byte to 44), and nothing else in the image moved. The recipes are hashed into `LOOM_BUILD` (`tools/gen_build.py` names
  `tools/presets/*.py`) but *not* into `build_id()`, the number `make build` prints and `make info` shows (`base/tools/
  build.py` hashes the app's and platform's C sources), so this image and the 48-preset one both say **`911527BA`**:
  the crash record's number cannot tell them apart, and the image size is what does.
- The docs moved with it: `docs/MANUAL.md`'s engine table (`| frames | table, scan, bend, ripple | 29 |`), this record
  (§5, §9, the interfaces table) and `docs/reson8/TODO.md`'s landing entry. Nothing else names the count.

## 10. The way back

| what | where |
|---|---|
| unit 1 before this landing (`D6A42986`, the MOD VIEW build, `main` `4e32f62f`) | `build/restore/landing-D6A42986.fwsc` |
| the landing's own image (`97AF30DC`, `df1f71a0`) | `build/restore/landing-97AF30DC.fwsc` |
| the 48-preset image (`911527BA`, `02fc8fc7`, 517,268 B) | `build/restore/landing-911527BA-48presets.fwsc` |
| the 66-preset image, this one (`911527BA`, `88f57fe2`, 518,240 B) | `build/restore/landing-911527BA-66presets.fwsc` |
| unit 1's data, before the first install | `build/backups/20261123T115111.467709Z` |
| its data at the first `make flash` (the `97AF30DC` image) | `build/backups/20261123T120333.632844Z` |
| its data before the 48-preset image | `build/backups/20261123T125627.926632Z` |
| its data before the 66-preset image | `build/backups/20261123T131855.395767Z` |

Going back is the first row (`landing-D6A42986.fwsc`) and the first backup
(`20261123T115111.467709Z`). The store needs no conversion: `PROJ_FORMAT` is 1 on both sides and no
parameter id was added — an older firmware **refuses** a project carrying engine 6 (and hides its user presets) rather
than half-reading it, which is the rule every engine addition has followed and what the old-reader test pins.
