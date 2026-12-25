<!-- SPDX-License-Identifier: MPL-2.0 -->
# Swappable RAM code: pay for what is used

**The opening record of a programme, 2026-12-18: a survey, nothing built or changed.** It reads `main` at `35deb885`,
the ELF in `app/build` (RAM code 39,664 B, the same as build `5EF882C9`'s log, `build/gate-jet/A/build.log:69`) and
landing 6's three gate builds. Figures come from `llvm-nm -S` and the build logs; a figure marked *estimate* was worked
out, not measured. Each landing it leaves gets its own design and plan under `docs/superpowers/` when its turn comes.

## Why

**The owner's question (2026-12-18):** "Many of our optimisations rely on RAM code. Could we pay for what we actually
use — make the RAM swappable, holding only the code for what's in use?" The model is AUDIO TO: USB audio and Bluetooth
audio are never on together, and only the one in use holds memory.

**The trigger** is landing 6's jet (the phaser's new style). Placed in RAM (candidate R) it adds 3,192 B of RAM code:
39,664 → 42,856 B, free SRAM 11,872 → 8,664 B, with 2,048 B kept spare (`build/gate-jet/A/build.log:69`,
`build/gate-jet/R/build.log:69`). Most songs never use it. Record 70's rule prices RAM code as permanent: a kernel pays
its bytes in every project, whether or not that project plays it.

**What the survey finds, in short.** AUDIO TO swaps buffers, not code. Even so, the code base already carries most of
what a swappable code region needs: every call into RAM code goes through a writable pointer, the kernels read as
position-independent, the guard can widen its code window at run time, and AUDIO TO's two-block handover gives a
proven way to take memory back from the audio path. About 18.9 KB of today's 39.7 KB of RAM code runs only when a project
or setting asks for it. The form that fits is a **RAM code cache with the flash as fallback**: each kernel stays
callable from the flash, the main loop copies a project's kernels into a fixed region and turns their pointers to the
copy, and a kernel is evicted by turning its pointers back and waiting two blocks. The audio path then never waits on a
swap. The cost is flash: about 40 % more for each kernel moved, and the slot is short.

## Where things stand

### AUDIO TO: what it swaps

AUDIO TO swaps **data buffers, not code**. One block of 17,728 B lives in the pool
(`app/bt.c:215`, `audio_blk[AUDIO_BLK] PLAT_POOL`). That size is Bluetooth's packet queue and reception ring, the larger
of the two users (`app/bt.c:15-18`); USB's ten-channel ring is 15,360 B. The block is lent either to Bluetooth
(`BTA(mem)(audio_blk)`, `app/bt.c:341`) or to USB (`plat_usb_audio_mem(audio_blk)`, `app/bt.c:350`), never to both.
The build turns this on with `bt_audio_mem = "app"` and `usb_audio_mem = "app"` (`app/fm1.toml:17-18`).

The swap belongs to **the main loop**: `audio_poll`, one step each frame, never blocking (`app/bt.c:266-355`). It moves
the block one owner at a time:

- Taking it back from USB: with interrupts off, then the arbiter waits until `app_blocks` has moved by two, so a render
  already under way finishes on the block it started with (`app/bt.c:303-315`).
- Taking it back from Bluetooth: once the radio is off and `plat_bta_mem(0)` says it has let go (`app/bt.c:325-337`).

This is safe because every user of the ring is an interrupt on core 0. Core 1 writes only `c2_trk`
([59](59-sram-corners.md) §2). It landed on 2026-12-01 (`a7b1ddf4`, `57872b16`, `17102b27`,
`9e0a12c2`; 59 §2) and freed 15,312 B.

**The code stays.** Bluetooth's SBC analysis filter, `SbcAnalysisFilter8` (1,650 B, `sbc_ram = true`,
`app/fm1.toml:21`), stays in RAM whichever of FM-1, BT and USB is chosen. AUDIO TO is the precedent for *who* may take
memory back from the audio path and *when* (the main loop, after two blocks). It is not a code swap.

### RAM code today: how it is placed

- **Selection.** `tools/size_fns.py`'s IR pass places the functions named in `RAM_SETS` in section `.c1_text.dsp`
  (`:127-192`). `ram_place` inlines a placed function's same-file callees unless `RAM_FAR` names them (`:359-394`), so
  the size that counts is the closure (record 70).
- **Calls across.** Every call between the flash and the RAM, either way, is rewritten by `far_calls` into a load of a
  **writable global** `@far.<callee>` (or `@farx.`) followed by an indirect call (`:329-356`). Placement therefore needs no
  source change, and the pointer can be repointed at run time. This is the main thing a swap can build on.
- **Linking.** With `ram_layout = "packed"` (`app/fm1.toml:44`), `.ram_text` is the first part of one SRAM region:
  `_rt_start`, then the platform's RAM code, then `.c1_text*` between `_c1_start` and `_c1_end`, then the app's
  `.app_ram` (`base/device/app_packed.ld:45-49`). `.data`, `.bss` and the pool follow it in the same budget.
- **Boot.** `boot_pack = "upkr"` (`app/fm1.toml:31`) stores `.ram_text` and `.data` packed in the image
  (`base/tools/build.py:1679-1690`). `fm1_cstart` unpacks them with the decoder's tables in the pool, then clears the pool
  (`base/device/main_fm1.c:2099-2117, 2157-2167`). Build A: 40,504 B packed into 24,320 B, a ratio of 0.60
  (`build/gate-jet/A/build.log:68`).
- **Guards.** The PC guard allows instruction fetch in the XIP window and in `_rt_start.._rt_end` only
  (`base/bsp/chip/fm1_guard.h:79-86`). `fm1_guard_pc_extend(hi)` widens the RAM window up to `hi`. It exists for code
  loaded at run time, and plat exposes it as `plat_code_window`, written for fm1-ripple's plug-ins copied into the pool
  (`fm1_guard.h:90-101`, `base/include/plat.h:1000-1003`, `base/device/plat_fm1.c:613`).
- **Core 1.** `.c1_text` is left out of the check that RAM code calls nothing in the flash, because core 1 runs only
  while core 0 waits for it in the audio interrupt (`base/tools/build.py:348-351`).

**What is in RAM now** (39,664 B), grouped by when the code runs:

| Group | Functions (bytes) | Total | Runs |
|---|---|---:|---|
| Platform | `fl_erase_window_ram` 1,630, `fl_prog_ram` 1,282, `fl_erase4k_ram` 1,096, `fl_jedec_ram` 802, `fl_read_ram` 522, `fl_uid_ram` 346, the two clock routines 276, `fm1_rf_burst_run` 32, `fm1_cpu1_main` 154 | 6,140 | must run while the flash is busy, or is core 1's loop: **never swappable** |
| Voice path and master | `voice_render` 9,132, `synth_bus_out` 1,330, `prepare_bus_gains` 576, the queue and join (`synth_take_voice`, `synth_join_*`, `synth_bus_begin`, `synth_vstat_clear`) 506, `master_process_core` 2,250, `master_tail1` 468, `mst_log2` + `mst_db2lin` 246 | 14,508 | every block, every project: **always resident** |
| Slot helpers | `slot_dry` 24, `slot_hold_mix` 106 | 130 | any slot at a rest mix |
| Master tape | `wow_run` 586, `char_tape_whole` 270 | 856 | only where a tape is placed |
| Riser | `fx_riser` 1,062 | 1,062 | called every block (`app/engine.c:3273`); does work only in a song slot with RISE or TAIL |
| felt (`EG_HYBRID`) | `hyb_seg` 8,584, `hyb_render_at` 150 | 8,734 | only on a track whose engine is felt |
| KNOT (h1) | `knot_render` 3,116 | 3,116 | only on an h1 track set to KNOT. No song on unit 1 plays it (record 70, the 2026-12-10 row) |
| KOI (h1) | `koi_render` 3,316, `koi_sin_turns` 152 | 3,468 | only on an h1 track set to KOI |
| SBC | `SbcAnalysisFilter8` 1,650 | 1,650 | only while AUDIO TO is BT and streaming |
| *(candidate)* jet | `jet` and its closure | *3,192* | only on a phaser with the jet style |

**Conditional RAM code: 18,886 B today** (tape, riser, felt, KNOT, KOI, SBC), 48 % of the total. With jet it would be
22,078 B. Record 70's ledger gives what each one buys: KNOT 1.05 points/KB, KOI 0.68, the tape path 0.95, the riser 0.53,
SBC 0.71–0.80 while streaming (0.27 on the means). Each figure is measured **on a song that uses the kernel**, so it says
nothing about the projects that don't. felt's share of the 2026-10-24 voice-path move (mean 57 → 50 %) was never
measured on its own ([26](26-ram-code-voice-path.md) §1).

### What is exclusive, and what is only rare

- **Settings that exclude each other:** only SBC. AUDIO TO is BT, USB or FM-1, so SBC's 1,650 B is idle under USB or
  FM-1. Unit 1 runs AUDIO TO = BT, so it would gain nothing.
- **Per track, not exclusive:** the engines and instruments. A project's eight tracks can use felt, KNOT, KOI and a
  phaser with jet all at once. **No two of the kernels above are mutually exclusive across a project**, so a single
  overlay slot shared by "one engine at a time" does not fit.
- **What a project uses changes only at known points:**
  - The h1 instrument is X1. It takes no lock, no automation and no recorded motion (`app/dsp/synth.h:219-224`), so it
    changes only by a knob, a preset or a load.
  - A voice takes its instrument at its note and keeps it to its end (`h1_sync`, `app/dsp/synth.c:1058-1108`). **Old
    voices go on rendering the old instrument after X1 moves.** Eviction has to follow which voices are sounding, not the
    knob.
  - An effect pick reaches its slot through `sends_update` and the pool's per-block claims inside `engine_render`
    (`app/engine.c:3423-3426`).
- **The effects pool already does pay-for-use for data.** Each block every place claims its run of 2 KB blocks
  (`efx_place`, `app/dsp/efx.c:868-874`). A pick that does not fit is refused at the page (`efx_slot_fits`,
  `app/dsp/efx.c:830-841`; `eng_slot_fits`, `app/engine.c:164-169`). A place that finds no room passes dry
  (`app/dsp/efx.h:79-81`). The pool holds 66 blocks (`app/engine.c:93`).

### Are the kernels position-independent?

A first reading of the disassembly (`app/build/reson8.dis`) covered `knot_render`, `koi_render`, `hyb_seg`,
`voice_render`, `SbcAnalysisFilter8`, `fx_riser` and `master_process_core`:

- branches inside each body are PC-relative;
- none uses an indirect jump or a jump table;
- data and constants are loaded as 32-bit absolute immediates, which stay valid wherever the code sits;
- calls out of a body are indirect, through the `@far` globals;
- the only direct calls are `koi_render` → `koi_sin_turns` (three) and `master_process_core`'s three to its own
  out-of-line helpers. Both are PC-relative to a neighbour, so the pair must move together as one blob.

A body copied byte for byte to another address would therefore run, provided its blob is moved whole. **This was read
by pattern, not from relocations.** It is the spike's first gate.

## The options and how they weigh up

The swap must never happen inside the audio interrupt partway through a block, and core 1 must never be inside code
while that code is overwritten. Flash read speed (XIP throughput, and how long a copy of N KB takes) is **not recorded
anywhere in the docs**. The only XIP figures are load deltas: a kernel rendered from the flash costs its ledger figure,
e.g. KNOT +3 points on sixteen voices ([52](52-h1-ram-rule-2026-11-26.md)).

| Option | SRAM saved | Swap latency, and where | Flash | Complexity | Core 1 | Failure modes | Host test | Record 70 |
|---|---|---|---|---|---|---|---|---|
| **(a) Linker overlays**: several sets linked at one address, loaded from the flash on demand | the region less the union a project needs; nothing if a project needs them all, since none exclude each other | a pick waits for its load (track silent or dry meanwhile); at the pick, in the main loop | load images stored raw: boot_pack packs only `.ram_text` and `.data` | linker `OVERLAY` support in this ld unknown; every call into an overlay needs a "loaded?" check; equal addresses make a stale pointer run the wrong kernel silently | a swap must wait for core 1's job to end | the wrong kernel's bytes at a valid address: wrong sound or a crash, hard to diagnose | the policy only; the bytes only on the device or in fm1-emu | the region becomes the cost; per-kernel points/KB no longer apply |
| **(b) Per-project set at load**, no fallback | same as (a), with a cap; a project over the cap is refused or loses a kernel | at load (stopped: unknown whether load stops the transport) or at a pick; the track silent until loaded | packed load images could be unpacked at run time (UPKR; the boot needs 641 B of scratch, `02356478`'s message), so no growth | a new refusal for engine picks, beside the pool's for effects | as (a) | a pick refused for code room: a UX the owner has not seen | as (a) | as (a) |
| **(c) Fixed bundles by a setting**, AUDIO TO-style | SBC only: 1,650 B, and only off BT (nothing on unit 1) | at the setting's change, by the arbiter's two-block rule | as (b) | small: the AUDIO TO arbiter is the model | the arbiter's rule covers it | as AUDIO TO | the arbiter's scenarios (`ar_two_owners`, `app/bt.c:222`) | none |
| **(d) Status quo plus discipline**: rarely used kernels stay in the flash | KNOT (3,116) and jet (3,192) could leave or stay out now; felt, KOI and tape on a song census | none: no swap | jet in the flash is +1,044 B over R's packed copy (C 624,488 against R 623,444 B) | none | none | the songs that use them pay XIP load | — | add "how many songs use it" beside points/KB |
| **(e) Already half there** | — | — | — | the `@far` writable pointers (`size_fns.py:329-356`), `plat_code_window` (`plat.h:1000-1003`), the pool's claims and refusals (`efx.c:830-874`), AUDIO TO's two-block handover (`bt.c:266-315`), the h1 instrument table (`h1_inst.h:64`, `h1.c:6`), the boot's UPKR decoder (`main_fm1.c:2099-2117`) | — | — | — | — |
| **(f) RAM code cache with flash fallback**, built from (e) | conditional set less the region: with a 6–8 KB region, about 7–12 KB of the 18.9 KB (*estimate*; a project's own set decides what it gains) | **none on the audio path.** A kernel renders from the flash until its copy is ready (the main loop: a copy, then one pointer store each `@far` slot). Eviction: pointers back to the flash, wait two blocks (~11.6 ms), then reuse | each moved kernel raw in `.text` instead of packed in `.ram_text`: about +40 % of its size (*estimate*: 18.9 KB → about +7.6 KB; KNOT + KOI + jet about +3.9 KB) | moderate: kernels as contiguous `.text` blobs, a pointer table per kernel (every `@far.`/`@farx.` slot, plus h1's `render`, which is a direct address in a const table), a region inside the guard's window, a main-loop manager | the pointer store is one aligned word, so either core sees old or new, both valid. Eviction relies on core 1 running only inside core 0's audio interrupt (`build.py:348-351`): after two blocks no stale call remains | evicting too early runs overwritten code. Mitigated by the two-block rule, a trap fill of an evicted region in debug builds, and a host audit | the manager and the audit on the host (placement is invisible there); the bytes in fm1-emu (which models core 1: `--flaky-core1`, `../fm1-emu/README.md:114`) and on the unit | the ratio still says what is *eligible*; the region's size is the one SRAM line item, judged on the projects played |
| **(g) Code as a pool tenant**: (f) with the region taken from the effects pool | SRAM moves between effects and code with the project | as (f), and a code claim through `efx_slot_fits`'s refusal | as (f) | (f) plus `plat_code_window` over the pool (the guard's window then also covers `.data` and `.bss`) and claims of 2 KB blocks | as (f) | as (f), and a pool reset (`efx_gen`) must evict first | as (f) | as (f) |

**How they weigh up.**

- **(a) and (b) assume the kernels exclude each other, and they don't.** Without a fallback they turn every pick into
  either a wait or a refusal.
- **(c) is real only for SBC**, which is 1,650 B and saves nothing on the unit the owner plays.
- **(d) is free and should run alongside.** Jet can land in the flash under record 70 as it stands; whether KNOT stays in
  RAM is the owner's call.
- **(f) is the composable frame.** It keeps every kernel callable, so a pick never waits and nothing is refused, and the
  region's size is a single setting. It leads to (g) when the pool should share the room. Its price is flash, and the
  slot is short:
  - build A has 12,816 B free in its 630,716 B slot (617,900 B image; `app/fm1.toml` `app_end`);
  - build C, with jet in the flash, has 6,228 B free;
  - all 18.9 KB moved as blobs (about +7.6 KB, *estimate*) would not fit beside landing 6 unless the parked size work
    ([81](81-loom-v037-programme.md) "Parked") comes back.
  KNOT, KOI and jet first (about +3.9 KB, *estimate*) fit.

**First spike: (f), with KNOT, KOI and jet as its tenants.** The whole design rests on three things, and each can be
shown on these three kernels: the blobs are position-independent, the pointer swap holds on two cores, and the swap
costs the audio path nothing.

## The first spike's brief

**Question.** Can a kernel built into the flash be copied into a fixed RAM region at run time and called through its
existing far pointers, giving the same samples as today's RAM-linked build at the same load, with no fault on either
core while kernels are loaded and evicted under play?

**Builds** (a spike worktree off `main`; nothing merged):

1. **P (parent):** `main` as is.
2. **S (cache):**
   - `knot_render`, `koi_render` + `koi_sin_turns` and `jet` leave `RAM_SETS`.
   - Each is built as one contiguous `.text` blob with start and end symbols.
   - A table lists every `@far.`/`@farx.` slot that names each blob; h1's `render` goes through one of those slots, not
     the const table.
   - An 8 KB region is reserved at the end of `.ram_text` (inside the PC guard's window).
   - A main-loop manager loads the kernels a project's tracks use (h1 tracks' X1, phasers' style) at load and at a
     pick, evicts by the two-block rule, and keeps a kernel while any voice still sounds it.
   - A debug switch, `THRASH`, evicts and reloads every N blocks.
3. **F (flash):** the three kernels in the flash with no cache. This is record 70's flash figure, reused if a recent one
   exists.

**Gates.**

1. **Blob check, as a build lint.** Over the relocations (`ld -q`/`--emit-relocs`) or the disassembly: no PC-relative
   reference leaves a blob, and no jump table sits in one. It is shown failing on a blob that calls out directly.
2. **Host.** `make test`, `make check`, `dsp_hash` 0 differ (placement does not reach the host). A host test of the
   manager: a kernel in use is never evicted; an evicted slot is never called within two blocks (an audit counter, as
   `ar_two_owners`); a voice holding an old instrument keeps its kernel.
3. **fm1-emu.** S runs a KNOT + KOI + jet song with `THRASH` at N = 1, both cores: no fault and no guard trip.
4. **Unit 1, the quick-round routine.**
   - Sixteen voices of KNOT pure and of koi rain, and a jet song.
   - S with its kernels cached must match P within ε 0.2 of `aud all`. F must reproduce its ledger figure.
   - S under `THRASH` on the same song: guard 0, drops 0, no crash record.
   - The copy time of each kernel, read with `plat_ticks24`: µs per KB, and main-loop frames skipped.
5. **Sizes.** Image (flash spent), RAM code, free SRAM, against P.

**Report.** The blob check's result and anything it found, the load table P/S/F, the copy figures, the `THRASH`
outcome, flash and SRAM deltas, and a census of the owner's eight slots (which of felt, KNOT, KOI, tape, riser and jet
each plays). That census sets the region's size in the design.

## The landings it would leave

| # | What | Kind and gate | Status |
|---|---|---|---|
| S | **The spike** (above) | spike, off `main`; the five gates; one unit session | brief ready; waits on the owner |
| 1 | **The design and plan**: the region's size from the census, eligibility under record 70 (ratio and use), the eviction rule, (g) left open | record; owner's decisions on the open questions | after S |
| 2 | **The mechanism, no tenant**: `size_fns.py`'s cache sets, the blob lint in `make lint`, the region, the manager, the host audit | tooling + platform; bit-identical (`dsp_hash` 0 differ, image identical outside the new code), `make test`/`check`, fm1-emu `THRASH` | after 1 |
| 3 | **First tenants: KNOT, KOI, jet** (landing 6's jet placed here if the owner holds it for this) | audio path, bit-identical; unit A/B against the RAM-linked build, ε 0.2; free SRAM up by the three less the region | after 2 |
| 4 | **felt** (`hyb_seg` + `hyb_render_at`, 8,734 B) | audio path, bit-identical; its many far calls (`size_fns.py:163-164`) in the table; unit figure on a felt song; flash about +3.5 KB (*estimate*), so it may wait for the parked size work | after 3; slot room |
| 5 | **The tape path, the riser, SBC** (SBC's eligibility follows AUDIO TO, (c) inside (f)) | audio path; SBC is fm1-base code in `.ram_text`, so it needs a vendored change recorded under `docs/upstream/`; a Bluetooth streaming run | after 3 |
| 6 | **Record 70 amended**: what "RAM code" costs once the region exists; the ledger gains a column for whether each row is resident or cached | record | with 3 |
| 7 | **What the freed SRAM buys** (effects blocks, `EFX_NB`, or margin) | owner's decision; build-only | after 3 |
| 8 | **Optional (g)**: the region taken from the effects pool | design pass first | after 7 |

## Open questions for the owner

1. **A kernel rendered from the flash for the blocks its copy takes**, against silence or dry until it is loaded. (f)
   assumes the flash. On a busy song this is a short load peak at the pick.
2. **Flash for SRAM.** Each kernel moved costs about 40 % more flash (*estimate*) in a slot with 12.8 KB free today and
   6.2 KB after landing 6 in the flash. Is felt's step worth bringing the parked size work forward?
3. **The region's size**, and what happens when a project needs more than it holds: the rest from the flash (graceful,
   (f)'s default), or ranked by points/KB?
4. **Jet now.** Land it in the flash (d) and move it into the cache at landing 3, or hold landing 6's placement for
   this programme?
5. **KNOT**, which no song on unit 1 plays: out of RAM now under (d), or kept until the cache takes it?
6. **What the freed SRAM is for**: more effects blocks, or margin.

## Risks and unknowns not settled from the code

- **Position independence** was read from a pattern search of seven functions, not from relocations. A literal pool, a
  PC-relative load of a constant or a jump table in a later build would break a copied blob. The lint is the guard.
- **Instruction fetch from SRAM just written:** whether either core caches it (and so needs an invalidate) is not
  documented here. fm1-ripple's plug-ins show that run-time code works on this chip, but that code is not in this
  workspace.
- **XIP throughput and copy time** are unmeasured, so are the frames a felt-sized copy (8.6 KB) takes from the UI.
- **Pointers held across a block.** A local copy of a far pointer across blocks, or a future cache of `H1_INST[i]->render`,
  would defeat the two-block rule. The `@far` loads are volatile at every call (`size_fns.py:345-347`). h1 keeps an
  instrument index, not a pointer (`synth.c:1107`).
- **Project load while playing:** whether a load stops the transport was not checked. It decides whether a load-time
  swap can ever coincide with sound.
- **Tooling that reads RAM code:** the stack checks (`stack_depth.py`, `c1_stack.py`, CPU1's stack line,
  `build/gate-jet/A/build.log:82`) and `ramcode.py` see link-time sections. A blob in `.text` that core 1 runs from RAM
  must still count in CPU1's stack.
- **Code layout:** moving 7–19 KB between the flash and RAM shifts layout, which alone moves a build ~2 points. Only the
  stage a kernel feeds can be compared.
- **Flash slot:** the size work is parked while the slot has room ([81](81-loom-v037-programme.md)).
  This programme spends that room.
