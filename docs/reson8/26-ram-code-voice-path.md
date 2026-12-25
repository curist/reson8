# 26 — The rest of the hot audio path in RAM: what was left, what it measured

**Status:** record, 2026-11-17. Three placements were built, installed on unit 2 and measured against the same
sixteen-voice acceptance case; **the master's chain is in the firmware** (commit `b6d3e56`), the other two are
rejected on their numbers. Everything here is measured on the unit except where it says otherwise.

**What was asked**: "moving the hot voice loop and engine kernels into `PLAT_RAM_CODE` and
re-running `measure_load.sh`", after SLOOP 3's 32 voices. The loop and the kernels were already in RAM; this page
was written to scope what was left, and then the three candidates were tried.

---

## 1. The record, first: the per-sample voice path is already in RAM

The `PLAT_RAM_CODE` route (`base/include/plat.h:20-33`, `.app_ram`, closed under calls, `base/tools/ramcode.py`) is
fm1-base's *app* mechanism and no DSP unit here uses it. What is used is the IR pass (`app/fm1.toml:31` →
`tools/size_fns.py`), which places named functions in `.c1_text.dsp` inside `.ram_text`, copied to RAM at boot, and
writes no source changes (`tools/size_fns.py:258-294`).

In RAM at the experiment's baseline (build `00BE3624`), by `llvm-nm -S app/build/loom.elf`:

| in RAM | bytes | when it runs |
|---|---:|---|
| `synth_render_on` (with `voice_samples`, `voice_subblock`, the filter/output loops inlined) | 13,012 | per voice per stretch, both cores |
| `eng_run` (every engine's sample loop) | 2,126 | per sub-block (16 samples) per voice |
| `hyb_seg` (felt's per-sample segments) | 6,958 | per stretch per felt voice |
| `hyb_render_at` | 150 | per felt voice per stretch |
| platform: the flash driver, the second core's loop | ~6,142 | — |
| **RAM code, total** | **28,388** | build report's `RAM code` figure |

Its measured win (`tools/size_fns.py:96-99`, on the unit, 2026-10-24): a song's mean load 57 → 50 %, its slowest
block 88 → 76 %.

## 2. What was left in the flash, and how often it runs

Sizes from the same ELF; the rate is what decides whether a placement can pay, because only code that runs per
sample is competing with the voice path for the XIP cache.

| function | bytes | rate | 16-voice share (measured) |
|---|---:|---|---:|
| `master_process` (groups, pump, EQ, colour, comp/limiter; callees inlined) | 3,272 | **every sample of the bus, every block** | **master 6.8 %**, worst block 7.5 |
| `drumline_render_mask` (the kit's per-sample render) | 17,826 | per sample, per kit voice | not exercised by the acceptance case (`drum` 0.86 there) |
| `char_bus` (the kit's character bus) | 2,422 | per sample on the kit's summed pair — **but returns at once unless the project turns the kit's character on** (`synth.c:1671-1681`; no factory kit sets `TP_CTYPE`, `build/gen/kits.h`) | 0 |
| `seq_advance` | 13,958 | once a block, core 0 | seq 3.5-6.3 |
| `synth_prepare` | 2,796 | once a stretch | prep 2.5-5.9 |
| `voice_chunk` + `char_coefs` (the per-chunk set-up) | 6,494 + 4,214 | per voice per chunk | **chunk 4.2** |
| `start` (a kit hit's set-up) | 11,206 | per hit | — |
| `fx_process_lag` (the effects, core 2) | 13,404 | once a stretch, beside core 0 | fx 0.0 in this case (its time hides) |
| `meng_run`, `smp_play`, `voice_steal`, `tap_voice`, `scope_take` | 368, 352, 110, 170, 146 | per chunk / per sample on a sample voice / per steal | — |

## 3. The budget, as it actually is

`ram_layout = "packed"` (`app/fm1.toml:35`): RAM code, `.data`, `.bss` and the pool share one region,
`0x01C00000..0x01C74000`, with 8 KiB kept spare (`base/device/app_packed.ld:26`, `base/tools/build.py:1331-1348`).

| | baseline `00BE3624` | the firmware now |
|---|---:|---:|
| the region | 475,136 | 475,136 |
| RAM code | 28,388 | 33,216 |
| .data+.bss | 92,996 | 93,000 |
| pool | 333,616 | 333,616 |
| used | 455,000 | 459,832 |
| free | 20,136 | 15,304 |
| **usable for more RAM code** (free less the 8 KiB) | **11,944** | **7,112** |

Two corrections to the intuition that started this page, both verified in the tree: **WiFi is off and free, not
blocked** (absent from `app/fm1.toml`, excluded with `ble = true`, `build.py:231-234`; a WiFi build would *take* RAM
and is allowed only a 2 KiB reserve, `build.py:1331`), and **`ramtext_extra` is not the lever** (refused with the
packed layout, `build.py:1055-1059`).

**The first version of this page quoted 23,872 B usable.** That was `build/gate-build.log`'s build `BE057564`, which
predates the sixteen-voice arena; the arena took 8,192 B of pool and 3,884 B of `.bss`, so the real figure at the
baseline was 11,944 B and it is 7,112 B now. A proposal written against 23,872 B would have overspent by 2×.

## 4. What a placement costs: measured, not estimated

Inlining is the cost, not the function. `ram_place` always-inlines a placed function's same-file callees unless they
are named in `RAM_FAR` (`size_fns.py:258-271`), so the RAM growth is the closure:

| what moves | RAM growth | free after (of which 8,192 is the reserve) |
|---|---:|---:|
| `voice_chunk` + `meng_run` + `voice_steal` + `tap_voice` + `scope_take` (the first sketch of stage 1) | +12,260 | 7,880 — **refused**, 312 B under the reserve |
| `voice_chunk` + `meng_run`, with `char_coefs`/`eng_chunk`/`char_prep` left in the flash | +6,108 | 14,024 |
| `char_bus` + `char_coefs` | +6,636 | 13,480 |
| `master_process` (its EQ/colour/comp callees inlined) | +4,828 | 15,304 |
| `synth_prepare` | +4,156 | 15,976 |
| `hy_run` + `meng_run` + `smp_play` | +4,636 | 15,496 |
| `char_bus` + `char_coefs` + `master_process` | +11,464 | 8,648 (456 B of margin: not a budget) |
| `drumline_render_mask` + `start` | ≈+40,000 (the `.pool` overflows by 20,280 B) | — |
| `seq_advance` | the build refuses: `branch target out of range` — the pass's unity-side rewrite iterates the units in `RAM_FAR` (`size_fns.py:333-336`), so a unit it doesn't know needs
  more than a name in a list | — |

## 5. The three that were tried

Same protocol each time: `tools/measure_load.sh --only sixteen` (the acceptance case; it builds its own project by
taps, so both builds play the same notes) with `tools/perf_read.py --every 5` sampling the same window. Unit 2, its
own boots. **`FM1B_BUILD` does not cover `tools/size_fns.py`** (`base/tools/build.py:1462-1472` hashes `app/`,
`base/device`, `base/include`, `base/bsp/chip` only), so every build here reports `00BE3624` and the A/B has to be
labelled by hand — a crash record cannot tell them apart.

| sixteen-voice case | baseline (28,388) | A: per-chunk set-up (36,924) | B: master + char_bus (35,648) | **B1: master only (33,216)** |
|---|---:|---:|---:|---:|
| usable over the reserve | 11,944 | 3,368 | 4,680 | **7,112** |
| idle load (no voice at all) | 20.0 | 19.0 | 17.0 | 18.0 |
| `all` (perf window medians) | 62.5 | 61.0 | 57.9 | 59.5 |
| `master` | 6.8 | 6.8 | 4.7 | **4.6** |
| worst block's `master` (120 / 180) | 7.5 / 7.2 | 7.0 | 4.4 / 4.7 | 4.7 / 4.3 |
| `chunk` | 4.2 | **3.7** | 4.0 | 4.1 |
| `hybrid` | 81.0 | 80.9 | 77.1 | 79.6 |
| sixteen @120 bpm | 65.5 | 64.0 | 61.0, 62.5 | 62.5, 63.0 |
| sixteen @180 bpm | 66.0 | 65.5 | 64.0 | 64.0 |
| peaks 120 / 180 | 81 / 82 | 80 / 79 | 71 / 73 | 72–76 / 74 |
| 16 held, guard trips, dropouts | ✓ 0 0 | ✓ 0 0 | ✓ 0 0 | ✓ 0 0 |

**What the numbers say.**

- **The master's chain is the one that pays, and it pays where it should.** `master` 6.8 → 4.6, its worst block
  7.5/7.2 → 4.7/4.3, and the idle load 20 → 18 — the cleanest reading available, because with no voice sounding only
  the master's per-sample chain is left. Confirmed in two independently built packages (B and B1).
- **Only ~2.2 points of the total movement is attributable to it.** `all` moved 1.5–4.6 points across the builds,
  but A — which touched nothing on the always-on path — moved it 1.5, so ±2 is the layout lottery. Peaks falling
  81/82 → 72–76 is the same lottery; deadlines did not move (0 trips, 0 drops, 0 steals).
- **The per-chunk set-up (A) does not pay.** `chunk` 4.2 → 3.7 is 0.5 of a 4.2-point stage — 12 %, not the two
  thirds this page first predicted. The first version derived ~9 % of a block from `synth.c:205-208`'s
  "~2,700 of ~4,100 cycles", but that comment measures **what the 2026-11-04 quick path skips** (the summary's own
  record: "chunk work 5.0-6.7 → 1.7-3.0 % per six voices", `docs/superpowers/plans/2026-11-04-engine-cost-vbs.md:83-86`).
  The fetch cost was already taken; what is left is arithmetic, and RAM code does not make arithmetic faster.
- **The kit's character bus does not pay either, and costs bytes.** It is a no-op in every default project, so
  keeping it (B, +2,432 B over B1) measured nothing. It is back in the flash, where a project that turns the kit's
  character on pays one pointer call per block.
- **8,536 B for A, 4,828 B for B1**, and the units are still short of a voice: one hybrid voice is 5–6 points
  (`its voices: … v0 5.0 … v7 9.5` in the acceptance output). B1 is ~2 points, i.e. a third of a voice.

## 6. What is in the firmware now (`b6d3e56`)

`master_process` and its inlined callees run from `.c1_text.dsp`, at 4,828 B of RAM code (33,216 total) and 7,112 B
of usable budget left. `.ram_text` closure, the 64-bit multiplies, CPU1's stack (1,700 B of 2,560) and `boot_pack`
are unchanged, `make test` passes, and the unit's log after the install reads `no crash recorded`,
`clock boot sys 02`, `rails boot 0B 1B now 0B 1B x0`, `power boot FB 44 A5 C0 fix 0`. Reverting it is one edit in
`tools/size_fns.py` (`RAM_DSP = []`).

## 7. What is left, and what it would take to know

- **The kit's per-sample render**, 17,826 B — the largest hot body in the flash, and the only per-sample one left.
  It does not fit (≈+40,000 B inlined; the pool overflows by 20,280 B alone). A partial placement (its inner loop
  only, cold callees left behind) is the shape that could fit, and a kit-heavy fixture is the measurement the
  acceptance case cannot give: at `drum` 0.86 there is no kit to measure.
- **`synth_prepare`** (+4,156 B) fits the 7,112 B and runs once a stretch: cheap to try, though §2 says its cost is
  arithmetic rather than fetch.
- **`fx_process_lag`** stays where it is: it runs on core 2 beside core 0's sequencer, and LOOM measured that
  arrangement better than RAM (2026-10-23, `size_fns.py:85-87`).
- **`seq_advance`** needs pass work before it can even be built (§4), and runs once a block.

## 8. Method notes worth keeping

- **`chunk` is `voice_chunk` alone**, from `tc` in `synth_render_on` (`synth.c:2503-2523, 2552-2553`), and
  `perf_read.py` prints it as the **sum of both cores** (`perf_read.py:185-191`). It does not cover `meng_run`,
  `tap_voice` or `scope_take`, and neither `synth0` nor `synth1` should be expected to fall by its amount.
- **`measure_load.sh` can report fewer voices than it played.** `release-all` occasionally loses a key's frame, and
  a key that stays down sounds nothing on its next press: three of five runs with the master in RAM read 12–13
  voices in the last read, with *lower* load and 0 steals, and every re-run held 16/16. Re-run a tempo before
  calling it a regression.
- **One paired run is not evidence.** A's phantom 1.5 and B-vs-B1's phantom 1.6 are the same magnitude as the real
  effect being chased; the stage that was moved is the only place to look for attribution.
- **Use the idle load** for anything on the always-on path: it is voice-independent and moved 20.0 → 18.0 while
  `all` moved by an amount that layout noise can produce.

## 9. Provenance

- Baseline `00BE3624` and the landed `b6d3e56`: `build/gate-build.log` and the build report (`RAM code`, `.data+.bss`,
  `pool`, `free`, `boot_pack`, the stack line).
- `llvm-nm -S app/build/loom.elf` (toolchain `build/pi32v2-llvm-23.1.5-5`) — every address and size in §1, §2, §4.
- `tools/size_fns.py` — the pass, the selection, the alwaysinline closure, the 2026-10-24 measured win, the
  2026-10-23 and 2026-11-03/07 decisions that put the master, the kit's render and the note starts back in the flash.
- `tools/measure_load.sh`, `tools/perf_read.py`, `base/tools/fm1_remote.py log` — the measurements, each with its own
  header for its contract; `build/measure_load.csv` holds the labelled rows.
- `app/dsp/synth.c:205-208` and `docs/superpowers/plans/2026-11-04-engine-cost-vbs.md:83-86` — what the ~2,700 of
  ~4,100 cycles actually measured.
- The three packages' build reports and measurement output are local (`build/exp/ramcode/`, gitignored); the
  branches `experiment/ramcode-a` and `-b` were the experiment's scaffolding and are gone, their conclusions here.
