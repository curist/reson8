<!-- SPDX-License-Identifier: MPL-2.0 -->
# 88 · The gate, and the phaser's jet and deep

2026-12-18 · landed on `gate-jet` (tip `9edcd2a7`, merge `ad1c3590` into `main`); unit 1 runs it (build `22179E37`) ·
landing 6 of [81](81-loom-v037-programme.md) · after [86](86-euclid.md) ·
Design ·
Plan ·
[Source and adaptations](../upstream/SYNC.md#d3c06339-and-4734f38f-the-gate-and-the-phasers-jet-and-deep-landing-6-of-81-2026-12-18)

**Two effects that take their timing from the song.** The gate is a twentieth effect in the list, beside the tremolo:
a trance gate after Open-XY's Trance Gate (MIT), 24 patterns of 16 steps locked to the song's place, with PATTERN,
RATE (a division) and LENGTH on the knobs and VARY, SMOOTH and SWING in the SEL list. The phaser gains STYLE (phaser,
jet, deep) and SYNC (off, 1, 2, 4 or 8 bars): jet and deep are a two-tap swinging line whose sweep can follow the song.
Both read one new thing, the song's place in sixteenths at each stretch, which this landing publishes to both cores
and keeps the same with the look-ahead on and off. The sources are upstream LOOM's `d3c06339`, `1f4220d1`'s gate,
`7c312d88`'s order, `1158c677`, `d1550a29`, `4734f38f`, `2d9b824a`'s jet half and `11ef00c0`. Under our feed the
kernels give upstream's samples bit for bit against the frozen reference, except jet while a knob turns: the owner
ruled its clicks a bug (below). `dsp_hash`
reports 0 differ on the 1,030 existing cases, with 8 new. On unit 1 every variant ran clean; the gate is under its
bar, and jet and deep are over the chorus's bar and ship on the owner's word.

## What landed

- **The song's place** (`app/seq/seq.c`, `seq.h`, `app/engine.c`, `app/dsp/efx.h`, `efx.c`). `seq_song_six` (upstream's,
  after `six_q8`) and `seq_song_inc` beside it: the place now in sixteenths modulo `EFX_SONG` (384) and its increment a
  frame, -1 and the tempo's increment where there is no transport clock or a count-in runs. `song_place` sets the
  stretch's place before each `render_sub`, live from the sequencer at the stretch's first frame, and with the
  look-ahead from the `LA_CUT` event that captured it there (the place's float bits in the event's spare words, no
  SRAM). `render_sub` publishes `efx_song` and `efx_song_inc` (`efx_song_set`) before either core takes the stretch,
  and runs the place on at its end (`efx_song_wrap`). Both feed values boot at 120 BPM's increment
  (`EFX_SONG_INC0`), never 0.
- **The rows' new arguments** (`app/dsp/efx_ins.c`, `efx.c`). `efx_ins_run` takes the running mode, the extras, the
  call's place and the increment; `row_render` hands each call `efx_song_wrap(efx_song + j · efx_song_inc)` for its
  first frame `j`, and `slot_row(ef, mode)` decides a row by the mode as well as the effect.
- **The gate** (`app/dsp/efx.c`, `efx.h`, `efx_ins.c`, `efx_ins.h`). `EF_GATE` = 19 appended (`NEF` 20), its row
  `{1, 45, 114}` (trance, 1/16, 90 %) with extras `{0, 19, 0}`, words `W_PATTERN`, `W_LENGTH`, `W_VARY`, `W_SWING`,
  `EF_ORDER` beside the tremolo. `GT_LV`, `GT_PAT`, `EFX_GATE_N`, `efx_gate_levels` (COLD) and `gate()`, upstream's
  `ins_one` case, its rate the feed's own (`sinc · 15 · 44100`). The levels are 16 bytes over `z[8..11]`, written into
  `efx_ins.h`'s "each its own word" rule as its one exception, with a `_Static_assert`. No memory, wet-only, awake 1.
- **Jet and deep** (`app/dsp/efx.c`, `efx.h`, `efx_ins.c`). The phaser's extras are `FEEDBACK, STYLE, SYNC`. A phaser
  slot's mode is `phaser_mode`: 0 for the allpass phaser, else the style plus 3 × SYNC (1..14; `efx_ph_style`,
  `efx_ph_sync`), derived by `efx_slot_set`, `efx_slot_extras` and `efx_slot_want` so the order of the calls does not
  matter. The pool's keep test compares a memory class (`mem_class`): jet and deep share one, the allpass another.
  `efx_need` asks one block for the line (1,024 int16), the allpass phaser's own count; `efx_pick` gives the five's
  phaser for mode 0 only. `jet()` is upstream's `efx_jet` (`noinline`), its phase in `quiet`, the place from the call,
  SYNC clamped at 4 at the dispatch, its sample loop an `always_inline` `jet_run` with the ramp and the style as
  compile-time constants (four loops).
- **A send's extras** (`app/pages.c` `slot_id`, `app/engine.c`, `engine.h`, `app/dump.c`). A send's X2 and X3 are its
  FX track's unused `TP_I2X2` and `TP_I2X3` for every effect but the delay and the reverb: `engine_fx` and `fx_req`
  carry them, `C_FX` writes them, `aux_changed` marks the send, `send_setup` reads them into `xt[1]`, `xt[2]`. The dump
  prints an FX track's two.
- **Pages, names, MOD and locks** (`app/pages.c`, `app/ui.c`, `app/dsp/synth.c`, `synth.h`, `app/midicc.c`). ABOUT's
  "steps cut out in time" and the gate's 16-bar picture; an `EK_DIV` knob prints its note and turns a division a click;
  `efx_knob_top` answers 23 for the gate's pattern; `efx_list_name` names a pattern byte of 24 or more "all", as it
  plays. `efx_extra_name` and `efx_extra_top` (COLD) name STYLE and SYNC and clamp to the list. STYLE and SYNC are no
  MOD lane's target, take no lock (`no_lock(par, p)`, its five callers passing `proj.trk[t].par`), and play the hand's
  byte at a step: `ins_own_extras` on a track and a kit, `ppar` for a send, `mst_own_x` for Master FX. A STYLE turn on
  a slot the pool would not serve says NO MEMORY and the style's name.
- **Manual, words and credits.** `docs/MANUAL.md` counts nineteen effects and describes the gate and the phaser's
  STYLE and SYNC; words `3-3-2`, `3-3-3-4` (`app/web/words/7498ebada7.json`). `LICENSING.md` gains the gate's row and
  an MIT block; `app/fm1.toml`'s credits name it. README has no credits section, so it has none here.
- **Test tools.** `tests/run_parallel.py` kills the tests still running on a Ctrl-C or TERM (each runs in its own
  process group, which the interrupt never reached); `efx_bench` gains jet and deep rows; the host gains `expect song`,
  `expect slotmode` and `LOOM_SONG_LOG`.

## The seams, and their reasons

| Seam (spec §) | Here | Why |
|---|---|---|
| The place is read at every stretch (Options, §1.2) | `song_place` before each `render_sub` | upstream reads it once a block, so a count-in that ends mid-block plays the rest of that block on the free-running place; every sixteenth, count-in end and transport start is a stretch boundary here |
| Each call gets its own first frame's place (Options, §1.4) | `row_render` hands `six` per call | upstream's jet re-derives its synced sweep from the block's place at every 32-frame piece, so at any mix under 127 it is pulled back each piece (a zipper) |
| The kernels' rate is the feed's (Options) | `bpm = sinc · 15 · 44100` at the dispatch | within a stretch the kernels advance as the place does, so a tempo change moves only the slope, from the next sixteenth |
| -1 only without a transport clock (§1.1) | upstream's `s->ext` dropped | under a clock in our place is the transport's (one-clock Guideline 1) |
| The sixteenth in progress at its own tempo (§1.1) | divisor `six_cur`, not `six_q8` | Guidelines 4 and 5; the new tempo's length would step the place inside a sixteenth |
| The look-ahead's place captured, not rewound (§1.2) | `LA_CUT` carries the place | upstream subtracts a block; ours stands where the live path stands, so look-ahead on and off give the same bits |
| No snap to `step_tick - 1` on a followed clock (§1.2) | dropped | the place is already the transport's |
| Jet and deep as a residual row (Options, §3) | `efx_ins.c` `jet()` in the slot's union and one block | inside `fx.c` it would need a second block and its own mix and glide |
| A send's extras in `TP_I2X2`/`TP_I2X3` (Options) | unused Insert 2 bytes of an FX track | no format change; upstream's `4734f38f` keeps a send's extras in its own track's slot bytes too |
| The gate's pattern name for 24..127 (§2) | "all" | upstream names `v % 24` while playing pattern 0; a page prints what sounds |
| A style change fades a block (§3) | `run_mm != mode` | the runner's rule for any mode change; upstream switches with its states zeroed |
| STYLE and SYNC take no lock or lane (§3, §4) | `no_lock`, `mod_slot_pg`, `mod_target_ok`, the hand's byte at a step | a lock on STYLE would fade a block, and across classes re-ask the pool, at every step |
| SYNC clamped at the dispatch (§3) | `sync > 4` → 4 | upstream's `1 << (sync - 1)` must never see a shift of 32 |

The build changed six points of the spec; its section "Changes during the build (2026-12-18)" has each, and they are
below under the rulings: the phaser's mode carries SYNC, jet's knob turns ramp, jet's exp2s stay precise, jet is
EXACT at rest only, the feed boots at 120 BPM's increment, and Master FX and the sends play the hand's byte for a
named extra.

## The tests, and how each failed first

| Test | What it holds | Failed first |
|---|---|---|
| `efx_ins_match` rows gate, jet, deep, jet sync (`tests/host/efx_ins_ref`: 800b5ee7's kernels frozen) | the kernels bit-exact under our feed, one reference call per call of ours | `absent … FAIL (REQUIRED: it has landed)` before Tasks 4 and 5; at Task 5 every jet line `FAIL (EXACT)`, -8.8 to +1.4 dBFS |
| `efx_ins_match` `jet far`, `deep far`, `sync far` | off-centre knobs EXACT at rest, their turns MOVED within 2.5 dBFS (most measured -0.5) | coverage: passed on both kernels at rest |
| `seq_test` `song-six`, `song-inc-stopped`, the place through ext-jitter, -offset, -ramp, -jump | -1 exactly without a clock; `step_tick % 384 - six_to_next / six_cur`; a tick's step within 32 samples; a snap equal to its error | compile errors, then link errors; mutations: `six_q8` as divisor and upstream's `s->ext` each fail ext-jitter |
| `songplace.xy` | the place stopped, turned, playing, at a mid-block count-in downbeat (frame 208,008, 136 into its block), at REC's first key | `FAIL song 0.00000 (inc 0), expected 1.43964` |
| `lookahead_test.sh` place leg (`song_place_cmp.py`) | look-ahead off and on: the same bits at the same frames up to the tempo change | with upstream's once-a-block rewind: `FAIL run 1: … place 3d3e37c0 …, on … 3d3e37ca` |
| `efx_test` `gate_test`, the tempo change, bytes of 127, the list's name, `EFX_ORDER` | upstream's `1f4220d1`/`d1550a29` test on our slot; an edge within a frame across a tempo change | `EF_GATE` undeclared; with `efx_bpm` as the rate the tempo test is 34.4 frames off (0.625 with the feed's) |
| `efx_test` no-feed run | a gate before any place is fed ends and stays bounded | found as `slew_test`'s hang; now fails rather than hangs on a 0 increment |
| `gate.xy` | the pick, the knobs, the lock editor's names, FX I, Master FX, gate → phaser writing the phaser's defaults | `expect par2.i2ef == 19, got 9`; the lock editor's `knobtext 1 "02", expected fall` |
| `midicc.xy`, `masterfx.xy`, the PRESET walks | CC 20 over 0..19 (`1158c677`) and the order a step on | the old values: `mst.color == 11, got 12` |
| `efx_test` `jet_test` | three sounds, SYNC from the place, rows not the five's, jet ↔ deep a block's fade on the same run, allpass → jet re-asked, the setters in either order | "three sounds", "sync 2 bars", "rows not the five's", the fade and re-ask cases |
| `slew_test` jet and deep rows | no click over 6 dB on any knob, slot and send | 7 rows over before the ramp: freq +20.3 / +23.6, depth +11.3 / +14.0, feedback +5.2 / +7.9, SYNC +6.2 / +8.8 dB |
| `efx_test` SYNC turn | a SYNC turn fades a block on the old SYNC | with `phaser_mode` back to the style alone |
| `gate.xy`, `phaser_style.xy` FX I; `dump_test` | a send's X2/X3 kept through save and load, and dumped | `par11.i2x2 == 19, got 0`; `dump: no line /^fx1 i2x2 1$/` |
| `phaser_style.xy` | the SEL rows' names, the stop at deep and 8 bars, NO MEMORY jet, a STYLE of 64 clicking to jet | `rowval STYLE: "0%", expected phaser`; `par3.i2x2 == 2, got 5`; `not said "NO MEMORY jet"`; `par3.i2x2 == 1, got 2` |
| `mod_targets_test` | STYLE and SYNC refused on Insert 2, FX I and Master FX; FEEDBACK, SMOOTH, SWING taken | `FAIL param 2 i2ef phaser: …`; `FAIL mst color phaser: …` |
| `phaser_style_lock.xy` | no lane recorded on STYLE/SYNC, none pasted, none played after the effect turned (track, kit, FX I, Master FX) | `expect lane 3 1 i2x2 >= 0, got 1`; `slotmode 2 2 == 0, got 1 / 2 / 5`; `slotmode 1 2` (kit); `slotmode fx1 1 == 0, got 2`; `slotmode mstr 1 == 0` |
| `gate_cores.xy` in `shuffle_test` | the same mix under every REFUSE and SEED placement, a track shared by both cores | with `efx_song_set` moved after `core2_job`'s start: `FAIL gate_cores SEED plain: differs from one at seeds 4` (and three more) |
| `lookahead_test.sh` gate_cores leg | the mix the same off and on up to the tempo change (frame 222,720) | with the rewind: first byte differs at frame 27,041 |
| `gate_countin.xy`, `gate_edge.py` | step 1 rises at the downbeat (136 into its block) and the step before is shut | with the rewind: `the transport's first stretch (frame 150784) has place 383.975342, not 0` (the mix itself did not fail: see the rulings) |

`make test`: 403 tests on `9edcd2a7`, all passed; `make test-base` 126; `make check` clean.

## `dsp_hash`

1,030 cases on the parent, 0 differ at every task; 1,038 at the tip, 0 differ. The eight new cases: `insert gate 0`,
`insert gate 1` (pattern 7, 1/8T, length 64, vary 40, smooth 30, swing 64), `master fx gate 60`, `insert jet 0`,
`insert deep 0`, `insert jet sync 2`, `master fx jet 60` (the spec's seven) and `insert jet far` (freq 20, the
off-centre case added with the click fix). Each feeds the place a block from a running frame count. `insert jet 0` and
`insert deep 0` were saved again inside the landing when jet's exp2s went back to the precise form; no existing case
moved. Task 12's forms changed no hash.

## Budgets

| Figure | Parent (`02356478`, build `5EF882C9`) | Tip (`9edcd2a7`, build `22179E37`) |
|---|---|---|
| Image | 617,900 B | 626,324 B (on `main` `454c244b`, 618,416 B: +7,908 B) |
| Slot free (630,716 B) | 12,816 B | 4,392 B |
| Free SRAM | 11,872 B | 11,864 B (−8 B: the feed's statics) |
| RAM code | 39,664 B | 39,664 B |
| Main stack (static) | 8,268 / 12,288 B | 8,384 / 12,288 B (after the rebase; no task of the landing moved it) |
| Interrupt stack | 4,900 / 5,888 B | 4,904 / 5,888 B |
| CPU1 job stack | 1,992 / 2,560 B, margin 568 | 1,988 / 2,560 B, margin 572 |

The image by task: 618,236 (Task 2, the feed), 618,488 (3), 620,164 (4, the gate), 621,932 (5, jet), 622,580 (the
click fix), 623,084 and 623,308 (7 and its fix), 623,308 (the credit), 624,488 (the final fix wave: jet's loop split,
`jet` 2,042 → 3,192 B), 625,812 (Task 12, +1,324 B, almost all the per-style loops), then 625,004 (C1) and 626,324
(C2) on `main` `454c244b`. CPU1's deepest chain stayed lush's (`fx_source > do_lush > lush_glide`) throughout;
`efx_ins_run` is not on it, so `gate` stays inlinable and needed no `noinline`. The interrupt stack is 4,904 B
against the 6,130 B its margin wants, as on the parent.

## Unit 1, round 1: the decision

2026-12-18. A `5EF882C9` (= `main` `02356478`), C `5A5041AB` (`gate-jet` `210edc7c`), R `6F90C84F` (C with `jet` in RAM
code). Harbor variants (`build/gate-jet/scores/h0..h7.xy`, every slot byte set), `load_probe --song`, 60 s, one run a
condition, Bluetooth streaming; summaries in `build/gate-jet/unit/{A,C,R}/`. `aud all` means:

| | plain | T4 chorus | T4 gate | T4 jet | T4 deep | Master chorus | Master jet (2 bars) | Master gate |
|---|---|---|---|---|---|---|---|---|
| A | 58.68 | 60.24 | | | | 65.53 | | |
| C | 59.30 | 60.82 | 60.25 | 61.86 | 61.83 | 65.65 | 69.01 | 63.77 |
| R | 58.33 | | | 60.39 | | | 66.53 | |

T4's Insert 2 at mix 100 (a pick's mix: the pieced path, the dearer one); Master FX at mix 60. Every run guard 0,
drops 0, heals 0 (`over_run` 1 in each, A's too). The owner's songs (slots 4–8) on A 72.85, 57.24, 50.82, 78.25,
69.00; on C 73.08, 57.70, 51.87, 78.93, 69.39 (+0.23 to +1.05), clean, within the ~2-point layout noise, as C's plain
is (+0.62).

| Effect, place | Over plain on C | Its bar (the chorus there) | Decision |
|---|---|---|---|
| gate, T4 | +0.95 | +1.52 | ships (under its bar) |
| gate, Master FX | +4.47 | +6.35 | ships (under its bar) |
| jet, T4 | +2.56 | +1.52 | ships: clean, over the bar, the owner's word |
| deep, T4 | +2.53 | +1.52 | ships: clean, over the bar, the owner's word |
| jet, Master FX (sync 2 bars) | +9.71 | +6.35 | ships: clean, over the bar, the owner's word |

Deep was judged on T4 alone (spec §7): its T4 figure is not over jet's, so jet's Master FX figure bounds deep's there.
A send runs the same kernel in time on the first core and is judged by the insert's figure; no send variant was run.

## R: jet in RAM code, not kept

R placed `jet` in RAM code (`RAM_SETS["dsp/efx_ins.c"] = (["jet"], [])`): 3,192 B, free SRAM 8,664 B. One A/B run
(C, then R; C's `h0`, `h3`, `h6` reused, the same firmware). Jet's own cost, over each build's plain: T4 +2.56 on C,
+2.06 on R (0.50 points); Master FX +9.71 and +8.20 (1.51 points). Over 3.12 KB that is 0.16 and 0.48 points a KB,
under [70](70-ram-for-cpu.md)'s 0.5. Not kept; the row is in 70's ledger. R measured C's form;
Task 12's per-style loops make `jet` larger since, so a RAM move now would cost more bytes than R's. The owner's
question that R raised, RAM code paid for only by the projects that use it, is its own programme,
[87](87-swappable-ram-code.md).

## Existing songs: no phaser turns into jet

A phaser slot whose `TP_I2X2` (or `MS_CX2`) held 1 or 2, left by an earlier effect, would play as jet or deep after
this landing (spec §4). On the host, every demo (`tools/demos/*.xy`, 23 scores) and the owner's eight-slot store
(`start-backup-final.bin`) were read with `loom_dump.py`: no Insert 2 phaser and no Master FX phaser in any of them,
and no lock or lane on `i2ef`, `i2x2` or `cx2`. The list is empty. The scanner finds C's own `h3`, `h4` and `h6` slots,
so it detects the case.

## Task 12: the same-sound round, and round 2

Every form is bit-identical: `dsp_hash` 0 differ, `efx_ins_match` and `slew_test` output byte for byte C's. Device
figures are one sample's path through the loop (`llvm-objdump` on the 23.1.8-1 ELF: instructions / stack loads /
stack stores); `efx_bench` on the host for shape only.

| Commit | Form kept | Device figure |
|---|---|---|
| `8bd53a8a` | `efx_bench`'s jet and deep rows | (tool) |
| `1a88d67a` | jet's line read on its int16; 2^-14 and 1/`JET_IN` once on the blend, the write's scale one product | static loop at rest 215 → 200; image −108 B |
| `d92aff76` | the gate's frames on two pointers and one count, a do-while | frame loop 12 → 10 |
| `a7b373b2` | the gate's glide coefficient kept in `z[5]`, keyed by SMOOTH in `z[4]` | ~33 instructions and a division off each call |
| `7ddcab4a` | jet's write index masked once a call | at rest jet 169 → 168, deep 152 → 151 |
| `667e173a` | jet's rate exp2 skipped when SYNC sets the sweep | 48 instructions off a synced call |
| `2c9704b1` | jet's style a constant in its loops (four loops) | at rest jet 168 → 161, deep 151 → 145; image +1,324 B |
| `9edcd2a7` | jet's N tap is its loop's tap read again when N ≥ 1 | at rest jet 161 → 149, deep 145 → 143 |

Net per sample, C → C2: jet at rest 181 / 26 / 10 → 149 / 18 / 12, deep at rest 164 / 21 / 7 → 143 / 12 / 7, jet's
ramp 192 → 166, deep's 173 → 158. Dropped: the triangle in quarter turns (clang made a straight 13-instruction select
where upstream's form branches: jet at rest 151 against 149, deep 151 against 143, though the host bench preferred
it), the rate exp2 as an if/else (spilled more), the style constant with the type's numbers opaque (worse, or inline
asm the build refuses), the style constant at rest only (+720 B, its ramp loop no better), the N tap with `vp` read
first (moved deep's registers), and the gate's bound as one select (clang went back to an indexed loop). Not tried:
caching the gate's `inc` (one division a call, not measurable) and jet's freq exp2 (it needs a word in
`efx_ins_st_t`, every slot's union larger: a RAM trade).

**Round 2** (2026-12-18): C1 `88018BC5` (C rebased, `3eb360a0`) against C2 `22179E37` (`9edcd2a7`), both on `main`
`454c244b`; summaries in `build/gate-jet/unit2/{C1,C2}/`.

| | plain | T4 gate | T4 jet | Master jet | gate over plain | jet over plain | Master jet over plain |
|---|---|---|---|---|---|---|---|
| C1 | 58.71 | 59.64 | 61.38 | 68.40 | +0.93 | +2.67 | +9.69 |
| C2 | 58.30 | 59.21 | 60.68 | 66.83 | +0.91 | +2.38 | +8.53 |

The `master` stage on Master jet went 15.76 → 14.62. Every probe clean (guard 0, drops 0, heals 0), every store
unchanged (`unit_guard`), no write needing SEL (the restore proof). No variant was worse on C2, so every form is kept.
The decisions above hold on C2's figures. Unit 1 runs C2.

## The rulings and the owner's decisions

- **Decided before the build**: jet's SYNC counts a bar as 16 sixteenths in any meter, as
  upstream; a send's extra bytes are the FX track's `TP_I2X2` and `TP_I2X3`.
- **The toolchain**: the Makefile's pin, 23.1.8-1, not the plan's older text.
- **The feed boots at 120 BPM's increment** (Task 4): `slew_test` hung, because a gate with `efx_song_inc` 0 computed
  an inf step and its loop never ended. The kernel stays upstream's; a gate before the first stretch runs at the
  default tempo for at most one stretch. The final fix wave gave the engine's own `song_inc` the same boot value.
- **Jet's knob clicks are a bug, and fixed** (revising Task 5's first ruling to keep upstream's
  kernel bit-exact). Upstream sets the taps' centres, swing and loop gain once a call, so a glide in 32-frame pieces
  stepped them. They now ramp across a call; at rest no ramp runs and the loop has upstream's shape. A SYNC turn is a
  mode change and fades a block. The figures are in the tests table; freq keeps +4.4 / +5.3 dB of its 6.
- **Jet's exp2s stay precise** (Task 5's fix round, reversing its first form): the cheap form moved the comb's band by
  1.2 dB and the sweep's rate by 0.34 dB at freq 20 and 100, degree 4 still 0.5 dB, against a 0.1 budget. Both calls
  are `fm_exp2f` with `lint_qm` waivers.
- **Master FX and the sends play the hand's byte for a named extra** (Task 7): spec §3's "no path changes a style at a
  step" binds them too. Master FX refuses `MS_CX2`/`CX3` as lane targets while its effect names them, where upstream
  takes lanes there.
- **The count-in's rewind check is the place log's** (Task 9): with this pattern the rewound place reaches 0 exactly
  at the downbeat and both pre-downbeat steps are shut, so the mix is identical; `gate_edge.py` and `song_place_cmp`
  catch the wrong place, and `gate_cores`' mix catches it in sound.
- **The gate's credit is upstream's line**: the Trance Gate's own source was not found. The project
  found is Open-XY (`github.com/etcetc000/open-xy`), whose README names "Open-XY contributors" and MIT; `LICENSING.md`
  links it and says the source was not found.
- **The unit round**: after the final fix wave and its re-review. R's A/B reused C's runs of the
  same firmware.
- **Jet and deep ship; R not kept**, as above.
- **C2's forms kept**: no variant worse than C1's.

## Left, and why

- **Not taken from upstream**: the place once a block and the look-ahead's rewind, `s->ext`'s -1, the snap to
  `step_tick - 1` (the seams above); `1f4220d1`'s delay rare code and `fx_test` overruns (no such tests or smear
  here); `11ef00c0` needs nothing (`efx_ins.c` builds at -O2).
- **Not built**: jet inside `fx.c` beside `do_phaser`; a send's extras in `TP_FXMODE`/`TP_FX_WIDTH` or appended to
  `par[]`; jet's tail kept like rumble's (a per-sample level track for a case upstream leaves as is); a slower freq
  glide for jet instead of the ramp; the cheap exp2s.
- **Not measured on the unit**: a send variant, deep on Master FX, the gate at mix 127 on a track (the cheaper path),
  and Task 12's forms on deep and the Master gate (C2 measured plain, the T4 gate and jet, and Master jet).
- **The host load model** (`app/host.c` `ins_cost`, `send_cost`): done after the landing (`53da1a5c`): `LOAD_INS_GATE`
  0.91, `LOAD_INS_JET` 2.38 (C2), `LOAD_INS_DEEP` 2.53 (round 1, as measured), Master FX gate 4.47 and jet 8.53 (deep
  there bounded by jet's, unmeasured), a send on the insert's figure; `loadmodel_gate_jet.xy`.
- **Parked for a later look** (the to-do): jet's freq click margin on a send (+5.3 of 6 dB); `make web` fails on `main`
  (found during the build-out work, not this landing's).
- **Deferred minors**: `ref8_run` ignores `has3` and `self_mix` (every row sets them alike); the `efx_ins_match`
  MOVED bound catches a runaway only; `slew_test` no longer steps the phaser's STYLE (fades covered by behaviour
  tests), and its gate pattern row is inert at its bytes (a pattern switch's slew is not measured); the lock editor
  names only the gate's pattern and rate through the slot's text; `ins_own_extras` calls COLD `efx_extra_name` per
  track per block (an early-out if a census shows it); the host's `knob N engine gate` cannot name the gate for a send
  (scenarios use id 19); `gate_edge.py`'s `MST_LA` regex fails loudly if the source changes; shuffle's SHARED check is
  per fixture, not per track; the spec's -0.5 against `efx_ins_match.c`'s -0.6 dBFS note; `efx_ins.h`'s gate comment
  lacks `z[4]`, `z[5]`; free SRAM −8 B against `.data+.bss` +4 B (alignment). Pressing REC with a SEL list open makes
  the REC hint too wide (pre-existing; the host fails the run).
