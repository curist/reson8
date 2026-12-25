# 23 — Hybrid voice capacity and cost

**Status:** draft for discussion, 2026-11-17. Nothing here is decided except the intention. Every solution below is an
option, including the ones we have not thought of yet.

**Owner's intention (2026-11-17):** sixteen simultaneous voices for the hybrid, like any other engine, with no ceiling a
player can hit without warning. No documentation or on-screen text as a substitute — *uncompromised voice acting, not
more info text.*

**On CPU:** ~4.5 points of one core a held voice is already good; 3.0 is the direction the
optimization aims at, **not a gate**. Less is better, and nothing waits on the number: this is a quality-of-
implementation target, not an acceptance line.

**Sequence:** this document is groundwork, not the next project. The **multi-timbral work is the
next main focus once the RESON-8 roadmap work is done**, and voice capacity, per-part allocation and the steal policy
are inputs to it. Pieces that are free and low-risk (the CPU ledger's open items, an interim re-size) may land earlier;
the structural choice should be taken with the multi-timbral design in view, not before it.

## What is true today

Measured on `main` (`33d89b9`), re-verified against the tree at `b84f5cd` (2026-11-17: nothing under `app/dsp`
changed between them; `tests/host/hybrid_test.sh` still prints 123 and 128). Host figures where the firmware has no
equivalent, and where it has one the target layout is still unmeasured:

| | value | where |
|---|---|---|
| voices in the synth | 16 (`NVOICE`) | `app/dsp/synth.h:16–20` |
| voices one track may take | 6 (`NVOICE_TRK`) | same |
| hybrid voices in the pool | **4** (`CN_SLOTS`) | `app/dsp/synth.h:36–38` |
| a voice's own state (`voice_t`) | 636 B | `app/dsp/synth.c:154–195` |
| the hybrid's state (`hyb_voice_t`) | 2,048 B | `app/dsp/hybrid.h:123–180` |
| one pool slot (`cn_slot_t`, `CN_LEN` 1,536 int16) | 3,072 B | `app/dsp/synth.c:385` |
| the pool | 12,288 B | `app/dsp/synth.c:387–389` |
| the whole synth object (`synth_t`) | 12,784 B (its reserved room, `SYNTH_BYTES`, 12,800 B) | host `sizeof`; `app/dsp/synth.h:286` |
| host cost, instructions an output sample | 123 at MIDI 60, 128 at MIDI 36 | `tests/host/hybrid_test.sh` |
| hardware cost | ~4.5 points of one core a held voice alone; a busy sixteen-voice mix's stage means sum to ~105 points over sixteen voices (~6.5 a voice — a workload-level figure, not an isolated measurement) | `docs/superpowers/plans/2026-11-13-felt-cpu.md`; `build/slot8-16v-guardfix/summary.json` |

Why it is 4: the hybrid is the one engine whose per-voice state does not fit inside `voice_t`, so the four slots were
provisioned when cane and felt shared them (`synth.h:39–42`). Cane is gone; the number is inherited.

The pool rows above are that measurement's snapshot. The four-slot pool has since been replaced by the arena; see "The
allocation, taken" below.

What a player sees: `cn_find` (`synth.c:759`) takes the quietest releasing hybrid voice anywhere; failing that, the
playing track's oldest; failing that, the oldest of any track. So a third hybrid part cannot be introduced without
cutting a held note on the first two — which is exactly the report that started this. `felt_cap` (`tests/host/synth_test.c:1170`)
asserts the four, so the tests currently *encode* the ceiling.

## What sixteen costs

RAM, by per-voice state size — the whole question is this table:

| per-voice state | 16 voices | against today's pool (12,288 B) |
|---|---|---|
| 2,048 B (today) | 32,768 B | +20 KB: 504 B past the 8 KiB spare rule (measured, below) |
| 1,024 B | 16,384 B | +4 KB |
| **768 B** | **12,288 B** | exactly today's pool |
| 636 B (a bare `voice_t`) | 10,176 B | −2 KB |

CPU: at 4.5 points a voice, sixteen is 72 % of both cores together — workable but tight; at 3.0 it is 48 %, and 2.7
would bring it to 43 %. Two cores split the voices (`meng_core`, `synth.c:2574`), so the practical figure is roughly
half that a core each (~36 % at 4.5). The load admission (`LOAD_ADMIT`, `synth.c:850`, checked in `find_voice` at 893)
stays the real guard; capacity is what may be *attempted*, not what is guaranteed to ring.

RAM, measured: `make build` at `b84f5cd` (2026-11-16) reports **free SRAM 28,168 B, 8,192 B of it kept spare**
(image 458,396 B; `.data+.bss` 93,008 B, pool 325,424 B) — so 19,976 B is usable before the spare rule is broken.
Sixteen voices at today's 2,048 B need +20,480 B: **504 B short**, i.e. ~32 B a voice. That is the whole RAM objection
to "sixteen now", and it is a fortieth of what this document first assumed (it said 20 KB "not available"): 1,024 B
a voice fits with 16 KB to spare, and so does anything at or under ~2,016 B. (Earlier figures of 32,064 B free predate
the 3,840 B stage the installed build added; `17-packaging-record.md:87`, `20-state-2026-11-17.md:10`.)

Which binds: **CPU at 4.5, and RAM by 504 B** at today's per-voice state. At 3.0 points and 768 B a voice, neither
binds — which is why the two numbers belong in one decision. Note how small the RAM half now is: a 32 B-a-voice saving
makes sixteen fit at *today's* state size, so RAM is no longer the reason to shrink the state — CPU is.

The 2,048 B was a *host* `sizeof`, and the target never asserted it: `hybrid.h` only required `sizeof(hyb_voice_t) <=
3072` (the old slot), never that it was 2,048. That is fixed now (`HYB_VOICE` below).

### The first lever, taken (2026-11-17)

A voice renders at most twelve partials (`HYB_KMAX`), while its state sized thirteen arrays and `rate` for the
record's `HYB_MAX_K` 24 — so half of every voice's state was storage no voice could fill. The arrays now use
`HYB_KMAX` and `HYB_VOICE` (1,280 B) bounds the state, with asserts that a record may still declare 24 and a voice
may never exceed 1,280 B.

| | before | after |
|---|---|---|
| `sizeof(hyb_voice_t)` (host) | 2,048 B | **1,256 B** |
| sixteen voices of state | 32,768 B | 20,096 B |
| image / RAM code / free SRAM | 458,396 / 28,536 / 28,168 B | 458,284 / 28,388 / **28,328 B** |

No per-sample or per-chunk change: every loop was already bounded by `h->nk` (≤ 12), so audio is bit-identical
(`tests/host/synth_pcm.sh check`, `hybrid_render.sh check`, `make test`). The pool is untouched — still four
3,072 B slots — so the freed bytes show up as 160 B more free SRAM, not as capacity: sixteen voices still need the
pool change, which is the multi-timbral decision. At 1,256 B, sixteen cost 20,096 B against today's 12,288 + 19,976 B
of headroom, leaving 12,168 B (~11.9 KB) spare.

### The allocation, taken (2026-11-17)

The four-slot `cn_mem` pool is gone: `app/dsp/synth.c` holds `vx[NVOICE][VOICE_EXTRA]` (`VOICE_EXTRA` 1,280 B, one block
a voice, the hybrid casting `hyb_state(v)`), so every voice may hold an engine's state and no engine owns voices. The
`cn_*` family, `voice_t`'s `tws`/`tws_pend` reservation and `synth_host_voice_slots` went with it. A voice's block is
the arena's row (1,280 B), not the 1,256 B the state measures: the row is the budget an engine is held to, and
`hybrid.h` asserts its bound against it.

| | value |
|---|---|
| the arena | 20,480 B (16 × 1,280), replacing 12,288 B (4 × 3,072) |
| SRAM, the packed budget | 446,808 → **455,000 B** of 475,136; free 28,328 → **20,136 B** (8,192 kept spare) |
| `sizeof(voice_t)` | 636 → **632 B** (the two slot bytes) |
| `sizeof(synth_t)` | 12,784 → **12,720 B** (`SYNTH_BYTES` 12,800 unchanged) |

The allocator now prefers a free voice, then the quietest releasing voice (a held note is never cut for the predicted
load, and the per-track share is contention's alone: `NVOICE_TRK` 6 → 8, and it never takes a voice that is not
sounding), then the asking track's own oldest, then the oldest of all.

**Acceptance, measured on unit 2 (2026-11-17).** `tools/measure_load.sh --only sixteen` plays four hybrid tracks, each
with its own four-note chord: two hold it for the whole bar (16/16, a pad), two stab it for a beat (4/16) on the beats
and off them. The hybrid's preset release is long (10 s), so each stab rings across the gap to the next and sixteen
voices sound, and re-strike, at every onset; a faster bar re-strikes more often, which is what makes the tempo the
variable that matters. The check requires **16 voices in every one of the four reads** (the minimum, not the best of
them) over the settle plus four reads of looping playback, then measures --seconds (60) of it. Its own words (the CSV's
`sixteen-felt-pattern` rows), build `1A3E24A2`, installed over a backup (`backups/reson8-unit2-pre-sixteen-*.bin`),
log `rails boot 0B 1B now 0B 1B x0`, `clock boot sys 02`, no crash:

| case | load % | peak % | voices | guard | dropouts |
|---|---|---|---|---|---|
| idle | 20.0 | 22 | 0 | 0 | 0 |
| sixteen 120 bpm (settle + 4 reads, reads `[16, 16, 16, 16]`) | 65.5 | 78 | 16 | 0 | 0 |
| sixteen 120 bpm, 60 s window | 63 | 67 | 16 | 0 | 0 |
| sixteen 180 bpm (settle + 4 reads, reads `[16, 16, 16, 16]`) | 65.5 | 79 | 16 | 0 | 0 |
| sixteen 180 bpm, 60 s window | 70 | 79 | 16 | 0 | 0 |

Sixteen voices are **addressable and rendered** on the unit: every read held all sixteen, and no read failed to. The
tempo's spread is the pattern's: the earlier one-chord-per-bar version read 60 % and 61 % at 120 and 180 BPM (the flat
number that started this pattern), this one 63 % and 70 %, with zero guard trips and zero dropouts at both.

What this is not: a measurement at seventeen. `NVOICE` is 16, so a seventeenth note is a steal, not a voice (the host
fixture `seventeenth_note_test` pins that: sixteen held, one more, exactly one old pitch gone and none doubled); the
unit shows it as voices 16 with nothing dropped. Twenty stays uncosted (spec §4, §9).

Design: `2026-11-16-sixteen-voices-design.md`.

## What a partial cut costs (measured 2026-11-17)

Q3's candidate — a voice renders fewer than its 12 partials — measured on the host, the same build with only
`-DHYB_KMAX` changed (`tests/host/hybrid_render.sh prof`, instructions an output sample of a held note, 16 samples a
call; the 0.2–2 s windows):

| note | 12 | 8 | 6 | 4 |
|---|---|---|---|---|
| A0 (21) | 127 | 111 | 103 | 92 |
| C2 (36) | 127–128 | 112 | 103 | 92 |
| C3 (48) | 128–130 | 114 | 106 | 94 |
| C4 (60) | 122–123 | 107 | 99 | 92 |
| C5 (72) | 124–127 | 104–107 | 99 | 92 |
| C6 (84) | 101–111 | 99–108 | 97–104 | 88–91 |

So the engine's cost is mostly *fixed* per voice, not per partial: eight of twelve partials is ~12 % cheaper (4.5 points
a voice becomes ~4.0), six is ~19 % (~3.6), four is ~25 % (~3.4). Cutting the pool's partials is therefore a small
lever, and it only ever applies to notes whose zone has more than 8 partials: the zones hold 24, 24, 24, 24, 19, 11,
6, 3 partials, i.e. a cap of 8 touches notes up to G#5 and leaves the top octaves identical.

And it is not free by ear. Level-matched as the blind page matches them, the cut's worst 50 ms window *under the
note*: for 12 → 8 it is 8–12 dB below the note on C2, A0 and the arpeggio, 15 dB on a re-strike, and 22–26 dB under C4
and the chord (masked); for 12 → 2 it is 0–6 dB, i.e. as loud as the note. A partial cut changes the instrument's
sound in the register a piano is judged in.

**Reading:** that is the shape of an option that does not pay. It buys ~0.5 of a point a voice and spends the thing
"uncompromised" means. The blind round is nonetheless built (`artifacts/partials-ab`, 7 trials: five at 12 → 8, two at
12 → 2 as the sensitivity check, seed in `out/key.json`), because the numbers do not settle audibility — the owner's
ear does. If the five ties, cutting is available as an admission lever after all; if they are heard, Q3 is answered *no*
and sixteen voices have to cost 4.5 points each.

## The tail rate and the interpolator (measured 2026-11-17)

felt renders its tail at 11.025 kHz when at most two of a voice's partials would sit above 3,400 Hz (those are then
left out), and at 22.05 kHz otherwise. Measured on the host with the engine itself, that splits the piano zone at E4/F4:
A0–E4 take the half rate, leaving out nothing above 3.4 kHz except one partial at 51–54 and 60–61 and two at 62–64
(the quiet cut takes more later, which is not the rate's doing), F4–C7 the full rate, C#7–G#7 the half again (two of their three partials), A7–C8 the full one — their three
partials all sit above the threshold, so they count as three lost and only the `HYB_TWO_LOST` 2 ceiling keeps their
tail.

Instructions an output sample, a held note's 0.2–2 s, 64-sample calls, `main` at `45deb0d`, over the sweep's 76 notes
(21–96):

| band | today | 2 → 3 | 2 → 4 | 3,400 → 4,400 Hz | every note half |
|---|---|---|---|---|---|
| A0–E4 (21–64) | 79.6 | 79.6 | 79.6 | 80.1 | 79.6 |
| F4–C7 (65–96) | 71.5 | 70.9 | 67.5 | 69.7 | **58.5** |
| 21–96 | 76.2 | 75.9 | 74.5 | 75.8 | 70.7 |
| the sixteen case's sixteen pitches (octave 0) | 79.7 | 78.5 | 77.8 | **78.8** | **70.9** |

At equal partial count the full rate is dearer by ~15 instructions (E4 75.7 against F4 90.5, ten partials each), but
the band is *cheaper* on average because its notes keep fewer partials — partial count is most of the cost, as the
section above measured. The sixteen case's own pitches are 53–79 (the panel maps a key to `KEY_BASE` 53 + the key
index, `app/ui.c:144`), so nine of its sixteen keys are in the full-rate band.

Every setting is a sound change by the `null` metric (worst 50 ms window, dB under the note; the plan's gate is 40 dB),
and the render set does not see most of it (its notes are 21, 36, 48, 60, 72, 80, 90 and 108 — none in F4–A4):

| setting | notes it changes | worst |
|---|---|---|
| 2 → 3 | F4 only | 25.0 dB under the note |
| 2 → 4 | F4–G#4, and D6–G#6 | 21.8–31.0 dB |
| 3,400 → 4,400 | D#3–F#3 and C4–G#4 (the partials it now keeps between 3.4 and 4.4 kHz, placed by a filter charactered at 3.4 kHz) | 24.8 dB; F#4 and G4 at 41.2–41.7 dB pass the gate, G#4 at 39.9 does not. A7–C8 keep one of their three partials |
| every note half | every note F4–C7 | 17.4–31.0 dB |

The three 3,400 Hz settings also silence A7–C8 (`on` 0: their three partials sit above the threshold); the 4,400 one
keeps their fundamental and drops the other two. That hole — a voice whose partials all sit above the threshold should keep the
full rate — is a condition of taking any of this, not a refinement.

**Reading:** the plan's own form of the change does not pay. 2 → 3 and 2 → 4 make one or two of the sixteen case's
keys 15–21 % cheaper and its mean 1.5–2.4 % cheaper — of order 2 points of a block, by arithmetic — for a change of
25–31 dB under the note on those keys, and they silence A7–C8 outright. Raising the threshold instead saves 1.1 % and
changes 13 notes at 24.8–41.7 dB (F#4 and G4 the only ones at the gate), trimming A7–C8 to one partial. The ceiling
(every note half) *is* a lever on the host — 11 % of the case's voice cost, 18 % of the F4–C7 band — but it drops every
partial above 3.4 kHz above E4 and leaves A7–C8 tail-less, i.e. a timbre change in the register a piano is judged in,
which is Q3 under another name: the owner's round, not a conclusion. The version that keeps the partials (a longer
11.025 kHz read) was not built, and the one nearby number — the 22.05 kHz linear interpolation is ~6 instructions an
output sample in total — does not bound its cost.

So: no round was run and nothing was installed. The per-voice CPU figure stands as measured elsewhere: **4.5 points a
voice alone**, and a busy sixteen-voice mix's stage means (synth0 51.8 + synth1 53.2 = 105 points over sixteen voices)
are ~6.5 a voice at the workload level, not an isolated measurement. The record, per note and per setting:
`docs/superpowers/plans/2026-11-17-felt-tail-rate.md`.

## Options (all open)

**A. Shrink the per-voice state to ~768 B.** Store state for the 12 modes the voice renders, not the 24 the record
keeps (the rest live in flash); 16-bit where the ranges allow (stage edges, rates, weights); recompute what is only read
at chunk boundaries (`hz`, `wgt`) instead of storing it; share or pack the beating arrays. Then sixteen voices fit in
today's pool, and the pool can either stay as 16 small entries or disappear. Trade: control-rate CPU at every chunk
boundary; the per-sample loop must not grow.
*Evidence:* the field-by-field budget above; `hyb_voice_t` was 2,048 B of which 1,776 B are the mode and beating
arrays. **Done 2026-11-17 for its first and largest item** ("The first lever, taken": 1,256 B, no CPU cost).

**A is now done, 2026-11-20** (plan: 2026-11-19-hyb-voice-state-cut),
merged into `main` (`1b93f7c`, `--no-ff`, 2026-11-20) and installed on unit 1 before the merge (`DC655AF1`, which a
build from `main` reproduces):

| | before | after |
|---|---|---|
| `sizeof(hyb_voice_t)` | 1,328 B (host) | **944 B** (host), 936 (target) |
| the arena row (`HYB_VOICE`/`VOICE_EXTRA`) | 1,344 B | **960 B** |
| sixteen voices of state | 21,504 B | 15,360 B |
| free SRAM | 21,552 B | **26,544 B** (+4,992) |

What was taken, each exact: the derived values are recomputed through `static inline` helpers (`crot`/`srot`, `hz`,
the tail's clocks `trate`/`tstep`/`ssrc`, `lsrc`); the record's *rate codes* are kept instead of the floats made from
them (`rk[12][3]`, 36 B for 144, read branchless through a 256-entry table of 1 KB); the beating, the held motion and
the exciter share one union, and the one-rate/two-rate tail history another; the field order closes every hole. The
render is bit-identical throughout (24 kernel cases, 335 DSP hashes, every fixture) and the tail-voices pool's row is
now 960 B, so eight tails fit in the room (see the tail design §4.4's recount).

Two things the unit taught, both measured rather than argued: the chunk-rate recomputes were **not** free — storing the
stage edges as codes and looking the rates up through a sign branch cost ~9 % of the engine's load on unit 1 (the
sixteen-voice violin read 84 % against the pre-cut build's 75.5 % there) while the host showed only 4 %; with the edges
stored again (+96 B a voice) and the table indexed by the code's byte (branchless) the unit is back to 75.5/76.5 % and
58/62 % on the keyed path (the pre-cut build's 58.5/62.5 %). So 1,152 B of the row and 508 B of table are the CPU's
part of this option, per the owner's rule that CPU is never traded for RAM.

**What is left of A**: `wgt` (the velocity colour), the attack-side `k_*` set, `pk1`/`pk2`, and the small items listed
in the plan (the glide's two floats, zone indexes, `on`/`pst` as bits) — each a later follow-up if a need asks, and
none of them free of CPU. **Task 6 of the plan is not planned**: recomputing `pk1`/`pk2` a pass costs per-partial
work in the tail's loop, and the owner's rule (2026-11-20) marks a saving that spends CPU as not planned rather than
gated on a measurement.

**B. Fold the state into `voice_t`.** One 16-entry array like every other engine, no pool, no accounting, no special
steal path — the cleanest answer to "we promised sixteen". Cost: `voice_t` grows for *every* voice (16 × delta), so a
768 B member makes the whole voice array ~22.5 KB, against today's 12.8 KB + 12.3 KB. Comparable, and it removes a
mechanism instead of tuning it.

**C. One arena, carved at boot.** No heap in this firmware, so nothing can be acquired at run time; but a single
reserved region plus a boot-time bumper allocator can give *allocation semantics*: reserve the maximum, carve it once
from the scene's engines, assert on collision, and share it between subsystems whose peaks are provably disjoint. Makes
"1 hybrid track" a policy rather than a constant. Does not create bytes.

**D. Unions for provably disjoint state.** Inside the voice: attack-side and tail-side fields are both live only during
the 20–65 ms hand-over, retrigger-fade fields for 64 samples — worth perhaps 100–300 B of the 2,048. Between
subsystems: boot/save staging versus audio-time state. A finishing tool, not the answer: a union only shares bytes
between alternatives that can never be live together, and hybrid voices are live together by definition.

**E. Interim relief.** Slot 3,072 → 2,048 B and cap 4 → 6 at no RAM cost; or 8 for +4 KB, which the measured
headroom covers (19,976 B). Visible improvement, no new mechanism. Downside: it touches the very constants A and B
remove.

**F. CPU, continuously.** The second-phase CPU plan (`docs/superpowers/plans/2026-11-13-felt-cpu-next.md`) targeted
≤3.5 points a voice. Its per-voice items are spent: the 4× read unroll, the level pass and the quiet cut a fourth as
often, and the beating on the cell grid landed (8–18 % each); the tail-rate policy was measured 2026-11-17 — the
measured constant-only settings do not pay (1.1–2.4 % of the case's voice cost for audible changes, and every one of
them depends on a rate rule that silences A7–C8), the one setting that pays on the host (every note at the half rate,
11 %) is a timbre change for the owner's round, and the longer half-rate read that the plan's own version needs was not
built (`docs/superpowers/plans/2026-11-17-felt-tail-rate.md`); the stage walk and the core split bias are rejected or
skipped, with measurements. What is left of felt's per-voice cost is that unbuilt read, the rate rule's top-zone hole,
and the structural idea below (the beating as two plain partials, still an open question), so this item no longer runs
continuously: 4.5 points a voice alone and ~6.5 in a busy mix at the workload level is where the engine is.

## Open questions

1. Does "sixteen" mean sixteen of *any* engine at once, or sixteen total with the hybrid allowed to fill the pool? The
second is what the hardware has; no design gives 16 hybrid + 16 sample simultaneously.
2. If capacity is real, does a per-track share still make sense, or is load admission enough? Today's policy is a
workaround for scarcity.
3. Must sixteen voices sound *identical* to one, or may the sixteenth buy its voice with fewer rendered modes on some
registers? This is the crux of "uncompromised", and it decides whether A's 12-mode state is enough. **Measured
2026-11-17, decision pending the blind round**: the cut saves ~12 % of the engine's cost for four of twelve partials
and is audibly different in the bass and middle ("What a partial cut costs").
4. Is 768 B per voice the right budget, or do we aim lower (B's fold into `voice_t` wants the state as small as
possible)? **Partly answered 2026-11-17 — see "The first lever, taken" below: the state is 1,256 B now, and 1,280 B is
the bound the build enforces.**
5. Should the pool be scene-sized at boot (C) even if A or B make sixteen static?
6. Which measured number do we trust for the CPU baseline — the 4.5 from the `3f1dfb9`-era hardware runs, or a fresh
`tools/measure_load.sh` on the current build?
7. How much of this belongs in the multi-timbral design rather than an engine-local fix? Sixteen hybrid voices is one
part of "several parts, each with its own engine at once"; the allocation and steal policy should be settled there.

## Proposed acceptance

- **On the unit:** sixteen hybrid voices across four tracks, held notes and pedal, at 120 and 180 BPM, with zero guard
  trips, dropouts and note-start steals — at a measured CPU cost recorded per build (the direction is 3.0 points a
  voice; anything at or under today's ~4.5 is acceptable, since capacity, not cost, is the goal).
- **Memory:** the pool's bytes and the linked image delta reported; no growth beyond the pool being replaced.
- **Sound:** bit-identical where the change is representational; anything else takes the blind round and the two
  acceptance rules recorded in `docs/superpowers/plans/2026-11-17-velocity-continuity.md` (a correct, free change is
  kept even when inaudible; an inaudible cheaper variant is taken).
- **Tests:** `felt_cap` rewritten to assert sixteen across tracks; slot accounting kept; the DEBUG page shows hybrid
  voices per track and the admitted count, so the next surprise is visible in ten seconds.

## Non-goals

- Any UI or documentation text that explains a ceiling instead of removing it.
- A runtime heap.
- Per-engine caps for engines that do not need one.
- Changing clocks or supplies, or spending RAM outside the pool that is being replaced.
