<!-- SPDX-License-Identifier: MPL-2.0 -->
# 65 — Landing 7: the ergonomic band

**Status: 7a done 2026-12-03 (branch `landing-7a-pages`, `9c18a076`..`7bb160af` off `main` `524d301a`, in `main`; unit 1
runs it, §7a.6). 7b done 2026-12-03 on branch `landing-7b-mixer` (`54e9e0d8`..`008a63a0` off `main` `612da0d4`, then
these records), in `main`; unit 1 runs it, §7b.6. 7c done 2026-12-03 on branch `landing-7c-lowcut` (`a9efc84a`..`f44073f7` off
`main` `5ef45f24`, then these records), in `main` (`222b9de9`); its spike's and its short unit runs are §7c.6.** Design: the
spec; plan: the
plan; the programme's row: [53](53-upstream-capability-programme.md).
This is the one record for all three sub-landings, a section each, each written when its sub-landing lands: **7a, the
pages** (below), 7b, the mixer and the arp's 1/4D, and 7c, the low cut. Each sub-landing is its own branch, review and
merge. The unit's runs and installs are in the workspace memo (`../../../FM1-HISTORY.md`), not here.

## 7a. The pages

Four small changes and a tool that touch no saved data (no section, no converter, `CT_VERSION` 2 as before) and, but for retrig,
nothing at audio rate. Saved data: none; the envelope times past 127 are bytes up to 146 in the fields that held 0..127,
and Play's mode 3 is the same byte.

### 7a.1 What shipped

- **EDIT from Mix opens an FX track's page 2** (`33998e1d`; ours, upstream cannot reach the page either). With FX I or FX II
  selected on a GLO page, EDIT keeps the track and opens its EDIT group at `P_PLAY`: LOW CUT, HIGH CUT, TO FX II (FX I
  only) and a delay's WIDTH. PAGE turns to its Engine page. Any other button, and EDIT from a non-GLO page, keeps the
  old redirect to the last instrument. `page_button` in `app/ui.c`. The row in 55's table of differences says it, and
  ends when upstream reaches the page.
- **A silent kit's Engine page** (`60495b6b`; LOOM `973c749`, its words at `fa088b9`). A fourth kit track draws its pads
  faint and bare (`PIC_VEILED`, a branch in `pic_drumline`) behind a box saying "SILENT, only 3 kits play"
  (`kit_silent_veil`), in place of the red line, which is gone. `kit_silent_veil` is upstream's, byte for byte. This
  fork's large type is off, so the 64 px box's geometry is upstream's and not drawn on the host.
- **Envelopes to ~40 s** (`6546b476`; LOOM `6dc6ec2`). The amp's and the filter's attack, decay and release run past 127
  to `ENV_HI` 146 on the same curve: 146 is 39.7 s, every value up to 127 means what it did. The six ranges in `FIXED`,
  nothing in `voice_chunk` (its coefficients were already `pf(...) / 127`). The text needs no cap (`PK_MS` prints 146's
  time already). A CC reaches 0..127 in and out and the dice do too (`cc_par`, `cc_out_param`, `act_scramble`), so the
  long times are set by hand.
- **Play's retrig** (`50db77d5`; LOOM `befcf7b`, our restart). A fourth voice mode, `VM_RETRIG`: mono, every key starts
  both envelopes from zero. Page text "one voice, each note from silence" (upstream's at `fa088b9`), the mode's name
  and the page's `% 4`. The retrigger branch's test is now `mode != VM_LEGATO`: as `== VM_MONO` a fourth mode would
  have taken legato's path.
- **The tool** (`02fe5f4e`): `tools/load_probe.py --no-load`, which measures the open project as it was set by hand,
  for the unit run (§7a.5).

### 7a.2 Retrig, as built

The owner decided (2026-12-02) the **overlap**: at a key the new note starts at once, its envelopes from zero, on a
second voice, while the old note fades to silence over `RT_FLOOR_S` (4 ms): no added latency, no instant drop. A tie
keeps the filter envelope (45 §7), upstream restarts both.

- **The old voice** goes to `steal_phase` 3 with `fast` set (a flag in the padding after `rt`, so no new storage): the
  steal fade's ramp, at `RT_RATE` instead of `STEAL_RATE`, ending in silence. It is detached at the key (`held` 0, no
  longer the track's `mono_voice`), so no note-off reaches it. A voice not yet heard (two keys in one tick) restarts in
  place.
- **The new note** takes a free voice through `find_voice` with its steal count off, so a retrig adds nothing to
  `synth_load_steals`; it glides from the track's `last_pitch` as a poly note does. On a tie it takes the old voice's
  filter envelope.
- **A full pool** does not make another track's note fade: the note restarts on its own voice, the steal's phase 1 with
  `fast`, after the fall (no 15 ms fade-in, the glide kept, `last_pitch` written by `voice_steal`, a tie keeping the
  filter).
- **A key during a steal's phase** takes no other track's voice: in phase 1 it replaces the pending note, in phase 2 the
  fading-in voice is detached into phase 3. MOD VIEW's pick of the track's voice skips phase 3 as it skips phase 1.

The figures, by 45 §7's measure on a sustained sine (A2, then E3): the largest sample-to-sample step at the key, then the
8 kHz high-passed energy of the four 2 ms windows after it.

| | largest step | 8 kHz high-passed energy, four 2 ms windows |
|---|---|---|
| retrig (the overlap) | 0.00285 | 4.1e-4, 8.2e-5, 4.2e-7, 4.6e-8 |
| mono | 0.00549 | 1.2e-3, 5.9e-4, 1.3e-3, 1.1e-3 |
| steal (one voice, poly) | 0.00326 | 3.8e-4, 4.2e-4, 1.0e-4, 2.4e-4 |

The old note's level at the key is 0.240 (fade slope 0.00136 a sample). The new note matches a poly note's to 6e-8 and
first sounds at sample 3 in both. The old voice is free after 13 sub-blocks. More in the task's own report under
`.superpowers/sdd/2026-12-02-ergonomic-band/` (`task-A4-report.md`).

### 7a.3 Rulings and edges

- **An LFO aimed at an envelope time keeps 127's depth** (`de69adf8`, the final review). Upstream's `fa088b9` scales by
  146; here the depth is capped, so every value up to 127 means what it did.
- **An LFO's sum on an envelope time clamps at 127** (`pf`, upstream's): a time set past 127 with an LFO on it plays at
  most 10 s.
- **A relative (endless) CC can reach 146** through `set_tp`, while CC out sends 127 (upstream's shape).
- **The Envelope picture's synth widths stop at 127's**: `a + d + r` at 146 came to about 219 px of the 208 px, so the
  release overlapped the decay. A drawing change, not a sound one.
- **Retrig's phase 3 ends at `steal_gain <= 1e-6`**, then 0: the float ramp leaves about 3.5e-10, and a test against 0
  freed the voice a sub-block late. Phase 1 keeps `<= 0`, so the full-pool fallback starts about 14 sub-blocks (about
  5 ms) after the key, not 4 ms.
- **A voice taken through `find_voice`'s last loop is an ordinary steal**: `fast` is cleared, 15 ms fade-in, no glide,
  the filter from 0. This corrects spec §4's word "glide" there: `voice_steal` sets `pitch_cur = pitch`.
- **The strings are upstream's at `fa088b9`** (the copy review): "one voice, each note from silence" and "only 3 kits
  play". The spec was written from the earlier wording.

### 7a.4 The budget

Against the parent `main` `524d301a`:

| | `main` `524d301a` | 7a (`7bb160af`) |
|---|---|---|
| Image, B | 553,016 | 553,828 (+812) |
| Free SRAM, B | 42,880 | 42,880 |
| RAM code, B | 30,112 | 30,112 |
| `synth_sizeof()` against `SYNTH_BYTES` | 20,864 | 20,448 of 20,864 B (`synth_test` prints "synth_t: 20448 of 20864 bytes"); `fast` sits in the padding after `rt`, so the struct did not grow |
| `DRUMLINE_BYTES` | 2,240 | untouched by 7a (no drumline change; the compile-time check holds) |
| `dsp_hash` cases | 640 | 644 (640 unchanged, 4 new, 0 differ) |

The image grew in steps: the silent kit's page +96 B (553,112), the envelopes +92 B (553,204; +188 B on the parent
at that point, against the spec's ~60 B, upstream's +56 B), retrig +620 B (553,824; the spec's ~150 B), the LFO's cap
+4 B. The envelopes and retrig cost more than estimated because of the CC and dice caps, the picture's clamp, the
`find_voice` argument and the third phase's branches in the voice path. Free SRAM and RAM code do not move: the spec
expected a few bytes of RAM code for retrig, but `voice_subblock` and `voice_steal` are flash or `RAM_FAR` here
(`tools/size_fns.py`). What this reduces: nothing; it adds flash and capability. Audio rate: retrig adds one voice for at
most 4 ms at each key of a retrig track, nothing in the other modes.

**`dsp_hash`: 644 cases = 640 unchanged + 4 new, 0 differ.** The new cases: `env long amp R146`, `env long filter A146`
(the long curve on one engine) and `retrig felt`, `retrig pm` (a held two-note phrase).

### 7a.5 The tests

- `tests/scenarios/fxpage2.xy`: EDIT from Mix on FX I and FX II opens Play, the knobs move `fenv` and `send2`, PAGE turns
  to Engine, ENV from Mix still returns to the instrument, and a non-GLO EDIT keeps the redirect. `backup.xy` used EDIT
  from Mix as its way to an instrument's Engine page, so it now presses ENV then EDIT.
- `tests/host/kit_silent_pic_test.py` (`kit-silent-pic`) and `kits4.xy`'s shot: the veiled pads and the box.
- `tests/scenarios/longenv.xy`: 146 in `par2.r`, its text 39.7 s, back to 127, a CC in at 127, CC out from 146 sending
  127, a released note still above -90 dBFS 20 s on.
- `synth_test`'s retrig cases (a) to (e): the largest step no larger than mono's plus the fade's own slope; the new
  note a poly note's and its onset not delayed; the old voice free after about 13 sub-blocks; a tie keeping the filter;
  the full-pool fallback (its own voice falls, no other track's note moves, `synth_load_steals` does not move, no
  15 ms fade-in, the glide kept); a key in a steal's phase 1 or 2 taking no other track's voice and leaving no note
  sounding after its note-off; MOD VIEW showing the new note. `retrig_d` checks every other track's voice, not the
  last. And the LFO-depth case. `tests/scenarios/retrig.xy`: the mode on the page (the drawn subtitle it cannot read).
- `tools/load_probe.py --no-load` and its test (`tests/host/load_probe_test.py`).

### 7a.6 The unit

Run on unit 1 on 2026-12-03, build `64BD1A6A` (the workspace memo's history, "unit 1 on landing 7a"; the plan's RUN,
the store left as it was). Boot log healthy (`clock boot sys 02`, `rails boot 0B 1B now 0B 1B x0`, `power boot FB 44
A5 C0 fix 0`). Harbor, `tools/load_probe.py --no-load --song`, three runs of 60 s each: T2 in mono 58.39 / 58.40 /
58.39 % `aud all`, in retrig 58.37 / 58.37 / 58.36 %; guard 0, drops 0, `ring … under 0` in every run. Retrig's
second voice for at most 4 ms at a key costs nothing measurable on this song. EDIT from Mix on FX I opened its page 2
on the panel. The silent kit's page and a release at 146 were checked on the host only.

## 7b. The mixer and the arp's 1/4D

Mix's black keys mute the sound, not the notes, and the arp gains a dotted quarter. One new saved section (`MIXR`, 24 B),
no converter, `CT_VERSION` 2 as before.

### 7b.1 What shipped

- **The arp's speeds are positions in the one division list** (`54e9e0d8`; LOOM `f823f6c`, our shape). `app/dsp/divs.h`
  holds the delay's eleven divisions (`DIVS_DELAY`) and appends 1/32T and 1/64 (`DIVS_EXTRA`) as 11 and 12; the delay
  never reaches them. The arp's own order, upstream's, is `ARP_ORDER`: 1/4D first, then 1/4 to 1/64, twelve in all
  (`NARPSPD` 12, the default 1/16 is index 7, was 6). `ARP_NUM` and `ARP_DEN` are gone, and the speed names come from the
  list at compile time (a host test checks each name is its note and mark). `fx.c` builds `DL_DIV` from the same entries.
  "dotted quarter" is in `words.tsv`. **No converter** (decision 4/9): a project saved before
  7b with an arp track reads each of its speeds and each `TP_P1` lock on it one step slower. The frozen stores and unit
  1's store hold no arp track. `dump_expected.txt`'s aux `p1` 6 to 7 is the same 1/16 default.
- **`MIXR`, the mixer's section** (`de444a57`). Eight state bytes (on, muted, wet only), then eight little-endian key
  masks: 24 B, inline, written by every save, never carried as unknown. A load without it leaves every track on
  (`project_defaults`); a load with it clamps a state past `MIX_WET` to on and masks the keys to eleven
  (`mixr_unpack`, `app/project.c`). The states are in `settings_t` after `trk[]`, so `SETG`'s blob is unchanged.
  Each object's own-section count is a named constant (`PROJ_OWN` 4, `PRES_OWN` 2), `SETG_RESERVE` takes `MIXR_LEN`,
  and `kept_sections`' cap is `CT_MAX` less the object's own count. **The presets object now keeps up to 6 unknown
  sections (was 5); a project keeps 4 (was 5): `MIXR` takes the entry.**
- **The engine's audio mutes** (`e8a18720`; LOOM `f7c62c3`, our bus). The UI writes `engine_amix` and `engine_akeys`
  each frame (`mix_send`); the notes play on. A synth track muted: its voices' gains to 0 through the punch's mute bit
  (perf bit 0, about 2 ms). Wet only (perf bit 1): `bus_out_wet` fades the dry out over about 5 ms (`wetq`, a byte of
  `trk_t`) with the sends as ever. A kit muted: all its keys muted, which is a difference (§7b.3). A kit wet only: its
  pair to 0, its sends at its level (`perf_mute[t]` stays the punch's alone, so a wet kit's sends survive). A kit's key:
  `drumline_amute`, the key's volume, pair and sends faded over about 5 ms (`dvoice_t mq`), a key hit while muted silent
  from its start. The perf cache's key (`perf_key`) carries the mixer state, so a change is not held back by `same`.
  The USB tap of a wet track still carries the track: the wet loop takes the faded-away dry off `was`, so the sum's
  difference is the unfaded pair.
- **Mix's gestures, drawing and words** (`d115268b`, `59264a52`; LOOM `796d488`). A black key's tap mutes or unmutes;
  SEL held and a tap: wet only (again: on). A kit track's black key held and white keys 1 to 11 mute its keys one by one.
  A hold solos at the mixer (the others muted there; a soloed track is heard even if muted, and keeps wet only); the
  double tap's latch stays, and a mute changed on Mix ends a latched solo. The solo no longer touches the scenes' mutes
  (`solo_mute` is gone). A crossed speaker under a muted track, "W" in the track's ink for wet only, the scene's mute bar
  at y 114, SOLO at 104. LEDs: lit heard, dim wet only, off muted or out of a solo. The reader says MUTED, WET ONLY,
  UNMUTED. Hint "BLACK mute|SEL+BLACK wet only|hold to solo", a kit's key held "WHITE mute a sound|let go when done".
  **Arrange's black keys, the scenes' mutes and CC 9 stay the note mutes**, and the mixer's mutes send no CC.
- **Undo leaves the mixer's mutes** (`undo_aside` in `mix_put` and `mix_sound`), as it leaves the scenes'.

### 7b.2 As built: the wet loop in the flash

The bus is always on here (landing 2a), so there is no `bus_prepare`. `synth_bus_out` stays RAM code with its loop byte
for byte as before; one test, `t->wetq || perf.mute & 2`, sends the call to `bus_out_wet`, a second copy of the loop in
the flash (listed in `RAM_FAR`, `tools/size_fns.py`), so the wet loop costs a far call and flash fetches only while a
track is wet or fading, and no RAM code. The spec put it there because the RAM-for-CPU rule does not admit 150 to 300 B of
RAM code for a loop that runs only while a track is wet. A mute changed while a track is idle snaps `wetq` to its target
in `synth_prepare` (`008a63a0`), so the next note has no dry leak and no fade-in.

### 7b.3 Rulings and edges

- **A kit muted at the mixer rings out its inserts** ("make kit match synth"). Upstream zeroes a kit's
  level after its slots, which cuts Insert 1 and Insert 2's tails while a muted synth track's Insert 2 rings on. Here the
  mixer's mute on a kit is "all its keys", set once a stretch in `render_sub` before either core renders, so the keys are
  muted before the slots. `g` stays the punch's and the host's. A written difference from upstream (55).
- **A muted kick key mutes the kick-only feed too** (rumble on a kit): the feed takes the key's fade (`mq`) as the voice's
  gains do. Upstream's tap ignores the mute. A written difference (55); `mixmute_test` has the case (the feed is exactly
  0 when muted).
- **Upstream does not end a latched solo on a kit-key mute; ours matches.**
- **Mix's card line 2** reads "Kit key held: white mutes sounds. SELECT: FX, master, Setup." SEL on Mix opens the track's
  list here, not the projects, so upstream's "SEL for projects" is false here; ours "Turn SELECT for FX I, FX II, the
  master and Setup." does not fit beside the new sentence, so the card names every place in two lines. The hint is
  upstream's; our "|WHITE play" did not fit. Both are written differences (55), for the owner's eye. Large type is off in
  this fork, so that scenario step is dropped.
- **Fixed (`346f5757`): an idle kit set wet only leaked its first hit's dry.** A kit skips `drum_post` when idle, so its
  pair's glide kept its last target and the first hit passed over the glide for about 10 ms (level, pan and punch changes
  on an idle kit had the same shape). `render_drums` now sets the kit's three glides (the pair's two, the sends') to their
  targets when it skips the kit, the gains from one helper (`drum_gains`) shared with `drum_post`. `engine_slot_test` has the
  case (failed first: dry 18.4 in the first block; now 0) and that a sounding kit set wet only still glides. Flash only.
- **A short `MIXR` body is not tested** (the element rule, as `slot_unpack`'s). The clamp is (`008a63a0`).
- **Fixed (`49ee7222`): `holds()`' doubled `for (k)` loop in `app/ui.c`** (base code, `b6fb30ad7`) runs once; no behaviour change.
- **Latched solo and LOAD PROJECT, a MIDI track's notes, the solo's CC 9**: a latched solo survives LOAD PROJECT, a MIDI
  track muted at the mixer still sends its notes (the mixer is audio only), and a solo sends no CC 9 and shows nothing off
  Mix. All follow upstream's model and the spec.

### 7b.4 The budget

Against the parent `main` `612da0d4`, at `008a63a0` (build `53C93E2A`):

| | `main` `612da0d4` | 7b (`008a63a0`) |
|---|---|---|
| Image, B | 553,828 | 556,128 (+2,300) |
| Free SRAM, B | 42,880 | 42,752 (-128) |
| RAM code, B | 30,112 | 30,176 (+64) |
| `SYNTH_BYTES` slack | 424 | 424 (`wetq` sits in the padding) |
| `DRUMLINE_BYTES` slack | not read | 112 |
| `dsp_hash` cases | 644 | 644 (0 differ, 0 new) |

- **Flash, over upstream's +1,924 B.** About 826 B of the image is `bus_out_wet`, the wet loop's second copy, which
  upstream did not need (one loop, a multiply inside it, and `bus_prepare`); that is most of the excess, and the spec's
  "below upstream" did not count it. By commit: arp +60, `MIXR` +216, engine +1,080, UI and card +932. Of the UI, about
  +900 B: `sp_front` +224 (the reader), `input` +156, `draw_page` +138, `ui_frame` +88, `page_footer` +68. The store
  +220 B (`project_load` +140, `settings_pack` +62). A non-inlined `scope_take` on the wet path alone might save about
  100 B.
- **Free SRAM -128 B:** data +64 (`proj` +24, `eng_akeys` 16, `eng_amix` 8, the far pointer 4, alignment) and RAM code
  +64. `perf_key` had grown 8 B to 12 B for a byte of mixer state (+32 B of pool); the final review's fix folds it into `f`
  (bits 2-3), and it is 8 B again.
- **RAM code +64 B, for the owner.** `synth_bus_out` went from 768 to 834 B: the loads of `wetq` and `perf.mute`, the far
  call through a pointer with eight arguments (half on the stack), the `bus_trk` store and the return. Two smaller shapes
  were tried and measured larger (30,188 and 30,184 B). The spec said none was intended and did not count this branch.
- **Audio path:** a muted track's voices keep rendering, so muting saves no CPU (upstream's shape). The wet loop runs only
  while a track is wet or fading, one multiply-add a sample over today's loop. Every kit voice gains a per-chunk test of
  its key's mute bit (upstream measured 783-784 to 785-786 instructions a sample on eight kit voices).

### 7b.5 The tests

- `tests/host/mixmute_test.c` (new): a held note on its voices and on its bus, muted under -300 dB after the fade, wet
  only's sends +0.00 dB, no click on any change by `slew_test`'s 8 kHz measure; a kit's key muted and a key hit while
  muted silent; a muted kick's tap exactly 0; an idle track set wet only has no dry from its first sample (`008a63a0`).
- `tests/host/engine_slot_test.c`: through the real `engine_render`, a wet kit's sends stay at its level, a kit muted at
  the mixer mutes all its keys before its slots and its Insert 2 rings on, the punch's mute still zeroes the whole level.
- `tests/host/store_migrate_test.py`: the frozen stores load with every track on; a save carries `MIXR` and a
  non-default mixer reads back; the clamp (a state past `MIX_WET`, a mask with bits 11-15). `sections_test.py`'s `BIG`
  and `dump_expected.txt` follow.
- `tests/host/seq_test.c` (every arp speed index one further; a 1/4D case, a note every six sixteenths), `fx_test.c` (the
  delay's eleven lengths bit for bit against the old literals) and `synth_test.c` (the names).
- Scenarios: `mixmute.xy` (new), `solo.xy`, `muteout.xy`, `scenes.xy`, `usbtracks.xy`; `arpfast.xy` and `copylocks.xy` by
  number.

### 7b.6 The unit

Run on unit 1 on 2026-12-03, build `53C93E2A` (the workspace memo's history, "unit 1 on landing 7b"; the plan's RUN,
the store left as it was). Boot log healthy (`clock boot sys 02`, `rails boot 0B 1B now 0B 1B x0`, `power boot FB 44
A5 C0 fix 0`). `tools/load_probe.py --slot N --song`, three runs of 60 s each, `aud all` against the parent
`64BD1A6A` (the same code as `612da0d4`): harbor 58.40 / 58.40 / 58.40 → 58.57 / 58.56 / 58.56 %, whale 55.65 /
55.66 / 55.63 → 55.60 / 55.56 / 55.57 %, slot 3 52.44 / 52.43 / 52.42 → 52.43 / 52.42 / 52.43 %; guard 0, drops 0,
`ring … under 0` in every run. No project there holds a mixer state, so the wet loop never ran: harbor's +0.16 (in
both cores' synth stages) is the size of the kit voices' per-chunk mute test upstream measured, or the layout; whale
moved −0.07. On harbor's Mix page, playing, the reader said "MUTED T2", "WET ONLY T3", "T1 keys muted: kick, snare"
and "solo: T4", each undone after; no crash recorded. The mutes' sound is the owner's ear.

## 7c. The low cut

A high-pass on each synth voice, before its filter, on Play 2's KNOB 3. One new track parameter (`TP_HPF`), packed in
`SETG`; no new section for a project, no converter, `CT_VERSION` 2 as before. A project saved before 7c was refused with
no slot; since 2026-12-05 it loads with the low cut off (§7c.8).

### 7c.1 What shipped

- **The filter** (`2ecfdfe9`; LOOM `69c6b13`, our shape). Upstream's mono 12 dB high-pass: x less its one-pole low,
  twice. A pass over the sub-block before the voice's filter loops, once a sub-block, only while the knob is up
  (`low_cut` in `app/dsp/synth.c`, `if (v->c.hpk > 0)`). Its coefficient is made when the value moves (`voice_chunk`,
  `hp_in` against `P(s, trk, TP_HPF)`), not per sample. The voice carries `hpk`, two lows `hp[2]` and `hp_in`; the
  sub-block's `cq_sig` has a seventh byte for the value, so a held voice follows the knob. The span is
  `LOWCUT_OCT` 6.64 octaves, `20 Hz * 2^(v * 6.64 / 127)`: 0 is off, 1 to 127 run from about 20 Hz up. **The filter and the
  text read the one constant**, so the text at 127 reads 1,995 Hz-ish, not 2.00 kHz (`PK_LOWCUT`, `hz_text`).
- **The parameter** (`ff02d740`). `TP_HPF` is appended to `par[]` (id 329) and packed in `SETG` with the others. A lock
  may carry it: `lock2[]` is `NTP_LOCK2` (Insert 2's ten and the low cut), and every loop over it runs to that. A MIDI
  track has no voice to filter: Play 2's KNOB 3 is blank there.
- **A project saved before it is refused with no slot** (no old saves). `settings_unpack` returns -2
  for a version 2 object whose CRC passes and whose stream is not this stride; `project_load` sets `load_why` "an older
  project format", loads the defaults and returns -1, so nothing writes over the slot. The rule is written above
  `project_load` and in [54](54-store-rules.md).
- **`PRLC`, the user presets' low cuts** (`ff02d740`). Sixteen bytes in the presets object, one a user preset
  (`user_lowcut[]`, beside `user_presets[]` and not in it: `presets_load` copies `PRES` as one flat array, so a longer
  struct would shift U2..U16 of an existing object). Absent, every low cut is 0; a value past 127 reads as 127. Saved by
  every presets save. **The presets object now keeps up to 5 unknown sections** (`PRES_OWN` 3, was 2: room for 5 kept sections, was 6): `PRLC`
  takes one of its entries.
- **A preset is the sound, with no low cut** (`1cb185a7`): loading a factory preset and RANDOMIZE PRESETS set the low cut
  to 0, as `load_preset` does; a user preset keeps its own (`PRLC`).
- **Play 2's KNOB 3 reaches it** (`f44073f7`, found on the unit, §7c.6). The page table was `int8_t` and `TP_HPF` (329)
  became 73 in it, a kit key's model byte, which the panel names "pitch": the knob edited another parameter on every synth
  track. The table is `int16_t`. The build had printed `-Wconstant-conversion` for it and nothing read it.
  **`#pragma clang diagnostic error "-Wconstant-conversion"`** (under `__clang__`) is now in `app/app.h` and
  `app/dsp/synth.h`, so such a constant is a build error. The owner (2026-12-03) took it in the app's headers;
  `base/tools/build.py`, which owns `CFLAGS`, is not changed, so a sync has no base diff to carry.
  `tests/scenarios/play2_knob3.xy` turns the knob and reads the text.

### 7c.2 As built: the pass in the flash

`low_cut` is `noinline` and listed in `RAM_FAR` (`tools/size_fns.py`), so it runs from the flash and the voice loop's RAM
code grows by its call site and test only. The spike's variants are in §7c.4.

### 7c.3 Rulings and edges

- **The -2 refusal clears `loaded.have_src` and `loaded.slot`**, as `CT_BAD_VERSION`'s arm does, and sets no slot. If
  wrong, a later autosave could write over a project this build cannot read.
- **`cq_sig`'s seventh byte landed with the filter** (it is the value the quick path compares). If wrong, a held voice
  would not follow the knob.
- **The spike's `XY_LOWCUT` reached `size_fns.py`** too, and stays: the list is the pass's place in the flash.
- **No separate `perf_read`**: `load_probe` reports the same counters.
- **C9 ended without its "on" run** (the KNOB 3 bug stopped it); C3's "on" figures stand, since the port's filter is the
  spike's A.
- **The guard is a pragma in the app's headers, not a build flag** (§7c.1).
- **A factory preset and RANDOMIZE PRESETS set the low cut to 0, a user preset keeps it** (`PRLC`). A preset is the sound
  and the low cut is the track's mix of it; the user's own save is the owner's wish and carries it.
- **The way back from a 7c build is the 7b package and the pre-install store backup.** A 7b build reads a 7c project
  shifted a byte a track and keeps the slot writable (the version 2 arm checks no exhaustion, a newer-format rule §7
  declines).
- **No factory preset has a low cut**: all are 0.
- **Deferred, left:**
  - `hp[]` is not cleared when the knob goes to 0, so a held voice resumes from its old lows (upstream alike).
  - `dump.c` leaves a user preset's low cut out of the dump.
  - The `sections_test` `BIG` comment's "largest".
  - `store_migrate_test`'s older-host case pins `5ef45f24` and rebuilds a host.
  - The pragma is unscoped: it covers base code after `app.h` in the unity translation unit (clean today).
  - `synth_t`'s 128 B slack: the next voice field hits it.

### 7c.4 The budget

The spike (`lowcut-spike`, `a3d3df25` and `2c4e5abd`, never merged; a RAM-only value on a spike CC 77): all three variants
bit-identical to the parent, `dsp_hash` 644, 0 differ for each.

| Variant | Image, B | RAM code, B | Free SRAM, B | Build |
|---|---|---|---|---|
| parent `main` `554cf130` | 556,128 | 30,176 | 42,752 | `53C93E2A` |
| A in the flash | 556,640 | 30,272 (+96: the call site and test in the RAM voice loop) | 42,648 | `04437062` |
| A in RAM | 556,596 | 30,440 (+264) | 42,488 | `E499F4D0` |
| B fused into the loop | 559,648 | 38,072 (+7,896) | 34,840 | `0E650023` |

The spike's first commit restructured the dispatch and moved A's off code (-288 B of RAM code); the review gated that to B
only (`2c4e5abd`), so A's off build is the parent's plus the one test. Host model (C2, sanity only): harbor with a low cut
of 60 on every synth track, A 46.6 to 48.2 % (+1.6), B +1.1. A is the one that went to the unit (§7c.6); A in RAM and B were
not measured there.

The landing, against `main` `554cf130` (the code of `5ef45f24`), at `f44073f7` (build `088BDCB5`):

| | `main` | 7c |
|---|---|---|
| Image, B | 556,128 | 556,552 (+424) |
| Free SRAM, B | 42,752 | 42,624 (-128) |
| RAM code, B | 30,176 | 30,272 (+96) |
| `synth_t` / `SYNTH_BYTES` | 20,448 / 20,864 (416 slack) | 20,736 (128 slack) |
| `DRUMLINE_BYTES` slack | 104 | 104 |
| `dsp_hash` cases | 644 | 659 (0 differ, 15 new) |

The fifteen new cases are a low cut of 20 and of 100 through each filter type, and one with the character stage. The
store: `SETG`'s compressed blob did not grow for a new project (the appended byte is a zero run), so `sections_test`'s
`BIG` stays 2,840 (the real ceiling measured 2,923), and `fitting_presets_section` is now two 174 B sections, 3,832 of
3,840.

### 7c.5 The tests

- `tests/host/synth_test.c`: a reference of upstream's formula (the voice's raw output tapped and injected), the cut off
  against the reference with the same filter for every filter type and for the character path, the level falling as the
  cut rises, a held note following the value on and off, the knob's ends, and the lock (held, read back, cleared by a
  reset).
- `tests/host/store_migrate_test.py`: a round trip (T2, T3, T8, a lock, U1 and U2), the frozen stores' low cut 0, a project
  an older build saved refused with no slot and the store unchanged. `sections_test.py` follows the sizes.
- `tests/host/dsp_hash.c`, `dsp_hash.ref`, `dump_expected.txt`, `store_v1_dump.txt`: the fifteen cases and the fields.
- Scenarios: `play2_knob3.xy` (new: the knob reaches the low cut and its text), `projects.xy` (a refused project).

### 7c.6 The unit

Two runs on unit 1 on 2026-12-03, recorded in the workspace memo (`../../../FM1-HISTORY.md`, 2026-12-03).

**C3, the spike** (builds `53C93E2A` and `04437062`; the owner staged it: the parent and A, A in RAM and B only if A
failed). `tools/load_probe.py --song`, three runs of 60 s each, `aud all`:

| | harbor (slot 4) | slot 3 |
|---|---|---|
| parent `53C93E2A` | 58.57 / 58.57 / 58.56 | 52.30 / 52.30 / 52.29 |
| A, off | 58.81 / 58.82 / 58.78 (+0.24) | 52.54 / 52.54 / 52.53 (+0.24) |
| A, 60 on every synth track | 60.34 / 60.36 / 60.34 | 54.70 / 54.69 / 54.68 |

The worst block was 104.2-104.6 % on the parent and 108.0-108.7 % with the cut on, harbor; ring under 0, guard 0, drops 0
and no crash in every run. **Verdict: on fits** (over off: +1.54 on harbor, +2.15 on slot 3; over the parent +1.78 and +2.39). **Off costs +0.24 on both,
outside the parent's 0.01 spread, so the spec's "off costs nothing" (§8.3) does not hold on the unit**: the per-voice test,
`cq_sig`'s byte, the larger voice and the RAM code's layout. The owner took A in the flash with those costs stated
(2026-12-03). No 6 dB round was needed.

**C9, the landing** (build `3B2B1EA0`, at `1cb185a7`; the owner's short run). A project saved before 7c was refused at
power-on and by LOAD PROJECT, the store byte for byte as before (nothing written). Harbor, whale and slot 3's song, rebuilt
from their scores, open and play. Harbor with the low cut off: 57.66 / 57.66 / 57.66, ring under 0 (the score's harbor,
not the stored one, so not comparable to the figures above). **The "on" run was not done**: the KNOB 3 bug (`f44073f7`)
was found there, and C3's "on" stands for the port's filter, which is the spike's A.

### 7c.7 Still open

From 7b, not this landing's, the owner's: the +64 B of RAM code, an idle kit set wet only plays its first hit dry for about
10 ms, Mix's card wording, and `holds()`' doubled loop. From 7c: the deferred list in §7c.3. **The hardware check is skipped**: the low cut's "on" run and KNOB 3 on the real panel at an install kept on 7c, because the KNOB 3 bug (`f44073f7`) is fixed, 5a's scenarios turn the real knobs, and the spike measured the cut's cost on the unit (§7c.6). The merge is done (`222b9de9`); the spike branch's numbers are in §7c.4.

### 7c.8 A project saved before 7c loads

Unit 1's store (backup `build/backups/20261205T010218.914029Z`) held six projects saved before 7c (slots 1, 3, 5-8),
made by hand and with no score: each opened as OLD FORMAT, defaults loaded. The owner took the exception to 2026-12-02's
"no old saves" for this case, as upstream loads its older formats: `settings_unpack` tries this build's stride, and on a
stream that does not fill it, the stride before the low cut (`NTP_V2LC` = `TP_HPF`), which must end the stream exactly
as version 1's does; `tracks_from` (version 1's mover, now given the stride) moves each track up with the low cut 0,
off. Any other stride is refused as before. `store_migrate_test.py`'s low cut case: (3) a project the host at
`5ef45f24` saved loads with its tempo and T2's cutoff, every low cut off, and saves back at this stride; (4) the same
stream with one match a byte longer is refused with no slot and not written over. Over the backup, the host at
`5ef45f24` and this one dump slots 1-3 and 5-8 the same but for later landings' defaults (5a/5b's master values, REC's
MODE auto, MIDI OUT's byte printed as its number): slot 4 (`long_exp`) is landing 6's. Firmware only; not on a unit.
