# rated-320: the local fork of fm1-loom

> Historical: this describes the LOOM-8 fork RESON-8 was made from, not RESON-8. The engines it names (Melodee's among
> them) and its GPL-3.0 licence statement no longer apply; see [LICENSING.md](LICENSING.md).

`rated-320` is the branch the owner's FM-1s run. It is LOOM-8 (upstream `origin`, github.com/charlesvestal/fm1-loom)
built on the local fm1-base fork, which leaves the clock and core voltages as the bootloader set them (320 MHz, SYSVDD
1.26 V, VDC14 1.40 V). On top of that it carries its own features, cuts and memory layout, described below as they
stand now.

- **Rules:** no clock or supply code in LOOM, ever (`../AGENTS.md`, "Local fork policy"). Never push the branch or
  open upstream PRs unless the owner asks. Upstream changes are **ported**, not rebased or merged (below).
- **History is elsewhere:** installs and their logs are in `../FM1-HISTORY.md`; why something was decided is in the
  commit that did it and in `docs/superpowers/specs/` and `plans/`. This file's earlier form, a dated log, is in
  `git log -p -- RATED-320.md`.

## On the units

Unit 1 (F508) runs `b63303c`, from the `rated-320-hybrid` line merged here on 2026-11-13; unit 2 (0FD2) runs another
firmware. `../AGENTS.md` "The units now" is the authority
for which build each unit has; update it and `FM1-HISTORY.md` on every install.

## Planned: two packaged resource regions, no user sample bank (not built)

Option B of `docs/superpowers/specs/2026-11-13-resource-region-design.md`: every factory sound comes in the package,
and the user sample bank goes.

| Range | Now | Planned |
| --- | --- | --- |
| 0x93000..0x96FFF | bank window 2 (16 KB) | unused |
| 0x97000.. | pool, 42 sectors | pool, 36 sectors (`APP_STORE_POOL_OLD 42u`: the boot moves the tail in) |
| 0xBB000..0xDBFFF | bank window 0 + the pool's tail | region 1, 33 sectors: the breaks, felt's sets |
| 0xE5000..0xFBFFF | bank window 1 (92 KB) | region 2, 92 KB: the sampler palette |

It needs fm1-base `origin/main` merged (`c8e0599`: the package carries a region) and a second local felucca-bsp
commit (the loader writes a second region in `PLAT_XDATA1`; `../fm1-base/RATED-320.md`, "Planned: a second resource
region"). Phase 1 also ports upstream LOOM's delta (below), keeping its region machinery and skipping its content (909
cymbals, large type) and its map (pool 20, region 0xAB000). Goes with the bank: `app/samples.c` and the SysEx upload,
the samples page, `tools/loom_samples.py`, the backup's samples. Rollout on unit 1: the spec's §14.

## Building and the checkout

- `make setup` prepares a fresh clone or worktree (the submodules from the local forks, the LLVM toolchain).
- `make` builds `build/app/reson8.fwsc` (identity `FM-1_1000`) with the native pi32v2 LLVM toolchain; `make test` runs
  the suite; `make jieli` builds with JieLi's compiler in Docker; `make env` shows the paths. The Makefile sets
  `AC79_SDK`, `JIELI_TOOLCHAIN` and `PYTHON` from the workspace. Without them three tests fail on setup, not on code.
  A fresh checkout needs `sh tools/fetch_llvm_toolchain.sh` once (`docs/LLVM-2315.md`).
- `base` points at the local fm1-base fork by absolute path in `.gitmodules` (`$WORKSPACE/fm1-base`,
  branch `rated-320`); a relative URL would resolve to GitHub and lose the fork. The clone needs
  `git config protocol.file.allow always` before `git submodule update --init --recursive`.
- `base/bsp`'s URL is GitHub, which does not have the fork's BSP commit. Fetch it from the local fork:
  `git -C base/bsp fetch $WORKSPACE/fm1-base/bsp rated-320-ring`, then check out the pinned commit.
- Pins now: base fm1-base `eae87b3` (its 2026-11-15 merge of `c8e0599`), bsp `801b9c5` (upstream plus the
  soft-interrupt helpers, `fm1_irq_soft_pend` / `_clear`, which the output ring needs).

## What differs from upstream

### Platform and memory

- **Clock and power:** LOOM writes neither. fm1-base runs M-VAVE's power setup at start (`fm1_power_stock`: the 1.3 V
  DC-DC, VDDIO 3.2 V, the radio's regulator automatic), the policy's one exception: without it Bluetooth crashed in use
  at the rated rails. A healthy log reads `clock boot sys 02`, PLL1 off, `rails boot 0B 1B now 0B 1B x0`,
  `power boot FB 44 A5 C0 fix 0`.
- **Drawing strip:** `APP_CANVAS_PX` is 240 × 40, not 240 × 120 (`app/app.h`), which frees 38.4 KB of SRAM. Taller
  regions draw once per 40-row band (`app/gfx_loom.c` `gfx_bands`), so **a draw must be repeatable within a frame**:
  animations advance once per frame (`ui.frame`), never per call. The SEL list draws only the rows that changed into
  row-sized canvases; a scroll, a theme or a page change redraws it whole.
- **Code in RAM:** `synth_render_on` and `eng_run` (the voice loop and every engine's sample loop) run from RAM
  (`tools/size_fns.py` `RAM_SETS`). Everything else is in flash, including the kit render, note starts, master and
  colour, and SBC analysis. Calls across the RAM/flash line go through pointers rewritten in the IR (`RAM_FAR`,
  `far_calls`), so the DSP sources need no placement attributes. The build must print `.ram_text: ... no calls`.
- **Layout:** `ram_layout = "packed"`, `boot_pack = true`, `ble_diag = false`, UI and platform at `-Oz`, DSP and
  sequencer at `-O2`. No resource region (`APP_RES_SECTORS` 0): its sectors are the projects' pool.
- **Output ring:** `audio_ring = 2`. The app renders two blocks ahead of the audio DMA, so a slow block can borrow from
  quick ones, at +11.6 ms of output latency. The load guard knows about the ring (`app/engine.c` `engine_load`).
  The log's `ring` line shows the depth, the fewest blocks ready and any underruns.
- **USB audio:** ten channels at 44.1 kHz: the master on 1–2, tracks 1–8 on 3–10 at their levels, before pan and sends.
  The USB host port is on.

### Bluetooth

Bluetooth is fully on: the own stack (`ble_stack = "own"`, nothing of JieLi's linked), pairing, MIDI with a computer,
MIDI devices as central, and A2DP audio out. The A2DP packet queue lives in the pool (`bt_queue_pool`) and the SBC
encoder is built at `-O2`. Room was made by cutting noise, phys, the 909 models and kit, and Jacquard's extra pitch
levels. A unit coming from a no-Bluetooth build may have BT MIDI saved off: GLO > Setup > SEL > BT MIDI.

### Engines, kits and presets

- **Twelve engines, saved by number:** knit 0, rayon 1, jacquard 2, bellows 3, cane 4, voile 5, sample 6, slice 7,
  kit 8, midi 9, trio 11, felt 12. Number 10 is `EG_RETIRED` (cz's): a project that uses it is refused. trio (three
  oscillators and a filter) comes from Melodee (GPL-3.0-only, so the firmware as a whole is GPL-3.0-only). cz is
  parked on `rated-320-cz`; `tools/loom_drop_cz.py` makes a backup with cz tracks playable here.
- **felt** (`app/dsp/hybrid.c`): the hybrid piano — recorded attacks (`HYB1` sets, the builtin piano in the image) and
  a modelled tail of beating partials. Design and calibration: `docs/superpowers/specs/2026-11-12-hybrid-engine-design.md`;
  its CPU work: `docs/superpowers/plans/2026-11-13-felt-cpu.md`.
- **Removed:** acid, noise, phys, wheel, the 909 models and kit, the FM drum kit. Kits are upstream's plus **CR-78**
  (Melodee's, models 21..33, `app/dsp/dcr78.c`). The rules for adding one: a full track of an engine at most +27 load
  points over idle, a kit's peak in a busy beat at most +22.
- **Engine numbering in saved data** (`app/project.c`): projects carry a mark in settings `rsv[9]`, and the presets
  object in its format word. With no mark (upstream's numbering, acid at 10) or V2, a load renumbers: acid becomes
  knit's "acid", noise knit's "noise rise", phys a cane preset by its model, and 909 kit keys play the x model of their
  part. V3 (0xE3, bit 17) is that numbering before felt; V4 (0xE4, bit 18) is this one: felt appended at 12, nothing
  renumbered. Only a V4 project may use engine 12, and none may use 10. Any other unknown engine number refuses the
  project without wiping the slot. Saves write V4. Tests: `engines_v2.xy`, `engines_v3.xy`, `engines_v4.xy`.
- **Jacquard:** one pitch level (high notes alias, as upstream before its levels), plus a scan envelope on its second
  page (depth, attack, decay, direction). A track's second-page locks belong to its engine: an engine change drops
  them (`app/ui.c` `x_locks_drop`).
- **Presets:** 147 factory presets: jacquard 29, knit 22, rayon 18, sample 18, trio 14, cane 13, voile 12, slice 11,
  bellows 9, felt 1 (cz's 64 left with cz). Each engine's first preset is its sound in a new project. Levels are set
  by loudness (ITU-R BS.1770, `tools/level_presets.py`) against each role's median, not by peak. trio dub seventh sits
  at volume 127 and is still short (kept by ear).

### Projects and samples

- **Eight project slots** (`NPROJ` 8), store format 21, sharing a pool of **42 sectors**, 0x97000..0xC0FFF, on upstream's store and
  formats. A song takes its settings plus one sector per ~16 % of the slot meter, so a two-sector song (every song so
  far) leaves room for all eight. A full slot (7 sectors) allows five. Past the room: MEMORY FULL, and nothing is
  written. Empty slots reserve nothing.
- **Sample bank:** 216 KB in three windows, as upstream. The header's unused entries are zero in a host-built image and
  erased on the device, so compare a read-back bank by its payload or with `loom_samples.py info`, not byte for byte.
- **Backups:** `base/tools/fm1_backup.py backup <file> --magic LM8B` (57 records, version 1) and the bank with
  `tools/loom_samples.py`. `tools/loom_dump.py BACKUP --all` prints a backup's projects as text through LOOM's own
  loader. Build the simulator from the commit the unit runs (`make host`).
- **HOME's list** caches `project_exists` per slot. Store reads mask interrupts, and reading every frame made the key
  lights flicker.

### Undo

- **On HOME + OCT- (undo) and HOME + OCT+ (redo)**, not upstream's HOME + REC / HOME + PLAY, which now do what REC and
  PLAY do. The manual still says upstream's keys (the owner's choice).
- **A patch history** (`app/undo.c`): up to 16 levels (`UNDO_N`), and the newest 2 (`UNDO_FLOOR`) always kept whatever
  their size. Stages close into runs of changed bytes; `UH_BYTES` is about 5 KB, two of the largest stage. Kinds:
  `U_PAT` (a pattern and up to 25 lanes), `U_SOUND` (tracks' sounds, weave included), `U_MASTER`, `U_ARR` (song,
  scenes, weave, the conductor's key) and `U_XL` (the locks a sound change drops).
- **One level** is upstream's unit: a knob's moves within 1 s, or a take and 3 s after. Two stages can be **joined**
  into one level (`UH_JOIN`): a sound change and the locks it drops, COPY TO EMPTY and its pick, a take and a throw
  thrown during it, a take and the pattern it continues on.
- **Out of the history on purpose:** mutes, a kit sound's mute and pattern picks (performance, owner); the settings
  header (tempo, groove, Setup's flags, etc.); load, new project and SAVE TO (a load clears the history); user presets,
  kits and the sample bank (flash, shared by every project); scene jumps and track selection.
- **Guard:** in the simulator, a saved change that opened no stage prints `PROBE unsaved with no stage` and counts in
  `expect dirtywarn` (`undo_guard.xy`).
- **Known gaps** (none loses data beyond a level): a throw made with HOME held writes with no stage; a song-driven scene
  change mid-take is not covered; a note on the first step of a pattern picked mid-take lands in the new stage's
  "before"; a queued loop that reaches its bar line after its stage closed; RANDOMIZE PRESETS over more than 25 lanes
  leaves locks out.
- GLO's Debug page shows "undo / redo N / M of 16".

### Pages and behaviour

- **GLO's Tempo page** (between Mix and Master EQ): KNOB 1 sets the tempo (HOME for tenths); any key taps quarter
  notes. The mean of the last four gaps sets the tempo, a gap a third off starts a new mean, and a gap under 90 ms is
  ignored. Keys only tap there. Under an external MIDI clock the page shows that clock's tempo and taps do nothing.
- **Step record** writes from a MIDI keyboard as from the FM-1's keys (`midicc.c key_midi`, upstream `#22`): the track
  on the screen's channel or 12-16, held notes a chord, the first one's velocity the step's; REC + OCT+ clears the
  cursor's step and goes on, OCT- goes back and clears that one (`stepclear.xy`).
- **Times as note values** (upstream `#10`): the delay's ten (1/32 .. 1/4 with triplets and dots, the knob saying what
  the line plays when it halves one) and the arp's dotted 1/8D and 1/16D. The store is **format 21**: an older project
  migrates its arp speeds, their locks and its delay times (`project.c`).
- **REPLACE** clears only the track the take records into: a THROW take targets the throw track and a WEAVE take
  clears nothing (upstream erased the instrument's notes, against its own manual).
- **A saved project keeps its own tempo** even when saved while a MIDI clock leads.
- **Kit pads** fade over time, blended by level, not by frame count and threshold.
- **A note's start** is admitted while the block's predicted load stays under 80 % (`LOAD_ADMIT`), or 100 % while the
  output ring holds a block ahead; past it only the quietest release tail makes room (a held note is never cut for the
  load). The log's guard counts the steals.
- **Four-note chord names** (from upstream `2ff5f7b`) that are wider than a step's cell fall back to the notes, as a
  step with no shape shows them. The full name still shows on the chord editor and the strum player. Upstream does
  not check the width; keep this when porting that region.
- **Refactors:** a page table (`PAGES` in `ui.c`, `page_t` in `pages.c`), named project flags and weave bytes,
  `count_in()`, `rec_live()`. Refactors are allowed but must stay behaviour-identical: every scenario's screens and WAVs
  match byte for byte. `REFACTOR-NOTES.md`.

### Tools

`tools/measure_load.sh` (on-device load: engines, kits, the busy and session songs; `--prepared` reuses a project
loaded with `tools/demos/busy_project.py`), `tools/perf_read.py`, `tools/level_presets.py`, `tools/preset_check.py`,
`tools/loom_dump.py`, `tools/loom_samples.py`. The audition page and multisample probe tooling are on the unmerged
branch `multisample-probe-20261109`.

## Budgets

From a build of `rated-320` after the 2026-11-14 port (`b06215d`) on fm1-base `eae87b3` (the 2026-11-15 merge);
`make` prints the current ones.

| | Now | Limit |
|---|---:|---:|
| Image | 547,512 B | 581,564 B (the slot) |
| SRAM free | 8,928 B | ≥ 8,192 B kept spare |
| RAM code | 47,060 B | no calls out (`.ram_text: ... no calls`) |
| Deepest stack | 1,980 B | 2,560 B, with a 256 B margin |

Main stack and interrupt stack: `stack_check` passes (`stack_bounds` in `app/fm1.toml` declares the USB host's probe
cycle two passes deep). To compare audio load between builds, use the log's `aud all` means, not dropout counts: the
same build has given 1 and 8 dropouts on the session song.

## Not yet verified on hardware

A 30-minute soak; ten power cycles; a BLE MIDI keyboard as central (the point of fm1-base's late-encryption retry);
A2DP reconnect after a failed attempt; scrolling SEL lists under playback; the cold-start pop beyond one cold start
(fixed by fm1-base's boot order; the switch-off pop is a separate event with no fix: there is no power-hold path).

## Known issues

- `build_id()` hashes the app, `device/`, `include/` and `BSP/chip` but not `bt/`, so an own-stack change can keep the
  build id. Left alone.
- Upstream's chord naming: four-note rotations take the root that comes first in the step (D3 G3 B3 E4 reads `G6`),
  and an eight-note strum line can lose its last note to `CUT TO FIT`.
- Unit 1 once reported `power boot 77 47 00 00 fix 1` (after a full power-off, on an older build). Not seen since; not
  chased.

## Taking upstream changes

Port, never rebase: the divergence (pages, sequencer, RAM placement, cut features, the own stack) makes a rebase's
conflicts hand-ports anyway. The platforms underneath (fm1-base merge, felucca-bsp and m-bootloader rebase) are
`../AGENTS.md`'s.

    last ported: b06215d (2026-11-14)

`git fetch origin && git log --oneline b06215d..origin/main` is the whole standing check: nothing else reports that an
upstream fix exists. Move the marker in the commit that ports, and note what was skipped and why. The 2026-11-14 port
took everything to `b06215d`: queued transport (#16), MIDI step record (#22), knit's even voice counts (#15), the delay
and arp times as note values with project format 21 (#10, two commits), the help cards' copy, step record's clears, the
manual's Troubleshooting (#21), the size work and the voices' 80 % admission. Skipped: the acid drive fix (`7af9a6d`:
acid is cut here) and upstream's base pin (`ffc0cd1`: this fork's base is its own). #18 and #19 were this fork's own
and were already here.

The range's 23 commits, sha by sha: 15 ported (`6d792ff`, `a0ac0b4`, `d345179`, `39511e2`, `a45097f`, `48f22b6`,
`2a6fcb0`, `430653a`, `beda2f5`, `7e2e0a6`, `60ef245`, `a4dfb59`, `76f1601`, `7c01e4c`, `b06215d`), 4 merge commits
(`792a8f0`, `9475428`, `267886e`, `4815ebe`), 2 already here (`969c5c0`, `12d8b97`) and 2 skipped (`ffc0cd1`,
`7af9a6d`). The merges' `git show --cc` is empty for the first three; the fourth's only reconciliation is the manual's
Recording section, which this tree has (its step-record line is the later `60ef245`). Re-check with
`git show --cc <merge>` on a sync.

Of the fork's changes offered upstream, #18 (HOME's list) and #19 (two reads past an end) are merged. #17 (tap tempo)
and #20 (the pads' fade) are open; if upstream lands its own version, keep one.

**Steps:**

1. Bring `../fm1-base` `rated-320` up to date (its `RATED-320.md`). Check that it contains the fm1-base commit upstream
   LOOM pins: `git -C ../fm1-base merge-base --is-ancestor $(git ls-tree origin/main base | awk '{print $3}') rated-320`.
2. Port the wanted upstream commits onto `rated-320`. Keep our `.gitmodules`.
3. Point `base` at the fork's head: `git -C base fetch origin rated-320 && git -C base checkout --detach FETCH_HEAD &&
   git add base`, and bring `base/bsp` to the commit it pins (fetch from the local fork, above). Don't run
   `git submodule update` before committing: it resets `base` to the old gitlink.
4. `make` and `make test`, then the checks below.
5. Back up the unit's data and bank, install (`base/tools/fm1_install.py build/app/reson8.fwsc`; delete a stale
   `build/app/reson8-res.bin` or pass `--no-resources`), and check the log against the line under "Platform and
   memory".

**What a port can break here:**

- **The 40-row strip:** an upstream draw that sets `cv_oy` / `cv_y1` itself writes past the strip (it has caused a bus
  error), and a draw that changes state when called breaks the bands. Run the suite under ASan
  (`CC` wrapped with `-fsanitize=address -fsanitize-recover=address`, `ASAN_OPTIONS=detect_leaks=0:halt_on_error=0`).
  Compare scenario screenshots with an `origin/main` simulator build: they should match except the kit pads mid-flash,
  GLO's page dots and list (eight pages, the Tempo row), and anything the fork changed on purpose.
- **RAM code:** a renamed function makes `size_fns.py` stop with the name; a new call that drags a big function into
  RAM overflows at link (add the callee to `RAM_FAR`).
- **GLO page order:** comparisons like `p < P_MASTER` or `p > P_MIX` must still leave Tempo out of the track pages,
  and an upstream scenario that turns SELECT a fixed number of times past Mix needs one more turn here.
- **The power-on page:** here it is HOME's Arrange, upstream's is Steps (`96dfca6`), so an upstream scenario that taps
  white keys straight away opens Steps first (`tap SEQ`, then `expect page Steps`).
- **Undo:** a new upstream undo kind needs a case in `undo_regs` and `do_undo`; a bigger stage moves
  `UNDO_STAGE_MAX`. Upstream scenarios that undo with HOME + REC / PLAY move to HOME + OCT.
- **Engines and presets:** new upstream presets are list conflicts in `tools/presets/*.py`. `dsp_hash` plays each
  preset beside `PRESETS[k + 7]`, so new presets give their neighbours new partners: restore the old partners in a
  scratch copy before believing a difference, and re-save the reference (`tests/host/dsp_hash.sh save`) only with every
  changed case explained. An upstream engine or kit model needs a new number here and load-time renumbering.
- **Upstream merges:** picking commits loses what upstream's merge commits reconciled (`git show --cc <merge>`). Diff
  against `origin/main` afterwards and account for every line lost.
