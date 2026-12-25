<!-- SPDX-License-Identifier: MPL-2.0 -->
# 42 — lofi, engine 5: the landing, its numbers, and the round

Record, 2026-11-21. **Landed, and unit 1 runs it** (`FM-1_1000`, the final build `0x685EC194`, image 471,396 B,
commit `fc937c93`; the figures in §4 were measured on `0x502936B7` (`162112b6`) before the ear round's presets, the
`1bit` removal and the panel's inert-knob display — 440 B of display and host fixes since — and are kept under the
build they were taken on). Design:
the landing's design; plan
its plan. Branch `lofi-engine`, from `main` `1155a20a`,
merged into `main` as `8833a82e` (39 commits, each task reviewed; the merge builds the same image, `685EC194`). It
lands [the chip-section spike](41-chip-section-spike-2026-11-21.md) — that record's recommendation, its kernel and its
STEP. The install and the soak belong to the workspace memo (`../AGENTS.md`, `../FM1-HISTORY.md`), not here.

## 1. What shipped

| piece | what it is |
|---|---|
| `app/dsp/lofi.h` | engine 5's whole path in float, header-only: **the chip kernel** promoted out of `app/dsp/spike/` — the quantiser (rounded, 1/8 · 1/128 · 1), the sample-and-hold (`1 + crush/8` samples, one more at their half rate), the coarse crush past 64 (three bits, after the wave branch), **five wave sources** (a four-duty pulse, triangle, saw, a noise that steps on a reload only, and the **16x16 nibble wave RAM** with its per-depth mean), **their one-pole TONE** (127 transparent, 0 a ~1 kHz pole, state zeroed at a note), and **STEP's maths**. No libm or FMA in a loop; the wave's `switch` is outside the sample loop, one loop a wave. Their vibrato, arpeggio, sweep, FX sends and `m->cutoff` are not taken: our LFO, the player and our FX cover each |
| the roster | `EG_LOFI = 5`, `NENGINE = 6`, `EG_NAME` `"lofi"`, `EG_ORDER_EACH` after the pulse; `eg_meng` and the two tables coupled to it (`AHEAD_EG`, `E_GLIDE`) — lofi is the first engine to take `E_GLIDE`'s bit 3, so E4's tone glides (~10 ms) as a continuous knob should. `lofi_t` is 52 B in the voice's own block, zeroed as the engine takes a voice over |
| STEP | their model, not a lookalike: a **240 Hz frame clock** (a phase, the ratio accumulated, no integer sample count asserted), the `step` knob as the divider (`const`, `d0`..`d15` one-shot, `l1`..`l15` looping), a 4-bit amplitude 15..0 multiplying the **tone-filtered** sample, the triangle a 32-step staircase (never re-quantised), the four duties 12.5/25/50/75 %, and `crush` off (their CRSH is the envelope's divider there) |
| the gate | `cfg_t` gains one byte, `amp_gate`: in STEP the ADSR is a **gate only** — the amplitude pinned full while the stage is not `ENV_OFF`, the envelope still stepping (its release is the timer, its level what the pool's stealing reads) — and `voice_chunk` writes the byte 0 before every engine's chunk, lofi's own chunk raising it. A one-shot that reaches zero **ends the voice while the key is down**, as theirs does. `dsp_hash` is what says the other four engines did not move |
| the panel | **§2**: eight knobs, four played on E and the set-up on X; the tone the one continuous knob |
| the presets | their five factory sounds, lifted from the ladder's table; **`pulse · chip` retired** with them (**§3**) |
| the spike's rungs | `spike/chip.h`, `spike/lofi_float.h`, `spike/lofi_as_is.h` and every registration, bench row and ladder page that named them: gone. `spike/` is back to its four host files (`spike.h`, `pulse.h`, `pm.h`, `spike_find.h`), which other host tools use |
| the fidelity reference | `tests/host/lofi_ref.json`: the five `faithful` rows' renders hashed **before** the rungs went, with the compiler's own `--version` line beside them (the hashes are that compiler's output); `tools/lofi_ref.py --check` re-renders each row through its preset and is a standing row of `tests/run_tests.sh` (`ok lofi-ref`) |
| the ladder and the round | `tools/chip_ladder.py`'s `faithful` page repointed at the presets through the real engine, its control kept; the `section` page retired with the section-as-mode option. `tools/step_ladder.py` renders the STEP round, one page at `build/lofi/step` |
| the bench | `app/dsp/bench.c`'s three lofi rows replaced the spike's five, driven as a voice drives the engine (a chunk every 64 samples, then the run) — a measurement build's rows, `XY_BENCH` only |

**The one device-only fix, which the host suites could not see:** the early end's zeroing was a `memset`, `synth.c`
includes `<string.h>` only under `PLAT_HOST`, and the device toolchain has no `string.h` at all. It is a `for` loop
(`162112b6`), the include staying host-only. No host-only path reaches a firmware image: the rungs are gone, and
`bench.c`'s rows and `spike/`'s includes sit behind `XY_BENCH`.

## 2. The panel

The spike offered three shapes and the owner took **B, a new number with its own eight knobs** — no knob means two
things depending on a stored mode byte, and three of the pulse's eight would be dead on a chip sound. Within B, the
layout is the four played knobs on E, the set-up on X.

| slot | name | values | stored | default | note |
|---|---|---|---|---|---|
| E1 | `chip` | `4bit` `4b/2` `8bit` `step` | index 0..3 | 0 | their CHIP 0, 1, 2 and 4; `step` is a mode, not a fourth depth. Their CHIP 3 (1 bit) was dropped with the addendum below |
| E2 | `wave` | `pulse` `tri` `saw` `noise` `wram` | index 0..4 | 0 | their WAVE |
| E3 | `duty` | four positions, **names follow E1** | index 0..3 | 1 | 12.5/25/37.5/50 %, and 12.5/25/50/75 % in STEP |
| E4 | `tone` | 0..127, 127 transparent | the byte, from `c.e[3]` | 127 | their TONE; **the one continuous knob**, so LFO-able and lockable |
| X1 | `crush` | 0..127, 0 off | byte | 0 | their CRSH; **no effect in STEP** |
| X2 | `table` | 16 names: `sq50` `sq25` `sq12` `sine` `tri` `saw` `saw2` `bas1` `bas2` `orgn` `holw` `voxa` `voxo` `voxe` `buzz` `stair` | index 0..15 | 0 | their WAV#, which their DUTY doubles as |
| X3 | `step` | 32 names: `const` `d0`..`d15` `l1`..`l15` | index 0..31 | 0 | their DCY, which their CRSH doubles as |
| X4 | `-` | - | - | 0 | spare |

`EG_DEF[EG_LOFI] = {0, 0, 1, 127}` (a 4-bit 25 % pulse, tone open); `LOFI_X_P`'s defaults are all 0, so a new lofi
track plays the chip alone. **Every discrete value is read as the byte it is** (`c.ex[]`), never as `tp/127`
— a knob float turns DUTY 96 into 95 and 50 % into 37.5 % — and only tone is read from `c.e[3]`, where its byte
round-trips exactly. E3's names are dynamic the way the hybrid's X1 already is (`tp_info_par`), and `tp_info` with no
track returns the non-STEP list.

Read: **the two doublings are undone because the page is free** — a table is chosen by its name, not by a 127-detent
knob showing `00..99` — and all five of their patches land exactly under it: `pulse ld` duty 1, `wave bass` 0,
`arp 8bit` 3, `wave lead` table 11 (`voxa`), `step lead` duty 1 and step 8 (`d7`).

**Three knobs are inert under a stored mode, and now say so (2026-11-21, owner).** `duty` reaches the pulse's wave
branch alone, `table` the wave RAM's, `step` the staircase STEP alone runs, so under any other mode the panel showed a
name for a value that did nothing. `tp_info_par` now returns a list of `-` for each of those positions — E3's four
when the wave is not `pulse`, X2's sixteen when it is not `wram`, X3's thirty-two when the clamped chip is not `step`
— from static dash lists, so nothing is allocated and the E3 ring still serves its two duty sets. The owner's ruling
is what stays: **the knob still turns and still stores its byte**, with the same range, default and name, so a
preset's stored value is kept rather than clamped away, and a `-` says the value cannot act rather than that it is
missing. `crush`'s STEP inertness is the same fact and stays a note on the table above.

The dash is the screen's, and three readers of the names are not: **the lock editor** draws `-` for a knob with no
lock, so a stored lock on an inert knob shows the value it holds behind a `*` in the editor's own lock colour
(`*voxa`; a `·` is not in the faces, ASCII 32..126, and a `.` prefix would read as a decimal point on duty's `75%`),
and the screen reader says "locked"; **a host script** names a value through the knob's plain list when the mode's
list is dashes (`set`/`lock` in `app/host.c`'s `value_of`, so `knob 1 x2 voxa` and `lock … x3 d7` still resolve in an
inert mode); and **`ui.c`'s `same_param_info`** compares the `names` pointer, so a sound taking a track with another
chip or wave now marks a `table`/`step` lock dead and can open the "locks will be dropped" stage where it used to
merge silently — the right reading, since a lock on a knob the new sound does not read is dead, and the same thing E3
already did across `4bit` → `step`. No audio path reads the names: `dsp_hash` 0 differ.

## 3. The presets

Their five factory sounds, lifted from `tools/chip_ladder.py`'s table (its `PATCHES`, `env_sets` and `OUR_VOICE`), not
chosen here — the sounds the `faithful` page played are the sounds the firmware ships.

| preset | role | E1 | E2 | E3 | E4 | X1 | X2 | X3 | amp (A, D, S, R) | their patch |
|---|---|---:|---:|---:|---:|---:|---:|---:|---|---|
| `pulse ld` | lead — **lofi's INIT** | 0 `4bit` | 0 `pulse` | 1 | 127 | 0 | 0 | 0 | 0, 60, 90, 30 | PULSE LD |
| `wave bass` | bass | 1 `4b/2` | 1 `tri` | 0 | 90 | 0 | 0 | 0 | 0, 50, 70, 20 | WAVE BASS |
| `arp 8bit` | pluck | 2 `8bit` | 0 `pulse` | 3 | 110 | 0 | 0 | 0 | 0, 60, 80, 40 | ARP 8BIT |
| `wave lead` | lead | 0 `4bit` | 4 `wram` | 1 | 110 | 0 | 11 `voxa` | 0 | 0, 70, 90, 30 | WAVE LEAD |
| `step lead` | lead | 3 `step` | 0 `pulse` | 1 | 127 | 0 | 0 | 8 `d7` | 0, 64, 127, 55 | STEP LEAD |

Every preset takes the page's deliberately neutral voice: filter `lp24` cutoff 127, resonance 0, envelope reach none
(64), keytrack 64; LFO off; character off; sends 0; poly; volume 100; glide 0; bend 2. `wave bass` states octave 0 (the
*stored* value 2, "as played") so the bass role's −2 does not lower what the page played; `arp 8bit`'s arpeggio is in
the notes, as on the page, and its role is pluck because that is what it is played as.

**`pulse · chip` retires** and the five sounds above take its place: a second chip-family voice is the defect knit and
rayon were removed for. The pulse keeps its E page, its pad and its unison, and drops to nine presets — 32 factory
presets now: 6 hybrid, 12 PM, 9 pulse, 5 lofi. Removing one **renumbers the factory list** (the PRESETS message's
count, `dump.c`'s numbering, the tests that pinned an index); nothing persisted addresses a factory preset by index,
so that is cosmetic.

## 4. The numbers

Unit 1 (`FM-1_1000`). The kernel figures are the bench image, `XY_BENCH` build `0x729A044C`,
`tools/hw_bench.py --reps 64`, three runs; the voice-level figures are the playing image, build `0x502936B7` of commit
`162112b6`. One core is **544.2 device ticks a sample** (24 MHz / 44.1 kHz; record 41 writes it 544). The final
image (`0x884C800E`) differs from the measured one only in its factory presets (ten lofi sounds instead of five) and
in the removed 1-bit branches, which no measured path executes: the 4-bit kernel's instruction path is the one timed
above, and the image is 470,956 B against 470,756 B.

*Preset counts in the final state: ten lofi presets (their five, the ear round's four, and `sq 50`), the pulse's
nine, the factory 37.*

### The kernel, and the pass line

| kernel | ticks a sample, three runs | median run | % of one core | host, instructions a sample |
|---|---:|---:|---:|---:|
| `lofi p1` — 4 bits, a reload every sample (the dearest setting) | **5.75 / 5.75 / 5.75** | 6.47 | 1.06 | 35.9 |
| `lofi p8` — the same at `crush` 56, a reload every eighth | **2.20 / 2.21 / 2.21** | 2.22 | 0.40–0.41 | 14.9 |
| `lofi step` — STEP, `d7`: the frame clock and the staircase | **9.33 / 9.40 / 9.40** | 9.48 | 1.71–1.73 | 48.5 |

The bench reports the **fastest of up to 64 runs**; the median column is the run set's, quoted so the gap between a
best block and a typical one is visible (p1's 5.75 against 6.47). The three runs are three invocations and agree to
0.07, as record 41's did.

**The plan's pass line was ±0.4 tick of the rung** (record 41 §3: 5.03 at period 1, 2.07 at period 8). `lofi p8`
lands **+0.13–0.14 — inside it**. **`lofi p1` is +0.72 over it, and the owner took the cost** (2026-11-21): the landing is
the same arithmetic (host 35.9 instructions a sample against the rung's 35.4) and its kernel is the cheapest of the
chip-family kernels measured (below), so a chip voice lands ~17–19 ticks against the hybrid's 19.6 and PM's 20.9.
+0.72 on a kernel is ~0.13 % of a core a voice, a whole pulse voice being 12.07 ticks.

**The cause is not established.** No attribution run was made, so what puts the kernel at 5.75 where the rung measured
5.03 — code layout, STEP's branch, the state block, the chunk's plumbing — is unknown. The decision is that we take the
gap, not that it is explained.

### The same unit, the spike's own bench image, the same session

The spike's `XY_BENCH` image (`D713A9BD`) was re-flashed on unit 1 and measured again, so the comparison is one unit on
one day:

| kernel | ticks a sample | |
|---|---:|---|
| `lofi/flt` period 1 | **5.03** | the rung the pass line is set against |
| `lofi/flt` period 8 | **2.07** | |
| `chip/lofi` period 1 | 7.17–7.24 | the section on the pulse's own int32 kernel |
| `chip/lofi` period 8 | 2.27–2.29 | |

Read: **record 41 §3 reproduces exactly**, so the +0.72 is the landing's and not the unit's or the day's. (The device
bench names that rung's rows `lofi/flt`; record 41's table calls the same rung `lofi/float`, its host name.)

### Where lofi sits among the engines

All device ticks a sample on unit 1, except where a voice is named:

| what | ticks | where |
|---|---:|---|
| lofi's kernel, period 1 | **5.75** | this landing |
| their int32 chip path (`chip/lofi`) | 7.17–7.24 | record 41 §3 |
| `pm int`'s kernel | 7.53 | record 32 §4 |
| **a whole pulse voice** | 12.07 | record 35's bench, row `voice` |
| **a hybrid voice** | **19.6** | this landing's sixteen-voice case, 57.5 % of 544.2 over 16 |
| **a whole PM voice** | 20.9 | record 32 §5 |

Read: **lofi stays on the cheap side** — the cheapest of the chip-family kernels measured, below the pulse's *whole
voice*, and well below the hybrid's and PM's per-voice figures. The spike's extrapolation for a chip *voice* was 16–18
ticks from the 5.03 kernel (record 41 §3); from 5.75 it lands ~17–19, still under the hybrid's 19.6 and PM's 20.9.
**That is an extrapolation, not a measurement** — no lofi sixteen-voice case has been run — but the +0.72 on p1 does
not move the ranking: 5.75 against 7.24, 7.53 and 12.07.

### The voice level (the playing image)

Sixteen voices at 120 bpm, `tools/measure_load.sh`'s `sixteen` case (the hybrid's `grand`), three runs:

| build | load, three runs | peak | voices | guard | dropouts |
|---|---|---:|---:|---:|---:|
| landing, `502936B7` (`162112b6`) | **57.5 / 57.0 / 57.5 %** | 73–74 % | 16 | 0 | 0 |
| `A2CF4B27` (pre-landing) | 53.5 / 58.5 / 59.0 % | 69–74 % | 16 | 0 | 0 |

Read: **no regression.** The case's own spread is ±3 points and `A2CF4B27`'s three runs span 5.5, so 57.5 against
53.5–59.0 says the same thing twice. One run's first PLAY read 14 voices as a transient; no run dropped a sample and
no run tripped the load guard.

### The session song's `aud all`

The same project on both builds (mean / max, core 1 and core 2):

| build | run 1 | run 2 | run 3 |
|---|---|---|---|
| landing, `502936B7` | `894/2001 858/1959` | `894/1796 858/1756` | — |
| `A2CF4B27` | `912/1836 872/1792` | `914/1837 874/1794` | `914/1835 875/1782` |

Read it as it is, not as a win: **the landing's means are ~2 % lower** (894 / 858 against 912–914 / 872–875) and **the
maxima are split** — 2001 and 1959 sit above `A2CF4B27`'s (1835–1837, 1782–1794), 1796 at the top of it, 1756 below it. A mean
moving ~2 % between builds is what code layout alone does, and the song carries no lofi track: this line says the shared
voice path did not move, and nothing about what lofi costs in a song.

### The images

| image | size | RAM code | free SRAM |
|---|---:|---:|---:|
| the playing image (`502936B7`) | **470,756 B** | 28,096 B | 26,168 B |
| the bench image (`XY_BENCH`, `729A044C`) | **503,216 B** | 29,104 B | — |

## 5. The rounds

**The fidelity page, repointed and checked.** `uv run --no-project --with numpy python tools/chip_ladder.py --page
faithful --check` → **`faithful: 6 rows check out (the last a control)`**: their five patches against the five presets
through the real engine, each pair matched at 2.93–2.98× loudness, peaks −1.0 dBFS, and the page's A = B control. The
hooks behind `--check` hold three things a repointed page could lose silently: each row's preset exists and is `lofi`;
our side is *not* the same render as a neutral `lofi` sound (the row measures the patch, not the engine's default); and
the row's tone byte reaches the engine (its render differs from the same render at tone 0).

**The fidelity reference.** `uv run --no-project --with numpy python tools/lofi_ref.py --check` → **`4 of 5 identical,
step lead differs (STEP)`**. What that means: **four of the five presets are bit-for-bit the renders the spike's ladder
played** — the capture `tests/host/lofi_ref.json` made before the rungs went, hashes of `lofi/float`'s output through
the page's voice — so the sounds the ear marked are the sounds the firmware plays, not near them. `step lead` is
**exempt on purpose**: the capture is that row's non-STEP render, and STEP is the mode the page stood in for. Its gate
is the round below, not a hash.

**The STEP round.** `tools/step_ladder.py` → `build/lofi/step`, four rows: their engine (`fe_render --engine LOFI
--preset 4`, their VIB and ARP off, TONE 127) against our `step lead` through the real voice path, our ADSR a gate:

| row | the gesture | A | B |
|---|---|---|---|
| 00 | one sustained note — **the A = B control** | LOFI STEP LEAD | LOFI STEP LEAD |
| 01 | a line | LOFI STEP LEAD | our step lead |
| 02 | a low note | our step lead | LOFI STEP LEAD |
| 03 | one sustained note | LOFI STEP LEAD | our step lead |

**Marked by the owner 2026-11-21: no row heard as different.** Read: the landing's STEP *is* their staircase under an
ear — which is what the design's §6 claimed and what the spike could not test, since neither of its candidates took the
envelope. That row was the whole reason STEP is in the landing.

## 6. What is not measured, and what a reader should not take from §4

- **Kernel ticks are not a voice.** 1.06 % of a core is one instance of the engine's loop: no voice path, no filter, no
  sends. A lofi *voice* is an extrapolation (~17–19 ticks, §4) until a lofi sixteen-voice case is run, and none was —
  the sixteen-voice case and the session song are the hybrid's.
- **`lofi step`'s host figure (48.5) is a floor.** The one-shot ends mid-chunk in the host bench's 30-batch loop, and
  the block that ends sounds 34 of its 256 samples while the harness divides by all of them (~0.4 % low). The unit's
  figure is exact: its bench caps at 65 blocks, and `d7`'s staircase ends at 120 frames, which it never reaches.
- **The p1 gap is turned into a decision, not an explanation.** +0.72 ticks over the plan's line, cost taken (owner,
  2026-11-21); the host count says the arithmetic is not it, and no experiment separates the plumbing from the code's
  placement, so nobody should read §4's ranking as resting on it either way.
- **No soak.** No 30-minute session, no ten power cycles, no BLE MIDI central keyboard on this build.
- **One transient read**: one of the sixteen-voice runs' first PLAY saw 14 voices, so that run's load read low.
- The session song's `aud all` is not a lofi measurement — it has no lofi track (§4).
- Their FX sends and their in-engine motion are still rendered by nothing (record 41 §6 stands).
- The retired preset took its `dsp_hash` cases with it: 387 cases, the four other engines' lines unchanged, the `chip`
  preset's lines gone and lofi's new ones named, with the file's rule comments saying why (design §14).

## 7. The way back

| what | where |
|---|---|
| the pre-landing playing image (`A2CF4B27`, commit `ea966a08`) | `build/restore/A2CF4B27-ea966a08.fwsc` |
| the landing's playing image (`502936B7`) | `build/restore/landing-502936B7.fwsc` |
| the ten-preset one, before the panel's `1bit`/dash work (`884C800E`) | `build/restore/landing-884C800E.fwsc` |
| the final one (`685EC194`, ten presets, four-position E1, inert knobs dashed) | `build/restore/landing-685EC194.fwsc` |
| the landing's bench image (`XY_BENCH`, `729A044C`) | `build/restore/bench-XY_BENCH-729A044C.fwsc` |
| the spike's bench image (`D713A9BD`, re-measured against) | `build/restore/bench-XY_BENCH-D713A9BD.fwsc` |
| unit 1's data, before the run | `build/backups/20261121T103622.670476Z` |

Unit 1 runs commit `162112b6`. Going back is the first file and the backup: the project format is v1 on both sides, so
the store needs no conversion, and the one thing that does not survive is a track saved as engine 5 — an older
firmware reads engine 5 as invalid and falls back to the hybrid, which is the rule every engine addition has followed.

## Addendum — the ear round's four presets (2026-11-21)

**The round and its marks.** `tools/lofi_candidates.py` drew six candidates from the panel's unused corners — a crushed
half-rate triangle, the noise source, the saw, STEP's triangle on a looping divider (`l4`), the 1-bit depth, a high wave
table with a touch of crush — each played beside the lofi preset it stands nearest, A and B in a random order on one
page (`build/lofi/candidates`), with one A = B control. The owner's marks: five *different, keep both* (`1bit bass`,
`noise perc`, `saw lead`, `stair wob`, `vox lead`), the control *no* as a control should be, and `crush bass` *no
difference* — it is `wave bass`'s triangle at tone 60 with the half-rate hold and the hard crush, the page's closest
pair (+0.994 correlated), so it is **not shipped**: a preset that duplicates one beside it is what the round was asked
to find. **`1bit bass` was then cut as well**: the mark was distinctiveness, and shipping asks a
second question the page never asked. The 1-bit depth's quarter-scale DC is theirs and the page played it exactly, and
it does not sound good, so it is no preset either.

**What shipped: four.** `noise perc` (pluck), `saw lead`, `stair wob` and `vox lead` (lead) follow the landing's five
in `tools/presets/lofi.py`, with the page's bytes unchanged — lofi has ten presets and the factory 37, §3's five
among them untouched. The gate is a render, not an eye: `tools/lofi_candidates.py --verify` renders each kept
candidate's page bytes and the factory preset of that name on the same events and requires the two **byte-identical**,
and faults if either rejected candidate is ever a preset (each with its own reason). Their `dsp_hash` partners are the
file's rule, `(k − 7) mod 36` — `pulse stab`, `metal ring`, `pulse ld`, `wave bass` — and no existing case moved;
`lofi_ref --check` still reads `4 of 5 identical, step lead differs (STEP)`.

### The `1bit` position's removal (2026-11-21)

**The ear, on the depth itself.** The second page (`--round onebit`, `build/lofi/1bit`) put their CHIP 3 (1 bit) in four
shapes. Where the depth is audible it is the wave tables — 1 bit reads a nibble's top bit, so the table sets the duty —
and there the owner preferred the preset beside it, `vox lead`, every time. The one shape he kept, the 50 % pulse, is one
the depth cannot change: at 50 % a pulse is already ±1, so the same row rendered **byte-identically at `4bit`, `4b/2`
and `8bit`** (the page's `--check` printed it, byte for byte). So the depth bought nothing the panel could not reach,
and `1bit bass` had already been cut as unpleasant.

**What went: the position and the depth.** E1 is four positions — `4bit` `4b/2` `8bit` `step` — so `CF_STEP` is 3 and
`LOFI_CHIP_N` is four names; the `1bit` position, the `CF_1BIT` value and `CQ_1BIT` in the kernel are gone with their
branches (`chip_step`'s 1/1 quantiser, `chip_wram_level`'s top-bit read, the noise's every-reload rate, `chip_mean`'s
per-depth mean — which is now one per table, so `chip_wram_level` and `chip_mean` take no depth at all). Their CHIP 3 is
a depth the reference has and this engine deliberately does not offer: no panel value, no preset and no stored byte
reaches it. Its behaviour stays on the record (the chip-section spike's design §3), not in the kernel.

**A stored byte is normalised, not reinterpreted.** A project or a user preset saved while the branch was unreleased
holds E1 in the five-position list, where 4 was `step`: `lofi_e1_load` (`synth.c`) reads a stored **4 as `step` (3)**
and holds every other lofi byte to 0..3. It is applied where a *stored* sound enters a track — a user preset
(`preset_apply`), a project (`settings_valid`), the dump that prints what those would load — and never to a factory
preset, which is compiled with the four-position list already. The map is **idempotent on purpose, and a stored 3 is
`step`**: the store has no version word to tell a STEP byte saved from now on from one written before the drop
(`PROJ_FORMAT` is frozen at 1), so mapping 3 back to `4bit` would corrupt every STEP sound saved from then on. The one
loss it takes instead is that a **1-bit sound saved before the drop now plays STEP** — the depth was just dropped as
worth nothing and no preset ever used it, which is the cheap side of the trade. Safe on an unreleased branch because no
device but the owner's has ever written a lofi E1 byte at all; unit 1's saved STEP sounds load as STEP.

**What did not move.** The presets' renders: `lofi_ref --check` still reads `4 of 5 identical, step lead differs (STEP)`
— only the E1 *byte* moved (`step lead` and `stair wob` now write 3). `dsp_hash` reports **0 differ, 0 gone, 0 new**
across its 391 cases, because every `synth 5 …` case is fed E1 90, which still clamps to STEP, and the removed branches
were the 1-bit path no case could reach. A render equality pins the migration itself: a stored `E1 = 4` renders STEP,
bit for bit the same as `E1 = 3`, and not as the depth it would be misread as.

### The round's one keep, shipped at the depth that survives (2026-11-21)

**`sq 50`.** The row the owner kept from the 1-bit page — the 50 % pulse at tone 60, `E3 3 E4 60`, a dark plain square —
is a factory preset, lofi's tenth and the factory's thirty-seventh. It is written at **`4bit`**, which is not a change of
what was heard: at 50 % duty a pulse already swings exactly ±1, so the row rendered byte-identically at `4bit`, `4b/2`
and `8bit` (the page's `--check` printed it) and at `1bit` too (the pre-removal build `1902b008` re-rendered the depth-3
row for this landing's task 13: its render, the same row at `4bit` there, and the preset's render here are one buffer,
132,864 samples). Writing the `1bit` byte would name a position no panel value, preset or stored sound reaches, so the
honest encoding of that sound is `4bit`.

**The gate.** `tools/lofi_candidates.py --round onebit --verify` now runs (the page and its `--check` stay closed, since
a rebuild would render STEP): it renders the kept row at E1 0 over `pulse ld`'s neutral voice on the row's own events and
requires `sq 50` **byte-identical** to it — peak 0.270, 3.01 s — and faults if an unkept row (`wram 1bit`, `buzz 1bit`,
`crush sq`) is ever a preset. The other three cannot be held to a render the way the six round's are: their sound is the
depth as it was, which no render produces any more, so their gate is their absence by name.

**What moved and what did not.** The factory is 37 presets and lofi's block ten; `dsp_hash` gained one case, `preset sq
50 / arp 8bit` (the rule, `(36 − 7) mod 37`), for 392 cases and **0 differ, 0 gone** among the other 391 — no lofi
render moved, because the depth the sound was heard at was inert there. `lofi_ref --check` still reads `4 of 5
identical, step lead differs (STEP)`. Both device builds compile (bench `EDA08337`, playing `884C800E`, app 470,956 B);
nothing was installed.
