<!-- SPDX-License-Identifier: MPL-2.0 -->
# 56 · The one effects list: the catalog, the pool, the places and their pages

Record, 2026-11-29–30. **Built, gated on the host and installed on unit 1** as build `8628C4DF` (§8). The
decisions it rests on, and what each costs if it was wrong, are in [57 · its decisions](57-effects-list-decisions.md). Landing 2 of [the
upstream capability programme](53-upstream-capability-programme.md), design the one effects
list, plan its
plan. Branch `landing-2-effects-list`, 95 commits from `main`
`535cfe7f` (83 files, +10,020 −1,523), ending `0c3a1faf`. **Part A** (the track bus the landing runs on, 2a) is closed:
installed on unit 1 as build `6C21EA19` and accepted by the owner (2026-11-29). **Part B** (2b, the catalog, pool, slots
and pages) was installed on unit 1 on 2026-11-30 and its demos played (§8). Provenance is `docs/upstream/SYNC.md`'s
round 2026-11-29; the install's own numbers belong to the workspace memo, never here.

## 1. What shipped

### The catalog

One list of thirteen effects — `off`, the character's seven (`drive`, `fold`, `crush`, `ring`, `tilt`, `tape`,
`sampler`), then `lofi`, `phaser`, `chorus`, `delay` and `reverb` — in `app/dsp/efx.h`/`efx.c`, in upstream's row shape:
a name, a group, a `voice` flag, the three knobs' words, their defaults and kinds, and the SEL extras. The numbers are
saved, so a new effect is only ever appended. `ring` and `tape` are the only `voice` entries (upstream's split): ring
needs the note's pitch, tape's wow bends the voices. The reverb is one row whose mode is its pick
(`RV_PLATE … RV_LUSH`). `efx_need(ef, mode, place)` answers a place's ask in 2 KB blocks: nothing for the character's
seven (except the master's tape, whose wow line is one block), one for the phaser's numbers, three for the chorus and
the lofi (their 2,048-int16 line plus the kernel states at the run's head), 12 for the plate, 33 for lush and the SPU
modes (their ring is the whole `FX_RV_LEN` 32,768 int16 — `app/dsp/fx.h:56` — and the states sit after it), and a
delay by its time at the tempo plus a send's 256-frame lag.

### The pool

One pool of 2 KB blocks, first fit, occupancy as a bit mask (`efx_fit`, `app/dsp/efx.c`). The sends and the master claim
first, then the tracks in order, slot 1 then 2 (`eng_slot_place`, `app/engine.c`); a project load gives every run back
and restarts the order. Newly granted memory is zeroed a slice at a time from the main loop, never in the audio
interrupt. **The pool is 66 blocks — 135,168 B — in the build's 341,080 B `.pool` region** (`EFX_NB`,
`app/engine.c:79`), not the design's 80: `EFX_MAX` 80 is the masks' extent, not a target. The count is the build's:
144,592 B of free SRAM once the old statics went, less the 8,192 B gate, in 2 KB blocks. A new project's two sends hold
45 of them (the 1/8 delay 12, lush 33), leaving 21 free (32 %).

**A track's 1/4 delay asks 23 blocks at 120 BPM, and the default pair plus it is 2 blocks short** (45 + 23 > 66). So
what ships is the design's fallback sentence: *the sends hold the longest pair; a track's two slots cannot*. A
project that asks for more gets the honest refusal — a track's slot passes dry, a send is silent — and the named
lever is `8b5d76e`'s stack cut (12 KB, ~5.9 blocks) when a project hits it, not a bigger pool.

### The places

One `efx_slot_t` a place, 216 B of state (`app/dsp/efx.h:198`): a track's Insert 1 and Insert 2 (sixteen, 3,456 B of
`SYNTH_BYTES`), the two sends and the master's effect. The places and what they may hold:

| Place | Holds | Why |
|---|---|---|
| Insert 1 (a track's) | the character's seven | its ids are `TP_CTYPE..TP_CMIX`, read where they are, so no saved id, p-lock, lane or preset moved |
| Insert 2 | any catalog effect; on a kit `ring` and `tape` are offered as stages (ring at C4, tape without its wow) | a track's bus stage has no pitch to bend, so a track's list omits ring and tape; a kit's pair has none either, and landing 8 runs them as stages (`efx_slot_rings`, [66](66-kit-slots.md)) |
| FX I, FX II | the same | a send returns wet only |
| Master FX | the whole catalog (landing 5a, [69](69-master-fx.md)) | the master holds the catalog, as a kit's Insert 2 does, on the same runner: `master_process` calls `efx_slot_run` on the pair after the EQ. The colour's kernel is gone; `off`, `tape` and `sampler` were the colour's three, now catalog ids |

**A kit's sends come before its inserts** (landing 8, upstream's rule, a send hears what comes before it): a kit's sends are per key, taken from each key before the kit is summed, so its bus filter, Insert 1 and Insert 2 come after them; a synth track's one send pair is taken after its inserts. A `voice` entry always runs before a bus stage, whichever slot holds it. A track's slots run on the bus after the voices,
the amp and the pan, and before the level and the send taps, so the sends hear the inserts. **The sends keep their own
entry**
(`fx_process_lag`: mono in, wet only, `fx_lags`' 256 frames) rather than the pair runner; the lag is load-bearing, and
their run's ask carries it. The sends' high-pass/low-pass ride on the slot through the same one-pole kernel, set from
`TP_FENV`/`TP_CUT`, so a new project's filters sound as they did.

The runner (`efx_slot_run`) is the one place a block is rendered: the wet mixed into the pair by the mix knob, the knobs
and the mix on a ~10 ms glide (`EFX_GLIDE_N` 441, a time constant), the dirt stages ramping a sample at a time, a
changed effect fading to dry over one audio block and the new one starting from silence. A delay turned longer grows its
line with the wet fading out over four blocks and the dry held at the mix's level (no swell); a tempo change glides the
read position instead of stepping it (`DL_WARP`).

### Part A, the bus it runs on

`synth_bus_begin`/`synth_bus_voice`/`synth_bus_out`: one pair a core, reused per track, the **level** on the joined pair
(the pan stays in the voice, upstream's), the sends tapped after it. A track renders whole on one core — no `bus_sp` in
this landing, the pool needs that RAM — and the halves are joined where a track is split. **The bus saves no RAM**: the
design said ~1.1 KB and the build's later number is the one that counts — `SYNTH_BYTES` 12,800 → 17,408 B (4,608 B, the
two cores' pairs); it is taken for the model and the sound. The kits' scratch row (upstream
`7f16f87`, Task A3) was built and **reverted** (`4924ad4d`): a shared kit's first-core sum lives in the pair until after
the voice loop, so pointing the kit's scratch there loses it — the row yields nothing, and the four `POOL` arrays stay
where they were.

## 2. The build's numbers

Measured on this tree, native pi32v2 LLVM, `make build` at the tip (`db583559`), and by the controllers' gates through
the branch:

| | |
|---|---|
| image | **577,936 B of 581,564** (build `8628C4DF`) |
| free SRAM | **8,480 B of 475,136**, the gate keeping 8,192 B spare — 288 B of margin |
| the pool | 66 blocks, 135,168 B, in the 341,080 B `.pool` region |
| `SYNTH_BYTES` | 20,864 B (Part A's two pairs, then sixteen slots at 216 B) |
| what the landing freed | the old effects statics, 121,856 B (`fx_mem` 11,520, the delay pair 44,800, `rv2_line` 65,536) |
| cost | Task 3b's moving paths +5,036 B of flash; Task 8's converter +1,332 B of flash and 429 B of SRAM (`trk_t` +11 B in three arrays); Task 9's send filter 456 B of SRAM |

## 3. `dsp_hash`: what moved, and why

The gate is `ONLY=dsp-hash sh tests/run_tests.sh`; at the tip it reads **603 cases, 0 differ or are gone, 0 new**.

| Change | Moved | Reason, as the reference's history states it |
|---|---|---|
| Part A, the track bus | **454 of 603** | the level leaves each voice's gain for the bus, so its product sits on the summed pair once — a reassociation, so every case with a synth voice moved at ULP level; multi-voice and send-bearing cases a little more (the sum's order, the taps after it) |
| Task 5, the character's five on the bus | **233 of 603** | the landing's one designed sound change: types 1/2/3/5/7 (drive, fold, crush, tilt, sampler), 210 `synth` cases (42 a type) and 23 `preset` cases; off, ring and tape are the lines they were, ring and tape still running on the voices |
| Task 6, the delay's line and the 1/4D | **one case**, `fx delay 2` | the hi knobs' 1/4 at 120 BPM (time 120, fine 110 = 0.59 s): the old 0.5 s line halved it, the 22,400-int16 line plays it whole |
| Tasks 3/3b, 4, 7, 9, 10 | **none** | the runner reuses the kernels; the glides are inert at rest; the master's colour was bit-identical at its own numbers (landing 5a replaced it with the catalog's effect); the pages, the store and the shedding move no audio |

Part A also re-baselined the three references that render through `synth.c`, each only after measuring its delta:
`dsp_hash.ref` (454 cases), `synth_pcm.ref` (**5.364e-7, −125.41 dBFS** on "five felt notes" R) and `lofi_ref.json`
(**5.364e-7**, PULSE LD), with the settled stretches at **−141 dBFS**; the placement's own floor test
(`bus_floor_test`, which has its own registered target) reads **−144.5 / −150.5 dBFS**, the evidence that the move is
rounding and not sound. The character's move has its DFT-bin test (the sum tone over the fundamental greater on the bus)
and the ring test that discriminates a silent voice entry.

## 4. The store's converter

The container moves to version 2 (`CT_VERSION`), and the first converter `project_upgrade` has ever had reads a v1
object:

- **Keyed on `CT_SLOT`'s absence, never on the version** — the project's documented rule. `CT_SLOT` ("TOLS") is 80 B,
  ten bytes a track, the Insert 2 ids in their order; a save writes it from `par[]`, a load applies it before anything
  reads them. A v2 object stripped of the section is refused whole, never shifted as a v1 one.
- **The pick's namespace**: `TP_ENGINE`'s byte was `fx.h`'s pick and is now the catalog's id (`efx_ef_of_pick` /
  `efx_mode_of_pick`, the inverse of `efx_pick`); the reverb's mode gets its own appended id, `TP_FXMODE`.
- **The delay's TIME** (`dl_old`): v1 had ten divisions, so 122..127 was the 1/4; it loads as 121, still the 1/4.
- **The stride**: the eleven appended ids grew `trk_t`, so `SETG` is decompressed at the v1 length and re-strided into
  today's `par[]` from the last track down. The fixture carries non-default values on T2, T3 and T8, or a shifted stride
  would read as clean.
- **The presets object converts by its version alone** — a preset carries no FX pick at all (`user_preset_t` holds
  `par[NTP_SOUND]`), so its v1→v2 is the version's acceptance, corrected from the design's first draft.
- **`APP_BACKUP_VERSION` 3 with `APP_BACKUP_VERSION_MIN` 2**: an image taken before the landing (version 2, container
  version 1) still restores and then converts; a version 1 image is still refused before anything is erased.

The proof is `tests/fixtures/store_v2.bin` — 6,505 B, sha256 `9639cd6b…`, **written by a `93ce0410` worktree**, a true
version 1 build with `FX_DL_N` 10 and the delay's TIME at 127 (the top of the 1/4 under ten divisions) — read by that
build and by this one during the freeze, plus a save/load round trip showing the two homes agree, a v1 image re-stamped
version 2 and still converting, and a v2 image without `CT_SLOT` refused. The older `store_v1.bin` converts too, as a
second independent v1 image. A v1 slot rewrites as v2 on open (`project_touch`) — a durable conversion, deliberate.

## 5. The pages: one page, five places

One slot page is drawn for Insert 1, Insert 2, FX I, FX II and the master's effect (the colour until landing 5a; `slot_page`, `app/pages.c:835`); the
knobs, the tag, the hint, the list and the picture each dispatch once. Every difference from upstream, with its reason:

| Upstream | Ours | Why |
|---|---|---|
| one slot page | the same, five places | the range's biggest consistency win; a page written once |
| the knobs' names from the effect's row | the same, through `efx_knob_word` | the reverb is one row in eleven modes: the plate's second knob is "motion", the SPU modes' and lush's "decay" |
| the mix as the fourth knob | the same; **a send's fourth is "return"** | a send's slot is wet-only, so its mix is the whole signal and the fourth knob is the level it comes back at |
| extras under SEL | the same: the effect's, then a send's own "send" head (HP, LP, and FX I's feed into FX II) | one page's list has to carry the place's own two rows as well |
| the TYPE row turns past a type with no memory and says NO MEMORY | the same (`1482b9e`): the list marks a row the pool would refuse as **"no memory"** and refuses it | the page keeps every effect the place can hold and says which the pool would not serve, rather than hiding it — page and engine ask the same mask |
| a large-type "not playing: memory full" on the effect's line | "**not playing: no memory**" on the effect's line, not the foot | `b8ddf01`'s constraint is kept (large type's band has no room in the foot); the string follows the catalog's own word |
| a knob's value text from the parameter | a character's knobs print through `tp_text_par` | a drive's tone reads "2.1 kHz" in the engine's text; the same effect reads its own words in a send |
| — | the delay's fine shows a plain percentage | a signed "% of the centre" was in the first draft and dropped: it tested the TIME knob where the fine is the first extra |
| FX: Insert 1, Insert 2, Sends, Throws | the same, **four pages** where this tree had three | Insert 2 is new; a kit has the same four since landing 8 ([66](66-kit-slots.md)), a MIDI track Throws alone |
| a silent kit says nothing on its slot's line | "**not playing: no drum unit**" | a slot with no unit under it is silent and the line says why (landing 8; a difference from upstream, on purpose) |
| Master FX is a GLO page | **Master FX** is the GLO page and the catalog's slot (landing 5a, [69](69-master-fx.md)) | the row closed: the page is upstream's, its list the master's own section (next row) |
| a slot list is the catalog only | a slot page's list keeps its own knob section; the master's effect list is **its own section** | this tree's convention (every page's list repeats its knobs); the master's had been appending all nine GLO pages' sections |
| the Debug page's rows | **SHED** (the ladder's level, then a character a track — its number where the ladder holds its insert dry, `.` where not), **TRIPS**, **LOAD** | four encoders where the page used one (`CORES`); the raw mask and the trip's diagnostics stay off the page, a host `expect` and a log line hold them |

## 6. Shedding

The guard's ladder is evaluated at block boundaries from the last block's load (`guard_apply`, `app/engine.c:495`):
level 0 everything runs; 1 the tracks' Insert 2 sheds; 2 their Insert 1 too; 3 the voices are capped (today's
`GUARD_VOICES`). A trip lands at level 2 **in one block**; a second trip while at 2 steps to 3, so an overload the
inserts do not relieve still gets the cap. Coming down is **one level per `GUARD_STEP_FRAMES`** (44,100 frames, ~1 s).
The **fade is the step**: a shed slot's mix ramps to nothing over `EFX_SHED_N` 441 frames (~10 ms), a bounded ramp, so
the block after a trip is a block with the kernel stopped — the CPU the ladder gives back. A shed slot **keeps its
memory and never re-clears it**: coming back is the same effect's mix gliding up (a 64 KB line passing silent for 46 ms
would be a hole the Debug count hides). **The sends are never shed** — a send-borne overload has only the voice cap, the
accepted tail — and the master's effect is not shed either (landing 5a: it is the runner's now, and `efx_slot_shed` still refuses it): it is the whole mix, so dropping it moves every track at once where the ladder's steps are a track's inserts, and the ladder is for the load a track's insert adds. A **kit's Insert 1 sheds with the ladder**
(per slot since landing 8: the kit's slots are the runner's, [66](66-kit-slots.md); the drumline's own character stage, `dl_char`,
is gone), so a driven kit is not the one track the ladder cannot relieve. Nothing is said to the player; the Debug page's SHED, TRIPS and LOAD are where it is seen.

## 7. What is known and left open

Each is open, with the reason, and on the whole-branch review's triage list.

- **The character's listening round is waived** — owner, 2026-11-29: "louder is a bonus to me anyway". The sound change
  stands on the arithmetic (the stage sees the summed, post-amp, post-pan pair, so a chord saturates as a chord) and on
  the +15 dB a driven track can gain, accepted unlistened. **No listen is claimed anywhere in this record.**
- **Free SRAM is 8,480 B, 288 B above the 8,192 gate.** Task 9 left 232 B (8,424); Task 10's fix rounds returned 56 B.
  The next SRAM-hungry landing must know the margin is nearly gone.
- **(Closed by landing 8: a kit's character is the runner's, its mix a glide, no staircase.) A shed kit's mix is a staircase at the 32-frame cell edges** (76/127 at position 223 → 62/127 at 224) — the
  character's mix is one integer a call, so a shed/release fade is quantised to 32 frames (0.7 ms) inside its 10 ms.
  Ruled deferred: a per-sample mix needs `char_bus` to take a ramp, a wider change than Task 10's gate. Only while the
  guard is stepping.
- **PRESETS' NO MEMORY is overwritten on screen by the following EFFECT message.** The refusal is still announced
  (`say_no`, kept 2 s, pinned by `insert2.xy`); the screen then names the effect actually picked. Changing it means
  touching the announcement priority every page shares.
- **The list resolves a row by its display name**, not by a carried id — a renamed or truncated row would fail silently
  (the list stays open, no message).
- **The sends' own non-GLO pages are unreachable on the panel** — `page_button` returns an effect track to
  `ui.last_inst` on every button but GLO (`app/ui.c:2517`, since `dd795b77`), so their Filter page cannot be opened:
  the sends' HP/LP reach the slot only by MIDI CC 74/75 (FX I's feed into FX II by CC 93). Pre-existing, not this
  landing's. The host simulator reaches the state through a backup restore, which is why the Engine page's redirect
  exists for it.
- **The host simulator's backup restore skips `app_ui_init()`** (`base/host/plat_host.c` against
  `base/device/main_fm1.c:1452`): a base-level divergence, so a restored project keeps the pre-restore selection where
  a device starts its screen again. Recorded, not fixed — a `base/` change would move many scenarios' expectations.
- **A ring on a kit with a moving amount is still sensitive to sequencer cuts** — pre-existing (ring's per-voice state
  and the chunk path), not this landing; tape's wow keeps the same shape.
- **`shed.xy`'s `wait 18` is block-phase-tied** — the release step waits a fixed number of blocks, so a different block
  phase could need one more.
- **The two-voice cap release is now the ladder's single step**: today's "two voices a second" release is replaced by
  the 3→2 step, and level 3 is reached by a second trip while at 2.
- **A slot's plate size at full wet still reads 7.1–7.8 dB on the slew metric** (the slot's own row gates at 6, the send
  column at 8.0); the design's follow-up is a slower plate glide with its own test for the day a track's insert at full
  wet arrives. The three send-side rows Task 3b printed with `~` are closed (the delay's time 12.9 → −1.4 dB, its fine
  9.1 → 1.4, no `~` rows left).
- Also on the list from the rounds: Part A's −125.4 dBFS whole-render difference has no in-tree test of its own
  (`bus_floor_test` isolates the placement); `EFX_SMEAR_N` 128 is unobservable in block counts at every division;
  `split_bench` carries a copy of `split_at` (production logic in a test); and the character path's end-of-piece flush
  has no test of its own.

## 8. The unit, and what is still owed

The landing ran on unit 1 on 2026-11-30. First `893D12EB`: backed up first (`build/backups/20261130T040615`), boot
lines healthy (`no crash recorded`, `rails boot 0B 1B now 0B 1B x0`, `power boot FB 44 A5 C0 fix 0`, `clock boot sys
02 mux 000001C1 fix 0`, `instruments: OK`), and the four demo projects played. The whole-branch review then found two
behaviour defects and a set of guards; its fix wave is `0c3a1faf`, built as **`8628C4DF`** (image 577,936 B, free SRAM
8,480 B) and installed after the review — harbor 65 % mean (94 max), whale 59 (75), `ring … under` unmoved, no crash,
no shed trips.

The log's `aud all` is **microseconds a block of 5,805**, so its figure over 58.05 is the load, and both of its
numbers are **per print window** (the counters are zeroed after each print, `base/device/main_fm1.c`), so a max is one
window's worst block and never a song's: on `893D12EB`, averaged over 25 one-second windows, harbor read 65 % mean,
mirrorball 46, dust 50, whale 59, none of them moving `ring … under` (their per-window worst-block maxima: 82–94 %).
Harbor on `8628C4DF`, 3 × 30 windows: mean median **64 %** (p90 66), per-window worst block median **84 %** (p90 91,
one window of 90 at 113 %, absorbed by the ring), `ring … under` 0 throughout — against Part A's 81 % mean and 85 %
worst block. So the mean is the load to compare and the worst block is one block's business: **the number that matters
musically is `ring … under`**, and the ring's minimum depth (1 of 2) on harbor is the thin headroom to watch if a
later landing adds cost, and a drive on T2's Insert 1 with harbor playing read 64 % with no drops. The same project and script, back to
back against Part A: harbor 81 % mean on `6C21EA19` and 64 % here, so the landing is about a millisecond a block
*cheaper* while playing (the sends' mono wet entry rather than the legacy stereo one) and a few hundred microseconds
dearer idle (the per-block slot work). The store converts on open, so the demo slots are container version 2 now and
`6C21EA19` refuses them — the designed refusal, shown by flashing back.

The install's own numbers, its backups and its way back belong to `../FM1-HISTORY.md`; `../AGENTS.md`'s unit cell says
what is true now.

- **The owner's listen** — the character's round is waived (2026-11-29, "louder is a bonus to me anyway"); what has
  never been heard is the slot page itself and the sends' filter, and that ear is the owner's.
- **The deferred list** is in [57 · its decisions](57-effects-list-decisions.md)'s last section, with the reason each
  waits.
