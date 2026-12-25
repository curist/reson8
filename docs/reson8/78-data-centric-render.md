<!-- SPDX-License-Identifier: MPL-2.0 -->
# 78 · The data-centric render: plan, render, join

2026-12-10 · a refactor; spiked, its direction chosen and measured on the unit (below, "The spikes"), then built: steps 1–5 are in `main` (`7d2fa6fc`), their unit figures below ("Steps 3–5 on the unit"); steps 5b and 6 are built on branch `dcr-6-contract`, host-proved, not yet on the unit ("Steps 5b and 6 on the host"); step 7 follows (the plan). The evidence that led to it is on branch
`spike-core-balance` (not merged): its design `docs/superpowers/specs/2026-12-09-core-balance-design.md` §1–§8, the
probe that keeps each window's slowest-block timeline (`load_probe`'s `tl_text`, `vblk_text`), and split S with its
test (`tests/host/split_voices_test.sh`).

## The intention

Restructure the audio render around data instead of shared mutation, so that **balancing the two cores becomes
simple and easy to get right**. Today each balancing step has to reason about which sums depend
on order and which per-track state the other core might touch, then prove byte for byte that it got both right. In
the new structure that correctness follows from the shape of the render, and the scheduler on top can be a plain
queue with no proof of its own. Load is the measure the refactor must not lose, not the reason for it.

## The shape

- **Plan:** once a stretch (`synth_prepare`'s unit: a block is one stretch or more, split at the sequencer's events),
  a read-only plan from the parameters: every per-track value a render reads (the bus gains,
  h1's track clocks, the shared LFO, the steal's decisions), fixed before any core starts. `synth_prepare` does part
  of this already.
- **Render:** each item renders into its own output and writes only its own state (its voice, its kit voice).
- **Join:** the outputs combined so that the result does not depend on who rendered what (the options below); the
  track's inserts, level and sends after its join, the master after the tracks'.

No item's result then depends on which core rendered it or when. Any core can take any item at any time, and a track's
voices split as finely as the cost needs. Two things still make the device's output depend on timing, and the shape
removes neither: the overload guard (a trip holds the inserts dry or caps the voices, and every run in the table below
tripped but two), and the measured costs the scheduler reads (`cost_m`), which must stay out of anything audible.
That the host and the device then agree byte for byte is a claim to check once, not a consequence: no device run has
been compared with the host's bytes yet, and the host builds with `-ffp-contract=off` against a different compiler.

## What it replaces

Two properties of today's render, which every balancing step so far has had to work around:

1. **Shared sums that depend on order.** Voices add into a shared bus pair (`synth_bus_voice`), and tracks add into
   whichever core's half took them (`mel_l` or `c2_l`, joined at the end). Float addition depends on order, so work
   can only move between cores where that order is kept, and the device's output already varies at the last bit with
   which core took which track: on 2026-12-07 changing the host's own schedule moved 134,956 of 11.4 M samples by
   1 LSB (the spike design's §4; inferred for the device, not measured there).
2. **Rendering writes shared per-track state.** S's audit (the spike design's §8): the cost means (`cost_m`, written
   to the voice and its track), the steal's `last_pitch` and `counter`, and `bus_trk`, written during the render;
   h1's track clocks, the shared LFO, `cq_gen` and the bus gains, read during it. Two cores on one track have to stay
   clear of all of it. Read again in the code, the reads are already plan-shaped and three writes are the work
   (below, "The shared state").

## Why now: what the cores showed

Unit 1, whole songs, one run a song, Bluetooth audio on (`build/core-balance/unit*`):

| Build | rainysunday mean / worst / trips | long_exp mean / worst / trips |
|---|---|---|
| `670B54F0` (base) | 76.23 / 127.1 / 2 | 76.97 / 121.7 / 2 |
| `AC40D141` (`main` `ee1c9d42`, the KOI lock round) | 76.10 / 128.1 / 1 | 77.21 / 122.5 / 3 |
| split S, 2 pairs (`3100FC54`) | 77.66 / 128.7 / 7 | 78.20 / 118.0 / 0 |
| split S, 4 pairs (`256D035C`) | 77.90 / 129.4 / 6 | 78.21 / 121.1 / 0 |

- In the slowest blocks the two cores end a median **19–23 points apart** (summed over a block's stretches). Were they
  to end together, those blocks' median worst would fall about 10 points: 106.9 → 96.2 (rainysunday), 111.3 → 101.8
  (long_exp). That is the ceiling, not the forecast: the join, a track's inserts after it and the master stay serial
  behind the last item, and split S's overheads (+1.2 in the means) are what a finer grain costs before any gain.
- **A track is one queue item** since the track bus, because its voices share one sum. long_exp's PM pad is 12
  voices, about 60 points, taken whole by the first core while the second takes everything else and ends 9–25 points
  sooner.
- In rainysunday's worst blocks the queue is turned (the second core late at the effects' job, or a kit shared), so
  the second core starts at the cheap end; the first finishes the dearest track while the second is still busy, takes
  the second dearest too, and ends 31 points after it.
- The Bluetooth encode before the last stretch costs about 2.8 points a hot block.

**Split S, the workaround tried.** The dearest track's last voices rendered by the other core, each into its own pair
started at −0.0, added back in voice order by the lead before the track's inserts: byte for byte on the host for
eight engines, through the −0.0 pairs, a claim protocol for the split voices and an audit of the shared state. On the
unit the other core took 185 of long_exp's 253 split voices and the join's gap fell 16.5 → 13.4 points, but the means
rose about 1.2 points (the pick in the prep, the lead's wait and join) and rainysunday's worst blocks never split
(a pending steal fenced them out). 4.4 KB of SRAM against a 2.2-point bar ([70](70-ram-for-cpu.md)); not kept. It is
the refactor's case in small: one item made order-free by hand, at a cost in code and proof a structure should carry.

## The contract: who owns each piece of state

The refactor is worth its cost only if it is the frame later untangling lands in, not a one-off for the synth voices
(no local maximum; composable and extensible, not a framework). The frame is three owners and one
graph, fixed C structs and static allocation:

- **Plan state:** written once a stretch before any core starts (`synth_prepare` and what joins it), read-only for
  the rest of the stretch. A render sees it through a `const` view.
- **Item state:** owned by one item (a voice, a kit voice), written only by that item's render.
- **Sink state:** owned by the stage that consumes a join (a track's inserts, its meters, the sink tap, the master),
  written only there, after its inputs are in.

Items produce into sinks, each sink with its combine (one of the options below), and a sink's stage runs when its
producers are in: voices → the track's sink → its inserts, level and sends → the group's sink → the master. The
scheduler is a ready queue over that graph. Untangling something later means moving one piece of state to one of the
three owners, or one subsystem (a kit, the effects' job) into items and a sink; neither changes the scheduler or asks
for a proof of its own. The test that holds the frame is the shuffle test (below, "The steps").

## The options, so the pass does not settle on the first that works

Two separate choices: how a sink combines its items so the bits do not depend on who rendered what, and what decides
which items exist. They compose: a pass can take one of each, or different ones for different sinks.

**How a sink combines.** Float addition is commutative but not associative: a + b is exact either way, a + b + c is
not. So a join of exactly two partial sums is already order-free (today's `mel_l` + `c2_l`, split S's lead and
other), and anything finer needs one of:

| Option | Bits fixed by | RAM | Load | What it leaves the scheduler |
|---|---|---|---|---|
| **A. A pair an item, a fixed-order join** | the join's order | a pair an item: 512 B a voice at 64 frames (8 KB for 16), 2 KB at 256 | the adds, ~0.3 points a voice; a meeting a chunk at 64 frames | nothing |
| **B. A reorder ring** | the drain's order (items claimed in order) | K pairs (K = 4 at 256 frames: 8 KB) | as A, plus a core's wait when the ring is full | claim in order; K sized so the wait is rare |
| **C. An integer sum** | associativity (Q8.24, two's complement, exact even through a wrap) | today's: one integer pair a core a sink | a conversion a voice sample in place of a float add (the voice's gain can carry the 2²⁴) | nothing; any item into any core's pair |
| **D. A reproducible float sum** (binned accumulators, as reproducible BLAS) | the binning | a few accumulators a sample | several operations a sample a voice | nothing |

D is listed to close it: its cost belongs to libraries that sum millions of terms, not 16 voices at 44.1 kHz. C is
the one that removes the order question at today's RAM; its price is a measurement (a voice's conversion against A's
adds), and it fixes the precision once (2⁻²⁴, ~144 dB under full scale, against a 16-bit output). A and B keep float
and move only order.

**What decides the items.** Whatever cuts the work into items must not read timing, or timing reaches the bits:

| Option | Items | Balance as good as | Note |
|---|---|---|---|
| **E. Items from data, taken dynamically** | voices (or the chunks of them), claimed by whichever core is free | the queue, at run time | needs a combine (A–C) for anything finer than two |
| **F. Pieces cut by the plan** | each track cut into pieces from data alone (sounding voices, an engine's table cost, never `cost_m`); a piece sums in voice order into its own pair, pieces joined in piece order | the cut | split S generalised; with two pieces a track, the join is the commutative pair, no new arithmetic |
| **G. A static partition** | the plan assigns each item to a core from a cost model; each core in a fixed order | the model | no claims and no waits but the end; the model cannot be the measured `cost_m` (that is timing), so it is a table, and its errors are the gap |

E with C is the simplest to get right and the least planned; F keeps float and today's precision at the cost of a
cut the plan must make; G is the cheapest at run time and the worst at a song the model did not expect. The pass
measures at least C's conversion and F's two-piece cut on the unit before choosing, and says why the others lost.

## The shared state

Read at `main` `138ac37c`. Three groups, and only the last is work:

- **Already plan-shaped:** the shared LFO (`goff[NCK]`), h1's track clocks (`h1_clocks`), `cq_gen` and the bus gains
  are written in `synth_prepare` and only read during the render. They move nowhere; the `const` view makes it a rule.
- **Item-owned already:** a voice's envelopes, steal fade, own `cost_m`, `wt_note_case[vi]`, `synth_vblk[vi]`.
- **Shared writes during the render** (the list S's audit found, read again in the code):

| Write | Where | Untangle | Bytes |
|---|---|---|---|
| A track's `cost_m` | the voice's timed render (`synth.c` ~4269): each voice writes its track's copy | the plan makes the track's value from its voices' once a stretch | none: only the scheduler and a new note's first guess read it |
| `s->counter` | `voice_steal`, when a steal's fade ends mid-render | the age is reserved when the note is asked for (`voice_take` already takes one then, `v->age = s->counter++`); `voice_steal` keeps it or takes a second reserved with it | rare: two steals pending at once order by their requests, not their fades' ends |
| A track's `last_pitch` | `voice_steal`'s fast path (retrig's fallback) writes it; `voice_start` reads it in the render | written at the request, and the glide's start kept in the voice then (a `pend_from` beside `pend_note`) | rare: a key within the ~5 ms of a fast retrig glides from that note, not the one before |

The counter is a race today, not only a fence: two tracks on two cores can end a steal in the same instant and lose
an increment. With the three moved, a steal touches only its voice, and a pending steal no longer fences a track out
of a split (rainysunday's worst blocks). The profiler's counters (`prof[]`, `synth_vworst`, `synth_load_steals`)
become per core or carry a waiver that says why they may race.

**The check left for the pass:** `voice_take` moves `v->trk` to the new track when a steal starts, so the old note's
15 ms fade sums through the new track's sink. With the plan fixing a voice's track once a stretch that stays
deterministic; whether it is the intended sound is the owner's to confirm.

## The spikes (2026-12-10) and the direction

Three spikes on the brief, each on its own branch off
`spike-combine-base` (`main` with split S), host-proved and built; no unit run yet. Base build `95400C3F`: RAM code
37,756 B, free SRAM 22,512 B.

| Spike | Builds (id: RAM code / free SRAM) | Host | What decided it |
|---|---|---|---|
| **C, the integer sum** (`spike-combine-c`) | C0 `4A916EE4`: 36,552 / 25,776; C1 `48EE02A8`: 36,828 / 25,488 | the split byte for byte against one core, and a track's voices rendered backwards the same; 551 of 749 `dsp_hash` cases differ from today's, all but 10 under 1 LSB at 16 bits, those 10 the sampler character's quantiser (5.85 at most) | no order to keep: a slot renders into the claiming core's pair, any number move with no RAM; RAM code −1.2 KB (the bus's dead send loops gone); headroom ≥ 31 dB (a track's pair 3.34 at most against 128) |
| **B, the reorder ring** (`spike-combine-b`) | B4 `BB782C42`: 37,796 / 18,328; B2 `5611AE0B`: 37,796 / 22,424 | 48 of 48, `dsp_hash` 0 differ (today's bits) | the lead pays an add, a sync and a free for every moved voice, growing with the split; the helper stalls behind the lead's drain (its fault path can lose a voice whose pair was reused, but on the device a failed second core restarts the FM-1: no `cpu2_fallback`, so that path is the host's alone) |
| **G, the static two-way cut** (`spike-combine-g`) | G1 `0D3C906E`: 37,928 / 24,392; G2 `9DF1BA1D`: 37,876 / 22,408 | 36 of 36; 522 differ (11.3 the same quantiser, in the spike's half-LSB units as reported) | the cut must come from a table, and the table ranks badly: 0.67–1.75 of the host's figures, KOI 4th by it and 1st on the host, no knobs or inserts in it; the second core took about 4 % of cuts |

**The direction: C, the integer sum, at every sink two cores write.** It is the one option that removes the order
question rather than managing it: the bits depend on which voices exist, not on who rendered them or when, so the
scheduler may use measured times freely (`cost_m`) — which G cannot, and which is what balance needs. It costs no
RAM (less, at the spike), and every later sink (the kits, the effects' job, the master) can take the same combine.
B is kept as the fallback only if the bits must stay today's, which nothing asks; G's cut is out, its table being the
weak point the spike measured.

What C has not shown is its load: a conversion and an integer add a voice sample in place of a float add, and one
conversion back a track sample, and the group's sinks were never spiked. That is the design's first gate, on the unit (the spec's §2), with the mix the
spikes suggested as its fallback: pieces cut by the plan from data, summed in float, converted once a piece, joined as integers.
The spec: the data-centric render.

### On the unit (2026-12-10): the round, the POC round, the survey and the gate spike

Unit 1, `load_probe --song`, one run a song a build, Bluetooth on; long_exp / rainysunday. Gap: the median over each
window's slowest block of |c1 end − c0 end| summed over its stretches; slowest: the median of the windows' slowest
blocks. Data under `build/dcr-round/`, `build/dcr-poc/` and `build/dcr-vq/`; each session's entry in the workspace's
`FM1-HISTORY.md` (2026-12-10).

**The spec's round (§2), failed.** Against the base `95400C3F` (main + split S, 77.15 / 76.84, run first and last within
0.02): C1′ `EA1E0B2E` (the track's sink with `fq_raw`) 78.11 / 77.79, +0.95 against a +0.3 bar; C2 `0820F9A8` (every
sink integer) 79.66 / 82.93, +1.5 / +5.1 on C1′ against +0.2. The gaps barely moved (14.1–14.7 / 20.6–22.9): the gap is
the queue's, and only step 5 changes the queue. B4 `BB782C42` 77.50 / 77.04, gap 12.9 / 23.6; G1 `0D3C906E` 75.84 /
75.31, gap 11.7 / 14.2 — the best then, at no cost, but only its cut track's bits are placement-free.

**The POC round: what the conversion costs.** C0 (spike C's truncating track sum, no split) 75.52 / 75.04 against
`main`'s 75.76 / 75.22: the integer sum itself is free. Q1 `2DFC318C` (the FPU's `ftoi` round-to-even, a loop range
instead of a per-sample clamp: three instructions) +0.70 / −0.09 on the base; Q2 / Q3 (every sink, Q3's passes fused)
+2.07 / +0.94 at best; pieces P1 / P2 lose. The kits' per-voice conversion is most of Q3's price (host: +68 % of the
kit's voice loop), against about four conversions a track sample for a track's post.

**The survey** (its record) weighed three frames —
integer sinks as designed, the integer track sink with the rest fixed by hand, G1's static cut — on a replay of step 5
over the recorded slowest blocks (checked against the unit to about ±4 points of gap): voice items would take the gap
from 17.2 / 21.1 to 2.7 / 3.9 and the slowest block down 2 to 5. Its recommendation, the owner's decision: **option 1's
frame, the voice queue over sinks no placement moves, each sink by its cheaper combine** — integer where the cores meet
at run time (a track's bus, the melodic group and sends, `ret_into`), float in an order fixed by data for every kit and
the drums' group (`share` from data, the shared kit's leftovers into `d2_*` in voice order). G cannot be a frame:
placement-free it replays worse than `main`, and its table must be kept.

**The gate spike** (`spike-vq` `7f52b6fb`, never merged): step 5's queue on C0's line, the bits not yet placement-free
beyond the track's sum (a load run does not read them); host byte for byte under a shared track and reversed voices.

| Build | Mean | Gap | Slowest |
|---|---|---|---|
| `AC40D141` (`main`) | 75.75 / 75.36 | 18.0 / 22.2 | 97.6 / 105.2 |
| C0 `4A916EE4` | 75.55 / 75.23 | 15.8 / 21.3 | 100.1 / 104.1 |
| V `B29884B3`, one voice a take | 74.27 / 74.04 | 3.0 / 5.0 | 97.2 / 100.6 |
| T `4A52C87D`, claims by track | 74.08 / 74.12 | 3.2 / 4.4 | 95.7 / 99.9 |

The replay held: the gap a fifth of C0's, the slowest block 3–4 points lower, and **the means 1.1–1.5 points lower** —
the first core no longer waits at the join for a whole track, a gain the replay did not count. That pays for the
narrower scope's conversions (expected near Q1's +0.3 and the joins') with room. The spec is amended accordingly
(steps 3–4 narrowed, the conversion Q1's, step 5 as T); the claims' grain stays a scheduling choice.

### Steps 3–5 on the unit (2026-12-10)

Unit 1, `load_probe --song`, one run a song a build, Bluetooth on; long_exp / rainysunday, means in % of the block
budget, gap and slowest as above. Data under `build/dcr/s3-unit`, `s4-unit`, `s4b-unit` and `s5-unit`; each session's
entry in the workspace's `FM1-HISTORY.md` (2026-12-10). Step 1's parent is `AC40D141`; the bar (spec §7) was +0.5 on
the parent's mean for steps 3 and 4, and for step 5 a gap at most half step 4's with the means at most step 4's, the end
state's means at most the parent's and its gap at most step 4's. Heals 0 and fq trips 0 on every build with the
conversion; each boot's edge log read as on the host (`fq0 00800000 f0` … `fq5 80000000 f1`).

| Step | Build | Mean | Gap | Slowest | Against |
|---|---|---|---|---|---|
| 3, a track's bus an integer sink (Q8.24) | `B7B104DA` (image +472 B, RAM code +152, free SRAM −128) | 75.69 / 74.97 | 16.6 / 23.6 | 98.6 / 102.2 | parent 74.86 / 75.00, 16.9 / 21.7, 99.7 / 104.3; `main` `177ECAD3` 75.20 / 74.77 |
| 4, the melodic group and sends integer (Q12.20), flash | `91D5F942` (image +744 B, RAM code −4, free −64) | 74.79 / 76.37, again 75.22 / 76.29 | 17.0 / 22.6 | 94.8 / 103.2 | parent 74.87 / 74.96, 100.2 / 103.3 |
| 4, RAM variant | `BF09E6AE` (RAM code +794 B, free 24,280 B) | 75.51 / 76.07 | 16.4 / 23.2 | 96.7 / 101.8 | not kept |
| 4, mix stage cheaper | `148B6C58` (image 589,360 B, RAM code 39,484, free 25,048: −96 on step 3) | 75.27 / 75.47 | 16.6 / 23.2 | 97.3 / 102.4 | parent 74.89 / 75.03, 100.3 / 104.1; step 3 `9A7A51D8` 75.19 / 74.80 |
| 5, the queue of voices | `3F93966E` (on `C4918351`: image +1,020 B, RAM code +324, free 24,600 B, −448) | 74.59 / 73.90 | 3.8 / 5.4 | 95.2 / 97.0 | parent 74.85 / 75.10, 15.5 / 21.6, 102.2 / 104.0; step 4 `C4918351` 75.77 / 75.25, 17.5 / 22.6, 101.0 / 101.3 |
| 5, the review's fixes | `6BEC9A90` (same figures) | 74.39 / 73.96 | 4.5 / 5.9 | — | worst blocks 114.4 / 108.6 against the parent's 121.2 / 120.3 |

Merged `main` `7d2fa6fc` is build `333551D6` (the fixes' second round; image 590,508 B, RAM code 39,808, free SRAM
24,600 B, 8,192 kept spare); the unit runs it (workspace memo, `FM1-HISTORY.md` 2026-12-10).

**Step 3** (`f7e524fa`) read +0.83 on the parent on long_exp against the +0.5 bar and −0.03 on rainysunday; the owner
accepted it as one run's noise (the parent itself read 75.76 at the morning's session, 74.86 here). `heal()` kept out of
line (`noinline`, cold) took `engine_render` from 8,874 to 8,598 B; step 3 measured again that way: +0.38 / −0.08.

**Step 4's first run missed.** Flash `91D5F942` was +0.13 / +1.37 on the parent, past the bar on rainysunday, and its
guard trips rose (10 / 6 against 2 / 1). The cause is the `mix` stage: 1.84 / 1.00 at step 3 → 2.61 / 1.99 (+0.8 /
+1.0), as the POC round's group-sink builds had shown (+0.80 / +0.96). The RAM variant (the joins with their settles,
`add_glide_q`, `ret_into`, `add_in`: 794 B) did not pay: +0.51 / −0.26 against flash, under [record 70](70-ram-for-cpu.md)'s
0.5 points a KB on both songs, so it was reverted. The owner's call was to make the mix stage cheaper before merging,
bit for bit: the join, the four settles and the zeroing in one pass, untouched sinks not settled, the drums' sends
added only when used, the kit's adds fused (47 → 31 device instructions a sample; 233 mix dumps byte for byte,
`dsp_hash` 0 differ). `148B6C58` then read +0.38 / +0.44 on the parent, inside the bar (the mix stage 1.88 / 1.10), and
step 4 merged (`72fa71a6`). The kits' sends skipped when a key sends nothing (the owner; 31 → 20 instructions a
voice-sample for such a key, bit for bit; `8e2da3c8`) came after, giving `C4918351`, step 5's base.

**Step 5's verdict.** The gap fell from 17.5 / 22.6 to 3.8 / 5.4 (4.5 / 5.9 on the fixed build), under a quarter of step
4's against the bar's half; the slowest block 101.0 / 101.3 → 95.2 / 97.0, the worst 118.8 / 121.8 → 114.2 / 107.8, the
guard trips 3 / 3 → 0 / 0; the means 1.2 / 1.4 below step 4's (75.77 / 75.25 → 74.59 / 73.90) and below the parent's.
The gate spike had expected 3.2 / 4.4 for the gap and means 1.1–1.5 lower than C0's: the first core no longer waits at
the join for a whole track. The owner: a clear win, no soak.

**What the comparison is worth.** Step 1's parent predates the cheaper SBC encode (the stage figures' `bta` 7.7
against 5.6, about −0.5 on the means), so against a baseline with that encode the programme's net effect on the means is
about −0.2 to −0.7; the gain is in the slowest blocks and the gap, where the cores' balance showed.

**Rulings that shaped the steps**: the delay's int16 line is a quantiser, so its cases are reported
and not held to the bound (it had made short_stretch fail at 7.06 LSB, the delay amplifying 0.001 LSB per track about
600 times; spec §1.7 amended); the render is the core pipeline, so RAM code that meets record 70's 0.5 points a KB on
both songs is kept past the per-step 256 B free-SRAM budget, which binds data, never the 8 KB spare (step 5's free SRAM
−448 is RAM code +324 that pays and data within 256); the steps after step 5 follow its verdict; no soak for step 5.

### Host and device: can a USB capture be exact (step 23, 2026-12-10)

**Yes, in principle.** AUDIO TO USB sends ten 16-bit channels at a 44.1 kHz label (`usb_audio_channels = 10`; the
BSP's multichannel input has no 24-bit or 48 kHz alternative and no resampler): each master sample is the render's
24-bit word (`engine.c`, the mix × 4194303) rounded to 16 bits, `(v + 128) >> 8` and saturated (`usb.c` `uac_tap`), no
dither, and with USB AUDIO full no gain after the render (it runs at 4096). The host's `usbwav` writes the same words
the same way (`plat_host.c` `usb_ch_master`), and both compile without fused multiply-adds and call no libm in the
audio path. What breaks exactness, each named by `tools/capture_compare.py`: a computer that resamples (the FM-1's
frames come at 24 MHz / 544 = 44,117.6 Hz, an asynchronous device: recorded directly they are the render's, through an
aggregate device none is), a dither or gain on the way (samples off the 16-bit grid), the ring running dry or
overflowing (repeated frames or a dropped 256-frame half: slips), the two load decisions (guard, `synth_load_steals`:
§1.2), MIDI in or an external clock, MASTER (USB AUDIO not full), and engine state at PLAY that the host does not share
(a free-running LFO's phase counts the blocks since the project loaded). The tool refuses unless the guard and the
steals are 0 on both sides (the host's stats line, `load_probe`'s summary, which now carries `steals`) and the operator
confirms the rest; the capture itself is Step 3, at a unit session.

### Steps 5b and 6 on the host (2026-12-10 – 2026-12-11): the contract's holes and the contract in the types

Branch `dcr-6-contract`, off `dcr-5b-holes` at `7e12ff0b` (step 5b's commits are in its history), which is off `main`
at `8b2e32e4` (before round 2026-12-11). Host-proved and built; **no unit run**. Session A measures step 6 together with
step 7's first group (spec §7), and the branches merge after it, in order, on the owner's word. Plans:
steps 6–7; designs: the data-centric spec's §4.5b and §4.6,
and voice-path ownership (step 6's second part).

**What steps 5b–7 are for**: the right boundary, so that the work of balancing the two cores is
correct by construction and cheap to change. The owner prefers the right boundary and interface over
micro-benchmarks. Each task was judged by whether it landed that shape; its census figures were recorded, and only an
extreme regression would have stopped it.

**Gates at every commit:** `dsp_hash` 0 differ (749 cases); `h1_match` unchanged; the mix dumps byte for byte against
the parent in four modes (plain, `LOOM_VREV=1`, `LOOM_C2_SEED=3`, `LOOM_ORDER_DEV=1`; 240 cases at the end); the
shuffle test passing. **The web build was never linked on this branch.** `make web` needs `emcc`, which this Mac does
not have. The ruled stand-in is `-DPLAT_HOST -DPLAT_WEB -fsyntax-only` over the touched DSP files and app.c's web unity
unit (`base/web/emu/emu_web.c`; app.c alone fails the same way at the base). A web-only link error would show at the
next `make web` elsewhere.

| Tip | Build | Image | RAM code | Free SRAM |
|---|---|---:|---:|---:|
| base `8b2e32e4` (LLVM 23.1.7-2) | `03DC9CBB` | 590,864 | 40,180 | 24,216 |
| 5b, review fixes `7e12ff0b` | `3C019735` | 590,976 | 40,180 | 24,216 |
| 6, Task 4 `c4e31738` (profiler, pulse pricing) | `A6F1B8EB` | 591,136 | 40,152 | 24,232 |
| 6, Task 5 `027389ac` (hybrid sets on the main loop) | `BB3D4360` | 591,272 | 40,152 | 24,240 |
| 6, Task 6 `947807e3` (`voice_begin`) | `CE0F0E5D` | 591,256 | 40,152 | 24,240 |
| 6, Task 7 + fixes `d7fb2a5a` (the `trk_t` split; = `6f922a15`'s) | `973ABEAD` | 591,280 | 40,048 | 24,336 |
| 6, 8c `7ea25500` (the voice's own state) | `12D1107D` | 591,004 | 40,160 | 24,176 |
| 6, 8d `426c72c6` (the core context) | `8EA23D16` | 591,136 | 39,816 | 24,480 |
| 6, 8e `03b1fc6d` (the plan's hidden inputs) | `C767B741` | 591,392 | 39,904 | 24,336 |
| 6, 8f `93419018` (the sink's binding) | `C3A7C1B8` | 591,336 | 39,948 | 24,304 |
| `808df485` (the final review's fixes: host only) | `3F3B473A` | 591,336 | 39,948 | 24,304 |

`3F3B473A` is `C3A7C1B8` apart from the 8 bytes of its build id. Its package is in
`build/dcr67/6-3F3B473A/`. Over the whole branch: image +472 B, RAM code −232 B, free SRAM +88 B. CPU1's job
stack is 2,008 B of 2,560 (1,976 until 8f). `make test` 326 passed, `make check` clean.

**Step 5b, the contract's holes** (spec §4.5b):

1. **The drums group's synth tracks in index order on the device too** (`1f20a795`). `dg_ord` kept the queue's
   order, and on the device that order is `order_dev`'s, by `cost_m`, a clock value. So the float adds into
   `perc_*`/`dsn*` had an order set by measured time. It is now built in lead-index order, each track's voices by
   index. `LOOM_ORDER_DEV=1` runs the device's order on the host. Fixture `dg_order.xy` failed at seeds 1–4 on both
   hosts before the fix and passes after it. The commit says 235 mix-dump cases; the run had 236.
2. **The second core's chained job lost to a race with the Bluetooth encode** (`28b26feb`). Neither `mst_job`'s
   read-then-set nor `render_sub`'s look-then-clear had a sync between its two steps. With the wrong interleaving,
   the first core skipped the second core's returns: the stretch's effect returns were lost. Now `c2_chained` is
   read again after the wait, behind a sync. The host can reach the window through `C2_POINT` (on the Bluetooth host
   only; on the device and in the web build it expands to nothing, `7e12ff0b`). `chain_race.xy` failed at seeds 1–6
   and 8 before the fix and passes after it. The commit's "make test 320" is from a run before a whitespace-only edit;
   the shuffle test and `make check` were run again after that edit.

The review fixes (`7e12ff0b`, image −40 B) also covered a shared kit claimed late by the second core. Before the fix,
that stretch ran with `on2 = 0`, and the kit was joined and posted twice.

**Step 6's first part, the contract in the types** (Tasks 3–8, spec §4.6):

- **The three shared writes are out of the render.** The profiler's slowest voice is one triple a core
  (`synth_vworst[2][3]`, Task 4), so the cores no longer tear one triple. A stealing pulse voice is priced in the
  set-up (`pend_pcost`), so no render writes the UI's knob cache. The hybrid sets are parsed on the main loop only
  (`hyb_resolve_all`, Task 5); the render only looks them up. On the device, `app_ui_init` forgets the sets, queues
  the cut, waits three blocks and then parses. On a declined restore this adds one cut to the notes started during
  the restore's question (ruled; the cheaper form is a to-do).
- **The voice's own set-up apart from the request's** (Task 6). `voice_begin` takes a `const synth_t *`, so a write to
  the synth from it does not compile.
- **`trk_t` split into `trk_plan_t`, `trk_sink_t` and `trk_ctl_t`** (Task 7). The voice path takes a
  `const synth_plan_t *`, and `voice_render(pl, v, core, pair, n)` is its one entry (`synth_bus_voice` is gone).
  The head is the pair with `restrict`, not the brief's `(l, r)`. Measured, `(l, r)` cost +83 stack operands in the
  voice loops (407 → 490) and −320 B of free SRAM.
- **`tools/csrc.py`**, one C reader for the lints that walk calls, with the device's conditional view (Task 3).
  **`tools/lint_voice_path.py`** checked by spelling what the voice path and the sink may write (Task 8). It had two
  review rounds, the owner's "enrich the lint first" round (35 planted shapes) and a third round, stopped. Each round
  found another way to write a stray write that the lint missed (the list in
  `.superpowers/sdd/2026-12-10-dcr-steps-6-7/f1-f15.md`), and the lint grew from an estimated 300 lines to 1,350.

**Why Task 8's spelling rules were replaced** (own §9). "Whose memory is this?" is a question about types and memory,
and a text lint can only guess the answer from the source text. The owner chose (2026-12-11) to make ownership
structural rather than add rules. Under that design, the voice path names no mutable global, and everything it may
write reaches it through parameters built outside it. The lint is cut to four rules that do not depend on how the
code is written. A host audit watches memory at run time. Task 8's rules stay in the history as what showed the need,
not as an end state.

**Step 6's second part, the ownership** (Tasks 8a–8f). Each loop figure is from `tools/loop_census.py`, given as
stack operands (or stack operands / instructions):

- **8a, the host audit** (`ef0b0196`, two review rounds). With `LOOM_AUDIT=1`, each `voice_render` call and each
  public sink entry is a bracket. The image's data pages are made read-only, and any changed byte outside the call's
  own memory fails, named by symbol. The bracket's own memory is chosen by the call's voice, core and track. Host-only
  state is marked `HOST_INSTR`. The self-test plants one fault per kind of memory. No device byte moved.
- **8b, the lint's final machinery** (`857131c1`, four review rounds). Four rules replace the spelling rules:
  1. no non-const object at file or function scope is named in a closure;
  2. the plan is const in the voice path;
  3. no cast drops const;
  4. host-only state carries `HOST_INSTR`.

  The pointer-call class was closed as a whole in the last round: one walker reads the full postfix callee, and a
  sweep of 3,607 adversarial runs found 0 escapes. The rewrite took the lint from 1,351 to 1,081 lines; after the review rounds it is 1,235. No C changed.
- **8c, the voice's own state** (`7ea25500`). `voice_own_t` (`synth_vown[vi]`, through `v->own`) replaces six
  globals (`meng_was`, `wt_note_case`, `hy_end`, `smp_vc`, `synth_vblk`, `synth_vinfo`), and `osc_sync` reads its `vx`
  row through `v->own->x`.
  - `meng_run` went 206 → 216 stack operands, from `osc_sync`'s row read through `v->own->x`. A one-site revert
    proved the cause. A first ruling would have kept `vx[v->vi]` under a standing REASONED entry; the owner reversed
    it and accepted the cost.
  - `voice_render`'s two filter-into-`fq_put` loops went +1 each. The owner accepted both.
  - `wt_sync` is out of line. Inlined, `voice_chunk`'s chunk loops went 45 → 92. Out of line, it costs one far call
    per site, the parent's calls.
  - `hy_end` returned through `hy_run` (a spike) measured `meng_run` 241, so `hy_end` goes through `v->own`.
  - Free SRAM −160 B, RAM code +112 B.
- **8d, the core context** (`426c72c6`). `core_own_t` is passed as `co` in place of `int core`, as `meng_run`'s
  fourth argument (variant b).
  - `meng_run` went back to 207.
  - `voice_render`'s ladder loop went 11 → 12, and its settled hp12 loop 6 → 7. Both were accepted (owner).
  - Variant (a), `own->work` set per call, left `meng_run` at 216. d1, with the flag by number, kept `fq_flag` as a
    standing entry, the worse shape. Neither landed.
  - `fq_rng_end` shares its test with `fq_rng_end_at` by macro. As a wrapper, `bus_out_wet`'s two heaviest loops
    went +2.
  - Free SRAM +304 B, RAM code −344 B.
- **8e, the plan's hidden inputs** (`03b1fc6d`). `pl->wt` is latched by `synth_prepare`. The hybrid's sets are a table
  (`hyb_tab_t`), refilled when the registry's generation `hyb_gen` moves, and handed to `hy_run` as its fifth
  argument.
  - Route (1), the table, and route (2), the plan, gave the same census. (1) landed because its interface is
    narrower.
  - `voice_render`'s pan/out loop went 2 → 3, the stack-passed fifth argument (isolated on a parent with an unused
    fifth argument alone). Accepted.
  - Set-up added: a load and a compare a stretch.
  - Free SRAM −144 B, RAM code +88 B.
- **8f, the sink's binding** (`9d50dd93`, `d2c1132b`, `93419018`). Each public sink wrapper builds its context on
  its stack (`sink_bind`) and calls an inner function that names no `synth_t` and no global: `kit_slots`,
  `kit_ring`, `bus_post`. The kit's hand-over is read through a const sink, so a write to it from the second core
  does not compile.
  - The plan's fallback, keeping a function in today's form "by the census", was reversed by the owner. Every sink
    function is split as the spec draws it: `PLAN_REASONED` is empty.
  - `synth_bus_out`'s integer-sink loops went (15,71)/(10,59) → (15,66)/(10,55).
  - `bus_out_wet` reads the scope's snapshot once, before the chunk loop. Read once a chunk, its two heaviest loops
    went 28/27 → 35/34. With the hoist they went to 25/24, below the parent's.
  - The set-up added by a post is about 30 instructions, once a track a stretch. `synth_bus_out`'s frame grew
    172 → 204 B, so CPU1's job stack is 2,008 B.
  - Free SRAM −32 B.

**No function is kept in today's form.** REASONED holds two init-once tables, `pip_wt` and `hyb_np`, which
`synth_init` fills before the first render. Made const, `pip_wt` would be read from XIP flash every sample. In total
the lint excuses 2 (name, function) pairs, against 42 at 8b. The voice path is 297 functions from `voice_render`; the
sink stage is 18 from `bus_post`, `kit_ring` and `kit_slots`.

**The census rule, relaxed during the second part**. The ownership spec had made any chunk or
sample loop above the parent's a stop. 8c's and 8d's loops were accepted one by one; from 8e on, a loop +1 or +2 is
accepted and recorded in the commit. Only an
extreme regression stops: a loop +3 or more, a function's hot loops clearly worse overall, or an inlining blow-up. The
loops accepted under it: 8c's `meng_run` 206 → 216 and `voice_render`'s two filter/output loops +1; 8d's ladder
11 → 12 and hp12 6 → 7 (8d also brought `meng_run` back to 207); 8e's pan/out 2 → 3.

**The SRAM gate, raised**. Part 2's gate was −256 B against `6f922a15`'s build. It went to
−512 B after 8c, then to −1,024 B in total. Running total at the end: 8c −160, 8d +304, 8e −144, 8f −32, so **−32 B**.

**The final review** (`7e12ff0b..93419018`): ready, with one host-only fix commit (`808df485`):

- **Each track posted once a stretch.** A second post aborts, naming the track and both cores. Before this, step 5's
  claims guaranteed it, but nothing checked it directly.
- **The audit's identity seams counted at their call sites.** The test requires each count to match its brackets, so
  removing any seam fails a run.
- **The blind spot stated.** The audit sees only `__data`, `__bss` and `__common`, not the heap or a stack.

What it named for step 7 is on [the to-do](TODO.md).

### Step 7 on the host (2026-12-11 – 2026-12-12): the scheduler simplified

Branch `dcr-7-sched`, off `main` at `f3ca5366` (steps 5b and 6 merged there on the owner's word, with round
2026-12-11), carries the first group, Tasks 10–14. The three bets (spec §4.7 items 5–7) are branches of their own off
its tip `822a7320`, and `dcr-7-bets` merges them. Host-proved and built; **no unit run**. Session A measures the first
group against step 6 and the reference; session B the bets. Plan: steps 6–7
Phase 3; design: the data-centric spec's §4.7.

**Gates at every commit:** as steps 5b and 6 (`dsp_hash` 0 differ, `h1_match` 353, the shuffle test on both hosts),
the mix dumps now in five sets (the four modes and the three together) against the task's parent, 244 cases (245 from
Task 16's fixture). The census (`tools/loop_census.py --min 1 --max 400 --top 2000`) against the parent's, every
moved loop named in its commit, under the owner's rule: +1 or +2 accepted and recorded, +3 or worse only on a loop
that is not a chunk or sample loop and with a reason.

| Tip | Build | Image | RAM code | Free SRAM | CPU1 stack |
|---|---|---:|---:|---:|---:|
| base `f3ca5366` (5b, 6, round 2026-12-11) | `0B2584F2` | 592,648 | 39,948 | 24,272 | 2,008 |
| 10 `9971342e` (the sink's binding, the stages' core checked) | `91A58A61` | 592,680 | 39,924 | 24,272 | 2,016 |
| 11 `2711b5e8` (the turn folded into the order) | `99ED64B5` | 592,588 | 39,924 | 24,272 | 2,016 |
| 12 `9b1ec7b3` (the pair clears gone) | `F13071FC` | 592,408 | 39,924 | 24,272 | 2,016 |
| 13 `fcd07b8d` (the claims' runs from the order) | `07D4C310` | 592,392 | 39,924 | 24,272 | 2,016 |
| 14 `822a7320` (the drums group's render to the flash) | `00EE2508` | 592,128 | 39,512 | 24,688 | 2,020 |
| bet 5 `bef71908` (the heaviest post off the meeting point) | `1337D6D2` | 592,416 | 39,632 | 24,496 | 2,032 |
| bet 6 `6c938bc8` (the kits' post fused, the steady block) | `02933255` | 592,308 | 39,512 | 24,688 | 2,020 |
| bet 7 `a5d9163b` (the shared kit's post on the second core) | `E90DEE10` | 592,328 | 39,512 | 24,688 | 2,020 |
| the three bets `cec4361c` (`dcr-7-bets`) | `3537901B` | 592,820 | 39,632 | 24,496 | 2,032 |

Packages in `build/dcr67/`: `7-11-99ED64B5` (Tasks 10 and 11 make one unit build: Task 10 moves no placement),
`7-12-F13071FC`, `7-13-07D4C310`, `7-14-00EE2508`, `7-bet5-1337D6D2`, `7-bet6-02933255`, `7-bet7-E90DEE10`,
`7-bets-3537901B`. The first group over the base: image −520 B, RAM code −436 B, free SRAM +416 B. The bets over
Task 14: bet 5 +288 / +120 / −192, bet 6 +180 / 0 / 0, bet 7 +200 / 0 / 0 (image / RAM code / free SRAM), together
+692 / +120 / −192.

**The first group** (spec §4.7 items 1–4, and step 6's hand-offs):

- **10, the sink's binding** (`7ce83568`, `9971342e`). The group sink `k` and the track ride in the caller-built
  `sink_core_t` (`trk` there rather than in `sink_bind_t`: only a post needs it), and the seam checks both, so a post
  moved to the other core with `SK_MEL` fails on the host. `ENG_CORE` names the core at every engine stage's argument
  and `tools/lint_eng_core.py` holds it; the kits' masks are checked disjoint each stretch (`LOOM_KIT_TWICE` plants
  the overlap, `LOOM_WRONG_SINK` the wrong sink). `synth_bus_out`'s integer loop
  +1, `bus_out_wet` +2, accepted.
- **11, the turn folded into the order** (`2711b5e8`). `order_dev` and the host's `synth_order` emit the queue
  turned (the cheapest at the bottom, each track's voices descending), today's turned array exactly, ties included;
  `synth_order_turn` and its counters are gone; `C2_POINT_IF`'s operands swapped. `render_sub`'s after-wait kit-leftover loop went 2/28 → 5/30 (+3),
  accepted: at most NDVOICE iterations a stretch, not a chunk or sample loop.
- **12, the pair clears gone** (`9b1ec7b3`). A pair is cleared only where a track begins in it (a first take on a
  pair holding no track, a track render's `synth_bus_begin`); `synth_split_ready`, `synth_split` and the prepare's
  clears are gone. `bus_test`'s `dirty_pair_first_take` holds the sums bit for bit with both pairs dirty;
  `lint_split_ready`'s first rule retired for it. `synth_prepare`'s zeroing loop +1.
- **13, the claims' runs from the order** (`fcd07b8d`). The order writes each item's runs (`r0`, `r1`) where it lays
  a track's voices; the drums group's removal and the kit's insertion keep them; `ws_runs` is gone and `ws_q1` packed
  once after the queue's last edit (`ws_pack`, out of line: in line it cost `render_drums`' kit loop +4).
  `render_drums`' kit loop 12/80 → 14/82, accepted. The commit says `ws_r1` is 32 B; it is 24 B (NVOICE 16 +
  NDVOICE 8).
- **14, the drums group's render to the flash** (`078b1ba7`, `b811db35`, `822a7320`). `synth_render_trk(s, core,
  trk, k, n)` is a track's whole group, both builds; `synth_render_on` is the host's range form alone. The engine's
  drums group is `dg_trk`, one entry a track in lead-index order, built out of line (`dg_group`: in line the kit
  set-up loop went +4, out of line +2), and `c2_late` is polled once a track, not once a voice (the task's placement
  change). RAM code −412 B (record 70: RAM code that buys nothing measurable goes).

**The bets** (spec §4.7 items 5–7), each off Task 14's tip; reviewed by the implementer's lane, then by Claude in the
CLI (2026-12-12), whose findings each took one more round:

- **5, the heaviest post off the meeting point** (`ea38a240`, `0d204a1d`, `bef71908`). `post_m`, a running mean of
  `synth_bus_out`'s post a frame on the posting core (`core_own[c].clk`, not on the host), with `cost_m`'s
  `n >= 32` guard: a short stretch's post is its overhead over a few frames, and without the guard a track with many
  cheap slots outranked the dearest post. The set-up copies it into the plan; `order_dev` lays that track whole at the
  first core's end, the host's order lays it last; ties and none measured leave item 1's order. `post_m` is the one
  sink field the set-up copies and never clears (an accumulating mean; spec §3's reset list says so). The engine hands
  the order its drums-group mask (`dg_mask`, computed before the order), so a track `dg_group` takes out of the queue
  is never the one promoted. On the host `post_m` is a knob, `LOOM_POST_M=<track>:<value>`, and the shuffle test moves
  a block through both orders, the drums group and the fault path, the mix byte for byte (`post_top` and `post_skip`
  in `LOOM_C2_DIMS`). A stale `post_m` survives a project load or a kind change for a few posts (placement only).
  Census against Task 14: `synth_bus_out` two +1s, nothing else moved in a hot loop.
- **6, the kits' post fused** (`b3529d73`, `94a180fb`, `d55b65bd`, `6c938bc8`). `add_glide4` adds a kit's level and
  pan into its pair and its level into both sends in one pass, **only on the steady block** — every glide at rest and
  all four adding — each cell the four `add_glide` calls' multiply and add in order (one loop, 0/22/84). Every other
  state makes the parent's four calls. The first form fused the moving block too: bit for bit (2,000,000 random cases
  against the four calls), but ~76 instructions a sample against the calls' ~40, and a per-step level or pan lock
  keeps a kit's glides moving ~85–90 % of the time; a wet-only kit's steady block was ~40 against ~16. So the
  dispatch is bit-identical by construction and never slower than the parent. Fixture `kit_send_glide.xy` (a send,
  a pan and a level to 0 and back while the kit rings) in the mix dumps.
- **7, the shared kit's post on the second core** (`200bad96`, `34c50d25`, `a5d9163b`). Once `kit_post2` has run and
  the first core's drums group is in (`ws_dgdone`, stored between two syncs as `ws_d0done` is), the second core posts
  the shared kit (`dg_post`: level, pan, sends, meter, its tap into `c2_trk`) and sets `ws_kpost2`; otherwise the
  first core posts after the wait. The drums' float order stays the data's either way. `drum_post(t, n, core)` posts
  only; the first core's slots are `drum_slots`, so the second core's post reaches no drums' scratch
  (`lint_split_ready`'s closure proves it, through `c2_late`/`fx_done` → `fx_job_timed` → `core2_job`'s direct call:
  the lint roots at `render_sub`, so a chain that stopped being a direct call would leave `dg_post` unread). `dsn_w` is one a core, OR-ed after the join. The fault path: a kit the
  failed core already posted is not posted again (`kit_split`'s DEFER run compared with the reference's mix); its tap
  channel for that block is lost (host and fallback builds). A fallback build only can post the kit twice: a wait given
  up while the second core is inside `dg_post`. The FM-1 restarts the core instead (`fm1.toml`: no `cpu2_fallback`).
  The shuffle test sees both outcomes inside one run (`kpost2`, `kpost0`) and compares the USB tap byte for byte with
  the one-core run, its kit channel held to carry signal. `core2_job`'s take loop 7/28 → 10/37 (it carries the
  `dg_post` poll) and `render_sub`'s given-back loop 2/28 → 5/30, both +3, once a claim and once a stretch's join;
  `engine_render`'s kit loop 11/79 → 13/83 (+2). The two +3s and the `drum_post`/`drum_slots` split accepted (owner,
  2026-12-12).
- **Together** (`dcr-7-bets`, `56ad59f8`, `c84abc3a`, `cec4361c`). `drum_post` merged clean, bet 7's shape calling
  bet 6's `add_glide4`; two conflicts, both bets' additions side by side (`LOOM_C2_DIMS`, the shuffle test). Every
  census move is a bet's own.

**Step 6's review hand-offs, as ruled** (not reworked): (1) `pl->par`'s live knob bytes stand outside the claim (spec
§1.2, live input; no snapshot); (3) `tap_bus`'s columns, halfword stores with one writer a column while a track is
posted by one core, which the posted-once check holds; (4) `synth_vstat_clear` against the previous block's chained
job: the join precedes the next block, unchanged by this step. (2), (5), (6) and (7) are Task 10's checks.

**Known limits and open minors**, for the record: the kit-mask and sink-registry aborts are live in the web emulator
too (they fire only on a real bug); only `core2_job`'s and `render_kit_item`'s kit marks are proved by a plant;
`synth_test`'s `LOOM_VREV` branch runs only when set by hand; spec §1.5 and `shuffle_test.sh:41` still describe a
track's voices in the old words; the join's copy branch is untested with a dirty pair 0; `order_runs` does not
assert the host queue itself, and nothing tests the runs through the engine's removal and insertion directly (the mix dumps and
`items_both`/`items_lost` hold them); bet 5's `heaviest_post` is a dead static on the device; bet 7's tap WAV is
removed even when its comparison fails, and `mix_dumps.sh` drops every score's WAVs.

### Sessions A, B and C on the unit (2026-12-12): step 7 measured, bets 6 and 7 kept, merged

Unit 1, `load_probe --song`, one run a song a build, Bluetooth on; long_exp / rainysunday, means in % of the block;
each build judged against the one before it, `ε` 0.2 on both songs in every session (the reference's first and last
runs within 0.02, a void run excepted); the plan sessions A and B;
the runs' data and the full tables in the workspace's `FM1-HISTORY.md` (2026-12-12, three entries).

| Build | long_exp | rainysunday | Against | Δ |
|---|---|---|---|---|
| reference `03DC9CBB` (5b's parent) | 73.635 | 71.36 | — | — |
| 5b `3C019735` | 73.80 | 71.33 | reference | +0.17 / −0.03 |
| 6 `3F3B473A` | 73.81 | 71.06 | 5b | +0.01 / −0.27 |
| base `0B2584F2` (+ round 2026-12-11) | 73.87 | 71.24 | 6 | +0.06 / +0.18, reported |
| 10 + 11 `99ED64B5` | 74.03 | 71.45 | base | +0.16 / +0.21 |
| 12 `F13071FC` | 73.35 | 70.79 | 10 + 11 | −0.68 / −0.66 |
| 13 `07D4C310` | 73.08 | 70.49 | 12 | −0.27 / −0.30 |
| 14 `00EE2508` | 73.17 | 70.515 | 13 | +0.09 / +0.03 |
| 14 `00EE2508`, session B's reference | 73.18 | 70.74 | — | — |
| bet 5 `1337D6D2` | 73.47 | 70.83 | 14 (B) | +0.29 / +0.09 |
| bet 6 `02933255` | 72.88 | 70.74 | 14 (B) | −0.30 / 0.00 |
| bet 7 `E90DEE10` (B and C) | 72.52 | 70.93 | 14 (B) | −0.66 / +0.19 |
| bets 6 + 7 `112E6F0F` | 72.59 | 71.02 | bet 7 | +0.08 / +0.10 |

**Session A** passes whole: the first group's tip −0.47 / −0.85 on the reference, round 2026-12-11 included; Task
12 (the pair clears gone) the step's gain; Tasks 10 + 11's rainysunday 0.01 over `ε`, accepted by the owner as
noise (a review of the two tasks' device code found tens of cycles a block, against ~3,700 for 0.2 points); Task 14's
rainysunday read +0.24 once and was rerun (its two runs 0.43 apart, the session's widest). **Session B**: bet 5 not
kept; bet 6 kept by its rule, bet 7 at the line. **Session C**: bets 6 and 7 together within `ε` of bet 7 alone, so
kept, every measured gain bet 7's (bet 6 bit-identical, 180 B of flash, the kit's post one function to build on).
**Bet 5**, reviewed on its runs: it promotes the right track (rainysunday's keys, juno on Insert 2) and the post
leaves the meeting point (−1.12 after the wait), but the cores' parallel work grows by more (+1.68) and the second
core's effects job runs later, so the meeting point rises with it; the best case is half the post (~−0.5), not the
replay's −1.0; on long_exp the posts are alike and noise picks the promoted track. `dcr-7-bet5` stays unmerged; a
retry would promote only a post at least twice the next and lay it at the second core's end. The larger lever it
pointed at: a shared track's join and post after the wait cost ~2.5 points in most windows of both songs.

`dcr-7-bets67` merged into `dcr-7-sched` (`4a0921aa`), and `dcr-7-sched` into `main` on the owner's word.

## What the design pass has to answer

Status: the pass is done, steps 1–5, 5b and 6 are in `main`; the list below is the pass's brief as it was set, and the steps' order is the plan's (step 7 pending).

Each answer is weighed first by what it leaves a scheduler to get right, then by whether a later untangling lands in
it without a new proof, then by its RAM and its load.

- **The combine and the cut.** One of A–C (or the commutative pair alone) and one of E–G, from the tables above, with
  the unit's figures that chose them. Free SRAM is 26,936 B (`fe3ec67c`), about 18.7 KB of it above the 8 KB spare
  record 70 never spends: a 256-frame pair for each of 16 voices (32 KB) is out, and every option is costed against
  the 18.7 KB.
- **The grain.** A voice, a chunk of one (`SY_CHUNK`, 64 frames: four meetings a 256-frame stretch), or a piece of a
  track. What a meeting costs, measured, decides it.
- **The scope.** The synth voices first; the kits (already split byte for byte through `d2_*`), the effects' job and
  the master each as items and a sink, or kept as they are with a reason.
- **The join's cost and place.** On which core, and whether a track's inserts and the master can start before the
  last item of another track is in (the graph's point).
- **The scheduler on top.** With items order-free, the queue can be plain dearest-first for both cores; the turn, the
  kit's sharing and the late check may simplify or go.
- **The bits.** Any combine but the commutative pair differs from today's sums, so today's bytes change once; after
  that the output depends on no schedule while the guard is not tripped; the host's and the device's bytes are
  compared once, on the unit, before that is claimed. `dsp_hash` is re-based at that step, and only there; `h1_match`
  (the kernels alone) does not move.
- **The steps.** A way to land it in pieces, each with its gates, the proven scheduling kept until a step replaces it.
  A first order, for the pass to keep or change:
  1. **The shuffle test** (host): a stretch's items rendered in a random order, cut at random between two "cores",
     the bytes the same as the ordered render. It fails today as soon as a track splits; it is the gate every later
     step and every later untangling passes, so no scheduling change needs a proof of its own.
  2. A track's `cost_m` into the plan (no bytes move).
  3. The age and `last_pitch` at the request (`dsp_hash` says what moved).
  4. The combine chosen, the shuffle test passing.
  5. The `const` view and the item/sink split of `trk_t`, with a lint rule for what the types cannot see (a global
     written from the voice path).
  6. The scheduler simplified on top, measured on the unit against `AC40D141`.
