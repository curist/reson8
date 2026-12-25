# 58 — The idle cost: what the effects runner added, and the options

**Status, 2026-12-01: closed.** Slot 3 plays clean on two cores: 0 trips and 0 dropouts in four takes, Bluetooth
audio off and streaming (section 11). The song had been saved one-core since 2026-11-30, and that is what the sections
below measured: they price the effects runner's cost correctly, but on one core it competed with the voices in series.
RESON-8 no longer has a one-core setting (`be6df548`). Sections 9 and 10 record the send-path savings (mono entry,
lush's still path, the knob handover), which stay.

**Asked**: the FM-1 uses about 5 points more CPU at idle than it did at `19759f76`; the suspicion
was that the sync work moved main-thread code out of RAM.

---

## 1. The suspicion is wrong, and four measurements say why

| claim | evidence |
|---|---|
| No application/UI code was ever in RAM | `PLAT_RAM_CODE` (`base/include/plat.h:42`) is unused in `app/`; `tools/size_fns.py`'s `RAM_SETS`/`RAM_FAR` name `dsp/*.c` functions only. `.ram_text` holds the flash driver, `fm1_cpu1_main`, the voice/render kernels and `master_process` — in both builds |
| RAM code went **up**, not down | `llvm-nm`/`llvm-objdump` on both ELFs: `.ram_text` **29,664 B (`19759f76`) → 30,560 B** (+896 B). Six functions joined (`voice_render`, `synth_bus_begin/voice/out`); `synth_render_on` became a wrapper. Nothing left RAM except by rewrite |
| What grew is flash | `.text` **536,336 → 560,348 B** (+24,012 B); `.pool` 327,536 → 341,080 B |
| The same delta appears where there is no XIP at all | the host simulator, same C, same instructions, no cache: idle 11.5 % → 14.1 % of its modelled block. A placement change cannot produce that |

So it is added *work*, not moved code. (The +5 on the device is bigger than the host's +2.6; section 6 is about
whether placement explains the difference.)
## 2. Which commit, measured

Host simulator at each point, `LOOM_WORK=2 LOOM_LOAD=0`, idle script, 674–689 blocks per run. The host's figure is
the model's (k = 0.226 ticks an instruction), so read the *deltas*, not the absolute numbers.

| rev | what | idle block |
|---|---|---|
| `19759f76` | the baseline | **11.5 %** |
| `274d1dcf` | the track bus (Part A) | 11.2 |
| `5e4e5c97` | the effects catalog, as data | 11.3 |
| `32b3de7f` | the slot runner | 11.4 |
| **`4a8adae4`** | **the sends on the catalog** | **13.7–14.2** |
| `254ae0d5` | Insert 2 plays | 14.6 |
| `ff55ff12` | one slot page | 14.3 |
| `5a592bdb` | the tip then | 14.2 |

Only two stages move, and they move together:

```
19759f76 : seq 3.3  fxj 2.2  synth1 5.4  mst 7.4  prep 6.6  out 1.5  mix 0.2
now      : seq 8.9  fxj 7.7  synth1 4.6  mst 7.4  prep 6.4  out 1.5  mix 0.2
```

On the host both cores are one, so `fx_job` runs **inline inside the `seq` window** (`app/engine.c:2295-2299`) and
`seq` double-counts it. Instrumenting both trees splits the job itself:

| host, idle block | `19759f76` | now |
|---|---:|---:|
| the job's buffer prep | 0.30 (two `zerof`) | 0.40 (mono → both channels) |
| the kernel call | **2.10** (`fx_process_lag`, mono in) | **≈7.3** (`efx_slot_run_lag` → `slot_render` → `fx_source`, pair in) |
| per-block claims on the first core (`eng_slot_place`) | — | 0.30 |
| `efx_tempo`, `sends_update`, `master_color_line` + 2 × `efx_slot_lags` | — | 0.00 |

**At idle the regression is the send path's runner: 3.5× the old direct call for the same two effects, the same 256
frames, the same sound.** The per-block claims are not the cost. This bisect ran with silent sends, so it could not see
a kernel that got dearer *on signal*: the lush reverb did, at `356dc86f` (section 10).

## 3. On the unit

Unit 1, `perf_read.py` 12 × 1 s, both sides on a fresh NEW PROJECT, stopped, 0 voices, BT audio off.

| | `A1A4EC99` = `19759f76` | `C2836003` = the tip | delta |
|---|---:|---:|---:|
| `all` (µs a block, of 5,805) | 906 (15.6 %) | 1,242 (21.4 %) | **+336** |
| seq | 122 | 203 | +81 |
| prep | 180 | 342 | +162 |
| master | 284 | 279 | −5 |
| wait | 116 | 133 | +17 |
| synth1 | 122 | 122 | 0 |
| out | 87 | 93 | +6 |
| mix | 52 | 52 | 0 |
| **fxj** (second core) | **145** | **505** | **+360** |

The reported "+5 points at idle" is this: **+5.8 points, +336 µs a block on the first core, and +360 µs on the
second** — i.e. roughly two-thirds more work per block while nothing plays. The second core's time overlaps the
first's, so it is work, not latency.

The record's own A/B, for the playing side (`FM1-HISTORY.md` 2026-11-30, the same project back to back):

| | Part A `6C21EA19` | landing `893D12EB` |
|---|---:|---:|
| harbor, mean | 4,706 µs (81 %) | 3,689 µs (64 %) |
| harbor, idle | 971 µs | 1,286–1,608 µs |
| the ring's minimum depth | — | 1 of 2 |

So the shape is: **the cost moved from per sample of signal to per block of existence.** A song that pushes the sends
got about a millisecond cheaper; a quiet instrument got a third of a millisecond dearer, always. Harbor's ring
headroom is 1 of 2 — that is the budget the idle tax is spent out of.

### 3a. And on the owner's song it is a regression, not a trade

Unit 1, the shipped build (`C2836003`), 2026-11-30: the project in **slot 3** — the owner's own, tempo 118 — opened as
it stood (not stopped on a NEW PROJECT, nothing changed, nothing written), `perf_read`'s windows.

| slot 3 | idle (stopped, 0 voices, 10 s) | playing (six 5 s windows) |
|---|---:|---:|
| `all` | 28.7 % (1,666 µs) | **77.6-78.5 % (4,504-4,557 µs)** |
| seq / fxj | 12.0 / 8.4 % | 25.4 / 19.9 % |
| prep / master | 5.7 / 4.6 % | 6.2 / 4.8 % |
| voices of the cap | 0 of 16 | **4-5 of 8** |
| guard trips | +0 | +2 (0 -> 2 -> 3 within the first second), then none |
| dropouts | +0 | **+6 to +11 per 5 s window, about 1.4 a second** |

A 45 s take went 33 -> 96 dropouts, and the steals climbed throughout (5 -> 63). The ladder had already done
everything it can: the voice cap is at 8 (`eng_voices_max`; the guard's level 3), both insert pairs are held dry, and
the ring underruns anyway — roughly once a second for the whole song. The release never completes either: a lone block
over the ring's 100 % line pauses it (`app/engine.c:484-486`), and this song has one more often than once a second, so
the project stays at 8 voices instead of recovering. Every note it does play is one of eight, and the holes are
steady, not occasional.

That is not the trade section 3 described. On a NEW PROJECT the tax is a tax; on this project it is the difference
between a song that ran clean and one that cannot finish a pass. The baseline side was the owner's recollection (the
same song at `19759f76`: no trips, no dropouts, all 16 voices) and was **not** re-measured here on purpose — flashing
`19759f76` over this store is section 7's hazard, and it would overwrite slot 3.

The playing figures are window averages after the guard has already reduced the voice cap. The send job can overlap
the sequencer on the other core. A change in mean `fxj` therefore gives no direct prediction of the slowest
block, ring underruns, or load with all 16 voices available.

**Where the idle part came from:** landing 2's **Task 6** of the one effects list plan,
commit `4a8adae4` (2026-11-29), our own programme's commit and not a ported upstream one — no sync round is
implicated (the 2026-11-30 round is later and unrelated). `git show 4a8adae4 -- app/engine.c` is two lines: the
send job's `DSP_FAR(fx_process_lag)(FXS(k), snd_acc[k], …)` (the mono send straight in) becomes a 256-sample
fan-out to a pair plus `DSP_FAR(efx_slot_run_lag)(EFXS(k), fx_ret[k][0], fx_ret[k][1], …)`. It bought the pool
and the glides for the sends; this song pays for them every block. It is not the only source on this song: `356dc86f`
(the kernels' moving paths, the same landing) made the lush reverb, slot 3's FX II, 23 % dearer whenever it has
signal (section 10). Section 5 prices the runner's parts, and section 10 records what was fixed.

## 4. Where it is, in the code

Per block, per send that holds an effect (a send with nothing running is skipped at `app/engine.c:2293`):

- `fx_job` expands the mono send into **both** channels before the runner sees it (`app/engine.c:1512-1518`);
- `efx_slot_run_lag` (`app/dsp/efx.c:937`) → `slot_render` (`:782-880`): per sample, the mix glide
  `m0 += (knob3 - m0) * gk` + `mix01` + `slot_mix` × 2 (`:866-874`); per piece, the `wl/wr` clear and `slot_knobs`
  (`:405`), and `delay_turn` for a delay; per block, `fx_tempo` and (when its filter is on) `fx_filter` coefficient
  recalculations;
- the kernel was fed through `fx_process_bus_lag` → `fx_source(f, 0, l, r, …)` (`app/dsp/fx.c`), which downmixes a
  pair per sample. Since section 9's build the send takes the mono accumulator straight (`efx_send_run_lag` →
  `fx_process_lag`).

This section describes the code at `98db9b21`. Section 10 records what changed since.

Sizes, all in `.text`: `efx_slot_run_lag` 2,612 B (with `slot_render` inlined), `fx_source` 15,936 B. Free SRAM on
the shipped build is **8,336 B against the 8,192 B kept spare** — 144 B of margin (`../../../AGENTS.md`; the 8,472 B
in its other paragraph is the previous build's). So the runner's 2,612 B does **not** fit as the build stands:
`base/tools/build.py:1818-1819` fails the build when the SRAM headroom is under the spare unless `fm1.toml` sets
`pool_spare` knowingly (RESON-8 sets none), and 8,336 - 2,612 leaves 5,724 B, 2,468 B short. It is an option once
something else frees ~2.5 KB, or with the spare spent on purpose; and this project's RAM rule wants **≥ 1 point of
load per KB measured** before RAM is spent (`52-h1-ram-rule-2026-11-26.md`, whose rule as written covers the ported h1
instruments), so it is a measured option, not an obvious one.

## 5. The options, with what each costs

| option | what it changes | what it risks | evidence it needs |
|---|---|---|---|
| **A. accept** | nothing | **a song that ran clean now trips the guard and drops out (§3a)** — this is the option it no longer is | none; the trade is section 3's table, and 3a is why it is not a trade |
| **B. revert the sends to the old path** | back to 2.1 units a block, and back to the legacy stereo wet entry — harbor loses ~1 ms | loses the landing's cheaper playing path; contradicts the monolith structure the catalog/pool is for | the recorded A/B already says the net is worse for songs |
| **C. optimise the runner** (the recommended line) | see the candidates below | must not change a rendered sample | `dsp_hash` 0 differ, the slew rows, then this doc's A/B |
| **D. the runner in `.ram_text`** | the device's per-block cost, if XIP is the amplifier | 2.6 KB of RAM; per the RAM rule, needs ≥ 1 point a KB | a device A/B with C landed and without |

Candidate C steps, **measured** 2026-11-30 rather than guessed. The split below is an ablation on the host simulator
(one variant a build, same idle script, same 724 blocks, `LOOM_WORK=2 LOOM_LOAD=0`), `fxj` = the send job as a share of
the 5,805 µs block; base 7.60. The send job is 2 × 256 frames, and `dg` is 0 for a send (its return is its wet):

| variant | `fxj` | what it costs | verdict |
|---|---:|---|---|
| baseline | 7.60 | — | |
| glide (`m0 += (knob3 - m0) * gk`) removed | 7.10 | **0.50** | skippable when `m0 == knob3` exactly |
| the mix loop removed (`mix01` + 2 × `slot_mix` a sample) | 4.50 | **3.09** (`mix01` 2.59, the glide's 0.50) | most of it hoistable: `mix01(k)` is one number, and `dg` 0 makes `slot_mix` the wet scaled |
| per piece `slot_knobs` + `fx_set_keep` + `fx_width` removed | 6.60 | **0.99** | the handover stays, but `fx_set_keep`'s re-derive of unchanged knobs is skippable exactly (section 10) |
| per block `fx_filter` removed | 7.49 | 0.10 | noise level |
| the pair fan-out replaced by the old two `zerof` | 7.49 | 0.10 | noise level — the 0.4 of section 2 does not reproduce at this size |
| remainder | ≈2.8 | the kernels themselves, via the pair entry, against 2.1 mono before | the mono entry took 0.3 of it (section 9); at idle the kernels are cheaper than at `19759f76` (section 10's bench) |

So the two that are both worth having and bit-identical:

1. **Hoist the mix, and scale the wet when the dry's share is 0.** For a send, `slot_mix(dry, wet, w, 0)` is
   `0*dry + w*wet`, i.e. `w*wet` for every finite sample — the per-sample `mix01`, the dry load and the extra
   multiply disappear from the loop. Only a `dry` of inf/NaN could tell the difference, which a kernel's output is not.
2. **Skip the glide when it has settled.** `slot_render` snaps `s->mix` to exactly the knob when within 0.02
   (`efx.c:882-884`), so a settled slot enters the block with `m0 == (float)s->knob[3]`, the `m0 += …` adds exactly
   `+0.0`, and the whole mix is one loop-invariant number for the block. Condition to test: `m0 == knob3` exactly, not
   "close". (Note what does *not* work: skipping the loop because the glide is settled would silence the send — the
   loop still writes `l`/`r`.)

**Both landed, 2026-11-30** (unit 1's build `F5A06AA4`, `app/dsp/efx.c`'s `slot_render`): the `hold` branch (the mix
at rest — `m0 == (float)s->knob[3]`, so `mix01` leaves the loop and the glide's add retires) and, inside it, the
send's wet-only scale (`dg == 0`, so `slot_mix`'s dry term is a zero nobody can hear). Measured on the host, same
script: `fxj` **7.60 -> 6.00 -> 4.60**, i.e. **3.0 of the 5.4 points** the runner added, for +384 B of image (580,024
B; free SRAM unchanged at 8,336 B) and no sample moved: `dsp_hash` 603 cases 0 differ after each step, the slew rows
unchanged, `make test` 2m21s all passed, `make check` green.

What is left of the tax on the host is **2.4 points**: the per-piece knob handover 0.99 (designed into `efx.h`), the
kernel's mono-to-pair entry ~0.7, and the rest of the mix. `fxj` sits at 4.6 against the old path's 2.2.

**Installed and tested on unit 1, 2026-11-30 (`F5A06AA4`): the savings are real and slot 3 still drops out.** Same
project, same scene (slot 3, scene 2, T3 muted), same probe:

| | before (build `019082BF`) | after (`F5A06AA4`) |
|---|---:|---:|
| idle `all` / `fxj` | 28.7 % / 8.4 % | **26.8 % / 6.6 %** |
| playing `all` | 77.6-78.5 % | **76.1-77.0 %** |
| playing `fxj` / `seq` | 19.9 % / 25.4 % | **18.2 % / 23.7 %** |
| guard trips | +2, then none | +2, then +1 |
| dropouts per 5 s | 6-11 | **4-8 (about 1 a second)** |
| voices of the cap | 4-5 of 8 | 4-5 of 8 (one window 5 of 16) |

So the host's 3.0 points are **1.7 on the device** — the rest of the send job while playing is the kernel on real
signal, which no mix arithmetic touches — and the song's own log says why it is not enough: `shed 2 m 4 l 110 a 92 r 3`
(a trip with the block at **110 %** and the average at 92 %) and `ring 2 min 0 under 36` (the ring's minimum depth 0,
36 underruns). The take still failed after the optimisation. The 1.7 points describe the mean playing job.

The narrowed B experiment keeps the slot and changes only the lagged send's input to the kernel. The original
5.4-point host difference includes the 3.0 already recovered. The mono-input experiment needs its own device A/B.

Two things NOT to do:
- **Do not fan a mono send out to a pair** (`engine.c:1512`) expecting 0.4: measured 0.10 at this size.
- **Do not skip a slot whose effect is `EF_OFF`** — already true by the `fx_lag_on` test at `engine.c:2293`; the
  remaining question is whether a slot that holds a run but is shut can reach the job, which the shed path produces.

### The range's other optimisations, priced for this

Three items of [the programme's optimisation track](53-upstream-capability-programme.md) could plausibly be read as
helping here. None of them is a lever on this regression, and one of them is the opposite:

| item | what it buys | in our case |
|---|---|---|
| `8b5d76e` (`main_stack` 24 -> 12 KB) | ~12 KB of **SRAM**, no CPU | The prize is real (our `main_stack` is still the 24,320 B default) but it does not fit yet: the static worst reads **14,856 B** (`base/tools/stack_depth.py` with this app's bounds), so 12,288 B is 2,568 B short and the number is stitched through indirect calls (`mst_job > do_save_slot > ... > fx_job_timed`), which is over-approximated but is what the build enforces. Taking it means bounding those chains first. Its value is to **option D**, not to the CPU: 12 KB free is what would let the runner's 2,612 B sit inside the 8,192 B spare |
| `34509a9` (8 KB from the data cache's ways) | 8 KB of **SRAM**, and it *shrinks the cache*: 8 ways -> 6 | Do not, for this. The live hot code is XIP (`fx_source` 15,936 B runs every block); giving a quarter of the data cache away is the one change that could make this regression *worse*. And section 1 already proves the mechanism is not placement: the host has no cache and shows the same 3.5x |
| `12f3c78` (a resting voice's silent sub-block skips its filter and outputs) | **CPU**, bit-exact | The only one that touches CPU, and it lands in the voice path, which is the largest cost on this song. On one core `seq` includes the inline send job, so slot 3's 78 % is not "seq 25.4 + fxj 19.9 + …". The voices are not named among the printed stages, and the retained worst block had 56 % in voices (section 9). On the host's run of slot 3 the voices are about twice the send job (section 10). How much the fast path buys depends on how many resting sub-blocks the trip blocks hold, which nobody has measured |

The gate for any of these is the same, in this order: `dsp_hash` bit-identical → `make test`/`make check` green →
**section 3a's test on slot 3: zero guard trips and zero dropouts over the full take.** For one spare block of
headroom, require `ring ... min >= 1`. The firmware samples depth *after* a successful take, so a full two-block
ring leaves one. A minimum of zero can accompany a successful take. The increment in `under` counts actual misses
(`base/device/audio_ring.c`, `ring_consume`).

## 6. How to measure it next time, and what this run got wrong

Both sides must run **the same project**. This run did not: `new_proj_band` (`app/ui.c:4613`) draws a random band on
every NEW PROJECT, so the baseline and the tip measured different engines, tempo and send knobs. That is why the
device's `fxj` ratio (3.5×) agrees with the host's identical-project ratio (3.5×) and can be believed, while the
device's **`prep` doubling (+162 µs) cannot be attributed yet**: the host, which is the same project on both sides,
shows `prep` *unchanged* (6.6 → 6.4). Either the band difference, or XIP pressure from the new flash-resident runner
slowing the always-on `prepare` path, or both.

Use the same store and open slot 3 on both builds. On Arrange select scene 2 and verify tempo 118, only T3 muted,
and stopped transport before each take. Pin and read back the Bluetooth audio state on each side. The following
commands assume the correct port has been selected and the project and scene have been verified.

```sh
uv run --with mido --with python-rtmidi python base/tools/fm1_remote.py --port "$PORT" bta off wait 500 bta status screen log
uv run --with mido --with python-rtmidi python tools/song_load.py --port "$PORT"
uv run --with mido --with python-rtmidi python base/tools/fm1_remote.py --port "$PORT" screen log
```

The first log resets the minimum-depth window. Compare the cumulative underrun counts in the two logs. The probe
requires stopped transport, snapshots before PLAY, carries each window's ending snapshot into the next, verifies
playback, and checks the cumulative counters through STOP. A zero-frame window or incomplete take fails.
Use `uv run --with mido --with python-rtmidi python tools/perf_read.py` for individual stages.
`measure_load.sh --only idle` creates a new project and changes the comparison workload.

Read `all` and the stage shares, and read `ring … under` on a song: `all` is µs a block of 5,805, per print window.
Two independent runs per side, and report the spread — the workspace's rule is that layout alone moves a build by
~2 points.

## 7. For whoever picks this up: what to re-derive, and what not to trust

Do your own research; this doc is one session's evidence, not a pin.

- **Do not trust the device stage split in section 3.** The two sides ran different bands. Re-run with the project
  pinned before building anything on `prep` +162 µs. My best guess — that the new flash-resident runner evicts what
  the always-on path kept cached — is a *guess*; the host cannot show it and this run cannot separate it from band
  noise.
- **The mix savings have been measured** in §5. The mono-input saving still needed its own pinned run.
- **Re-derive the bisect yourself** if the numbers matter: it is 8 host builds at ~1–2 minutes each, and the
  script is in section 6's shape plus `git checkout` in a worktree. The host has no XIP, so it measures algorithmic
  work only — that is the point, but it also means it cannot price a placement change.
- **Check whether the mono wet entry is really a win for the songs you care about.** The record has harbor
  (81 % → 64 %); no other song was measured. One song is not the catalogue.
- **Ask whether the runner should exist on a send at all.** A send's job is one mono signal into one effect and out;
  the runner's generality (a pair, a mix glide, a dry share, fades, grows, the shed ladder) is what the 3.5× buys.
  A cheaper send-only path that keeps the runner for tracks and the master is a legitimate answer, and so is
  "the pool's clear, the fits and the fades stay; the per-sample mix glide goes".

### The other finding: a build treats a newer slot as free, so it can overwrite it

Independent of the idle cost, and a live hazard for any future container version. It was met once on a unit on
2026-11-30 — the run, its backups and the way back are in the workspace memo (`../../../FM1-HISTORY.md`), which is
where that belongs; what follows is the code, which is where it has to be fixed.

- `project_exists()` (`app/project.c:1221`) answers "is this slot free?" with `ct_parse_frame(...) == CT_OK`. A slot
  written by a **newer** container version fails that test, so a build that cannot read it reports it **free**.
- `new_proj_band()` (`app/ui.c:4613`) takes the lowest free slot, sets `ui.dirty = 1`; `autosave()` (`app/ui.c:6048`)
  writes it out 3 s later when stopped and silent.
- `project_load()`'s refusal path is correct and narrowly so: `CT_BAD_VERSION` sets `proj_slot = PROJ_NOSLOT`
  (`app/project.c:1026`) so *that* slot is never written — but the slot it was told to open is not the one NEW
  PROJECT will choose.
- So refusing a slot is not enough: on the next NEW PROJECT the slot it could not read is the lowest "free" one, and
  autosave writes over what the newer build left there. The slot a load was aimed at is protected; every other one
  the build cannot read is not.

**Fixed (branch `fix-slot-newer-version`):** 1, 2 and 3 below are taken. `project_exists` reads the object's magic
alone: an `RSN8` object 0 of any version (a newer one, or a corrupt one of ours) is occupied, so NEW PROJECT passes it by
and the autosave never reaches it; SAVE TO there asks REPLACE PROJECT first, and LOAD PROJECT still refuses it with no
slot, saying NEWER FORMAT (it said OLD FORMAT until 2026-12-09; a stride or a PATT length the build does not know may be
another build's or a corrupt store, and still says OLD FORMAT). `tests/host/store_migrate_test.py` `newer_slot_case` pins it (a newer frame in slot 1: NEW PROJECT takes slot 3,
slot 1's objects unchanged; the control takes and writes slot 1). `make flash` (`tools/device.py newer_objects`) reads
the backup it has just taken and warns before installing when a slot or the user presets are of a container version
past this build's (`tests/host/install_contract_test.py`). Builds before the fix still overwrite, so 4 stands for them.

Fixes worth considering, cheapest first (as first written):

1. `project_exists` counts a slot **occupied when its frame parses as a container at all** (`ct_parse_frame`'s
   "newer version" answer included), because "not ours to read" is not "empty". The consequence to weigh: a slot of
   another firmware's project would then be reported occupied, so NEW PROJECT would skip it rather than reuse it —
   which is the behaviour the `CT_BAD_VERSION` comment already states ("not ours to load, and not ours to
   overwrite").
2. A test that pins it: put a frame with a future version into a simulated store, assert `project_exists` is 1 and
   that NEW PROJECT does not choose it (`tests/host/container_test.c` or the capacity/store suite).
3. The tool side: an installer knows the package's container version; it could warn when the running store holds a
   newer format than the package reads. `fm1_install.py` is vendored and generic, so this needs a RESON-8-side
   wrapper or a `make flash` check.
4. Until (1) is in a build, the workspace rule stands and should be read as a **data** rule, not a measurement
   convenience: restore a v1 store before flashing a v1 build (`../../../AGENTS.md`, *A package the running firmware
   refuses*; `../../../FM1-HISTORY.md`, the way-back lines).

## 8. Picking this up in a fresh session

**Baseline for the mono-send experiment.** Unit 1 ran build **`F5A06AA4`** (`main` `98db9b21`, the mix savings of §5),
installed 2026-11-30 with its boot log healthy and the store intact. Its way back is
`build/restore/landing-019082BF.fwsc`; the pre-flash store backup is `build/backups/20261130T145647.852258Z`
(34,480 B, 18 of 57 parts), and `build/backups/20261130T-fx-split/` holds the 22:19 one. Slot 3 is the song under
test; the measured live state is **scene 2, T3 muted** — a different scene (6, T2+T4 muted) plays at 35 % with one
voice, which measures nothing.

**November 30 readings.** The baseline idle column used a fresh project. The other columns used slot 3, scene 2.

| | `19759f76` | `019082BF` (the runner) | `F5A06AA4` (now) |
|---|---:|---:|---:|
| idle `all` | 15.6 % (fresh project) | 28.7 % | 26.8 % |
| idle `fxj` | 2.5 % (145 µs) | 8.4 % | 6.6 % |
| playing `all` | — | 77.6-78.5 % | 76.1-77.0 % |
| playing `fxj` | — | 19.9 % | 18.2 % |
| dropouts a second | none recalled (measured 2026-12-01: 0 with BT audio off, ~0.7 streaming, 16 trips a take; section 11) | 1.2-2.2 | 0.8-1.6 |

**What the first optimisation establishes.** A saving of 3.0 host-model points at idle accompanied 1.7 device
points of playing `fxj`. The quotient is 0.57 device points per host point for those observations. The workload
and the metric differ, and neither a conversion factor nor an XIP penalty follows. The old device idle figure
in the table above came from a random new project. There is no measured slot-3 playing baseline at `19759f76`.

**Experiments in order** (as planned on 2026-11-30: 1 is done, section 9; section 10 supersedes the order)

1. Feed the lagged send's mono accumulator to `fx_process_lag` inside the slot runner. Preserve the per-piece
   knobs and delay-time updates, lag compensation and per-sample mix transitions. The fixed target of 127 still
   glides up from zero at startup. The settled mix already uses one coefficient. Compare the two slot entries'
   stereo output byte for byte through startup, settled processing and an effect change. The send cases in
   `dsp_hash` call the underlying kernel directly. Measure the device before assigning this change a CPU saving.
2. **If that is not enough, option D** (`.ram_text`): 2,612 B does not fit the 8,192 B spare as the build stands
   (8,336 B free), so it needs either the spare spent knowingly (`fm1.toml` `pool_spare`) or `8b5d76e`'s 12 KB first —
   and that is blocked by a static stack worst of 14,856 B against a 12,288 B target (§5's table). Both are decisions
   with a paper trail to write, not a quick change.
3. If dropouts continue, inspect the worst-block timeline, per-core counters and ring depth on the pinned song.
   Mean stage shares alone cannot attribute individual misses. On one core the inline send job is inside `seq`.

**The gate, in order.** `dsp_hash` (`tests/host/dsp_hash.sh`) bit-identical or a designed, listed set of moves →
`tests/host/slew_test.sh` → `make test` and `make check` → `make build`'s own checks (image, free SRAM, `.ram_text`,
stacks, the pool) → **the device run**: `tools/song_load.py` on slot 3, scene 2, which prints the windows above and
exits non-zero if anything tripped or dropped. The bar is: **no trip, no dropout, and the log's `ring … under` line
clean for the whole take** (`ring 2 min 0 under 36` is what a failing take looks like; read it with
`fm1_remote.py --port <name> log`, or `run(["log"])` from the same connection).

**Practicalities that cost time if rediscovered.**

- The port's macOS name goes stale after a reinstall (`make info` names it). If `mido.get_input_names()` is empty and
  `ioreg -p IOUSB` shows no FM-1, the unit is off the bus — unplugged, powered down, or crashed; nothing to measure.
  After the 2026-11-30 session it was off the bus, so the next session starts by plugging it in and confirming
  `make info` reports `FM-1_1000`.
- The device's `perf_read` field named `guard` is the trip count. `cap` is the voice limit (`eng_voices_max`,
  8 at guard level 3). `drops` is `plat_xruns`, the output ring's underruns on this build.
- The transport: `tools/song_load.py` starts and stops it; `PLAY` needs the unit on any page, and the reader's first
  frame is the one carrying `stopped, tempo` / `playing, tempo`.
- To reproduce §5's pre-optimisation ablation, start a worktree at `98db9b21^` (the parent). Build the host and
  run `LOOM_WORK=2 LOOM_LOAD=0 LOOM_WORK_LOG=work.log app/build/host/reson8_host idle.xy`, passing the script
  filename as an argument. The five script lines are `wait 200`, `wav idle.wav`, `wait 4000`, `wavstop`, `work`.
  `fxj` is zero-based field 20, or `$21` in awk (`app/host.c`, `work_end`).
- The session's throwaway probes and scripts lived in `build/` and are not tracked; `tools/song_load.py` is the one
  that is, so start from it.

## 9. Unit 1 mono-send comparison, 2026-12-01

A was the installed mix-saving build `F5A06AA4`. B was `C7B124E5`, built from the same audio sources with a
mono input for the lagged send job. The slot still owns its memory, knobs, delay-time updates and per-sample mix
transitions. Both builds ran the same saved slot 3, scene 2, tempo 118, only T3 muted. The store dump identified
slot 3 as open, with one core enabled and startup scene 6. Each take began stopped on scene 2, included 10 seconds
idle and six nominal five-second playing windows, and counted trips and drops through the confirmed stop.
Bluetooth audio was checked separately with the radio audio path off and with the remembered device streaming.

| Build | Bluetooth audio | Idle all / fxj (%) | Playing all (%) | Playing fxj (%) | Trips, take 1 / 2 | Dropouts, take 1 / 2 |
|---|---|---:|---:|---:|---:|---:|
| A · F5A06AA4 | Off | 25.6–25.7 / 6.5 | 74.4–80.5 | 17.8–17.9 | 4 / 4 | 5 / 5 |
| B · C7B124E5 | Off | 25.0–25.1 / 5.8 | 73.9–79.9 | 17.2–17.3 | 4 / 4 | 5 / 5 |
| A · F5A06AA4 | Streaming | 26.8 / 6.6 | 76.1–76.9 | 18.2 | 4 / 4 | 40 / 39 |
| B · C7B124E5 | Streaming | 26.3 / 6.0 | 75.7–76.6 | 17.6–17.7 | 4 / 5 | 38 / 38 |

Playing ranges span all twelve windows per row. The mono entry saved about 0.6 percentage points of the block
in the playing send job. Every take tripped at startup and recorded underruns. The small difference in streaming
dropout counts across two takes does not establish a reliable improvement in playback. Both builds reached
ring minimum zero. B's retained worst block ended at 139.3% with 56.1% in voices, all on core 0.

Unit 1 was left on B, stopped on its original scene 6 with Bluetooth audio streaming. The final store backup
(`build/backups/20261201T022539.869976Z/projects.bin`) compared byte-identical with the pre-test copy.
The rollback package is `build/restore/landing-F5A06AA4.fwsc`. Raw take outputs are local in `build/ab58/`.

The baseline's retained worst-block timeline explicitly reported `ONE-CORE` in both stretches. The send ended at
20.0% of the block budget, all measured voices ran on core 0 (55.6%), the last kit post-processing mark was at
126.6%, and the block ended at 138.7%. These are elapsed positions except for the summed voice cost. This trace
was retained across baseline takes. It does not identify which individual underrun it accompanied. On this
project, `seq` includes the inline send job. Adding the two stage shares would count that time twice.

B added 356 bytes of linked image (580,380 bytes). Free SRAM stayed at 8,336 bytes and RAM code at 30,560 bytes.
The dedicated host comparison checked both output channels byte for byte across startup, settled processing,
a delay knob change and a switch to chorus. The slew suite passed using the mono entry, the DSP hashes matched
all 603 references, and `make test`, `make check` and the native firmware build passed. The host idle script
gave mean `fxj` 4.68 on A and 4.38 on B across the 723 blocks after the first.

### Optimisations to investigate

1. **Find the expensive work in the first oversize blocks.** On the pinned one-core song, reset the slowest-block
   capture just before PLAY and collect the voice breakdown, kit timing, stretch boundaries and ring counters
   through the first trip. Repeat with streaming off and on. The baseline trace makes the pulse and hybrid
   voices and the kit left on core 0 candidates. Time each contribution before changing a loop. The upstream
   resting-voice fast path is worth testing only if those blocks actually contain resting sub-blocks.
2. **Measure the existing two-core schedule as a separate experiment.** The project saves one-core mode, and
   the trace shows the effects and voices running in series. Use a backed-up copy with the same scene, arrange
   settings and Bluetooth state, verify core 1 actually takes work, and compare full-take guard and dropout
   counts. A clean two-core take would establish scheduling headroom. The one-core regression would remain open.
3. **Test redundant per-piece knob updates** (done on the host, section 10). Section 5's host ablation removed the whole handover. A safe
   candidate skips only repeated effective values after they reach the kernel. Invalidate on kernel start,
   re-grant and effect or mode change, and continue to advance delay-time and mix glides. Compare rendered
   samples through knob moves, fades and grows, then measure on the unit. The ablation gives no device forecast.
4. **Defer RAM placement until a timed function justifies it.** Measure the actual linked symbol after the mono
   change. Only 144 bytes remain above the SRAM spare. A placement experiment needs a justified source of RAM
   and a same-workload device A/B before spending it.

For each candidate, report idle and playing stage shares, per-take guard and dropout deltas, and ring minimum.
The song passes with zero trips and zero dropouts for the full take. A minimum of one establishes a spare block
on every take from the ring.


## 10. The song on the host, and the reverb's still path, 2026-12-01

Sections 2 and 5 measured an idle new project. Slot 3 itself runs on the host: the store backup
`build/backups/20261201T022539.869976Z/projects.bin` goes into the simulator through `tools/loom_dump.py`'s
`store_file`, then `storeload`, `projload 3`, `cores 0`, `scene 2`, `tap PLAY`, 15 s, `work` (`LOOM_WORK=2
LOOM_LOAD=0`, 2,564 playing blocks). FX I is a delay with every send at 0 %; FX II is **lush** (`fxmode 10`, `RV_LUSH`),
fed by the kit's d5/d11 and T4. The host's means are in its model's units: read the deltas.

| tree | `all` | `fxj` | voices (`synth0`) |
|---|---:|---:|---:|
| section 9's mono send (`C7B124E5`'s source) | 38.6 | 18.9 | 33.9 |
| the same, the send forced into one whole-block `fx_process_lag` call with no per-piece knobs (a probe of the old shape, not kept) | 38.2 | 17.1 | 34.7 |
| + the lush ticks specialised | 37.0 | 15.8 | 33.8 |
| + `fx_set_keep` skips an unchanged handover | 37.2 | **15.1** | 34.6 |
| + the gliding copy built for size (the tree as it stands) | 36.6 | **14.9** | — |

The probe row says the runner was no longer most of this song's send cost: putting back the old shape saved 1.8 of 18.9.
The rest was the kernel. A standalone bench of `fx_process_lag` (one kernel, 256 frames, lag 256, noise in three
blocks of eight, instructions counted as `LOOM_WORK` counts them), `19759f76`'s `fx.c` against this one's:

| effect | `19759f76` | before the fix | after |
|---|---:|---:|---:|
| lush, signal | 78,818 | **96,733 (+23 %)** | 78,286 |
| plate (pick 4) | 94,236 | — | 92,716 |
| delay, signal / silent | 41,344 / 8,818 | 38,885 / 7,571 | 38,735 / — |
| chorus, lofi, phaser | 38,082 / 23,773 / 29,003 | — | 36,462 / 22,267 / 28,729 |
| the nine SPU modes | ~75,560 | — | ~76,430 (+1.1 %) |

**The lush regression** came with `356dc86f` (a reverb's size glides). Every line read in a tick became
`mv ? lu_rdm(…) : LU_RD(…)`, about 25 a tick, and the branch and the glide's lengths stayed in the loop when the size
is still. On the bench `mv` was never true in steady state (23,984 calls, 0 gliding): the cost was the choice, not the
glide. `do_lush` now decides `mv` once and calls `lush_ticks` with it as a constant (`always_inline`), so each copy
compiles without the other's reads. It uses the same arithmetic in the same order. The gliding copy is out of line
and built for size (`lush_glide`, `noinline, minsize`, 2,090 B), because two fast copies put the image 184 B over the
app slot (581,748 of 581,564 B). It runs only while the size knob turns.

**The knob handover**: `slot_render` hands the kernel its knobs every 32-frame piece (`fx_set_keep` → `fx_derive`:
`exp2f`s and `onepole_k` for the reverbs), 8 times a block per send. `fx_set_keep` now returns early when the type, the
mode and the four clamped knobs are the ones the slot already holds. That is exact because `pt[]` is always
`fx_derive` of those fields and the tempo: only `fx_init` and `fx_set_keep` write them, both derive, and `fx_tempo`
keeps the delay's time in step.

Idle, section 2's script: `all` 13.7 → **11.9** (`19759f76`: 11.5), `fxj` 4.38 → 3.57. The lush fix does not move
idle because a silent lush returns before its ticks. The knob skip does.

Gates: `dsp_hash` 603 cases, 0 differ, after each change; the slew, efx and fx suites pass; `make test` and
`make check` pass; `make build` passes with image 581,376 B (188 B under the slot, +996 B over `C7B124E5`), free
SRAM 8,336 B and RAM code 30,560 B, both unchanged.

**What this does not establish.** No device run. Section 5's 3.0 host points became 1.7 on the device. The device's
`fxj` on this song is about 1,000 µs of a 5,805 µs block, with the voices larger still. Nothing here forecasts whether
the trips and dropouts stop. The baseline device figure for slot 3 at `19759f76` still does not exist. Measuring it
means installing a container-1 build over this store, which is section 7's hazard. The next step is section 6's
pinned A/B of this build against `C7B124E5`, with section 5's bar (no trip, no dropout, `ring … under` unchanged for
the take). If it still trips, the voices are the cost to look at next: section 9's list, items 1 and 2.

## 11. The cause: slot 3 was on one core, 2026-12-01

The slot-3 backups show the setting flip. Every one through 2026-11-29 16:37 (local) saves `one core off`; every
one from 2026-11-30 11:50 saves `one core on`. That covers all of sections 3a, 5, 9 and 10's device runs. The
only writer is the Debug page's CORES knob, upstream's code: a debug build honours the project's saved choice. The
crash branch beside it (`app/app.c`, "it crashed with two cores: one from now on") cannot fire here, because
`plat_cpu2_barred()` is 0 without `FM1_CPU1_FALLBACK`. Nobody recorded the turn.

**The baseline, measured.** `19759f76` (`A1A4EC99`) ran slot 3's format-1 copy, from the backup of 2026-11-30 16:18.
It matches today's song line for line, except the format and the Bluetooth-audio setting. The copy went in as a
store holding only that slot, repacked as a version-2 backup (`build/ab58b/base/slot3-v1.bin`). It also ran one
core. Section 6's procedure on scene 2, two takes each:

| build | cores | BT | idle `all` | playing `all` | `fxj` | `prep` | trips / dropouts per take |
|---|---|---|---:|---:|---:|---:|---|
| `A1A4EC99` (`19759f76`) | one | off | 16.6 | 70.5-71.2 | 11.9 | 3.8 | 16 / 0, 16 / 0 |
| `A1A4EC99` (`19759f76`) | one | streaming | 17.5 | 72.0-73.1 | 12.2 | 4.1 | 16 / 22, 16 / 23 |
| `10CE3FF5` (section 10) | one | off | 23.9 | 74.6-77.0 | 13.7 | 5.9 | 12 / 4, 12 / 4 |
| `10CE3FF5` (section 10) | one | streaming | 24.9 | 73.7-77.9 | 14.0 | 6.2 | 10 / 48, 12 / 42 |
| `81274FD2` (two cores) | **two** | off | 20.4 | 53.3-55.1 | 15.1 | 8.4 | **0 / 0, 0 / 0** |
| `81274FD2` (two cores) | **two** | streaming | 21.7 | 54.9-56.7 | 15.5 | 8.9 | **0 / 0, 0 / 0** |

On two cores `fxj` runs on the second core beside the sequencer, so it is no longer inside `seq`. The ring's
minimum was 1 with Bluetooth audio off and 0 streaming, with no underrun in either. Section 10's send-path savings
showed on the unit as expected: `fxj` 17.6 → 14.0 on one core. On one core that freed time went to voices, because the
guard released the cap further, and the trips rose.

**Corrections.** "At `19759f76` the same song ran clean, all 16 voices" was a recollection. Measured on one core,
the baseline tripped on every take, capped the voices at 8 and dropped out while streaming. It was clean only with
Bluetooth audio off. The song ran clean when it was composed because it was then on two cores.

**What is left, and not planned.** The one-core idle comparison (16.6 % at `19759f76`, 23.9 % now) is sections 2
and 10's runner cost plus `prep` and the sequencer's own part, about 2 points each on the device. None of it endangers
a song on two cores. Section 9's list is done or moot: the two-core comparison is this section, and the trip
blocks are gone. Option D would spend SRAM that the RAM rule cannot justify now.
