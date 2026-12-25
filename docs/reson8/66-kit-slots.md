<!-- SPDX-License-Identifier: MPL-2.0 -->
# 66 — Landing 8: a kit's slots become the catalog's

**Status: built and run on unit 1, 2026-12-02; branch `kit-slots` (HEAD at this record's commit), not yet merged into
`main` (the owner's go).** Design: the spec; the programme's row:
[53](53-upstream-capability-programme.md). This record holds what shipped (§1), where a kit's slots run (§2), the pool
(§3), `dsp_hash` (§4), the budget (§5), the unit's load and the optimisation round (§6), the owner's four decisions (§7),
what landing 5 reuses (§8) and what is left (§9). The install of the unit and its way back are in the workspace memo,
not here (`../../../FM1-HISTORY.md`, 2026-12-02).

## 1. What shipped

- **A kit's Insert 1 and Insert 2 are the catalog's slots**, on the kit's pair, after its bus filter and before its
  level, pan and keys' sends (`drum_post`). `synth_kit_set` tells them from the kit's bytes (`epar`, once a stretch),
  `synth_kit_slots` runs them, `synth_kit_ring` says whether the kit renders on while they ring. `dl_char`, its three
  76 B buffers and its shed clock are gone (the kit's Insert 1 sheds with the ladder per slot now, like a track's).
  Upstream: LOOM `543e088`'s `synth_kit_slots`.
- **Insert 2 on a kit.** The whole catalog but `ring` and `tape` is offered as a track's is; ring and tape run on a kit
  as **stages** (`efx_slot_rings`): ring at C4 (`KIT_RING_HZ`), tape without its wow. A kit's Insert 1 bytes keep their
  meaning (`TP_CTYPE` ids 0 to 7 are the catalog's `EF_OFF..EF_SAMPLER` in the same order).
- **The kick feed.** `drumline_render` takes a `kick` argument (LOOM `ad7e73d`'s `drumline_render_kick`): the kicks
  alone, in the first core's pair, for a slot that hears kicks. Nothing hears them until landing 4's rumble
  (`efx_hears`, `efx_host_hears`, the runner's side input exist and are tested); a kit whose slot hears kicks is never
  the shared kit.
- **A silent kit** shows "not playing: no drum unit" on its slot's line (upstream says nothing there: a difference, 56
  §5, because a slot with no unit under it is silent and the line says why).
- **Pages.** A kit's FX page is four pages, Insert 1, Insert 2, Sends, Throws, upstream's (55). The one slot page, its
  list and its "no memory" serve a kit as a track.
- **The store is unchanged** (§7, decision 4): no converter, no new section, no version bump.

## 2. The cores' answer: where a kit's slots run

(Spec §2.) A kit that is not shared renders whole on the first core inside `render_drums`, slots included, before the
first core's first voice; the queue gives the second core more synth voices meanwhile. **The shared kit**'s halves meet
where they met, and its slots run on the second core (`ws_bus2`) **as soon as both parts are done** (it has rendered
every kit voice it took, and the first core's part is done: `kit_post2`, checked after each item it takes), else on the
first core after the join. The fault path skips the kit's items when `ws_bus2` is set.

The first build ran the shared kit's post at the second core's queue's end; the unit's run showed that the plate then
ran there whole while the first core waited (§6). Three changes followed from the owner's optimisation round, all in
the same branch: the post as soon as both parts are done; the queue turned for whichever core frees first; and the
shared-kit rule applied only in short stretches (§6).

`split_drums_test` is the byte-for-byte check, one core against two, and now four runs. The host runs the second core's
job at once, so it gained `LOOM_C2_DEFER` (1: a job held to its wait; 2: the voices' job held and one that posted the
kit reports failure, `eng_c2_voices`, host only). Under it: 430 stretches take the second-core post (411 once the
short-stretch rule is in), and the fault-path run is the same WAV as one core (it FAILs with the skip removed: 422
stretches differ). `kit_post2` costs 36 B of the second core's stack: CPU1's deepest is 1,488 of 2,560 B.

## 3. The pool

A new project's sends hold 45 of 66 blocks and a new project's kits hold none (Insert 1 off, Insert 2 bytes 0): **21 free
on a new project, 9 with a kit plate** (a plate asks 12; measured on the host, `kit_insert2_claim.xy`: a kit's Insert 2 at
mix 0 asks no memory, and a plate loaded in a kit claims the pool after a load, `poolfree 9`). A kit's places are its
track's, claimed in the existing order (sends and master, then tracks by number, Insert 1 then 2). Spec §5's table of
what each slot takes stands as written (phaser 1, chorus and lofi 3, plate 12, delay 11 at 1/8 and 23 at 1/4, lush 33,
rumble 2); a refused slot passes the kit dry and the list marks it "no memory". A kit's knob from `i2ef` off leaves mix 0
and so claims nothing, by design (a synth the same).

## 4. `dsp_hash`

**624 cases: 603 unchanged, 14 moved by design, 21 new.**

- **New**, in two steps. First the parent's behaviour pinned (16: `kit <type> <mix>` for the seven types at mix 64 and 127,
  and the two controls `kit off` and `kit drive 0`), the 603 at 0 differ. Then, with the landing, four more (`kit i2
  phaser`, `kit i2 chorus`, `kit i2 plate`, `kit i2 ring`) and `drum kick feed`: 16 + 5 = 21.
- **Moved**, the 14 kit character cases (seven types, two mixes): the slot starts from silence and its mix glides up (the
  start fade, about 10 ms), the 7 at mix 64 differ at rounding after it (the runner mixes outside the stage), ring at both
  mixes differs throughout (its depth glide a 32-frame piece at a time, not a call). The two controls and the other 603 do
  not move. `kit_floor_test` (its own `run kit-floor` line) measured **0 difference from frame 4,096 on** for the mix-127
  non-ring cases, within the floor for the mix-64 ones, and ring printed; it fails a silent case and one with no start fade
  to measure. The slew test gained a kit column (amount, tone and mix turned on a kit's pair, within `SLEW_DB` 6).

## 5. The budget

Against Task 0's baseline (build `D86CA053`, the tree this branch left; the unit's parent is `24EEB23D`):

| | Baseline | Before the optimisation round | HEAD (`A8E19B15`) |
|---|---|---|---|
| Image, B | 537,088 | 538,052 | 538,200 |
| Free SRAM, B | 42,176 | 42,400 | 42,400 |
| RAM code, B | 30,584 | 30,584 | 30,600 |
| `SYNTH_BYTES` | 20,864 | 20,864 | 20,864 |
| `dsp_hash` cases | 603 | 624 | 624 |

The image is **+1,112 B** linked flash against the baseline and free SRAM **+224 B** (the three 76 B `dl_ch` buffers gone),
RAM code +16 B. The pool is as before. What this reduces: source (the kits' second character path and its shed clock
go) and SRAM; it adds flash and a capability. The pool's share is stated in §3. The round's `kit_post2` and the queue's
turn are the +148 B of image and +16 B of RAM code between the middle and last columns.

## 6. The unit, and the optimisation round

Unit 1, 2026-12-02; the install, the pre-run backup, the restore and the keep decision are in the workspace memo (see
`../../../FM1-HISTORY.md` 2026-12-02), not here. `tools/load_probe.py --song`, 60 s a run, `aud all` means in %. Slots 4
to 7 are the demos (harbor, mirrorball, dust, whale), slot 3 the owner's song, slot 8 a deliberate project (harbor's
kit with a drive on Insert 1, then with a plate on Insert 2). Zero drops and zero "no crash recorded" lines in every
run quoted.

| slot | parent `24EEB23D` | landing 8 as first built (`18399ac1`) |
|---|---|---|
| 3 owner's song | 53.6 / 53.7 | 54.3 |
| 4 harbor | 60.5 | 60.9 |
| 5 mirrorball | 59.8 | not run |
| 6 dust | 58.5 | not run |
| 7 whale | 55.8 | not run |
| 8 harbor, kit drive | 60.6 | 61.8 |
| 8 harbor, kit drive + plate | n/a | **69.1**, worst 122.4, **2 guard trips**, 0 drops |

A drive on a kit costs about a point; a plate on its Insert 2 cost eight and tripped the overload guard twice in 60 s.
Per the plan's step 4 this was the stop, and the owner ordered an optimisation round. The unit's summaries are under `reson8/build/unit-kitslots/`; the steps, each measured on the unit:

1. **The shared kit's post as soon as both parts are done** (`2b8562f2`; see §2). The plate had sat at the second core's
   queue's end: wait 11.0 to 5.5 %, guard 2 to 0 in two runs, slot 8 69.1 to 67.7, worst 122.4 to 121.2. Harbor alone
   60.9 to 60.7.
2. **The fault path** (`49c66cba`): a second core failing after the post no longer re-renders the kit's voices into a
   timeline that already holds the posted kit (a likely click). Host-tested with `LOOM_C2_DEFER=2`.
3. **The queue's turn** (`b200950b`, tidied in `7e1d30f8`): when a kit is shared or the second core is late, the synth items
   after the kit's are reversed, so the dearest sit at the first core's end and whichever core frees last takes a cheap
   one. **This one is not about kits: it changes the order every song's voices are taken in, on one rule (a kit shared
   or the second core late; one core never turns it)**, so it reaches the plain songs, and their figures are its own:
   slot 4 harbor 60.6 to 58.1, slot 8 67.6 to 67.3 (worst about 123 to 119), slot 3 52.1 (the older build 54.3), wait
   2.2 / 4.2 / 1.9, guard 0. On the FM-1 only the voices' summing order moves (rounding); the host's costs are flat, so
   the order itself is device-only and `synth_test` checks the reversal on known queues.
4. **The shared-kit rule in short stretches only** (`bc59100d`, then `863c0ecf`, the owner's option 2). Not sharing the kit
   while the second core is at the effects' job fixed the short first stretch's wait (+8.7 to +12.6 points down to about
   0) but also unshared it in every block's first stretch: the means rose a point (slot 8 +1.2, slot 4 +0.8, slot 3 +1.6).
   Gated to stretches under `KIT_LATE_N` = 128 frames (the worst blocks' short stretches were 8 to 83, the long ones 173 to
   248), the means come back most of the way and the worst-block gain stays. 64 frames reads the same within 0.1.

**Where the unit ends, at HEAD (`A8E19B15`):**

| slot | mean | worst | guard | wait | before the round (first build) |
|---|---|---|---|---|---|
| 3 owner's song | 52.6 | 92.6 | 0 | 1.9 | 54.3 / 102.6 |
| 4 harbor | 58.5 | 103.5 | 0 | 2.2 | 60.9 / 105 |
| 8 harbor, drive + plate | 67.6 | 113 to 114 | 0 | 4.1 | 69.1 / 122.4 / 2 trips |

Two runs of each slot agree to 0.1; drops 0, "no crash recorded", `ring 2 min 1 under 0`. The means are about 0.3 to 0.5
above item 1's; it is either the cost of rendering the kit whole on core 1 in the short late stretches, or code layout
(AGENTS: layout alone moves the worst block about 2 points; the means are not worth chasing further). Slot 4 and slot
3 end **below** the parent's means (58.5 against 60.5; 52.6 against 53.6) because of item 1's turn.

**The plate itself.** The plate's kernel (`do_reverb`, inlined in `fx_source`) costs about 13.6 points a block summed over
both cores on the unit, twice the host model's instruction-count estimate (+6.9); the split is now about as even as two
cores make it. **Tried and not kept: the kernel in RAM** (branch `reverb-ram-trial`, `fcb32c80`, not merged): slot 8 mean
-0.95, worst -4, for 2,784 B of RAM code (free SRAM 42,400 to 39,616 B) = **0.35 point a KB**, under the 1 point a KB
bar and not one of the heavy engines the rule names; plain songs do not run that kernel (slots 4 and 7 as controls read
0.0 and -0.2). **Decided: the reverb stays in the flash.** Options not taken and left to the owner's
ear: the plate at a lower rate, or a kit's plate refused while a send holds one.

## 7. The owner's decisions, 2026-12-02

1. **The kit's character on the catalog's rows sounds slightly different, accepted unheard**: the ~10 ms start fade,
   amount and tone gliding, ring's depth a piece at a time, a per-kit shed fade without the 32-frame staircase (57 #30
   closed), a kit holding a slot rendering 0.1 s past its last hit. §4's moved set is accepted without a listen.
2. **A track turned into a kit keeps its Insert 2** (ours: past `NTP_SOUND`, one rule for every track), where upstream's
   slots reset with the engine.
3. **A kit's sends do not hear its inserts: upstream's rule, as a rule.** A send hears what comes before it. A kit's sends
   are per key (`DP_SEND1`/`DP_SEND2` on each key), taken from each key before the kit is summed, so they come before its
   bus filter, Insert 1 and Insert 2; a synth track's one send pair is taken after its inserts, so its sends hear them.
   Sends taken once after a kit's inserts would lose the per-key sends; running the inserts again on the send buffers
   would cost two more sets of pool memory and two to three times the effect's CPU.
4. **No backward compatibility, no old/new conversion; the store does not change.** The landings are built in one go and
   the songs predate them. The plan's Tasks 1 and 3 (a frozen store fixture, `CT_KSLT`, the converter and the rewrite on
   open) were built, reviewed and then **dropped**; the branch was reset and Task 2 re-landed. What an older save does
   instead (spec §6): a kit's leftover Insert 2 bytes, kept from a synth turned into a kit or written by CC 95, were inert
   and are **now audible on the kit** (and its lanes on them); accepted, and unit 1's store holds none (the only Insert 2
   in any slot is slot 8's T6, a synth). A kit's Insert 1 bytes keep their meaning.

## 8. What landing 5 reuses

(Spec §2.) After this landing every kit's slots run before its `drum_post`, never after, on whichever core, and
`drum_post` is the one place a finished kit enters the groups. Landing 5's drums group filter (on the drums' pair and
their sends, after every kit) therefore moves `drum_post`'s two send targets from `s1`/`s2` to the drums' own pair (two
more buffers) and runs once after the last kit's post: the shared kit's, after the join in `render_sub`, or at
`render_drums`' end when none is shared. Nothing in the slots or the kick feed changes for it. What it cannot reuse: the
two buffers and the filter's CPU, which sits on the first core after the join. Landing 4 owns the synth track's insert tail
(its design's §2) and uses `efx_slot_rings` and the kick feed.

## 9. What is left

- **`late` is computed twice** around the shared-kit choice; compute it once there (readability, no behaviour).
- **On a real second-core fault the synth voices are re-rendered** after the second core had already added some. This was
  so before landing 8; the host test cannot hear it (`LOOM_SOLO`), and the kit is no longer part of it.
- **`dsp_hash.sh`'s line width**: a comment line is 136 columns, in a file that already has others over 120.
- **A kit's tail ended keeps an old Insert 2 pool claim until the next hit** (the same rule as a synth bus).
- **The slot page shows "no drum unit" when the slot is off**, the spec's literal reading.
- **Ruled, parked**: `kit_units` copies `ins_tell`'s rule (a host estimate only), no `bandnew` in the dropped fixture.
- **The plate's cost**: the kernel itself; a same-output rewrite would chase the smaller part of the unit's cost (the
  model's count is half the unit's), so a hardware bench of the plate (`XY_BENCH`, `tools/hw_bench.py`, whose "plate" is its
  own Dattorro, not `do_reverb`) comes first.
