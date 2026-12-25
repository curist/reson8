<!-- SPDX-License-Identifier: MPL-2.0 -->
# Upstream capability programme: the features upstream LOOM grew, in RESON-8's own shape

**Owner's direction, 2026-11-27; the why, 2026-12-01.** RESON-8 is the instrument at the rated clock (320 MHz at the
bootloader's voltages), where upstream went to 360 and 396 MHz; so optimisations weigh most, quality-of-life and
ergonomics are valued, and a capability comes only if it fits the rated budget. The standing rule is
[SYNC](../upstream/SYNC.md), "What we take, and why"; this programme applies it. Four kinds of upstream change are
wanted: **capability** (things the instrument can do that it could not), **quality-of-life** (the same capability, less work to reach), **fixes**
(a defect we share, taken as the sync rounds already do) and **optimisations** (the same behaviour in less flash, RAM
or CPU). Each capability is its own landing on this tree's store, and **how it is ported depends on where it runs**
([SYNC](../upstream/SYNC.md), "What we take, and why"): audio-path DSP is rebuilt in this tree's
shape and measured on the unit, since at 320 the measurement changes what ships; control-rate and sequencer logic,
pages and the store's plumbing follow **upstream's code** — its names, structures and function boundaries — adapted
only at the seams this tree forces, each listed in the landing's design. Landings 2–5b predate the rule and stay as
built; MOD (6) is the first under it.

**The pages are upstream's too**: where upstream has also solved a UI or ergonomic problem — the
page set and its order, a page's layout, a knob's behaviour, a list's conventions — we take **their solution**, so
there is one design to maintain and the next sync's UI work applies here instead of being adapted line by line. Our
own pages stay only where upstream has no equivalent, and every such difference is written down (see "Pages and UI"
below) rather than discovered by a sync.

Sound engines stay **out of scope**: RESON-8 chooses its engines (hybrid, pm, pulse, lofi, frames, h1) by its own
criteria — CPU at 320 among them — and upstream's tartan, lace, velvet, tulle, knit, rayon, cane and the sample bank are not part of this
programme.

Fixes need no programme: the sync rounds keep taking them as they arrive (`docs/upstream/SYNC.md`). This page holds
the capability and quality-of-life work, and the optimisations that are independent of it.

This page is the programme's design: what is wanted, in what order, under which constraints, and what each landing
must show. It is not the status list — [the roadmap](ROADMAP.md) says where it stands and [the to-do](TODO.md) holds
the next move per landing; a finished landing is a line here and a record in `NN-*.md`. Each landing still gets its
own design and plan under `docs/superpowers/` when its turn comes.

The upstream range is the 2026-11-27 sync round's triage ([`docs/upstream/SYNC.md`](../upstream/SYNC.md), "Round
2026-11-27": all 183 LOOM commits of `22d9613..9ed457d`), plus what the 2026-11-29 and 2026-11-30 rounds added to it
(the delay's memory and the NO MEMORY convention into landing 2; the USB audio band and the mod envelopes' knob order
below).

## What is wanted, per upstream band

The middle column is the capability — what a player gets. The right column is the part of this tree it has to meet,
which is what makes each one a landing rather than a port.

| Upstream band | The capability we want | Our shape, and what it costs |
|---|---|---|
| The one effects list (~28 commits: `c1390d0`…`8720ed9`) and the effects' glides (`8720ed9`) | **An effect in any of the places an effect goes**, the memory shared and only what fits offered; **nothing steps** when a knob, a lock or an LFO moves one | **Landed (landing 2, [56](56-effects-list.md))**: a catalog, one pool of 2 KB blocks, the slot runner with ~10 ms glides, Insert 1/2 a track, the two sends and the master's colour as places, container 2 with the FX I/II pick and the delay's TIME converted |
| The inserts + rumble band (12: `6093eee`…`2ab9df7`) | **An insert on a track**: tremolo, univibe, rat, autowah, juno chorus (upstream's simple echo became its delay, `543e088`, which is here); the **rumble** as a low end that ducks under the kick | **Landed (landing 4, 2026-12-02, [68](68-residual-catalog-rows.md))**: the six catalog rows — tremolo, autowah, univibe, juno, rat and rumble, ids 13..18, upstream's sound at `6bcf91c` (bit-exact, rumble's folded constant at −144.5 dBFS), on a track's Insert 2 (a synth track's and a kit's) and on FX I/II; juno 1 pool block, rumble 2. A synth track's Insert 2 now rings out after its notes (0.1 s, then while it rings; a tail's block runs Insert 2 alone). Rumble hears the kicks alone on a kit (landing 8's feed). Every row's picture is upstream's, the five older rows' too. One quick unit pass: rat +1.5 and rumble +0.7 points over the chorus, the bar waived by the owner |
| The lock ramps (`072cca2`) | **Pattern locks that ramp without cutting the render into stretches** — upstream measured 80.7 → 74.7 % mean load | **Landed 2026-12-01** ([61](61-lock-ramps.md); in `main`, the merge of `lock-ramps`; unit 1 runs it): a pattern's ramps put once a block, `chunk_cap` gone. The audit corrected the premise ("every ramp target glides, which landing 2 made true"): a pattern lane reaches landing 2's slots only through a synth track's own inserts (the FX sends' slots and the master's values are MOD's, landing 6), and some targets step (sends, engine knobs, a kit's filter coefficients); the renders found no row needing the chunk, so the exact port was taken. On the unit: ramps' `aud all` 46.91 → 32.18 %, stretches a block 4.01 → 1.05 |
| Master FX + Master CLIP (`cb4bf4d`, `2597a49`…) | **An effect on the master**, and a **soft clipper** (CLIP, its drive named PUSH) between the level and the limiter | The master's place was already a catalog slot ("Master color": `off`, `tape`, `sampler`); landing 5a widened it to the whole catalog, replaced the page, and added the clipper as a small DSP with its drive/knee measured and its own glide. Data: a new section |
| The master filters (`b41d5db`, `ae0f33d`) | **A DJ filter on the drums group, one on the melodic group and one on the whole mix**, on a GLO page | New DSP (a 12 dB state-variable filter, stereo) and the master's values. The group filters run on each group's pair **and its sends** before they meet, so the drums' needs **routing work here** (taken, to match upstream; landing 8 left it one place, every kit's slots running before `drum_post`, the only entry to the groups: [66](66-kit-slots.md) §8): a kit's sends go straight into the shared `s1/s2` today (`engine.c` `drum_post`) and the shared kit is split across the cores, so the drums get their own send pair (two more buffer pairs in pool RAM) and a point after both cores' kit parts; upstream needed a second loop in the master's RAM code for it (`master_tail_f`, dropped again in `ae0f33d`) — the CPU cost is the design question. Data: a new section |
| The MOD track (upstream's MOD as at `0c03d2b`: `118ed9c`, then its code through `50fa4c3` and the copy review; `118ed9c..3b6fb68` holds two commits, the design) and the range's per-voice Mod env 1/2 (`4c43de6`) | **Automation lanes**: an aux track whose patterns drive any parameter over time, with glide or step a lane, targets chosen or learned; **two mod envelopes a voice** | Our sequencer's patterns, scenes, locks and song, on the one clock (in, `93ce0410`). MOD's lanes come from the project's shared lane pool (96, beside the p-locks) and reach the voices through the lock path at control rate; they never touch `voice_chunk`. The envelopes are separate: their own 23-target list (`ME_TARGET`, synth engines only) read per voice in `voice_chunk`, +864 B of synth state upstream; a MOD lane can move the envelopes' values, nothing more. So they land apart: MOD in 6, the envelopes in 6b. Data: MOD 48 B (patterns and a scene column at `patterns_t`'s end, in PATT by upstream's prefix rule, not a new section: owner, 2026-12-04, decision 1; **MOD landed 2026-12-05, [71](71-mod-track.md)**); the envelopes 14 B a track (track parameters in `par[]`, packed in `SETG`: no old saves are kept, below). **The envelopes' knob order and defaults come with them** (`c45306c`, `e50c0d0`): ATTACK, DECAY, RELEASE, AMOUNT on the knobs and TARGET, SUSTAIN, LOOP on SEL, RELEASE defaulting to 64 as DECAY does — upstream first put RELEASE on SEL at 40, and a long decay with sustain 0 then dropped to 0 at the note's end |
| The mixer and page ergonomics (`f7c62c3`, `796d488`, `f823f6c`, `69c6b13`, `6dc6ec2`, `befcf7b`, `973c749`) | **Mutes as mixer states with wet-only**, the **arp's 1/4D**, a **low cut** on each voice, **envelopes to ~40 s**, **Play's retrig**, a **silent kit's Engine page** | Each is small and meets a page or a knob this tree designed itself: a band of small landings, each with its own page decision and test. All but the low cut are free at audio rate; the low cut is a filter a voice, so it is measured like a capability (`3574aca`, `541aca7` — HOME + knob resets and the centre catch — went with landing 1b) |
| **The USB audio band** (12, from the 2026-11-30 round: `d35b932`, `7f2ebca`, `8ad4f7a`, `7641639`, `c51f758`, `239671f`, `cab98a3`, `02826ac`, `fd091ff`, plus the simulator's and the docs') | **The computer's audio as an input to the instrument** — heard through the FM-1's mix, or taken by the app (a mixer track, its level, pan, inserts, recordable) — and **the recording side improved**: 24-bit both ways, the input on the computer's clock, the output asynchronous, two named devices, and the rings lent by the app instead of static RAM | **Not wanted** (no computer audio into the FM-1). Only the band's `usb_audio_mem` hooks are taken, by AUDIO TO, so that Bluetooth audio and the recording side share one block lent by the app; the playing side, the route, the page and `01c74c5`'s serial digest stay out. Our recording side (`usb_audio_in = true`, 10 channels) is unchanged |

**Not this programme's**, though the same rounds brought them: **the live mirror** (`38511d0`, `a1f509a`, `9294c39`:
no app here mirrors its screen, and the 2026-11-29 round put it out of scope — ~10 KB of code and an effects block for
a demo tool; a capability of its own if the owner ever wants the screen on a computer), and **the panel clock**
(`9272e82`, `4a2b9fa`: a platform change waiting on a device check of each unit's panel, a row in [the to-do](TODO.md)).
`usb_serial` (`31b77b2`) was already ours (`app/fm1.toml:9`, since 2026-11-20).

## Pages and UI: upstream's solution, and where we still differ

Our page set was already close to upstream's — the same Arrange/Song/Steps/Bar, the same Engine/Play/Play 2/Sub/Env
group, the same Mix and Setup — so this is a convergence rather than a rewrite. Landing 1b took the conventions
([55](55-pages-and-ui.md) holds the full table against upstream `9ed457d`, a reason a row) and landing 2 the slot
pages. What still differs, and what ends it:

| Upstream | Ours today | What happens |
|---|---|---|
| `P_MFILT` (master filter) | **Master filter**: KNOB 1 drums, KNOB 2 melodic, KNOB 3 mix, KNOB 4 the resonance of all three; CC 30, 31, 74, 71 | done 2026-12-04 (landing 5b, [69](69-master-fx.md) §5b): upstream's words and pictures; `draw_mfilt` without MOD's master targets until landing 6 (in since: `mod_shown(MODT_MST, …)` and `mod_tgt_name`, [71](71-mod-track.md)) |
| `P_MASTER2` = **Master FX** (a slot of the catalog) | **Master FX**: the catalog's slot, the whole catalog (landing 5a, [69](69-master-fx.md)) | done |
| `P_MOD` (the MOD track's page), and the MOD track's **own eleventh Arrange row** (`MD`) | — (MOD VIEW is here, `pages.c`) | done 2026-12-05 (landing 6, [71](71-mod-track.md)): upstream's page, "Lanes", the 33rd; the `MD` row and black key 11 |
| **Mix as a mixer**: mutes as mixer states, wet-only, the marks in the number's place | Mix's mutes are the scenes' | the ergonomic band (landing 7), now that the effects list gives "wet only" something to mean |
| A send's own filter on a page | **the same as upstream**: the FX track's page 2 (HP, LP, TO FX II, and our WIDTH), the same values on the FX pages' SEL list ("send"), CC 74/75/93. Neither tree reaches page 2 from the panel (`page_button` returns an effect track to `ui.last_inst`, since `dd795b77` here) | a reachability fix in the ergonomic band (landing 7): EDIT from Mix opens it, a difference from upstream that 55 lists when it lands |
| `P_OSC2`, `P_KMOD` (knit's osc 2 and Mod page) | — | n/a: knit is not here |
| Their help cards, hints and screen-reader wording for generic pages | ours, in our voice | followed where the string is generic (a knob's name, a list's row); ours where the page is ours |

**What stays ours, with a reason each:** the engine pages of engines upstream does not have (`h1`'s instruments,
`frames`, the hybrid's sets), the lock editor and the p-lock latch, the Debug page, the screen reader's audit strings,
undo/redo on HOME + OCT−/OCT+ (`70556adb`), and eight project slots under the product's name. Those are features, not
divergence; [55](55-pages-and-ui.md) lists them beside the differences so the next sync can tell the two apart.

## Optimisations from the same range

The **optimisations** weigh most in this programme ([SYNC](../upstream/SYNC.md), "What we take, and why"): at 320 MHz
the headroom upstream sized its features against is not here, and several of these pay for the landings' memory. Most
are independent of the feature landings: each is taken with a measurement on the unit and a `dsp_hash` verdict (0 differ, or a designed set of
moved cases), and each states which of source, linked size or runtime it reduces.

| Upstream | What it gives | The first step here |
|---|---|---|
| `8b5d76e` | `main_stack` 24 KB → 12 KB, measured: 12 KB of SRAM back (~5.9 pool blocks) | Measure this tree's main loop's stack depth (`base/tools/stack_depth.py`, `tools/c1_stack.py`); the same cut only if our margin holds. **The named lever** for the SRAM margin and for a project the pool refuses (below) **Taken our way 2026-12-01** (`b52b231d`): 12,288 / 5,120 on static worsts with `stack_check` on for good ([59](59-sram-corners.md) §1) |
| `34509a9` | 8 KB of SRAM back by lending two of the data cache's eight ways as RAM, with a start-up test | `base/bsp/chip/fm1_cache_ram.h` is vendored; the app places its objects there (`LOOM_CR`-style section) and stops if the test fails. Needs a device run: the flash's data on six ways measured nothing upstream. **Not planned**: it was the lever for a margin under 300 B, which the stacks and AUDIO TO have answered, and it trades RAM for an audio-CPU risk ([59](59-sram-corners.md) §4). Reopened only if a landing runs short of SRAM, with the unit's `aud all` means with and without |
| `12f3c78` (the voice part only) | a sub-block of exact silence into a resting voice skips its filter and outputs: bit-exact CPU | **Measured, not taken** (2026-12-01, [62](62-exact-silence-voices.md)): quiet in 0–0.15 % of an engine's sub-blocks here (0.025 % of the owner's song's), against lace's 40 % upstream; look again with an engine that rings out under a held note. Its host check (`SYNTH_QUICK_CHECK`, dead since `04279c35`) repaired and run by `make test` |
| the `size_fns` series (`4cb74bd`, `0fe7d3f`, `3a9b88c`, `d5149de`, `2b9040f`, `c0dcf3e`, `5947123`, `07b07c1`, `538f446`, `5e376d1`, `bd66029`) | flash back for code that never runs per sample | `cold_helpers` and `share_math` ported 2026-12-06, 8,240 B of linked flash recovered with SRAM unchanged. Bus gains separately moved into RAM for 672 B. The remaining passes stay parked. See [the size and bus gains record](../upstream/SYNC.md#cold-dsp-helpers-shared-math-and-bus-gains-2026-12-06). |
| `31d79e0` | the DSP's rooms sized to their structs on the device | **Taken 2026-12-19**: our device structs measured 22,920 B (`synth_t`), 1,132 B (`master_t`), 2,256 B (`drumline_t`); `SYNTH_BYTES` 22,952 → 22,924, `MASTER_BYTES` 1,792 → 1,136, `DRUMLINE_BYTES` 2,264 → 2,260 (host 2,268), and `synth.c`'s knob/name tables with `tp_info_par`'s two rings to `.spare` (850 B). `FXSLOT_BYTES` left 5,760: no device slot allocation uses it (the slots are `EFX_SLOT_BYTES` 216 in the pool; `fx.c`'s asserts tie it to `FX_STATE_BYTES` and the chorus line). Free SRAM 12,776 → 14,296 B (+1,520), image 621,528 → 621,556 B (+28), RAM code and stacks unchanged; `.spare` 12,932 → 13,772 B (76 B left); `make test` 437, `make check` clean ([SYNC](../upstream/SYNC.md#31d79e0-the-dsp-rooms-to-their-structs-2026-12-19)) |
| `a6d79b4`, `e85cc0d`, `8e7ef8b`, `920784d` | the profiler's parts, `perf_read --stacks`, the effects' bench, the kit's instruction ceiling | Tooling; taken when the measurement they make is the one we need |

Already settled: `bcdd6c3` (the kits' state in `.spare`) gave 8,768 B back, and `7f16f87` (the kits' scratch in the
bus buffers) yields nothing here — a kit whose voices are shared across the cores keeps its first-core sum in the bus
pair until after its voice loop ([56](56-effects-list.md) §1). `3b916e5` (the 909's voices ending under −100 dB) is
n/a: this tree has had no 909 bank since 2026-11-03. The rest of upstream's band (the effect slots'
bookkeeping at size, the sequencer's steps at size, the pool cleared a slice at a time, the effects' buffers in the bus)
is about structures the landings build, so it arrives with them.

## What is out of scope

- **Sound engines**: tartan (Chordism's four-voice chords), lace (modal resonator), tulle (granular, and it needs the
  sample bank this tree removed), velvet (upstream dropped it in the same range), knit, rayon, cane, and the sample
  bank itself. RESON-8's engines are chosen by this tree's criteria; the h1 route (X1 instrument, X2 algorithm) is the
  path for new instruments here, and it arrives as its own design, never as a sync.
- **Upstream's pages, project-format numbers and preset band** wholesale: we build these capabilities into our pages
  and our container (see the store rule).
- **Upstream's demo songs** (their scene, their engines) and their measurement records.

## The rules this programme works under

- **The store.** Our projects and presets are our own container ([`container.h`](../../app/container.h), `CT_VERSION`
  2 since landing 2, reading 1..2), sectioned by tag with its own length and CRC; the rule is written above
  `project_load` ([54](54-store-rules.md)). **This programme keeps no old saves loading and converts none** (decided
  below): new data takes the simplest form a new build reads correctly (a section, or a track parameter appended to
  `par[]` and packed in `SETG`), a changed meaning gets no converter, and nothing is kept so that an older build reads
  or carries it. Every landing that touches saved data states what it adds, and that a project saved and reloaded on
  the new build round-trips. A device run over a real project comes before any install that changes it, with
  [`make backup`](../../BUILDING.md) first.
- **Memory.** Two budgets. **SRAM**: the margin above the 8,192 B gate, under 300 B after landing 2, is ~14.9 KB
  since the stacks (free SRAM 23,096 B, `b52b231d`) and ~30 KB once AUDIO TO lends its block (15,360 B more; the
  roadmap has the current figure). It is still the budget every landing spends, so a landing states the SRAM it
  takes and the margin it leaves. **The effects pool**, nearly spent: 66 blocks of 2 KB (135,168 B, inside
  the `.pool` region beside the synth, the kits and the band's strings); a new project's sends hold 45, and a track's
  1/4 delay beside them is 2 blocks short, so the pool refuses honestly (a track's slot dry, a send silent). A landing
  states its pool and SRAM bytes and the free share it leaves.
- **CPU.** This is the instrument's bottleneck, and at 320 MHz it has less room than upstream's feature was sized
  for: a landing whose load does not fit is cut down or not taken. Every landing states the load it adds or saves, measured on the unit
  (`perf_read.py`, the `aud all` means, and `ring … under` as the number that matters musically), never on the host's
  instruction model alone.
- **The audio path stays bit-identical unless the change is meant to be heard.** `dsp_hash` is the gate: 0 differ for
  a change that is codegen or plumbing, and a stated, designed set of moved cases for one that changes the sound.
- **One landing, one reviewable change**, with a working system at every checkpoint: after each landing the instrument
  boots, plays the demo songs and saves. No landing is provisional work a later one deletes.
- **The review gate holds every landing** (`reviewer`, uncapped), and a record in `docs/reson8/NN-*.md` when it lands.
- **The toolchain is our native `PI32V2_LLVM`** (decided 2026-11-29), so every landing's size and load is measured on
  it; upstream's open toolchain is a parked non-goal.

## The order, and why this one

By the rule first — optimisations, then quality-of-life, then the capabilities that fit — and by dependency inside
that, not by upstream's own order. The landings keep their numbers as names (the to-do and the records cite them); the
sequence is the list below. Done:

1. **The store's rules, made concrete** — [54](54-store-rules.md) (2026-11-27).
1b. **The pages and UI conventions, upstream's** — [55](55-pages-and-ui.md) (2026-11-27). Before the effects, so the
   slot, MOD and master pages are born in that shape.
2. **The one effects list**, with the glides — [56](56-effects-list.md), its decisions [57](57-effects-list-decisions.md)
   (2026-11-29–30). First because the catalog makes every later effect a row, the store converts once, and the glides
   are one function instead of one per effect.

Next, in this sequence:

- **`e8292bc`, the keys on time** — a fix, not this programme's: the 2026-11-29 sync round's last owed port, held
  until the effects list was in. It touches the key path, the render's queue and a new interrupt (a 1 kHz tick, whose
  cost is measured too), so it is its own landing with its own plan, review and device run ([the to-do](TODO.md),
  [SYNC](../upstream/SYNC.md)). **In `main` 2026-12-01** (+788 B, 88 B SRAM); the device run is in the workspace memo.
- **3. The lock-ramp change** (`072cca2`) — **done 2026-12-01, in `main`** (the merge of `lock-ramps`; [61](61-lock-ramps.md); unit 1 runs it): the exact port, every pattern lane's value put once a block. With ramps running the unit's
  `aud all` fell 46.91 → 32.18 % and the stretches a block 4.01 → 1.05; the songs without ramps moved ≤ 0.08 points;
  image −52 B, free SRAM unchanged. Its renders found the shared LFO's rate following the stretch cuts (fixed 2026-12-06, [61](61-lock-ramps.md) §2.1).
- **The rest of the optimisations**: `8b5d76e` (the main loop's stack) is **taken our way** (2026-12-01, `b52b231d`,
  [59](59-sram-corners.md) §1) and AUDIO TO's shared block is the other SRAM corner (59 §2), so the margin these were
  ordered for is no longer short. What is left keeps its place by the rule (optimisations first): `12f3c78`
  (exact-silence voices) is **measured, not taken** (2026-12-01, [62](62-exact-silence-voices.md): quiet in 0–0.15 %
  of an engine's sub-blocks here against lace's 40 % upstream; look again with an engine that rings out under a held
  note), and the restore's buffer lent by the app (59 §3) is **built** (2026-12-01, branch `restore-buffer`,
  [63](63-restore-buffer-lent.md): `proj_stage` lent, not `io_buf`; free SRAM 38,376 → 42,216 B; **in `main`**,
  unit 1 runs it).
  `34509a9` (the cache's ways as RAM) is not planned (the table above), and the rest of the
  `size_fns` series stays parked after the two passes above landed on 2026-12-06.
- **7. The ergonomic band**, in whatever order the unit asks for them: mutes/wet-only, the arp's 1/4D (appended to 2's
  division list, not a third one), the longer envelopes, Play's retrig, the silent kit's page, the sends' page 2 reachable from Mix (EDIT; upstream cannot reach it either), and the low cut — the
  one item that costs audio-path CPU (a filter a voice), so it carries a load measurement and may come in cheaper than
  upstream's or not at all. **In three sub-landings** ([65](65-ergonomic-band.md)): **7a, the pages, done 2026-12-03 (branch
  `landing-7a-pages`, in `main`)** — EDIT from Mix opens an FX track's page 2, the silent kit's page, the
  envelopes to ~40 s, Play's retrig (image +812 B, `dsp_hash` 644/0 differ; unit 1 runs it, retrig at no measurable
  cost on harbor). **7b, the mixer and the arp's 1/4D, done 2026-12-03, in `main`, unit 1 runs it** — Mix's
  mutes are the mixer's (audio, wet only, a kit's keys), the arp's 1/4D on the delay's division list, `MIXR` the one new
  section, no converter (image +2,300 B, RAM code +64 B, `dsp_hash` 644/0 differ; harbor +0.16 `aud all`, whale −0.07,
  slot 3 0, [65](65-ergonomic-band.md) §7b.6). **7c, the low cut, done 2026-12-03, in
  `main`** (`222b9de9`) — upstream's mono 12 dB high-pass on each synth voice, Play 2's KNOB 3, in the flash; `TP_HPF` appended to
  `par[]`, a project saved before it refused with no slot (since 2026-12-05 loaded with the low cut off: [54](54-store-rules.md), [65](65-ergonomic-band.md) §7c.8), user presets' low cuts in `PRLC` (image +424 B, RAM code +96 B,
  `dsp_hash` 659/0 differ; unit 1: off +0.24 `aud all`, 60 on every synth track, over off, +1.54 on harbor and +2.15 on slot 3, [65](65-ergonomic-band.md) §7c.6).
- ~~**8. A kit's slots, the catalog's**~~ (`543e088`'s `synth_kit_slots`; match upstream), before 4
  — **done 2026-12-02, branch `kit-slots`, in `main`** ([66](66-kit-slots.md)): a kit's Insert 1 on
  the slot runner (`dl_char` and its shed clock gone), Insert 2 added, both on the kit's pair with pool blocks as a
  track's, the shared kit's slots on the second core as soon as both parts are done, and the kick feed (`ad7e73d`) in
  for rumble. Decisions of 2026-12-02 are recorded below as decided, decision 4 among them: **no store change, no
  converter**. `dsp_hash` 624 (603 unchanged, 14 moved, 21 new); image 537,088 → 538,200 B, free SRAM 42,176 → 42,400 B;
  pool 21 free on a new project, 9 with a kit plate. Unit 1: harbor with a drive and a plate on its kit first tripped the
  guard twice (69.1 %); an optimisation round brought it to 67.6 %, no trips, and the plain songs under the parent's
  (harbor 60.5 → 58.5). **Next move: landing 4**, which owns the synth track's insert tail and uses `efx_slot_rings` and
  the kick feed.
- ~~**4. The residual catalog rows**~~ — **done 2026-12-02, branch `landing-4`; the owner decided its merge**
  ([68](68-residual-catalog-rows.md)): the six rows, ids 13..18, each upstream's sound at `6bcf91c` by its same-sound
  forms (tremolo's one ramp at pan 0, the mono pair once for autowah, univibe and rat, rumble's loop past the duck and
  its folded constant at −144.5 dBFS; juno's steady form under 5 %, not kept), no tradeoff taken; a synth track's
  Insert 2 tail (a tail's block runs Insert 2 alone, a kit's too); rumble on a kit through landing 8's kick feed;
  every row's picture upstream's. `dsp_hash` 640 = 624 unchanged + 16 new; image +14.9 KB (rumble's fast loop
  +4.7 KB, accepted), free SRAM −32 B; pool: juno 1 block, rumble 2. Unit 1, one quick pass on harbor T3 (1 run ×
  25 s): `aud all` over the chorus tremolo −1.96, autowah −0.83, univibe +0.20, juno −1.67, **rat +1.53, rumble
  +0.70**; guard 0, drops 0, `ring … under` 0. The owner waived the bar and merged; the ladder steps stay levers.
  The landing as planned: rat, tremolo, univibe, juno, autowah and rumble — a row each, its
  DSP, its `dsp_hash` cases and the page it joins, the memory ones carrying only an `efx_need` number. A row is admitted on
  its own load, and **one that does not fit at 320 is made to fit before it is left out**, in
  this order: **first the same sound for less CPU** — upstream's algorithm computed more cheaply with nothing given up
  (a specialised loop, coefficients hoisted out of the sample loop where they do not move, tables, restructured
  arithmetic), the `dsp_hash` cases unchanged or moved inaudibly; **then a tradeoff** (control-rate modulation, fewer
  stages, a lower internal rate, interpolated taps in place of a longer line), stated, the audible ones to the owner's
  ear; a row stays out only when no form of it fits, and the rest still land. The design states each row's upstream
  cost, the form taken here and what, if anything, it gives up. These run once a slot on a track's or a send's pair, not once a voice, so their cost does not grow with
  the polyphony; the headroom since landing 2 is mostly SRAM (the stacks, AUDIO TO, the restore's buffer), which pays
  for the memory rows' pool blocks, not for their CPU. *Done when* each admitted row sounds,
  is saved and loaded, and a device run hears it with the demos clean.
- **5. Master FX and CLIP/PUSH**, then **the master filters**: **5a (CLIP and Master FX) is done 2026-12-04 on branch
  `landing-5a-master-fx`, in `main` (`c14b1864`)** ([69](69-master-fx.md) §5a; the unit's figures: the workspace memo,
  2026-12-04); **5b, the master filters, is done 2026-12-04 on branch `landing-5b-master-filters`, in `main`
  (`ffb9c791`)** ([69](69-master-fx.md) §5b; next is landing 6). The master's slot is 2's catalog, so this is the page,
  CLIP's DSP and glide, and the filters' CPU question, not a second slot. The master's colour ran `fx.c`'s own
  `color_block`; 5a runs the catalog's slot runner there and deletes it. CLIP is small; the
  mix's filter needed a second pass upstream (`mf_stage`), at a higher clock, so it is the part most likely to be cut
  down. The drums group's filter brings the routing work above (its own send pair, a point after both cores). The
  chain is upstream's: the groups with their DJ filters → their sum with the pump → EQ → Master FX
  → compressor → level → the mix's filter → CLIP → limiter → soft ceiling; the filters follow the EQ, they do not
  replace it.
- **6. MOD** (upstream's at `0c03d2b`; design, upstream's code adapted only at its listed seams) — **done 2026-12-05 on branch `landing-6-mod`, in `main`** ([71](71-mod-track.md); its seams S1-S39 in the spec's §3 and SYNC's "Landing 6"; image +21.1 KB, free SRAM −280 B, RAM code 0, `dsp_hash` 672/0; unit 1 runs it: with the stress pattern harbor 72.04-72.07, whale 70.42-70.44, slot 3's song 66.84-66.85, no under-runs, the workspace memo 2026-12-05; **next is landing 6b**): control-rate lanes through the lock path, any knob `mod_target_ok` allows
  (upstream `pages.c:1540`; the master's values need a path in `s_lock`). **Its shape is upstream's** (owner,
  2026-12-01): an aux track of its own (`AUX_MOD`), 8 patterns of up to 8 lanes drawn from the project's shared lane
  pool (so MOD and the p-locks share 96), 1–64 steps on a scale from a sixteenth to a bar, five lane shapes, targets
  from the list or LEARN; the project loader learns to accept MOD lanes; the spec states its RAM and store bytes
  (upstream: 48 B of data, ~150 B of state). **Its Arrange row
  comes with it**: upstream puts the track below THROW as an eleventh row, `MD` — the scene's MOD pattern (`P<n>`, `-`
  for none), the whole pattern's bar with its playhead, `mute` at the right, black key 11 to mute it (`b7681e5`;
  `pages.c:4190-4205`), normal type only, since `arrange_large` stops at `NSEQT` (`pages.c:4067`). WEAVE has no such
  row in either tree. Here, the layout matches and key 11 and a scene's mute bit are free.
- **6b. The mod envelopes** (`4c43de6`, with `c45306c` and `e50c0d0`) — **done 2026-12-05 on branch `landing-6b-menv`, in `main`** ([72](72-mod-envelopes.md); spike pick S1 (O1-O3), O4 not taken; image +6,312 B, free SRAM −1,952 B, RAM code 0, `dsp_hash` 702/0; unit 1 runs it, idle +0.43, no under-runs, the workspace memo 2026-12-05; the next landings are on the to-do: variable patterns, a track's group) — after MOD (split from 6,
  since they share no table): two a voice, their own 23 targets, per voice in `voice_chunk` — audio-path CPU, so their
  load decides their shape (how many, at what rate), and the voice state grows (upstream +864 B; `SYNTH_BYTES` has
  ~400 B of slack here, to be measured). MOD VIEW (`pages.c`: the newest voice's LFO and envelopes, not the MOD track)
  is extended for them, never re-ported. **The next landing** (landing 6 done): MOD leaves it ready (the MOD spec's §10), the
  envelopes' `TP_*` appended to `par[]` reach `mod_target_ok` and `synth_lock` with no MOD change; 6b checks the voice
  reads the locked value and adds MOD VIEW's `mv.mp` and the envelopes' dots.

**Every capability landing's *done when* includes the budget**: its load on the unit, at 320, with the demos and the
owner's songs at `ring … under` 0, and its SRAM and pool bytes against the gate. The rest of the optimisations
(`31d79e0` last; the size work parked until flash runs short) run beside all of this. **The USB audio band** is not wanted;
AUDIO TO takes only its `usb_audio_mem` hooks.

## What this programme does not decide

Named here so they are not answered by accident inside a landing:

- ~~Two slots a track, or one?~~ **Decided: two, as upstream has them.**
- ~~What the Character page is called once the catalog arrives?~~ **Decided: Insert 1**, its seven types as rows.
- ~~Whether the computer's audio is wanted through the FM-1 at all?~~ **Decided: no.** AUDIO TO
  takes the band's `usb_audio_mem` hooks and nothing else.
- ~~Whether `34509a9` (the cache's ways as RAM) is still wanted?~~ **Decided: not planned**;
  reopened only if a landing runs short of SRAM.
- ~~Where the rumble goes?~~ **Decided: the sixth catalog row of landing 4**, upstream's shape.
- ~~Whether a catalog row that does not fit at 320 is dropped?~~ **Decided: made to fit first** —
  the same sound for less CPU where it can be had, then a stated tradeoff (landing 4); left out only when no form
  fits.
- ~~Whether a kit's slots become the catalog's, as upstream's are?~~ **Decided: yes**, as landing
  8 before landing 4 — Insert 1 and 2 on the kit's pair and a kick-only feed for rumble (`543e088`), replacing the
  drumline's `dl_char` (56 kept it).
- ~~Whether the sends get a filter page of their own?~~ **Decided**: it is here already, as
  upstream's; landing 7 makes its page 2 reachable from Mix.
- ~~Whether the master's filter replaces or follows Master EQ, and the clipper's place?~~ **Decided (owner,
  2026-12-01): upstream's chain** — the filters follow the EQ, CLIP between the level and the limiter (landing 5),
  the drums group's filter with its routing work.
- ~~How many MOD patterns and lanes, and a track or a column?~~ **Decided: upstream's** — an aux
  track with its own Arrange row, 8 patterns of up to 8 lanes from the shared pool, 64 steps (landing 6); the mod
  envelopes apart, as 6b.
- ~~Whether a kit's character on the catalog's rows is heard before it is accepted?~~ **Decided:
  accepted unheard** (landing 8) — the ~10 ms fade-in, the glides and the 0.1 s hold are too fine to tell apart.
- ~~Whether a track turned into a kit keeps its Insert 2, or it resets with the engine as upstream's slots do?~~
  **Decided: ours** — Insert 2 is the track's (past `NTP_SOUND`), one rule for every track;
  presets and user kits keep their size, and a preset brings no effect of its own.
- ~~Whether a kit's sends hear its inserts, as a synth track's do?~~ **Decided: upstream's rule,
  stated as a rule** — a send hears what comes before it. A kit's sends are per key, taken from each key before the
  kit is summed, so they come before its character and Insert 2; a synth track's single send comes after its inserts.
  Sends after a kit's inserts would lose the per-key sends; inserts run on the sends too would cost two more sets of
  pool memory and two to three times the effect's CPU.
- ~~Landing 4's budget bar, the synth track's tail, rumble's tail and the older rows' pictures?~~ **Decided (owner,
  2026-12-02)**: a row may cost what the chorus costs in the same slot (on a send too for rat and rumble), with no
  under-runs on harbor and on the owner's song, no fixed number of points; a synth track's Insert 2 rings out, inside
  landing 4; rumble's tail as upstream's but cut once inaudible (60 dB down for its longest line, and its network's
  longest path past its last input; ~8.6 s the ceiling at full decay, not a length); chorus, phaser, lofi, delay and reverb take upstream's pictures with the
  six. Rat's and rumble's ladders as the design orders them, each audible step to the owner's ear.
- ~~Whether the programme keeps old saves loading and converting?~~ **Decided: no** — "we are
  building the landings in one go, and songs are built before all these upstream sync programme work … we don't need
  to worry much about backward compatibility or old/new versions conversion etc." The landings ship together, and the
  conversions would protect data the units do not hold: unit 1's store (2026-12-02) has no kit with Insert 2 bytes and
  no arp track. So no converter, no frozen fixture, no carrying for older builds and no newer-format rule; a project a
  landing can no longer read is refused with no slot, never written over (landing 7c). The units' data is protected by
  the run itself: `make backup` first, the backup restored before older firmware goes back on.

All of the programme's named decisions are closed. A new one that comes up inside a landing is named here before
that landing answers it, with the owner's ear where it is audible.
