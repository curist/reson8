<!-- SPDX-License-Identifier: MPL-2.0 -->
# 68 — Landing 4: the residual catalog rows

**Status: built; one quick unit pass; the owner waived the bar and decided the merge (2026-12-02).** Branch
`landing-4`, 18 commits rebased onto `main` `e53a8dfd` (the bus meter, [67](67-bus-meter.md), and the SBC encoder's
multiply), `09d201a0`…`a0bad7da`. Design: the spec;
plan: the plan; the programme's row:
[53](53-upstream-capability-programme.md). This record holds what landed (§1), the rows one by one (§2), the tail (§3),
the pool, SRAM and flash (§4), `dsp_hash` and the reference (§5), the unit's quick pass (§6), the rulings (§7), the
differences and minors kept on record (§8) and what is left (§9). The unit's installs and its way back are in the
workspace memo (`../../../FM1-HISTORY.md`), not here.

## 1. What landed

- **Six catalog rows**: tremolo, autowah, univibe, juno, rat and rumble, ids 13..18 appended (`EF_TREMOLO`..
  `EF_RUMBLE`), upstream LOOM's inserts band (`6093eee`…`2ab9df7`) at `6bcf91c`. Each one is offered on a track's
  Insert 2 (a synth track's and, through landing 8, a kit's) and on FX I and FX II. Each has its kernel, its row
  (upstream's words, kinds and defaults), its page entry and picture, its `dsp_hash` cases and its match lines.
- **The plumbing** (`d2371d29`): the kinds `EK_SYNC` and `EK_LIST` in upstream's order, `efx_lfo_hz` as synth.c's
  `lfo_hz` (now `synth_lfo_hz`), the list in upstream's order through `EF_ORDER`, and the rows' state in the character's
  union (`efx_ins_st_t`, `z[16]`, the phase, `g3`, `quiet`; the slot stays inside `EFX_SLOT_BYTES` 216, asserted).
  It adds a third path in `slot_render` (`app/dsp/efx_ins.c`, upstream's `ins_one` cases) under upstream's call rule:
  a wet-only row runs once a stretch at mix 127 and in 32-frame pieces below it; juno and rumble mix themselves. A
  send's HP/LP runs before the row. Every use of a run's head as fx.c's states is gated on the five (`s->kern`).
- **A synth track's Insert 2 tail** (`ebf45b01`, `0fb890bb`; §3).
- **Every row's picture is upstream's** (`6aa27b80`): the five older rows' (chorus, phaser, lofi, delay, reverb) too
 .
- **Rumble on a kit** (`01fe5816`): it hears the kicks alone, through landing 8's hook (`hears`, `efx_slot_run_in`, the
  kick feed; [66](66-kit-slots.md) §1).
- **The tests**: `efx_bench` (LOOM `8e7ef8b`, over this tree's runner), `efx_ins_ref` (upstream `6bcf91c`'s kernels,
  copied by line range, `tests/host/efx_ins_ref/SOURCES.txt`) and `efx_ins_match`, which holds ours to them;
  `slot_pic_test` for the pictures; a host counter of the mono pair's share (`inssides`, `a0bad7da`).
- **The store is unchanged**: no new section, no converter, `CT_VERSION` 2. A new id is only appended.

## 2. The rows

The bench is the host's (`efx_bench`, instructions a sample at the defaults, 256-frame stretches): a guide, never the
unit's figure. The chorus, the bar's reference, reads 155.0 there. "Same sound" means each form's verdict in
`efx_ins_match` against upstream's frozen kernel (bit-exact, or its worst in dBFS). The unit's column is the quick
pass of §6: `aud all` mean over the slot off, and against the chorus's +3.69 in the same place.

| Row | Upstream | Form here, its verdict | Host bench (stereo; mono) | Unit, over off (vs chorus) |
|---|---|---|---|---|
| **tremolo** (13; 0 blocks) | `7a61b34`: a gain a side `e0 − e1·sin(ph)`, the right's sine `pan`/2 of a cycle on, ramped between 16-frame edges, made up to the dry's average | At pan 0 one sine and one ramp serve both sides while the two starting gains are bit-equal. The spec asked for the ramps' states (`z[0]`, `z[1]`) bit-equal; the gains are a superset that also returns to one ramp after a pan glides back to 0. **Bit-exact** | 20.9 → **16.6** (−20.6 %); no mono path | **+1.73** (−1.96) |
| **autowah** (14; 0) | `bca430e`: an envelope of the pair's middle opening a TPT low-pass a side, its `tan` once in 16 frames | The mono pair once: both sides bit-equal, the left's filter alone, copied. **Bit-exact** | 57.7; mono 58.8 → **47.4** (−19.4 %) | **+2.86** (−0.83) |
| **univibe** (15; 0) | `bca430e`: four allpasses a side at the Uni-Vibe's caps, swept by a lagged lamp, dry + wet to wet alone | The mono pair once. **Bit-exact** | 93.0; mono 92.8 → **68.9** (−25.8 %) | **+3.89** (+0.20) |
| **juno** (16; 1 block) | `43e103f`: the Juno-60's chorus, a 1,024-int16 line read at two triangle-swept taps, each darkened by a pole, mixed with its own make-up | Upstream's loop. The steady form (no glide adds at rest) saved 1.9 %, under the 5 % rule: **not kept**. **Bit-exact** at every mix but 0 (§8) | **83.1**; no mono path | **+2.02** (−1.67) |
| **rat** (17; 0) | `bca430e`: 300 Hz high-pass, an op-amp of gain up to 2,000, a soft clip at twice the rate, the filter's pole, a make-up from smoothed powers | The mono pair once, its two power sums still taken twice in upstream's order. **Bit-exact**. The stereo path reads +1.5 % (133.9 → 135.9), the side count's codegen; two variants did not move it | 135.9; mono 134.0 → **82.7** (−38 %) | **+5.22** (**+1.53**) |
| **rumble** (18; 2 blocks) | `0b50254`/`d9f1db2`: the track's input high-passed and low-passed, decimated to a 1.38 kHz tick through two diffusers and a four-line Hadamard network, out through four poles and a saturation, ducked on each hit | The loop past the duck with no gate (smoothstep and gate exactly 1): **bit-exact** (18 of 18 with upstream's constant swapped back). Its make-up's constant folded, `pr · (RB_GAIN / RB_DRIVE)`: **−144.5 dBFS** worst (the hit train; −150.5 on noise). Its tail its own two quiet counts (§3) | 131.2 → **116.1** (−11.5 %); no mono path | **+4.39** (**+0.70**) |

The ladder steps the spec named for a row over budget are **levers, not taken**: rat (a) one Newton step in the clip,
(b) the clip at the base rate (audible); rumble (a) the drive's `1 / pr` once in 16 frames, (b) its output chain at 1/8
of the rate (audible-possible); univibe's 64-point coefficient table in place of four `tan` and four divides. No
tradeoff is in this landing: every row is upstream's sound (juno's mix 0 aside, §8).

**The host's model of the demos** (Task 11; the host's instruction counts, not the unit):
harbor's busiest melodic track is T3 (turbo keys, 8.8 points, pan 52), whale's T2 (abyss, 9.4). Against the chorus on
harbor T3 the model read tremolo −1.9, autowah −1.1, univibe −0.4, juno −1.3, **rat +0.4**, rumble −0.1 (whale T2 at pan
30: −2.1, −1.2, −0.5, −1.5, +0.6, −0.4). The unit put univibe, rat and rumble higher than the model did (§6). Over ten
scores the mono pair ran on 63 % of autowah's frames, 59 % of univibe's and 63 % of rat's (centred tracks 99 %). Once a
univibe has gone stereo it never comes back to the mono path, even on silence: its states do not flush to exact zero.
Autowah and rat come back in a track's rests.

## 3. The tail: a synth track keeps its bus while Insert 2 rings

(Spec §2; `ebf45b01`, `0fb890bb`, and the final fix `e5cddf8d`.) A synth track whose voices have all ended now keeps
its bus for 0.1 s (4,410 frames) while Insert 2 is set, then for as long as Insert 2 rings (`efx_slot_rings`: a fade,
or a delay or reverb still awake, or rumble's own counts). `synth_prepare` lends it a free, silent voice as its group's
lead (upstream's borrowing). The hold is landing 8's `kit_hold` in synth.c's `trk_t` (a track is a kit or a synth
track, never both; Ruling P1). `synth_bus_voice` now publishes the group's track rather than the voice's, so the
second core's half of one track's tail never joins another track's bus. An Insert 2 turned off while it rings keeps the
track rendering through its fade.

**A tail block runs Insert 2 alone** (the final review's I1). As first built, the borrowed lead's block ran Insert 1 and
then Insert 2 on the zeros. A fold with its tone off 64 then gives a constant ~1.4e-9 on silence: the quick and
accurate sines of its bias differ, and the 12 Hz DC blocker stalls a few hundred ulps short. fx.c's delay counts as
quiet only on an input of exactly 0, so the delay or reverb behind it stayed awake and the track borrowed a lead every
block for ever (measured on the host: still borrowing 35 s on, at every fold tone off 64). Now `trk_t.bus_tail` marks
a tail's block, and `synth_bus_out` starts its slot loop at Insert 2. Insert 1's states stay as the voices left them,
which is how Insert 1 behaved before this landing (spec §2: "Insert 1 is not part of it"). **The same fix reaches a
kit** (landing 8's tail, already on unit 1): `synth_kit_ring` sets `bus_tail = !sounding` and `synth_kit_slots` starts
there. So a kit's Insert 1 is now skipped during its 0.1 s hold too, where landing 8 ran it: the leftover is about
−80 dB of the bus filter's tail, inaudible (the owner: "got it", left as is). `!sounding && !kit_hold` would have
kept landing 8's behaviour exactly. No `dsp_hash` case moved. `synth_test`'s fold-before-a-delay and fold-before-a-reverb
cases, and the kit's, failed before the fix (the bus never given back) and end at 6.5 s, 2.3 s and 2.5 s after it.

**Rumble's tail** is cut once inaudible (owner's decision 5). Rumble rings while its input was above 1e-5 within the
network's longest path (23,360 frames, ~0.53 s), or while its read heads were above 1e-3 (−60 dB) within its longest
line (503 ticks, ~0.37 s). Each count is kept as what is left of its hold, so a fresh (zeroed) rumble rings nothing
(`4705bf80`; as first built it rang 0.53 s on silence). Over the decay sweep: 0 early stops in 24 (with a 32-tick hold
in its place, 20 in 24). At decay 0 it stops 1.69–2.20 s after a burst (the spec simulated ~1.9–2.3 s).

**What it changes for existing projects:** an Insert 2 delay or reverb on a synth track now rings out after the notes
end, where before its tail stopped with the last voice (upstream's behaviour, and what the page promises). Every Insert
2 effect now costs its kernel for the 0.1 s hold, and a delay or reverb costs it for as long as it rings. **That is new
load where none was**: a tail overlaps other tracks' next notes. The quick pass ran harbor with the slot off and saw
nothing amiss, but no run measured a tail as such (§9). The meter reads a tail block's output as well: since 67 it is
taken in `synth_bus_out` after the inserts, which a tail block runs through.

## 4. Pool, SRAM, flash

- **The pool**: juno takes 1 block (its line, exactly `EFX_INS_N` int16), rumble 2 (`EFX_RB_N` = 1,820 int16, upstream's
  `RB_L` layout), the other four none, the same in every place. A new project keeps 21 free. Juno on an Insert 2 leaves
  20 and rumble 19 (`insert2_juno.xy`, `insert2_rumble.xy`, through a save and a load).
- **Free SRAM**: `main` 42,912 → **42,880 B** (−32), RAM code 30,076 → 30,112 B. On the branch alone (from
  `0fc89335`) each of the two `synth.c` changes that live in RAM code cost 32 B of free SRAM: Task 2's tail
  (`synth_bus_voice` +20 B, the rest alignment) and the final fix's `bus_tail` start in `synth_bus_out`, 42,400 → 42,336
  B. Rebased onto the meter's `synth_bus_out`, the two together cost 32 B. The spec said "SRAM 0", and it is not quite.
- **Flash**: the image `main` ~537,824 → **552,704 B** (+14.9 KB). On the branch, 538,200 → 553,048 B (+14,848),
  step by step:

  | Commit | Image | Step |
  |---|---|---|
  | the tail | 538,368 | +168 |
  | the plumbing | 538,532 | +164 |
  | tremolo | 541,152 | +2,620 (with the third path linked for the first time) |
  | autowah | 543,032 | +1,880 |
  | univibe | 544,284 | +1,252 (`pic_atan` with it) |
  | juno + its lock fix | 546,476 | +2,192 |
  | rat | 548,032 | +1,556 |
  | rumble, its kit hook and its fix | 552,772 | +4,740 |
  | the older pictures | 552,928 | +156 |
  | the final fix wave | 553,048 | +120 |

  The spec estimated 6.5–10.5 KB. **Rumble's +4.7 KB** is mostly its fast loop, a second copy of the frame body (both
  copies inlined into `efx_ins_run`, 8,070 B on the device). The owner accepted the image's growth (2026-12-02: plenty
  of room). Of the slot's 597,948 B, 45,244 B stay spare.
- **The stacks**: CPU1's deepest 1,532 of 2,560 B (`slot_run` 464, `fx_source` 572 on the path).

## 5. `dsp_hash` and the reference

- **`dsp_hash`: 640 cases = 624 unchanged + 16 new**: `insert delay tail`, two a row (`insert <row> 0` and `1`,
  upstream's two knob sets), and `insert autowah 1 pan`, `insert univibe 1 pan` and `insert rat 1 pan`, which pin
  the stereo path. Each was saved
  by the commit that adds it, under a guard that the row ran (awake at some block, its hash unlike Insert 2 off). After
  the rebase onto `e53a8dfd`: 640, **0 differ**.
- **`efx_ins_match`**: every row on stereo noise, mono noise and a hit train, in 256-frame stretches and in 37/219/256.
  Tremolo's pan glides 60 → 0 and rumble's decay 70 → 40. The final review added mix 100 for the four wet-only rows
  (a fresh Insert 2's mix: `214d65a6`, 30 lines). Results: tremolo, autowah, univibe, juno and rat bit-exact; rumble
  within −144.5 dBFS (FLOOR −120). Juno at mix 0 is printed and held to neither list (−123.7 dBFS on noise, −117.6 on
  the hits: it passes the dry exactly, §8). A self control and a skew control show the comparison can both pass and
  fail. `REQUIRED` makes a landed row's absence fatal.
- **The pictures**: `slot_pic_test` checks each of the eleven rows. Each must differ from the slot off and from every
  other row, move with the knob it reads and stay still under one it does not. The five older ones must also differ from
  the boxes this tree drew before (`tests/fixtures/slot_pic_base.bin`). It checks difference and movement, not likeness
  to upstream: that is the owner's eye.

## 6. The unit: one quick pass

Unit 1, 2026-12-02, at the owner's go: **one quick pass**, 1 run × 25 s (1,102,500 frames) per setting, on harbor's T3
at its stereo pan 52. That is below the spec's floor of ≥ 2 runs of ≥ 25 windows. **The owner's song's copy, the mono
path and FX I were not measured.** Each row was at its defaults, mix 100, on Insert 2. `aud all` mean:

| Setting | Mean % | Over off | Against the chorus |
|---|---:|---:|---:|
| off | 53.18 | — | — |
| chorus | 56.87 | +3.69 | 0 |
| tremolo | 54.91 | +1.73 | −1.96 |
| autowah | 56.04 | +2.86 | −0.83 |
| univibe | 57.07 | +3.89 | +0.20 |
| juno | 55.20 | +2.02 | −1.67 |
| rat | 58.40 | +5.22 | **+1.53** |
| rumble | 57.57 | +4.39 | **+0.70** |

In every copy: guard 0, drops 0, worst block 90.8–95.9 %, `ring … under` 0. **Rat (+1.5) and rumble (+0.7) are over
the bar** (no more than the chorus in the same place). Univibe's +0.2 is inside what code layout alone moves (~2 points)
in a single run. **The owner waived the bar and decided the merge (2026-12-02).** The ladder steps (§2) stay named as
levers for a song that needs them.

**The first write was invalid.** `song_to_unit` cuts a score at its first `tap`, and the copies set Insert 2 after one,
so every slot played plain harbor (eight equal means). The copies were rebuilt with the settings before the first tap,
checked on the host, written again and read back. Lesson: a score for the unit puts its settings before its first `tap`.

## 7. The rulings (the controller's, with what each costs if wrong)

| Ruling | Costs if wrong |
|---|---|
| P1: a synth track's hold reuses landing 8's `kit_hold` (comment widened, no rename, no second field) | a misleading name (a cheap rename later) |
| P2: Task 1's harness lists only the sources that exist then; Task 3 adds `efx_ins.c` and `EFX_HOST_SETTLED` | one script edit |
| P3: the harness finds a row by its name at run time (absent if not found) | nothing |
| P4: the "reviewer" gate = a final whole-branch review on opus, one fix wave, one scoped re-review | a missed second review if the ladder had added code (it added none) |
| P5: a worktree `../reson8-landing-4`, branch `landing-4` off `main` | nothing |
| P6: the plan's line numbers predate landing 8; implementers find things by name | nothing |
| A character's `efx_slot_awake` stays 0 (it was an undefined address-0 read; `LOAD_SYNCFX` is the lofi's and phaser's measured figure) | the host's meter reads a send's drive as free (a host guide only) |
| Rumble's "rings 0.53 s on silence" fixed at once, not deferred (decision 5: cut once inaudible) | one fix round |
| I1 fixed by skipping Insert 1 on a tail's block, not by loosening fx.c's quiet test (which would move every delay case) | Insert 1's states freezing over a tail (as on `main` before) |
| The kit's tail fixed in the same wave only if no kit `dsp_hash` case moved (none did) | a separate decision |
| M2: `efx_slot_clear` zeroes a row's run (juno's line, rumble's blocks) with its states, as efx.h says | a few hundred bytes of writes on a heal |
| This record is 68 (67 is the bus meter's) | a rename |

## 8. Differences and minors kept on record

**Stated differences from upstream's sound or behaviour:**

- **Juno at mix 0 is the dry exactly.** Upstream's is the dry times `mix_up(0)` = 0.99999785. The runner's fades end at
  mix 0, and a fade must end on the dry. Every other mix is bit-exact.
- **Juno's read past its line.** Where `w − d + 1024` rounds up to 1024.0f, upstream's juno reads `ln[1024]`, one past
  its line. Ours masks the index and reads `ln[0]`. Otherwise it is bit-identical. No match case reaches it.
- **Rat's swell on a send.** At full distort a quick turn swells **+7.4 dB** for ~30 ms on a send. Upstream's make-up is
  smoothed over 30 ms and lags the clip's gain, and a send has no dry under it. It is upstream's sound, audible, and
  kept. `slew_test` waives that one row (`SEND_RAT_DB 8`); on a slot the same turn reads +3.2.
- **Rumble at mix 0** keeps upstream's arithmetic (dry + wet × 0), so a −0 dry sample usually comes out +0.
- **The lock editor** walks `TP_I2EF` in id order; upstream's walks its catalog's order (its ids are its order). The
  list and PRESETS walk upstream's order (`EF_ORDER`). Recorded in [55](55-pages-and-ui.md).
- **Juno's mode** is held to 0..2 on the page's turn and in the lock editor (`efx_knob_top`). A MIDI set or a stored
  byte past 2 is still a mode (read modulo 3). A step lock's byte can stay > 2 if its effect lock changes later; that
  is harmless.

**Minors the reviews marked record-only:**

- A row restarted on a kept run (rumble → another → rumble inside one block's fade) starts with its counts quiet over
  full lines (final review M3). On a silent synth track the lines then freeze after the 0.1 s hold and play under the
  next note. It is rare and small; the five's delay has the same "kept run, fresh states" shape on `main`. Lever:
  `slot_start` drops the keep for a row with memory.
- A self-mixing row's mix (juno, rumble) moves in whole-number steps a 32-frame piece during a fade or glide: a 100 → 0
  fade is eight steps of ~12 (M4). The spec's "a piece at a time"; not heard.
- `efx_slot_clear` keeps a row's `g3` (a glide's value is one of the numbers a clear keeps).
- The run-arrival `fx_grant` gate also stops a write of fx.c state into the master tape's wow line, which `main` made.
  It is a fix to `main`'s behaviour.
- `efx_ins_match`'s FLOOR −120 is looser than the skew control's worst (−124.5): the control needs only a finite figure.
- The tail's chunk-clock check is equal by construction on the host; the device order rests on reading.
- A borrowed silent lead is profiled under its last engine (device profiling only).
- `dsp_hash`'s row guard watches track 0's Insert 2 (every case puts the row there).
- The host load model's per-row figures (`LOAD_*` in `app/host.c`) are the bench's mono figures, which is a send's
  path. The model keys them through a chain of comparisons; a table would serve more rows.
- `pages.c`'s `UV[4]` repeats `efx_ins.c`'s `UV_R`, as upstream's does (its source named).
- `slew_test` has no clamped-sense regime for autowah's mix and decay (its rows use sense 0, as the tilt's do).
- The picture code: `ui.frame / 3` still redraws a static picture; `slot_pic_test` has no send-page dump; the ink check
  is `>= 2` pixel values for every row (the lofi's picture has two); a doc comment before `draw_slot_pg` still names
  "the pool's five".
- The final fix report put the SRAM's −32 B on the wrong function: it is `synth_bus_out`.
- Comment widths over 120 columns in `app/host.c` and `efx_ins.h` (no lint rule exists for width).

## 9. What is left open

- **The measurement the spec asked for**: ≥ 2 runs, the owner's song's copy, rat and rumble on FX I, the mono path on
  the unit, and a tail on its own. The borrowed lead is queued at cost floor 1, so a ringing reverb or rumble can land
  last on the critical path. Its lever (a cost by Insert 2's kind) waits on a run showing it.
- **Rat and rumble over the bar** (waived): their ladder steps, and univibe's table, wait for a song that needs them.
- **Rumble on a kit** unshares the kit while it is there. Its cost was not measured on the unit; landing 8's approach A
  (a kick feed on each core) is the lever.
- **M3's keep** for a row with memory (§8).
- **Not this landing** (spec): Insert 1 holding any row (a store change); Insert 1's ring-out (a sound change moving
  210+ cases); the master holding these rows (landing 5); upstream's later rows and extras (the delay's wobble and
  smear, shimmer, lush S).
