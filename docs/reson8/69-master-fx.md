<!-- SPDX-License-Identifier: MPL-2.0 -->
# 69 — Landing 5: Master FX and CLIP, then the master filters

**Status: 5a done 2026-12-04 on branch `landing-5a-master-fx` (`e590fb8f`..`3e28da61` off `main` `1b131b2c`, then these
records); reviewed; in `main` (`c14b1864`, post-merge build `7E8DAACC`, the same image, RAM code and free SRAM). 5b done
2026-12-04 on branch `landing-5b-master-filters` (`8c517db7`..`55f47d5e` off `main` `7e84d646`), a unit spike first (§5b.2);
reviewed; in `main` (`ffb9c791`).** Design: the
spec; plan: the
plan; the programme's row: [53](53-upstream-capability-programme.md).
This is the one record for both sub-landings, a section each, each written when its sub-landing lands: **5a, Master FX and
CLIP** (below), and **5b, the master filters** (§5b). Each sub-landing is its own branch, review and merge. The unit's runs and
installs are in the workspace memo (`../../../FM1-HISTORY.md`), not here.

## 5a. Master FX and CLIP

Two capabilities on the master, both inside `master_process` and on the master's pages, neither touching the render's
routing, and both costing nothing but a call or a test while off. One saved section (`MSTX`, 5 B), no converter,
`CT_VERSION` 2 as before. The branch also carries a firmware fix (F1, §5a.3) and the tooling and two demo songs built
during a detour before the unit run (§5a.5).

### 5a.1 What shipped

- **CLIP** (`76eb686f`, `a0993f82`, `ee0a12a9`; LOOM `2597a49` `27b9ca0` `d16ef2e` `f956e9e` `b84a4db` `c847792`). A drive of 0
  to +8 dB into a soft knee after the level and before the limiter, the knob "drive" on screen (upstream's copy review).
  0 skips the stage, so a project at 0 is the master sample for sample. The drive glides in the loop as the level does
  (`glide1`, about 10 ms), off glides to unity and then skips the stage, and a new master takes its first value at once.
  **No new saved byte**: it takes `MS_RSV3`'s, the byte that was the EQ's blend and that every RESON-8 save wrote as 0.
  **The page**: Master EQ's KNOB 4, the EQ curve narrowed and a column at the right, the drive up from the bottom and the
  depth the peaks go into the knee hanging from the top (`master_clip_depth`, in the flash, once a block, into
  `eng_clip`); "drive" and "drive off" under it; HOME + KNOB 4 resets it to 0. **CC 19** on the master's channel.
- **The knee and the soft ceiling are a cheap rational** (`caa8f45a`; "we don't ever want true precise
  sine, cosine, tangent" and "cheap on the hot path, accurate where critical"). Upstream's knee is
  `0.5 + 0.3 tanh((s − 0.5) / 0.3)`. Here both curves are `t(x) = x(27 + x²) / (27 + 9x²)`, held at 1 from x = 3: the
  knee `0.5 + 0.3 t`, the soft ceiling `0.89 + 0.11 t`. The knee misses `tanh` by at most 0.0071 and the ceiling by 0.0026,
  and the ceiling is exactly 0.8 and 1.0 where `tanh` only approaches them. The three CLIP `dsp_hash` cases were saved
  again with a history line; no other case reaches the knee or the ceiling. **RAM code**: with `tanh` inlined once a side
  in the loop (the spec's place) the stage cost +976 B of RAM code over the estimate of 150 to 300 B; the owner asked for a
  cheaper form and a spike measured four (the exact `tanh` 31,256 B, an exp-only form 30,896, a Padé 5/4 30,756, the
  rational 30,708, and the rational on the ceiling too 29,336). The landed form is the last: **RAM code 30,008 → 28,060 B
  (-1,948)**.
- **Master FX** (`e590fb8f`, `105c9bd5`, `d7e1a4e8`, `b9703c32`; LOOM `cb4bf4d`'s master half). The master's place, which
  landing 2 made a catalog slot holding the colour's three values, now holds **the whole catalog** and runs it on the slot
  runner (`master_process` calls `efx_slot_run` on the pair after the EQ, a far call from the RAM code into the flash).
  - **The colour's kernel is gone** (`color_coefs`, `color_block`, `mc_sat`, `MC_*`, `MC_NAME`, `MC_EF`, the master's
    colour fields): one kernel for every place. **RAM code 31,256 → 30,008 B** from this alone (-1,248, the inlined
    `color_block`); the one far call was listed in `RAM_FAR` for `tools/size_fns.py`.
  - **`MS_CTYPE` is a catalog id**, `master_max` its top, with **no converter**: §5a.3.
  - **Five master values appended**, upstream's names and order: `MS_CK3`, `MS_CX1..4` (`NMS` 16 → 21). The reverb's mode
    is `MS_CX1`. **Mix 0 is off**: the slot fades and gives its memory back; turned up it claims again from silence. The
    slot is a pair, so ring (at C4) and tape (with its wow) run on it as stages, as on a kit's Insert 2.
  - **Tape's wow** (`wow_run`, `efx_wow_t`) moved into `efx.c`: one pool block, the colour's own formula (0.55 Hz, a 6.1 Hz
    flutter an eighth as deep, `(4 + 28 a) · mix` samples about 64), run on the pair before the dry is copied for the mix,
    so it is not mixed against the dry. A frozen copy of `color_block`'s wow is the test's reference, bit for bit at three
    depths. **A send's tape gets the wow too** (the plan's Q3, yes: a send's tape ran without one): one block on a send and
    on the master, none on a track.
  - **The page** (`d7e1a4e8`): P_MASTER2 is "Master FX", the slot page for a place that offers the whole catalog. PRESETS
    steps to the next effect that fits, SEL lists the catalog then the extras in the master's own list section (56 §5),
    HOME + a knob puts back the effect's own default, the reverb's type goes through the generic mode branch and a refused
    mode is said. **CCs on channel 11**: 20 the effect (scaled over the catalog), 21 and 22 knobs 1 and 2, 23 the mix,
    **29** knob 3. The GLO page lists in `tools/measure_load.sh` and `tools/demos/device_load.py` follow (`lint_glo_pages.py`).
  - **The master is not shed.** The reason changed: it is the whole mix, so dropping its effect moves every track at once,
    where the ladder's steps are a track's inserts (56 §6).
- **The tape's fast paths** (§5a.4): the runner skips the dry's copy and the mix's loop for a slot fully wet at rest, and
  runs tape's wow, and its stage when nothing glides, once a block at rest.

### 5a.2 As built: the store

`SETG`'s head is frozen, and growing `master[]` in place would make `settings_unpack` read an older project's
packed-length word from inside its tracks' stream: every project saved before 5a would fail as "its settings". So
`settings_t.master[NMS]` moved to the struct's tail (RAM only) and the head keeps `mst_head[16]`, which `settings_pack`
fills and `settings_unpack` copies back; **`MSTX`** (`CT_MSTX`, inline, one byte a value, `master[16..]`: 5 B) carries the
rest, read by the element rule `MIXR` uses (what the section has, the others their defaults). `PROJ_OWN` 4 → 5,
`SETG_RESERVE` takes `MSTX_LEN`, `unknown_section` excludes `CT_MSTX`, and a project holds `SETG`, `PATT`, `TOLS`, `MIXR`,
`MSTX` (`CT_MAX` 8 leaves three for kept sections). A project from before 5a loads with the five at their defaults. The
rule is in [54](54-store-rules.md); `sections_test.py`'s `BIG` 2,840 → 2,819, and the dump fixtures gain `master clip`,
`master ck3` .. `master cx4`.

### 5a.3 Rulings and edges

- **No converter for `MS_CTYPE`**: it was the colour's id (0 off, 1 tape, 2 sampler) and is a catalog id,
  so a project saved with the colour's tape opens with the catalog's drive and one with its sampler with fold. **Q1, checked
  on unit 1's store before the install** (a read-only read of its backup on the 7b host, the A8 run's first step; not in the
  memo's entries): `master color` was 0 in all eight slots, so the list of projects this moves is empty. Every save writes 0 in byte 3 (CLIP off).
- **Q2: no listening round** for the master's tape and sampler changing to the catalog's at the same knob values (a
  different drive range, tone curve and sampler); skipped by the owner's decision. Off is unchanged, and no demo set the
  colour.
- **Q3: a send's tape has the wow** (above). **Q4: the bar** for a master effect was the chorus on the master; rat and the
  plate are over it, accepted (§5a.7). **Q8: a kit's sends through its own dynamic filter** (`fdfddc0`, `7c5bb50`) is not
  taken, its own decision, and is independent of the master filters (taken later: landing 5 of
  [90](90-loom-v038-programme.md), 2026-12-18).
- **CLIP's +976 B stood** until the owner asked for a cheaper form: the only smaller form was a RAM helper called per knee
  sample, a RAM saving bought with audio-path CPU, which the owner's rule marks not planned. The rational came from the
  owner's "cheap on the hot path" instead.
- **The glide test asserts `glide1`'s real shape** (63 % at 441 frames, within 1 % by about 2,030), not "within 1 % at 441":
  the spec's "about 10 ms" is the time constant, and upstream's `d16ef2e` uses `glide1`.
- **The colour's guard between A2 and A5** (an intermediate state): a catalog id outside the colour's own range read as
  off, so no commit indexed out of bounds; deleted with the kernel.
- **Master tape from mix 0 up starts the wow from a cleared line** (about 64 samples of silence and a 64-sample delay step
  on the whole master, and back at the fade's end): by the spec (the wow before the dry, mix 0 off), upstream the same. Not
  listened to; the by-ear checks were skipped (owner).
- **A character stage keeps its filter states across off → tape** (the wet glides in about 10 ms), as every character slot
  does.
- **`c1_stack`** (the core-2 stack check) read 1,532 B at the parent and reads 2,068 B of 2,560 now (2,060 at the head): it
  counts far calls to the RAM functions listed in `RAM_FAR`, and `efx_slot_run`'s listing made it see a chain that
  `synth_bus_out` already had through `far.efx_slot_run` at the parent. It fits with 256 B margin, and the figure is
  pessimistic (pooled with `voice_render`'s frame).
- **Final review (opus)**: ready to merge, 0 Critical, 0 Important. Its minors were comments (taken) and one listen (the
  tape's mix sweep through 0, above).
- **F1, a firmware fix found during the detour** (`c5b4c867`; not 5a's, pre-existing): `after_load` called `apply_brain()`
  after `project_apply()`, and `apply_brain` writes the BRAIN knob's key and scale into `pats.scene[cur_scene()]` while
  `cur_scene()` was still the previous scene (`engine_scene` is queued), so **a project saved on scene 2 with another scale
  overwrote a scene's conductor key and scale on load**. `apply_brain` is split (`apply_brain_to`, `apply_brain_loaded`):
  the knob is set from the loaded scene first, in `after_load` and `ui_init`. Image +84 B. `load_scene_cond.xy` is its
  scenario.

### 5a.4 The tape round

The unit put the master's tape through the runner at +3.8 `aud all` over the colour's tape on the parent (§5a.7), and rat
and the plate over the chorus. The owner asked for a quick round (2026-12-04): same sound first (`dsp_hash` 0 differ),
tradeoffs only to the owner, the unit's means decide. A host spike (`master_fx_bench`, host instructions a block, a branch
off `3103ee97` never merged) found the instructions explain about a fifth of the tape's +3.8 (the pi32v2's count 204 against
191 a sample for the colour), the rest being inferred flash cost, with the wow loop 65 % of it (two sines a sample); rat and
the plate run the same path as on a send (a send's mono, the master's stereo), so their cost is inherent. The owner took:

1. **skip the dry's copy and the mix's loop when a slot is fully wet at rest** (`652a534b`: the character's stage already
   has the wet in the pair, `slot_mix(dry, wet, 1, 1)` being the wet);
2. **tape's wow once for the block, and (fully wet, no filter) its stage too, not eight pieces of 32, at rest** (`729cbb81`:
   nothing glides and the states carry, the same samples; the ring is excluded, its glide steps per call);
3. a variant with tape's hot loops in RAM (`XY_TAPE_RAM`, `54c8728e`), **built only for a unit A/B**, to be kept at 1 point
   or more a KB.

Not taken: the spike's candidates 3 and 5 (owner): the wow's LFO sines computed every 16 frames and ramped between (-78 dB, and two `dsp_hash` cases would move), and a float wow line in place of int16. The crossing test (`1f884f9f`: 21 runs of the fast
paths against the pieces across changes of the knobs, at the master, a send and an insert, 127 → 100, the knob off at rest,
a fade, a filter during wet-only; mutation-checked) is `efx_test`'s. **The RAM variant lost the A/B** (§5a.7: under a point a
KB but for one song) and was removed (`3e28da61`, -71 / +14 lines); the flash fast paths stay. Their cost: `wow_run` is out
of line in the default build, +332 B of flash.

### 5a.5 The detour: tooling and two songs

Before the unit run the owner asked (2026-12-03) for songs to hear on the unit, which meant the host's scripts and songkit
had to reach what a project saves. All host or tools, no firmware but F1:

- **The host** (`b6e41204`, `6ba6431a`): a command for each thing a project saves without one (the mixer, a scene's kit
  mutes, its conductor scale and degree, and others), a **`names`** listing of the engines and every value list a knob takes
  by name (820 lines; `nv_add` dies past its cap, `80a2427a`), Insert 1 is the eight characters everywhere (no `kitinsert`),
  `loop` goes through `seq_bar_go`. **Value parsing** (`bd9f4b97`, `00686bcb`, `80a2427a`): a value the host cannot read is
  refused, not stored as 0 (`param d3.ftype lp` had stored the filter off, because `param` took its value with `atoi`); one
  parser (`hnum`, `hnumx`, `hnumu`, `hflt`) over about 150 sites; `param` on an FX track's engine stores the pick's two
  bytes as the knob does; **`tools/lint_host_numbers.py`** is in `make lint` (a bare `atoi` fails it).
- **songkit** (`2d1ded29`, `962e8d5e`, `3103ee97`): typed inserts, sends, master, mixer, a paragraph's kit mutes and
  conductor, the weave and a pattern's loop; **every name is checked against the host's `names` at write time**; a voice
  effect on a synth track's Insert 2 is refused (the panel refuses it); a send's typed slot is written before the master's
  lines (a pool reset places it at its default size); the project name is checked as `song_to_unit` takes it (one word of 1
  to 15 characters, `song_to_unit` refused "dusk dub" at the unit), the rule shared between them. The 14 existing
  songkit scores regenerate byte for byte.
- **The load model** (`f850b96a`, `1aa9a686`, `9f8e82a4`): `--check` prices each track's Insert 2, each kit's slots and the
  master's effect (landing 4's per-effect costs; every insert pair as stereo, since a centred pan does not make a pair
  bit-equal; a character on a pair stage on the line fitted at or above the six unit rows, `1.10 + 0.0305 ×` the host bench,
  tape on a kit 2.86, on the master 5.37), so a demo is held to what the unit will run, not the model that priced only the
  sends.
- **Two demo songs**, composed for listening, not as feature vehicles (owner): **`dusk_dub`** (a lo-fi dub at dusk, D minor,
  84 BPM, 68 bars: Master FX tape and CLIP, FX I's 1/8D delay and FX II's plate throws, rumble, univibe, juno, a low cut, a
  wet-only mallet, scene mutes) and **`funk_strut`** (a funk-rock strut, E minor, 102 BPM, 88 bars: autowah bass, tremolo
  chords, rat lead, CLIP, Master FX chorus, scene and kit mutes, A:B passes). The owner listened to dusk_dub's host render:
  "good song :)". funk_strut's kit top was tamed after the owner's listen ("the perc entering at 5 sec is too sharp"): its
  hats' accented sixteenths and CLIP 96 put 5 to 10 kHz some 10 to 20 dB over dusk_dub's at the same level, and the fix
  took a low-pass on the snare and hats (`ftype 1`), `mst hi` 50, CLIP 75, shorter hats; 5 to 10 kHz ended 2.1 dB over
  dusk_dub's relative to the total and 10 kHz up under. **`dusk_dub` is at 82 % on the model** (over the 77 % the demos are
  held to): the owner (2026-12-04) kept it as heard and had the unit's `load_probe --song` measure the real cost (§5a.7).
  Both were written to the unit's slots 5 and 6 during the owner's runs and restored away at the end (the workspace memo).

### 5a.6 The budget, `dsp_hash` and the tests

Against the parent `main` `1b131b2c` (build `088BDCB5`), at `3e28da61` (build `7E8DAACC`):

| | `main` `1b131b2c` | 5a (`3e28da61`) |
|---|---|---|
| Image, B | 556,552 | 556,064 (-488) |
| Free SRAM, B | 42,624 | 44,800 (+2,176) |
| RAM code, B | 30,272 | 28,060 (-2,212) |
| `sizeof(master_t)` against `MASTER_BYTES` (the device) | 920 of 1,792 | 852 of 1,792 (host, 8-byte pointers: 856) |
| `synth_sizeof()` against `SYNTH_BYTES` | 20,736 of 20,864 | 20,736 of 20,864 (unchanged; no drumline or voice change) |
| `dsp_hash` cases | 659 | 667 (659 unchanged, 8 new, 0 differ) |

What it reduces: **linked flash** by 488 B and **RAM code** by 2,212 B (the colour's inlined kernel, -1,248, and CLIP's
cheap curves, -1,948, less CLIP's stage and the far call); free SRAM rises by 2,176 B because RAM code is SRAM. The
image's and RAM code's steps by commit: CLIP 556,828 (the section) → 557,396 / 31,256, Master FX 556,452 / 30,008, the
cheap rational 555,648 / 28,060, F1 555,732, the tape's flash paths 556,064. `master_t` shrinks 68 B (the colour's fields go; the pointer to its
slot and CLIP's fields come in), inside the fixed `MASTER_BYTES`. Audio path: none while off but a far call a block (below).

**`dsp_hash`: 667 = 659 unchanged + 8 new, 0 differ.** The new cases: `master push 64`, `master push 127`, `master push
stepped` (0 to 127 at block 60: the glide; the three were saved again with the cheap rational), `master fx tape 64`,
`master fx tape 64 mix 127`, `master fx sampler 64`, `master fx chorus` (the master with a slot bound and a pool block) and
`send tape 64` (a send's tape through `efx_send_run_lag` with its wow).

**The tests added or changed** (all run in `make test`, and `make check` passes):
- `tests/host/fx_test.c`: the knee's and ceiling's error bounds against `tanh`, the exact ceilings (0.8, 1.0), flatness and
  oddness, the 0.3-amplitude sine at CLIP 127 peaking at 0.710 against the limiter's 0.75 (a knee check the limiter alone
  fails), the glide's shape, the stepped case starting at 0, 0 equal to never set; the slot's digest in place of the
  colour's.
- `tests/host/efx_test.c`: the wow bit for bit against the frozen `color_block`, the needs, and the fast paths against the
  pieces across changes at three places (host switch `efx_host_slow`). `engine_slot_test.c`: the master's slot (dry before
  clear, sounds after, granted, uncleared or refused for tape and chorus, mix 0 off, the chorus through `engine_render`
  equal to `efx_slot_run` on the pair, heal). `slew_test.c`: CLIP's glide.
- `tests/host/store_migrate_test.py` (a project with CLIP and a Master FX delay, its knobs and extras, round trips; the
  frozen stores load with `MSTX` absent and the values at their defaults) and `sections_test.py`'s constants; the dump
  fixtures.
- Scenarios: `masterdrive.xy` (KNOB 4 turned on the real page, the column, CC 19), `masterfx.xy` (every effect through
  PRESETS, the knobs' on-screen text beside their values, the SEL list, mix 0 giving its memory back, the NO MEMORY refusal,
  HOME + a knob, CCs 20 to 23 and 29 both ways, saved and reloaded, an undo of a picked effect's extras), `midicc.xy`,
  `pages.xy`, `load_scene_cond.xy` (F1), and, for the tooling, `mixer_cmds.xy`, `scene_cmds.xy`, `setup_cmds.xy`,
  `param_words.xy`, `loadmodel_inserts.xy`, `loadmodel_chars.xy`; `songkit_test.py`, `names_test.sh`,
  `host_numbers_test.sh`, `lint_host_numbers_test.py`.
- Each test written for the code was seen failing first (the plan's rule), the master FX ones at the link for the missing
  API, the page's on the old page's name; the cheap rational's on the exact ceiling it did not have.

### 5a.7 The unit

Two runs on unit 1 on 2026-12-04, recorded in the workspace memo (`../../../FM1-HISTORY.md`, the two 2026-12-04 entries; the
store restored to its backup at the end of each). `tools/load_probe.py --song`, three runs of 60 s, the frame-weighted `aud
all` mean, every trio within 0.05; guard 0, dropouts 0, `ring … under 0` throughout, no crash.

**The A8 run** (parent `1b131b2c` built in a scratch worktree, then `80a2427a`):

| | parent | `80a2427a` |
|---|---|---|
| harbor, all off | 57.79 | 57.97 (+0.18) |
| whale | 57.32 | 57.55 (+0.23) |
| slot 3's song | 52.18 | 52.40 (+0.22) |
| harbor, the colour's tape 64, mix 127 | 62.70 (master 9.54) | Master FX tape 64: 66.50 (master 13.64) |
| harbor, Master FX chorus, mix 60 (Q4's bar) | | 65.72 (+7.75 over off) |
| harbor, Master FX rat, mix 60 | | 68.37 (+2.65 over the bar) |
| harbor, Master FX plate, mix 60 | | 73.37 (+7.65 over the bar; worst block 123.8-125.4 %) |
| harbor, drive 64 / 127 (Master FX off) | | 59.14 / 59.19 (+1.17 / +1.22) |
| dusk-dub / funk-strut | | 69.11 / 65.38 (master 15.38 / 16.00) |

Against the plan: **off is +0.2 over the parent**, outside the parent's own spread (about 0.01); about a third of it is the
master's, the far call to the runner once a block, the rest layout. **CLIP costs about 1.2, not the plan's 0.5 or less**
(the master's share 0.94 to 0.99); the owner accepted it. The master's **tape through the runner costs +3.8 over the
colour's** (spec §2.5: to the owner before the merge). **Rat and the plate exceed the chorus bar** (Q4). `ring 2 min 0` on
dusk-dub: no headroom at its tightest point, no under-run.

**The A/B** (flash against RAM, builds `F323DB11` and `AD5EF4A3`, at `1f884f9f`):

| | A8 run | A, the flash fast paths | B, +1.0 KB RAM |
|---|---|---|---|
| harbor, Master FX tape 64, mix 127 | 66.50 | 64.49 (master 11.67) | 64.36 |
| harbor, tape 64, mix 60 | 66.49 | 65.65 | 65.32 |
| dusk-dub | 69.11 | 69.18 | 68.19 |

The fast paths take 2.0 points off a fully wet master tape: **its gap to the old colour goes from +3.8 to +1.8**. RAM takes
off 0.1 to 0.3 on harbor and 1.0 on dusk-dub, under the owner's rule of 1 point a KB for RAM bought with CPU, but for one song; the owner
dropped the variant.

**Accepted, recorded, not optimised further**: the master's tape +1.8 over the old colour, CLIP about
1.2, off +0.2 over the parent, and rat and the plate on the master over the chorus bar. dusk-dub at 69 on the unit against
82 % on the model.

### 5a.8 Found during the landing

Three things found, all pre-existing and none caused by 5a, are rows in [the to-do](TODO.md): the effects pool never moves a slot, the older hand-written demos no longer play on the host, and `c1_stack.py` follows far calls only to the functions in `RAM_FAR`.

The last one, done 2026-12-09 (branch `c1-stack-far-calls`, the image unchanged, build `6C82B538`): `c1_stack.py` is
now fm1-base's stack check (`base/tools/stack_depth.py`) rooted at CPU1's loop `fm1_cpu1_main`, its indirect calls
resolved by the IR's flow of the functions' addresses (`stack_ir.py`: a far call's `@far.*` global, a struct field, a
parameter), with no list to keep. A call that flow cannot follow counts every taken function and fails the check
unless `WAIVE` names it with why. It reads **1,804 B** of 2,560 (`fm1_cpu1_main 28 > mst_job 56 > core2_job 104 >
synth_render_on 136 > voice_render 496 > meng_run 272 > hyb_render_at 68 > hyb_seg 352 > hyb_tune 180 > …`) where the
list read 2,072 B: the list gave every RAM function with a call through a register every listed far target, so
`voice_render` (496 B) was charged with `efx_slot_run`'s chain, which only `synth_bus_out` (124 B) and
`master_process_core` call (`@far.efx_slot_run` is loaded in `synth_bus_out` alone). That chain is 1,784 B through
`synth_bus_out`. The new figure counts more too: the root is CPU1's loop (28 B), and the jobs `mst_job`,
`fx_job_timed` and `bta_job` besides `core2_job`. fm1-base's parser had skipped the RAM code whole (every function
in `.ram_text` 0 B with no calls: a table in the flash reached past it), fixed there; that also moves CPU0's interrupt stack from 3,852 to 4,608 B of 5,120 (inside it, under the check's margin of
5,760 B wanted). Records in [SYNC](../upstream/SYNC.md).

## 5b. The master filters

Three DJ filters on the master, drums, melodic and mix, with one resonance, upstream's from LOOM `fa088b9`: a Cytomic 12 dB
state-variable filter, a low-pass left of the knob's middle and a high-pass right of it, off in the middle (62 to 66,
64 the stored value). The arithmetic is upstream's, bit for bit against a frozen copy in the tests; the place each
filter sits in the chain is upstream's; the shape of the code around `master_process` is ours,
chosen on the unit (§5b.2). One saved section grew (`MSTX`, 5 B to 9 B), no converter, `CT_VERSION` 2 as before.

### 5b.1 What landed

On `landing-5b-master-filters`, off `main` `7e84d646`, merged as `ffb9c791`:

- **`8c517db7`, `dbbceb20`: the store.** Four values appended after `MS_CX4`: `MS_DFILT` (drums), `MS_MELF`
  (melodic), `MS_MFILT` (mix) and `MS_FRES` (resonance), `NMS` 21 to 25, defaults 64, 64, 64, 0 (`MS_FILT_OFF` 64), upstream's
  names ("drums", "melodic", "mix", "res"). They go in `MSTX`, now 9 B, read by the element rule `MIXR` and `MSTX` already
  use: a 5 B `MSTX` from 5a loads with the filters off. Rule in [54](54-store-rules.md).
- **`c3b7e783`: the DSP** (LOOM `b41d5db`, `fdfddc0`, `ae0f33d`). The filters' code (`mf_*`: the cutoff and mode maps, a
  Padé `tan`, the coefficients, the plan a block, the pair loop, the quiet sends skipped) is in the flash. The master's
  last loop is two passes around the mix's filter in the shape of §5b.3.
- **`52cecc38`: the routing in the engine.** The drums' and melodic filters run after both cores, on the kits' and the
  melodic tracks' own groups, which the engine keeps apart in the stretch's master output (§5b.3).
- **`c6e979b3`: the load model** (`app/host.c`, `mfilt_cost`) prices the filters from the unit's figures, with a scenario.
- **`6a8edb81`: the Master filter page**, CC 30, 31, 74, 71, and the scenarios. Page and CCs in [55](55-pages-and-ui.md).
- **`55f47d5e`: the final review's fixes:** a lint for open-ended master value ranges (§5b.5), GLO's seventh page in
  `midicc.xy`'s comment, the one dead-zone test (`mf_knob_on`) shared by the busy bit, `mf_on` and `mf_mode`, and the
  comments at the no-slot fallback and the host's tap stages.

The filters' mode is a value, and values change only in `drain` and `heal`, at a block's start, where the plan is made
too. So `mf_on` (the live value) and `mf_plan` (the block's start) agree; the one-block race the spike's review named
cannot happen in this tree. A filter fades in when the knob leaves the middle and out when it returns.

### 5b.2 The spike, and why F3c

The spec (§5.5) asked for a unit spike before any port: the filters' cost was unknown and upstream had needed a second
loop at a higher clock. A throwaway branch `master-filters-spike` (off `main` `7e84d646`, not for merge) built the variants, bit-identical to the reference, the values RAM-only and set by the same CCs. Unit
1 measured them (the workspace memo, `../../../FM1-HISTORY.md`, 2026-12-04, "measures landing 5b's master-filters spike"),
`tools/spike_mfilt_run.py`, `load_probe`'s `--song` reading, three songs three runs each (trios within 0.01), then by the
owner's call one run a condition on harbor. "On" is drums LP 40, melodic HP 90, mix LP 50, resonance 64. Every run had
`ring ... under`, guard and drops at 0. The `aud all` mean on harbor, with the master stage's share (PR_MST) in
brackets, and the RAM code each build costs against the parent P `7e84d646`'s 28,060 B:

| build | RAM code | off | on |
|---|---|---|---|
| P (the parent) | 28,060 | 58.11 (4.88) | |
| F, upstream's form, the filters in the flash | 28,224 (+164) | 58.40 (5.42) | 66.82 (7.34) |
| R, F with the pair loop in RAM | 29,172 (+1,112) | 58.25 (5.42) | 66.16 (7.28) |
| F2, the one-loop master back to P's text, pass 1 in the flash | 28,212 (+152) | 58.33 (5.32) | 67.69 (7.82) |
| F3a, `master_process` as P's, pass 1 in the flash | 28,060 (0) | 58.33 (5.11) | 67.89 (7.88) |
| F3b, F3a with pass 1 a small RAM function (comp off only) | 28,136 (+76) | 58.11 (5.11) | 67.64 (7.79) |
| **F3c, F3b with the compressor-on pass 1 in RAM** | **28,852 (+792)** | **58.17 (5.13)** | **66.74 (6.92)** |

Whale and slot 3 moved as harbor did (P 57.67 and 52.39; F on 66.19 and 61.48).

**The verdict, by the spec's own test (§5.5, strict):** F does not fit: the filters off cost +0.29 to +0.46 overall and
+0.54 in the master's share over P (P's spread is 0.01), and the filters on cost +8.5 to +9.1 against the spec's 3 to 4.
R takes 0.5 to 0.7 points off the filters on for 948 B more RAM code than F: under the owner's rule of one point a KB
for RAM bought with CPU, so **R is dropped**. The owner then asked for tier 1 only, the same sound
made cheaper, and no tier-(2) tradeoffs (coarser pieces, unfiltered sends, a filter left out): **none was taken**, and the
owner took whatever the end result was.

**The off-cost investigation.** Tier 1's first try, F2, put the one-loop master's text back and recovered only 0.1 of the
off cost, so the cost was not the pass wrapper. Four throwaway builds, each run once on harbor with the filters off, found
where it was (the all mean, PR_MST in brackets, P 58.11 (4.88)):

| | what it is | off |
|---|---|---|
| E1 | F2 with P's `master_process` codegen, the data where F2 puts it | 58.01 (4.83) |
| E2 | P with F2's data shift | 58.13 (4.88) |
| E3 | F2 with the filters' flash code linked last | 58.67 (5.35) |
| E4 | F2 with the six audio buffers and the master's memory 64-byte aligned | 58.34 (5.32) |

`nm` against P showed the layout moved by 152 B of RAM code (the data and pool by 0xA0 to 0xA8, the audio buffers from
32-byte aligned to 8 mod 32), but E2 and E4 say layout and alignment do not matter: **the off cost is `master_process`'s
own codegen**. The filter branch in it raised the stack frame from -124 to -140 B (-156 in F) and changed register
allocation in the per-sample loop. With P's codegen (E1) the off cost is gone.

**F3c is that finding as a shape:** `master_process` is byte-identical to the parent's, 804 instructions, 0 differing
(the one difference is the absolute data address of the far pointer to `efx_slot_run`). The mix's filter path runs
outside it (§5b.3). F3a and F3b took the core back to P's text and the filters-off cost with it (58.33 and 58.11 overall, 5.11 in the master's share,
one run each), but made the filters on dearer (+0.45 to +0.54 over F in the master's share, a pass 1 from the flash);
F3c's compressor-on pass 1 in RAM (+716 B over F3b) takes that back, **1.26 points a KB over F3b** on harbor, over the rule's one. The owner approved
F3c's +0.3 KB RAM code (+0.8 KB over P) under Q6 (RAM code for the filters), which the spec had asked about, and
accepted it as the shape (2026-12-04).

### 5b.3 As built

- **The chain** (upstream's): the drums' filter on the kits' group, the melodic filter on the melodic
  group, their sum with the pump, EQ, Master FX, compressor, level, **the mix's filter**, CLIP, limiter, soft ceiling.
- **`master_process_core`** (RAM) is the parent's `master_process`, the compressor's step shared through one macro
  (`MST_COMP_STEP`). With the mix's filter off or at rest the engine calls it. With it on or fading, the engine calls
  **`master_process_mix`** (flash), which runs the core with the compressor off and the level at 1.0 and a hook after
  the master's slot, in `efx_slot_run`: the hook runs **pass 1** (`master_tail1`, a small RAM function: the compressor and
  the level, the same arithmetic) and the filter (`mf_stage`, flash), then the core's loop does CLIP, the limiter and the
  ceiling on the result. The wrapper puts the compressor's, the level's and the slot's state back. `master_process` is the
  public name the host's tests and `dsp_hash` call. A host-only counter checks that the hook ran exactly once on every
  mix-path block.
- **Where the values and the busy byte live.** The four filter values sit in `potx[]` at the end of `master_t`, not in
  `pot[]`: growing `pot[]` to `NMS` would have moved every offset in the core and made it differ from the parent's. The
  head's alignment padding holds a busy byte (`MASTER_BUSY_OFF`, checked by a `_Static_assert`): bit k is "a filter's
  knob is off the middle", bit 3 + k "its mode runs". It is per master, and the engine's pick and the wrapper read the
  same byte, with no global. `master_mf_busy()` is inline, so with every filter off the engine makes no flash call.
- **The routing** (`52cecc38`). While the drums' or the melodic filter is on or fading, the kits' sends are added
  into a pair of their own in the stretch's master output (zeroed at the stretch's start) instead of the mix's sends, by
  every `drum_post`, the shared kit's included; the FX returns are held back while the melodic filter runs. After both
  cores' sums: the drums' filter on the kits' pair and their sends, then the metronome (skipped in the kit's render
  while the drums' filter is on), then the melodic filter on the melodic pair and its sends, and the kits' sum is added
  after it, **before the returns and the sends' copy**. So the kits' sends and the returns of what the drums send
  follow the drums' filter, the returns are not filtered by the melodic one (a melodic HP thins the dry and leaves the
  reverb whole), and what is already ringing in FX I and FX II rings out. The metronome follows the drums'. With
  both off the path is today's. The engine reads the decision from the master's own state, once a stretch.
- **The kit's own sends through its dynamic filter** (`fdfddc0`, `7c5bb50`'s other half) is **not taken** (Q8): a sound
  change to every kit with its dynamic filter on and its sends up, its own decision, independent of these filters
  (taken later: landing 5 of [90](90-loom-v038-programme.md), 2026-12-18).
- **The load model** (`mfilt_cost`): per filter, from harbor's F3c figures on the unit (PR_MIX 0.96 to 6.52, PR_MST 5.13
  to 6.92), the group filters' +5.56 split by instruction counts (the pair loop is 39 instructions a frame as a low-pass
  and 46 as a high-pass, a group twice that with its sends), the mix's +1.79 its own: the drums 2.55 as a low-pass
  (times 46/39 as a high-pass), the melodic 3.01 as a high-pass (times 39/46 as a low-pass), the mix 1.79 as a low-pass.
  Charged only while a filter is on or fading, to `serial` beside the master's slot. The derivation is the comment above
  the constants.
- **Words** are upstream's: the MS names above, "off", "LP 5.8 kHz", "HP 73 Hz", the footer. `mfilt_text` prints "1000 Hz"
  for a cutoff of about 999.6 Hz, upstream's own wording, kept ([SYNC](../upstream/SYNC.md)).

### 5b.4 Rulings

- **R is dropped**: 0.5 to 0.7 points for 948 B is under the one-point-a-KB rule for RAM bought with CPU.
- **No tier-(2) tradeoffs**: tier 1 only, and the owner took the end result.
- **F3c's RAM is admitted under Q6**: +716 B over F3b (+792 B over P), 1.26 points a KB, and the audio-path code that is
  not in the flash is only `master_tail1` and the core.
- **The method:** the spike was iterated on harbor alone, one run a condition (a proof-of-concept round, "POC" in the
  entries), the three-song three-run sets kept for P, F and R. Single runs are single runs; the filters-off figures below
  are read that way.
- **By ear** (owner, on harbor): with the filters on the mix is quieter with more reverb, which is the design: the
  melodic high-pass thins the dry and the returns skip it. A listen turning the knobs by hand was skipped.

### 5b.5 The budget, `dsp_hash` and the tests

Against the parent `main` `7e84d646` (build `F9FFBF37`), at `ffb9c791` (the branch's `55f47d5e`; the build id drifts with the generated files, so no id is quoted):

| | `main` `7e84d646` | 5b (`55f47d5e`) |
|---|---|---|
| Image, B | 556,188 | 562,152 (+5,964) |
| Free SRAM, B | 44,800 | 43,936 (-864) |
| RAM code, B | 28,060 | 28,852 (+792) |
| `sizeof(master_t)` against `MASTER_BYTES` | 852 of 1,792 | 1,136 of 1,792 |
| `synth_sizeof()` against `SYNTH_BYTES` | 20,736 of 20,864 | 20,736 of 20,864 (unchanged) |
| `dsp_hash` cases | 667 | 672 (667 unchanged, 5 new, 0 differ) |

What it costs: **linked flash** +5,964 B (the filters, the page, the routing), **RAM code** +792 B (`master_tail1`, the
shared macro's second site and the hook), free SRAM -864 B (the RAM code and `master_t`'s 284 B of filter state). No
saved format change but `MSTX`'s four bytes; the project's `SETG` is as it was. `dsp_hash`'s five named cases:
`master filter mix lp 40`, `master filter mix hp 90 res 100` (the mix's two passes), `master filter drums lp 40 sends`,
`master filter melodic hp 90 quiet sends` (the sends skipped) and `master filter sweep` (the knobs across the middle,
the fade out and the new side in); the 667 others are unchanged, since a filter at the middle is off and every stage is
skipped.

**The unit's figures** are in `../../../FM1-HISTORY.md` (2026-12-04, the two 5b entries); `load_probe`-style `aud all`
means, harbor unless said, one run each for the port. **The filters off, as measured:** F3c 58.17 (PR_MST 5.13) and the
port 58.16 (5.02) against the parent's 58.11 (4.88): **+0.05 to +0.06 overall and +0.14 to +0.25 in the master's share**,
single runs, not "at the parent's". **The filters on:** harbor 66.74 (F3c) and 66.76 (the port: the mix 6.54, the master
6.87), +8.6 over off; whale 66.04; slot 3 61.66 (the port). `ring ... under`, guard and drops 0.

**The tests added or changed** (all in `make test`, `make check` passes; each written for the code was seen failing first):
- `tests/host/mfilt_ref.{c,h}`: upstream `fa088b9`'s filter arithmetic (`app/dsp/fx.c:727-913`), renamed with a prefix,
  the state in a plain container, untouched otherwise. `fx_test.c`'s `mfilt_identity` cases (drums and melodic with loud
  and with quiet sends, a knob sweep across the middle, a resonance turn, a stretch longer than the plan and its pieces,
  the mix's two passes), bit for bit against it, with a control (a reference 2^-20 off in one sample is caught); upstream's
  response checks (the dead zone transparent, LP and HP levels, the resonance, swept noise's peak, no NaN); **the guard for
  `master_tail1`**: the compressor at 100, the level moving, CLIP off and on, the filter on then fading, against the one-loop
  master's own arithmetic and the reference, bit for bit (a perturbation of `g_step` by 1e-6 fails it); the hook check
  (it ran, and it was never missed).
- `slew_test.c`: the master filter cases (the three cutoffs and the resonance, no dead knob).
- `engine_slot_test.c`, "the master filters' routing": the filters off equal digests taken from the engine before the
  routing (a kit with sends, a synth with sends, both: one core and the second core); drums LP 0 takes the highs from the
  kits' sends, pair and returns, the shared kit's included, and leaves a synth track's alone; melodic HP 127 the converse,
  and a return's low end survives; the metronome follows the drums'. The second core is simulated (`LOOM_C2_DEFER`).
- `store_migrate_test.py` (a round trip of the four values, the frozen stores load with them at 64, 64, 64, 0, and
  `mstx_older_case`, a 5 B `MSTX` written by a host built from `git archive 7e84d646`), `sections_test.py`'s `BIG` 2,819 to
  2,815, the dump fixtures.
- `masterfilter.xy` (the real knobs on the page: names and words, the centre catch, HOME reset, saved and reloaded, the
  CCs both ways, the card), `loadmodel_filters.xy` (harbor's two chorus pairs: the model's +7.3 against the unit's +7.35),
  `midicc.xy`, `pages.xy` and the others that count GLO's pages (`autosave_off`, `ccendless`, `copyempty`, `edits`,
  `frames`, `modview`, `muteout`, `pump`, `shed`, `undo_levels`, `undo_saved`, `unrun_paths`, `reset`), `lint_glo_pages`
  with `tools/measure_load.sh` and `tools/demos/device_load.py` (GLO has ten pages in a debug build, nine otherwise),
  `layout_sweep.py`.
- **`tools/lint_master_ranges.py`** (in `make lint`, with `tests/lint_master_ranges_test.py`): a lower bound on an `MS_*`
  index (`>= MS_x`) must be and-ed with an upper bound in its own clause, or waived with `/* master-range: open -- why */`.
  The trap `>= MS_CK3` ran the slot's path for the filters' values (and set a low-pass at 60 Hz as default) and was met
  twice in 5b; the recurring-failure rule asks for a lint. It found a third instance, `master_set`'s last branch, now
  bounded. The first version let any upper bound on the line count; a mutation put back showed it, and the rule is per
  clause now.

### 5b.6 What waits

Deferred from the reviews, each can wait (rows in [the to-do](TODO.md)): the lint misses the reversed form and a
continuation line starting with an operator, and takes an upper bound on another variable; `MST_COMP_STEP` depends on
about ten locals of its callers; the host's `STAGE(2)`-false tap captures skip the mix's pass 1; `efx_slot_run` gains one
load and compare a call for the hook (every call, sends and tracks too; inside the measured figures);
`loadmodel_filters` asserts off and on separately where the delta is the claim, and carries an 845-line song copy;
`engine_slot_test` has no case with both group filters together, a fade-out stretch or the mix filter's interplay; the
load model prices quiet sends as loud and a fade by the knob's side. For landing 6: `draw_mfilt` needs upstream's
`mod_shown(MODT_MST, ...)` and `mod_tgt_name` when MOD gains master targets (this tree has no MOD VIEW code for the master
yet).

**Closed on `gaps-5b-6` (2026-12-09):** the `STAGE(2)`-false taps run the hook (host only); `engine_slot_test` has the
three cases; the load model prices a group's sends only when they ran and a fade as the mode that runs, its group figure
re-derived from what harbor ran (the kits' sends sound 19.8 % of its choruses: 0.0401 points an instruction a frame, so the
drums' and melodic figures in §5b.3 read 1.87 and 3.69 on harbor; `loadmodel_mfsends.xy`); `efx_slot_run` carries no
hook, the master's slot runs through `efx_slot_run_master` (needs a unit run to say what it saves). **`MST_COMP_STEP`
stays a macro**: as an always-inline function (pointers to the callers' locals, or a struct of them) the image was not
byte-identical (`master_process_core` 803 -> 852 or 802 instructions, `master_tail1` its stack slots swapped), so nothing
landed.
